/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/backup.h"
#include "core/xmodem.h"
#include "core/nvmem_device.h"
#include "core/nvmem_access.h"
#include "core/state.h"
#include "core/audio_codec.h"
#include "core/memory_profiling.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "drivers/usb_vcom.h"
#include <string.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "interfaces/display.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "core/vfo.h"
#include "core/usb_test.h"
#include "core/usb_sms.h"
#ifdef CONFIG_C5000_PROBE
#include "drivers/baseband/c5000_probe.h"
#endif
#if defined(BOOTLOADER_ENTRY)
#include "stm32f4xx.h"
#endif

extern const struct nvmDevice eflash;

#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
static const size_t EFLASH_SIZE = 1024*1024;    // 1 MB
#else
static const size_t EFLASH_SIZE = 16*1024*1024; // 16 MB
#endif

static const size_t SECTOR_SIZE = 4096;

static size_t memAddr = 0;

/*
 * A restore may start with a segment header block instead of a raw image
 * starting at address 0. This lets a host (e.g. a codeplug editor) rewrite
 * only some regions of the flash in a single transfer:
 *
 *  offset 0: "ORTXSEG1" magic
 *  offset 8: number of segments (uint32, little endian, 1..RESTORE_MAX_SEGS)
 *  offset 12: per segment start address and length (2 x uint32, LE). Both
 *             must be multiples of the 4 kB sector size.
 *
 * The data of all segments follows the header block, in the given order.
 */
#define RESTORE_MAX_SEGS 64

static const char SEG_MAGIC[8] = { 'O', 'R', 'T', 'X', 'S', 'E', 'G', '1' };

/*
 * Flash regions a segmented restore may write. A plain image (no segment
 * header) is the radio's own full backup and may write everything. On the
 * MD-UV3x0, MD-3x0 and DM-1701 the segments are limited to the codeplug areas: the
 * TYT/OpenRTX codeplug and the old DMR contact database. The OpenRTX
 * settings and VFO at the end of the flash are never written by a segment.
 */
struct flashRegion
{
    uint32_t start;
    uint32_t end;   // Exclusive
};

#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0) || defined(PLATFORM_DM1701)
static const struct flashRegion segAllowed[] =
{
    { 0x002000, 0x040000 },     // TYT general settings, zones, lists
    { 0x110000, 0x1A0000 },     // TYT channels and contacts, RTXC codeplug
    { 0x200000, 0xFA0000 },     // DMR contact database (cleanup only)
#ifdef CONFIG_DEVMEM
    // Device memory (core/devmem.h): its own region, so that a segment
    // clearing the old database area cannot reach it, while a backup of it
    // can still be restored on its own
    { CONFIG_DEVMEM_ADDR, CONFIG_DEVMEM_ADDR + 0x10000 },
#else
    { 0xFA0000, 0xFB0000 },     // DMR contact database, last 64 kB
#endif
};
#else
static const struct flashRegion segAllowed[] =
{
    { 0x000000, 0xFFFFFFFF },
};
#endif

static bool segmentAllowed(uint32_t addr, uint32_t len)
{
    for(size_t i = 0; i < (sizeof(segAllowed) / sizeof(segAllowed[0])); i++)
    {
        if((addr >= segAllowed[i].start) && ((addr + len) <= segAllowed[i].end))
            return true;
    }

    return false;
}

/*
 * Security registers of the SPI flash, holding the calibration data and the
 * hardware information on the MD-UV3x0, MD-3x0 and DM-1701 (NVM areas 1 to 3, 256
 * bytes each). They are read for a full device backup, never written here.
 */
#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0) || defined(PLATFORM_DM1701)
#define SECREG_FIRST_AREA 1
#define SECREG_NUM        3
#define SECREG_SIZE       256
#else
#define SECREG_NUM        0
#endif

static bool fullDump = false;
static bool fwDump   = false;

/*
 * Range read ("ORTX-READ-RANGE <address> <length>"): only a part of the
 * flash, so that a host tool can read a small area (e.g. the device memory)
 * without the whole 16 MB transfer. Read only.
 */
static bool     rangeDump  = false;
static uint32_t rangeStart = 0;
static uint32_t rangeLen   = 0;

/*
 * Firmware backup (MCU flash). On the MD-UV3x0, MD-3x0 and DM-1701 the STM32F405 (or
 * its APM32 clone) has 1 MB of internal flash at 0x08000000: the TYT
 * bootloader in the first 48 kB, then the firmware. The read-out protection
 * of these radios only blocks the debug port and the bootloader, code running
 * from the flash itself can read it. The flash is only read here.
 *
 * The transfer starts with one 1 kB header block:
 *  offset  0: "ORTXFW01" magic
 *  offset  8: flash start address (uint32, little endian)
 *  offset 12: number of flash bytes that follow (uint32, little endian)
 *  offset 16: identification string, as in the "ORTX?" reply, NUL padded
 * followed by the flash content.
 */
#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0) || defined(PLATFORM_DM1701)
#define FW_BACKUP     1
#define MCU_FLASH_BASE 0x08000000UL
#define MCU_FLASH_MAX  (1024UL * 1024UL)
#define MCU_FSIZE_REG  ((const volatile uint16_t *) 0x1FFF7A22UL)
#else
#define FW_BACKUP     0
#endif

static bool     firstBlock;
static uint32_t numSegs;
static uint32_t segAddr[RESTORE_MAX_SEGS];
static uint32_t segLen[RESTORE_MAX_SEGS];
static uint32_t curSeg;
static uint32_t segOffset;

static inline uint32_t readLe32(const uint8_t *p)
{
    return  ((uint32_t) p[0])        | (((uint32_t) p[1]) << 8)
         | (((uint32_t) p[2]) << 16) | (((uint32_t) p[3]) << 24);
}

static uint32_t dumpEnd = 0;

static int getDataCallback(uint8_t *ptr, size_t size)
{
    if((memAddr + size) > dumpEnd) return -1;
    if(nvm_devRead(&eflash, memAddr, ptr, size) < 0) return -1;
    memAddr += size;
    return 0;
}

/**
 * Write data to the flash, erasing each 4kB sector before writing its first
 * byte. Writes must proceed linearly from a sector-aligned address.
 *
 * @return 0 on success, -1 if the flash refused the erase or the write, or
 * if the data read back differs.
 */
static int writeLinear(uint32_t addr, const uint8_t *ptr, size_t size)
{
    if((addr + size) > EFLASH_SIZE) return -1;

    size_t firstSector = (addr + SECTOR_SIZE - 1) / SECTOR_SIZE;
    size_t endSector   = (addr + size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    for(size_t sec = firstSector; sec < endSector; sec++)
    {
        if(nvm_devErase(&eflash, sec * SECTOR_SIZE, SECTOR_SIZE) < 0)
            return -1;
    }

    if(nvm_devWrite(&eflash, addr, ptr, size) < 0)
        return -1;

    // Read the data back: the SPI flash reports neither a refused program
    // (e.g. a write protected area) nor a worn out cell, only a timeout.
    // A difference ends the transfer, so the host does not report success.
    uint8_t buf[128];
    while(size > 0)
    {
        size_t chunk = (size > sizeof(buf)) ? sizeof(buf) : size;
        if(nvm_devRead(&eflash, addr, buf, chunk) < 0)
            return -1;

        if(memcmp(buf, ptr, chunk) != 0)
            return -1;

        addr += chunk;
        ptr  += chunk;
        size -= chunk;
    }

    return 0;
}

static bool parseSegmentHeader(const uint8_t *ptr, size_t size)
{
    if((size < 12) || (memcmp(ptr, SEG_MAGIC, sizeof(SEG_MAGIC)) != 0))
        return false;

    uint32_t count = readLe32(ptr + 8);
    if((count == 0) || (count > RESTORE_MAX_SEGS) || ((12 + 8 * count) > size))
        return false;

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t addr = readLe32(ptr + 12 + 8 * i);
        uint32_t len  = readLe32(ptr + 16 + 8 * i);

        // Reject the whole header on bad segments, nothing gets written
        if(((addr % SECTOR_SIZE) != 0) || ((len % SECTOR_SIZE) != 0) ||
           ((addr + len) > EFLASH_SIZE) || ((addr + len) < addr) ||
           (segmentAllowed(addr, len) == false))
        {
            numSegs = 0;
            return true;
        }

        segAddr[i] = addr;
        segLen[i]  = len;
    }

    numSegs = count;
    return true;
}

static int writeDataCallback(uint8_t *ptr, size_t size)
{
    if(firstBlock)
    {
        firstBlock = false;
        curSeg     = 0;
        segOffset  = 0;

        if(parseSegmentHeader(ptr, size))
        {
            // A refused header ends the transfer: nothing is written and the
            // host is told, instead of taking the data and dropping it.
            return (numSegs == 0) ? -1 : 0;
        }

        // Other files written by this firmware or its host tools start with
        // an "ORTX" magic too (firmware backup, full device backup): they
        // are not flash images, writing them from address 0 would shift
        // everything, the settings included.
        if((size >= 4) && (memcmp(ptr, SEG_MAGIC, 4) == 0))
            return -1;

        // Plain image starting at address 0
        numSegs   = 1;
        segAddr[0] = 0;
        segLen[0]  = EFLASH_SIZE;
    }

    while((size > 0) && (curSeg < numSegs))
    {
        size_t chunk = segLen[curSeg] - segOffset;
        if(chunk > size) chunk = size;

        if(writeLinear(segAddr[curSeg] + segOffset, ptr, chunk) < 0)
            return -1;

        segOffset += chunk;
        ptr       += chunk;
        size      -= chunk;

        if(segOffset >= segLen[curSeg])
        {
            curSeg++;
            segOffset = 0;
        }
    }

    return 0;
}

#if SECREG_NUM > 0
/*
 * Full device backup: one 1 kB block with the security registers (one after
 * the other, then 0xFF), followed by the whole flash.
 */
static bool secRegsSent;

static int getFullDataCallback(uint8_t *ptr, size_t size)
{
    if(secRegsSent)
        return getDataCallback(ptr, size);

    secRegsSent = true;
    memset(ptr, 0xFF, size);
    for(size_t i = 0; i < SECREG_NUM; i++)
    {
        if(((i + 1) * SECREG_SIZE) > size)
            break;

        if(nvm_read(SECREG_FIRST_AREA + i, 0, 0, ptr + (i * SECREG_SIZE),
                    SECREG_SIZE) < 0)
            return -1;
    }

    return 0;
}
#endif

#if FW_BACKUP
static const char FW_MAGIC[8] = { 'O', 'R', 'T', 'X', 'F', 'W', '0', '1' };
static bool     fwHeaderSent;
static uint32_t fwSize;

static void fwIdString(char *buf, size_t len);

/**
 * Size of the MCU flash: the flash size register (in kB) of the STM32F4,
 * limited to 1 MB. A blank or implausible register gives the 1 MB of the
 * STM32F405VG used in these radios.
 */
static uint32_t mcuFlashSize()
{
    uint32_t kb = *MCU_FSIZE_REG;
    if((kb < 256) || (kb > (MCU_FLASH_MAX / 1024)))
        return MCU_FLASH_MAX;

    return kb * 1024;
}

static int getFwDataCallback(uint8_t *ptr, size_t size)
{
    if(fwHeaderSent == false)
    {
        fwHeaderSent = true;
        memset(ptr, 0, size);
        memcpy(ptr, FW_MAGIC, sizeof(FW_MAGIC));
        const uint32_t base = MCU_FLASH_BASE;
        memcpy(ptr + 8,  &base,   4);   // Cortex-M4: little endian
        memcpy(ptr + 12, &fwSize, 4);
        fwIdString((char *) ptr + 16, size - 16);
        return 0;
    }

    if((memAddr + size) > fwSize)
        return -1;

    memcpy(ptr, (const void *) (MCU_FLASH_BASE + memAddr), size);
    memAddr += size;
    return 0;
}
#endif

void eflash_dump()
{
    memAddr = 0;
    dumpEnd = EFLASH_SIZE;

    if(rangeDump)
    {
        rangeDump = false;
        memAddr   = rangeStart;
        dumpEnd   = rangeStart + rangeLen;
        xmodem_sendData(rangeLen, getDataCallback);
        return;
    }

#if FW_BACKUP
    if(fwDump)
    {
        fwDump       = false;
        fwHeaderSent = false;
        fwSize       = mcuFlashSize();
        xmodem_sendData(1024 + fwSize, getFwDataCallback);
        return;
    }
#endif

#if SECREG_NUM > 0
    if(fullDump)
    {
        fullDump    = false;
        secRegsSent = false;
        xmodem_sendData(1024 + EFLASH_SIZE, getFullDataCallback);
        return;
    }
#endif

    xmodem_sendData(EFLASH_SIZE, getDataCallback);
}

void eflash_restore()
{
    firstBlock = true;
    numSegs    = 0;
    // One extra block for an optional segment header
    xmodem_receiveData(EFLASH_SIZE + 1024, writeDataCallback);
}


/*
 * Host commands on the USB serial port, see backup.h.
 */

#ifndef GIT_VERSION
#define GIT_VERSION "unknown"
#endif
// One word: "1.0.0-beta.1+1cb2c05" (fork version and commit), or the commit
// alone for a build without a version tag. See meson.build.
#ifndef USB_VERSION
#define USB_VERSION GIT_VERSION
#endif

#if defined(PLATFORM_MDUV3x0)
#define USB_PLATFORM_NAME "MD-UV3x0"
#elif defined(PLATFORM_MD3x0)
#define USB_PLATFORM_NAME "MD-3x0"
#elif defined(PLATFORM_DM1701)
#define USB_PLATFORM_NAME "DM-1701"
#else
#define USB_PLATFORM_NAME "unknown"
#endif

/*
 * Capabilities listed after the protocol name in the "ORTX?" reply:
 *  FULL "ORTX-READ-FULL" sends the security registers (calibration,
 *       hardware info) in front of the flash backup
 *  WL   segmented restores are limited to the codeplug areas
 *  RTXC an OpenRTX codeplug written to 0x110000 (see cps_rtxc_flash.h) is
 *       used instead of the TYT codeplug
 *  FW   "ORTX-READ-FW" sends the MCU flash (bootloader and firmware)
 *  SET  "ORTX-GET" and "ORTX-SET key=value" read and change the settings
 *  RANGE "ORTX-READ-RANGE <address> <length>" sends a part of the flash
 *  BOOT "ORTX-BOOTLOADER" switches to the TYT bootloader after a
 *       confirmation on the radio
 *  BATT "ORTX-BATT" reports the battery voltage and charge
 *  STAT "ORTX-STAT" reports the live values of the test page in one line
 *  TEST "ORTX-TEST ..." test mode for a test bench: frequency, mode, power,
 *       test signal and limited transmissions (core/usb_test.h)
 *  SMS  "ORTX-SMS ..." sends an M17 SMS on the current channel and reads
 *       the inbox (core/usb_sms.h)
 *  SMSDEL "ORTX-SMS delete <seq>" removes a message from the inbox
 *  HEARD the M17 Last Heard log is kept in the flash at CONFIG_LASTHEARD_ADDR
 *       (core/lastheard.h), readable with RANGE
 *  DEF  "ORTX-DEFAULTS" reports the default values of the settings
 */
#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0) || defined(PLATFORM_DM1701)
#define USB_CAP_RTXC " RTXC"
#else
#define USB_CAP_RTXC ""
#endif

#if FW_BACKUP
#define USB_CAP_FW " FW"
#else
#define USB_CAP_FW ""
#endif

#if defined(BOOTLOADER_ENTRY)
#define USB_CAP_BOOT " BOOT"
#else
#define USB_CAP_BOOT ""
#endif

#if defined(CONFIG_USB_TEST)
#define USB_CAP_TEST " TEST"
#else
#define USB_CAP_TEST ""
#endif

#if defined(CONFIG_USB_SMS)
#define USB_CAP_SMS " SMS SMSDEL"
#else
#define USB_CAP_SMS ""
#endif

#if defined(CONFIG_LASTHEARD_ADDR)
#define USB_CAP_HEARD " HEARD"
#else
#define USB_CAP_HEARD ""
#endif

#if SECREG_NUM > 0
#define USB_CAPABILITIES " FULL WL" USB_CAP_RTXC USB_CAP_FW " SET RANGE" \
                         USB_CAP_BOOT " BATT STAT" USB_CAP_HEARD USB_CAP_TEST \
                         USB_CAP_SMS " DEF"
#else
#define USB_CAPABILITIES "" USB_CAP_RTXC USB_CAP_FW " SET RANGE" USB_CAP_BOOT \
                         " BATT STAT" USB_CAP_HEARD USB_CAP_TEST \
                         USB_CAP_SMS " DEF"
#endif

#define USB_ID_STRING "OpenRTX " USB_PLATFORM_NAME " " USB_VERSION " ORTXSEG1" \
                      USB_CAPABILITIES

#if FW_BACKUP
static void fwIdString(char *buf, size_t len)
{
    strncpy(buf, USB_ID_STRING, len - 1);
    buf[len - 1] = '\0';
}
#endif

static char   usbCmd[96];
static size_t usbCmdLen = 0;

static void usbReply(const char *msg)
{
    vcom_writeBlock(msg, strlen(msg));
    vcom_writeBlock("\r\n", 2);
}

static bool radioTransmitting()
{
    const rtxStatus_t *status = rtx_getStatus();
    return (status->opStatus == TX) || platform_getPttStatus();
}

/*
 * Radio settings over USB ("ORTX-GET", "ORTX-SET key=value"). Each setting
 * has a stable text key, so host tools do not depend on the binary layout of
 * struct settings. Values are integers, except callsign, locator and
 * meta_text. meta_text is the M17 meta text of the current channel and of the
 * VFO, as edited in Settings > M17 > Meta Text (printable ASCII, up to 52
 * characters).
 */
enum usbSettingKind
{
    US_INT,
    US_TEXT
};

struct usbSetting
{
    const char         *key;
    enum usbSettingKind kind;
    int                 min;
    int                 max;
};

// Attenuations the radio cannot use are accepted from 0 dB on, as from older
// host tools: it uses its lowest one instead
#define USB_FM_MIC_ATT_MIN(min) (((min) < 0) ? (min) : 0)

static const struct usbSetting usbSettings[] =
{
    { "callsign",      US_TEXT, 0,   9  },
    { "locator",       US_TEXT, 0,   POSITION_LOCATOR_LEN },
    { "brightness",    US_INT,  5,   100 },
    { "standby",       US_INT,  0,   100 },
    { "contrast",      US_INT,  0,   255 },
    { "timer",         US_INT,  0,   15  },
    { "battery_icon",  US_INT,  0,   1   },
    { "timezone",      US_INT,  -24, 28  },
    { "gps",           US_INT,  0,   1   },
    { "gps_time",      US_INT,  0,   1   },
    { "voice",         US_INT,  0,   vpHigh },
    { "phonetic",      US_INT,  0,   1   },
    { "macro_latch",   US_INT,  0,   1   },
    { "auto_shift",    US_INT,  0,   3   },
    { "step",          US_INT,  0,   10  },
    { "tx_timeout",    US_INT,  0,   7   },
    { "m17_can_rx",    US_INT,  0,   1   },
    { "m17_mic_db",    US_INT,  0,   CODEC_MIC_GAIN_MAX_DB },
    { "m17_mic_filter",US_INT,  0,   1   },
    { "m17_send_loc",  US_INT,  0,   1   },
    { "meta_text",     US_TEXT, 0,   52  },
    { "standby_led",   US_INT,  0,   1   },
    { "fm_mic_att_nfm",US_INT,  USB_FM_MIC_ATT_MIN(FM_MIC_ATT_NFM_MIN), 15 },
    { "fm_mic_att_fm", US_INT,  USB_FM_MIC_ATT_MIN(FM_MIC_ATT_FM_MIN),  15 },
    { "m17_tx_bass",   US_INT,  0,   2 * AUDIO_EQ_ZERO },
    { "m17_tx_treble", US_INT,  0,   2 * AUDIO_EQ_ZERO },
    { "m17_rx_level",  US_INT,  0,   15  },
    { "m17_rx_bass",   US_INT,  0,   2 * AUDIO_EQ_ZERO },
    { "m17_rx_treble", US_INT,  0,   2 * AUDIO_EQ_ZERO },
    { "fm_compressor", US_INT,  0,   1   },
    { "fm_comp_point", US_INT,  0,   15  },
    { "fm_mic_agc",    US_INT,  0,   1   },
    { "fm_agc_level",  US_INT,  0,   7   },
// The entries below have fixed indices, used in the functions that follow:
// those a radio does not have leave a gap without a key
#ifdef CONFIG_DTMF
    // 0 (double) is accepted on all radios, also from profiles of a host tool;
    // those with one stage store it as single
    [33] = { "fm_preemph",   US_INT, FM_PREEMPH_DOUBLE, FM_PREEMPH_OFF },
#ifndef CONFIG_NO_FM_DEEMPH_SWITCH
    [34] = { "fm_deemph",    US_INT, 0,   1   },
#endif
#endif
#ifdef CONFIG_CTCSS_TAIL
    [35] = { "ctcss_tail",   US_INT, 0,   CTCSS_TAIL_240 },
#endif
#ifdef CONFIG_M17_DC_TRIM
    [36] = { "m17_dc",       US_INT, -64, 63  },
#endif
#ifdef CONFIG_REF_TRIM
    [37] = { "ref_trim",     US_INT, -REF_TRIM_MAX, REF_TRIM_MAX },
#endif
#ifdef CONFIG_M17_TX_EQ
    [38] = { "m17_tx_eq",    US_INT, 0,   1   },
#endif
#ifdef CONFIG_CTCSS_TAIL
    [39] = { "ctcss_hold",   US_INT, 0,   CTCSS_HOLD_MAX_MS },
#endif
#ifdef CONFIG_RX_TRIM
    [40] = { "rx_trim_vhf",  US_INT, -RX_TRIM_MAX_HZ, RX_TRIM_MAX_HZ },
    [41] = { "rx_trim_uhf",  US_INT, -RX_TRIM_MAX_HZ, RX_TRIM_MAX_HZ },
#endif
#ifdef CONFIG_M17_CHIP_MODEM
    [42] = { "m17_chip",     US_INT, 0,   1   },
#endif
#ifdef CONFIG_M17_CHIP_MIC
    [43] = { "m17_chip_mic", US_INT, 0,   1   },
#endif
#ifdef CONFIG_M17
    [44] = { "m17_refl_once",US_INT, 0,   1   },
#endif
};

#define USB_SETTING_META    20
#define USB_SETTING_M17_MIC 17

#define USB_SETTINGS_NUM (sizeof(usbSettings) / sizeof(usbSettings[0]))

/*
 * True if this radio has the hardware for a setting. The others are neither
 * listed by "ORTX-GET" nor accepted by "ORTX-SET", like their menu entries,
 * which are hidden too.
 */
static bool usbSettingAvailable(size_t idx)
{
    if(usbSettings[idx].key == NULL)
        return false;

    switch(idx)
    {
#ifndef CONFIG_SCREEN_BRIGHTNESS
        case 2:     // brightness
        case 3:     // standby
            return false;
#endif
#ifndef CONFIG_SCREEN_CONTRAST
        case 4:     // contrast
            return false;
#endif
        case 8:     // gps
        case 9:     // gps_time
            return state.gpsDetected;
#ifndef CONFIG_DTMF
        case 22:    // fm_mic_att_nfm
        case 23:    // fm_mic_att_fm
        case 29:    // fm_compressor
        case 30:    // fm_comp_point
            return false;
#endif
#if !defined(CONFIG_DTMF) || defined(CONFIG_NO_FM_MIC_AGC)
        case 31:    // fm_mic_agc
        case 32:    // fm_agc_level
            return false;
#endif
        default:
            return true;
    }
}

static int usbSettingGet(size_t idx, const struct settings *s)
{
    switch(idx)
    {
        case 2:  return s->brightness;
        case 3:  return s->standbyBright;
        case 4:  return s->contrast;
        case 5:  return s->display_timer;
        case 6:  return s->showBatteryIcon;
        case 7:  return s->utc_timezone;
        case 8:  return s->gps_enabled;
        case 9:  return s->gpsSetTime;
        case 10: return s->vpLevel;
        case 11: return s->vpPhoneticSpell;
        case 12: return s->macroMenuLatch;
        case 13: return s->autoShift;
        case 14: return s->vfoStep;
        case 15: return s->txTimeout;
        case 16: return s->m17_can_rx;
        case 17: return settings_m17MicDb(s);
        case 18: return s->m17MicFilter;
        case 19: return s->m17SendLocator;
        case 21: return (s->standbyLedOff == 0) ? 1 : 0;
        case 22: return -settings_fmMicGain(s, false);
        case 23: return -settings_fmMicGain(s, true);
        case 24: return s->m17TxBass;
        case 25: return s->m17TxTreble;
        case 26: return s->m17RxLevel;
        case 27: return s->m17RxBass;
        case 28: return s->m17RxTreble;
        case 29: return s->fmCompressor;
        case 30: return s->fmCompPoint;
        case 31: return s->fmMicAgc;
        case 32: return s->fmAgcLevel;
#ifdef CONFIG_DTMF
        case 33: return settings_fmPreEmph(s);
        case 34: return (s->fmDeEmphOff == 0) ? 1 : 0;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case 35: return s->ctcssTail;
#endif
#ifdef CONFIG_M17_DC_TRIM
        case 36: return s->m17DcTrim;
#endif
#ifdef CONFIG_REF_TRIM
        case 37: return s->refTrim;
#endif
#ifdef CONFIG_M17_TX_EQ
        case 38: return s->m17TxEq;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case 39: return s->ctcssHoldMs;
#endif
#ifdef CONFIG_RX_TRIM
        case 40: return s->rxTrimVhf;
        case 41: return s->rxTrimUhf;
#endif
#ifdef CONFIG_M17_CHIP_MODEM
        case 42: return settings_m17Chip(s) ? 1 : 0;
#endif
#ifdef CONFIG_M17_CHIP_MIC
        case 43: return s->m17AdcMic ? 0 : 1;
#endif
#ifdef CONFIG_M17
        case 44: return s->m17KeepReflDest ? 0 : 1;
#endif
        default: return 0;
    }
}

static void usbSettingSet(size_t idx, struct settings *s, int v)
{
    switch(idx)
    {
        case 2:  s->brightness      = v; break;
        case 3:  s->standbyBright   = v; break;
        case 4:  s->contrast        = v; break;
        case 5:  s->display_timer   = v; break;
        case 6:  s->showBatteryIcon = v; break;
        case 7:  s->utc_timezone    = v; break;
        case 8:  s->gps_enabled     = v; break;
        case 9:  s->gpsSetTime      = v; break;
        case 10: s->vpLevel         = v; break;
        case 11: s->vpPhoneticSpell = v; break;
        case 12: s->macroMenuLatch  = v; break;
        case 13: s->autoShift       = v; break;
        case 14: s->vfoStep         = v; break;
        case 15: s->txTimeout       = v; break;
        case 16: s->m17_can_rx      = v; break;
        case 17: settings_setM17MicDb(s, v); break;
        case 18: s->m17MicFilter    = v; break;
        case 19: s->m17SendLocator  = v; break;
        case 21: s->standbyLedOff   = (v == 0) ? 1 : 0; break;
        case 22: settings_setFmMicGain(s, false, -v); break;
        case 23: settings_setFmMicGain(s, true, -v); break;
        case 24: s->m17TxBass       = v; break;
        case 25: s->m17TxTreble     = v; break;
        case 26: s->m17RxLevel      = v; break;
        case 27: s->m17RxBass       = v; break;
        case 28: s->m17RxTreble     = v; break;
        case 29: s->fmCompressor    = v; break;
        case 30: s->fmCompPoint     = v; break;
        case 31: s->fmMicAgc        = v; break;
        case 32: s->fmAgcLevel      = v; break;
#ifdef CONFIG_DTMF
        case 33:
            s->fmPreEmph = v;
            s->fmPreEmph = settings_fmPreEmph(s);
            break;
        case 34: s->fmDeEmphOff     = (v == 0) ? 1 : 0; break;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case 35: s->ctcssTail       = v; break;
#endif
#ifdef CONFIG_M17_DC_TRIM
        case 36: s->m17DcTrim       = v; break;
#endif
#ifdef CONFIG_REF_TRIM
        case 37: s->refTrim         = v; break;
#endif
#ifdef CONFIG_M17_TX_EQ
        case 38: s->m17TxEq         = v; break;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case 39: s->ctcssHoldMs     = v; break;
#endif
#ifdef CONFIG_RX_TRIM
        case 40: s->rxTrimVhf       = v; break;
        case 41: s->rxTrimUhf       = v; break;
#endif
#ifdef CONFIG_M17_CHIP_MODEM
        case 42: settings_setM17Chip(s, v != 0); break;
#endif
#ifdef CONFIG_M17_CHIP_MIC
        case 43: s->m17AdcMic       = (v == 0); break;
#endif
#ifdef CONFIG_M17
        case 44: s->m17KeepReflDest = (v == 0); break;
#endif
        default: break;
    }
}

static void usbSendSettings()
{
    struct settings s;
    char meta[sizeof(state.channel.M17_meta_text)];
    char line[80];

    pthread_mutex_lock(&state_mutex);
    s = state.settings;
    memcpy(meta, state.channel.M17_meta_text, sizeof(meta));
    pthread_mutex_unlock(&state_mutex);
    meta[sizeof(meta) - 1] = '\0';

    for(size_t i = 0; i < USB_SETTINGS_NUM; i++)
    {
        if(usbSettingAvailable(i) == false)
            continue;

        if(i == 0)
            snprintf(line, sizeof(line), "callsign=%.9s", s.callsign);
        else if(i == 1)
            snprintf(line, sizeof(line), "locator=%s", s.locator);
        else if(i == USB_SETTING_META)
            snprintf(line, sizeof(line), "meta_text=%s", meta);
        else
            snprintf(line, sizeof(line), "%s=%d", usbSettings[i].key,
                     usbSettingGet(i, &s));
        usbReply(line);
    }

    usbReply("END");
}

/*
 * Default values of the settings, in the format of "ORTX-GET". Texts have
 * none. The M17 mic gain is the one in dB that its default 0 stands for.
 */
static void usbSendDefaults()
{
    char line[80];

    for(size_t i = 0; i < USB_SETTINGS_NUM; i++)
    {
        if((usbSettingAvailable(i) == false) || (usbSettings[i].kind == US_TEXT))
            continue;

        int value = usbSettingGet(i, &default_settings);
        if(i == USB_SETTING_M17_MIC)
            value = codec_micGainDefaultDb();

        snprintf(line, sizeof(line), "%s=%d", usbSettings[i].key, value);
        usbReply(line);
    }

    #if FM_MIC_ATT_NFM_MIN != 0
    snprintf(line, sizeof(line), "fm_mic_att_nfm_min=%d", FM_MIC_ATT_NFM_MIN);
    usbReply(line);
    #endif
    #if FM_MIC_ATT_FM_MIN != 0
    snprintf(line, sizeof(line), "fm_mic_att_fm_min=%d", FM_MIC_ATT_FM_MIN);
    usbReply(line);
    #endif

    usbReply("END");
}

static bool usbValidText(const char *v, size_t maxLen, bool locator,
                         bool freeText)
{
    size_t len = strlen(v);
    if(len > maxLen)
        return false;

    for(size_t i = 0; i < len; i++)
    {
        char c = v[i];
        if(freeText)
        {
            if((c < 0x20) || (c > 0x7e))
                return false;
        }
        else if(locator)
        {
            if(isalnum((unsigned char) c) == 0)
                return false;
        }
        else if((isalnum((unsigned char) c) == 0) && (c != '/') && (c != '-')
                && (c != '.'))
        {
            return false;
        }
    }

    return true;
}

/*
 * Apply "key=value". The state thread saves changed settings to flash after a
 * short time, as for a change made in the menu.
 */
static void usbSetSetting(const char *arg)
{
    // Settings may change in test mode, but not during a transmission
    if(usbTest_transmitting())
    {
        usbReply("ERR BUSY");
        return;
    }

    const char *eq = strchr(arg, '=');
    if(eq == NULL)
    {
        usbReply("ERR SYNTAX");
        return;
    }

    size_t keyLen = eq - arg;
    const char *val = eq + 1;
    size_t idx;
    for(idx = 0; idx < USB_SETTINGS_NUM; idx++)
    {
        if((usbSettings[idx].key != NULL)
           && (strlen(usbSettings[idx].key) == keyLen)
           && (strncmp(usbSettings[idx].key, arg, keyLen) == 0))
            break;
    }

    if((idx >= USB_SETTINGS_NUM) || (usbSettingAvailable(idx) == false))
    {
        usbReply("ERR KEY");
        return;
    }

    const struct usbSetting *set = &usbSettings[idx];
    if(set->kind == US_TEXT)
    {
        if(usbValidText(val, set->max, idx == 1, idx == USB_SETTING_META) == false)
        {
            usbReply("ERR VALUE");
            return;
        }

        pthread_mutex_lock(&state_mutex);
        if(idx == 0)
        {
            memset(state.settings.callsign, 0, sizeof(state.settings.callsign));
            for(size_t i = 0; val[i] != '\0'; i++)
                state.settings.callsign[i] = toupper((unsigned char) val[i]);
        }
        else if(idx == 1)
        {
            memset(state.settings.locator, 0, sizeof(state.settings.locator));
            strncpy(state.settings.locator, val, POSITION_LOCATOR_LEN);
        }
        else
        {
            // Same as the menu: the current channel, and the VFO so that it
            // is kept across a restart.
            memset(state.channel.M17_meta_text, 0,
                   sizeof(state.channel.M17_meta_text));
            strncpy(state.channel.M17_meta_text, val,
                    sizeof(state.channel.M17_meta_text) - 1);
            memset(state.vfo_channel.M17_meta_text, 0,
                   sizeof(state.vfo_channel.M17_meta_text));
            strncpy(state.vfo_channel.M17_meta_text, val,
                    sizeof(state.vfo_channel.M17_meta_text) - 1);
        }
        pthread_mutex_unlock(&state_mutex);
        usbReply("OK");
        return;
    }

    char *end;
    long v = strtol(val, &end, 10);
    if((*val == '\0') || (*end != '\0') || (v < set->min) || (v > set->max))
    {
        usbReply("ERR VALUE");
        return;
    }

    pthread_mutex_lock(&state_mutex);
    usbSettingSet(idx, &state.settings, (int) v);
    if((idx == 14) && (v > 0))
        state.step_index = v - 1;
    pthread_mutex_unlock(&state_mutex);

    // Show a new brightness right away, as the menu does
    if(idx == 2)
        display_setBacklightLevel((uint8_t) v);

    usbReply("OK");
}

/*
 * Arguments of "ORTX-READ-RANGE": start address and length, in decimal (the
 * commands contain no 'C', which hexadecimal numbers could), separated by a
 * space. The range must be within the flash and not empty.
 */
static bool parseDecimal(const char **p, uint32_t *value)
{
    const char *s = *p;
    uint64_t v = 0;

    if((*s < '0') || (*s > '9'))
        return false;

    while((*s >= '0') && (*s <= '9'))
    {
        v = (v * 10) + (uint64_t) (*s - '0');
        if(v > 0xFFFFFFFFULL)
            return false;
        s++;
    }

    *value = (uint32_t) v;
    *p     = s;
    return true;
}

static bool parseRange(const char *args)
{
    uint32_t addr, len;

    if(parseDecimal(&args, &addr) == false)
        return false;
    if(*args++ != ' ')
        return false;
    if(parseDecimal(&args, &len) == false)
        return false;
    if(*args != '\0')
        return false;

    if((len == 0) || (addr >= EFLASH_SIZE) || (len > (EFLASH_SIZE - addr)))
        return false;

    rangeStart = addr;
    rangeLen   = len;
    return true;
}

#if defined(BOOTLOADER_ENTRY)
/*
 * Bootloader request over USB. Written by the device thread (USB command,
 * replies) and the UI thread (answer of the user); single byte accesses.
 */
#define BOOTREQ_TIMEOUT_MS 30000

static volatile uint8_t bootReq = BOOTREQ_IDLE;
static long long        bootReqTime;

static bool bootloaderBusy()
{
    return bootReq != BOOTREQ_IDLE;
}

uint8_t eflash_bootloaderRequest()
{
    return bootReq;
}

void eflash_bootloaderAnswer(bool confirmed)
{
    if(bootReq == BOOTREQ_ASK)
        bootReq = confirmed ? BOOTREQ_GO : BOOTREQ_CANCEL;
}

/*
 * Erase the first flash sector of the firmware, which holds its vector table,
 * and reset the MCU: the TYT bootloader then finds no valid firmware and stays
 * in its update mode (USB DFU). Same method as md380tools
 * (applet/src/usb.c, reboot_into_bootloader()).
 *
 * Once the sector is erased neither the vector table nor any code linked into
 * that sector may be used, and where the linker puts a function is not fixed.
 * So the routine is position independent assembly (no literal pool, no calls)
 * that is copied to SRAM and run from there with interrupts off.
 *
 * FLASH registers (base 0x40023C00): KEYR +0x04, SR +0x0C (BSY bit 16, error
 * flags 0xF3), CR +0x10 (SER bit 1, SNB bits 3-6, PSIZE bits 8-9, STRT bit 16,
 * LOCK bit 31). CR value 0x21A: sector erase, sector 3, 32 bit parallelism
 * (supply 2.7 V - 3.6 V). Reset through SCB->AIRCR (0xE000ED0C), keeping the
 * priority grouping.
 */
extern const uint8_t bootEraseStart[];
extern const uint8_t bootEraseEnd[];

__asm__(
    "    .section .text.bootErase,\"ax\",%progbits\n"
    "    .balign 4\n"
    "    .syntax unified\n"
    "    .thumb\n"
    "    .global bootEraseStart\n"
    "    .global bootEraseEnd\n"
    "bootEraseStart:\n"
    "    cpsid   i\n"
    "    movw    r0, #0x3C00\n"
    "    movt    r0, #0x4002\n"
    "1:  ldr     r1, [r0, #0x0C]\n"         // wait while BSY
    "    tst     r1, #0x10000\n"
    "    bne     1b\n"
    "    ldr     r1, [r0, #0x10]\n"         // unlock if LOCK
    "    tst     r1, #0x80000000\n"
    "    beq     2f\n"
    "    movw    r1, #0x0123\n"
    "    movt    r1, #0x4567\n"
    "    str     r1, [r0, #0x04]\n"
    "    movw    r1, #0x89AB\n"
    "    movt    r1, #0xCDEF\n"
    "    str     r1, [r0, #0x04]\n"
    "2:  movs    r1, #0xF3\n"               // clear stale error flags
    "    str     r1, [r0, #0x0C]\n"
    "    movw    r1, #0x021A\n"             // PSIZE x32 | SNB 3 | SER
    "    str     r1, [r0, #0x10]\n"
    "    orr     r1, r1, #0x10000\n"        // + STRT
    "    str     r1, [r0, #0x10]\n"
    "3:  ldr     r1, [r0, #0x0C]\n"         // wait for the erase
    "    tst     r1, #0x10000\n"
    "    bne     3b\n"
    "    mov     r1, #0x80000000\n"         // lock again
    "    str     r1, [r0, #0x10]\n"
    "    dsb\n"
    "    movw    r0, #0xED0C\n"             // SCB->AIRCR
    "    movt    r0, #0xE000\n"
    "    ldr     r2, [r0]\n"
    "    and     r2, r2, #0x700\n"          // keep PRIGROUP
    "    movw    r1, #0x0004\n"             // SYSRESETREQ
    "    movt    r1, #0x05FA\n"             // VECTKEY
    "    orr     r1, r1, r2\n"
    "    str     r1, [r0]\n"
    "    dsb\n"
    "4:  b       4b\n"
    "    .balign 4\n"
    "bootEraseEnd:\n"
    "    .previous\n"
);

// SRAM copy of the routine: .bss2 is in the 128 kB SRAM, which can execute
// code (the 64 kB CCM RAM holding .data and .bss cannot)
#define BOOT_ERASE_MAX 192
static uint32_t __attribute__((section(".bss2"))) bootEraseRam[BOOT_ERASE_MAX / 4];

static size_t bootEraseSize()
{
    uintptr_t start = ((uintptr_t) bootEraseStart) & ~((uintptr_t) 1);
    uintptr_t end   = ((uintptr_t) bootEraseEnd) & ~((uintptr_t) 1);
    return end - start;
}

static bool enterBootloaderPossible()
{
    size_t size = bootEraseSize();
    return (size > 0) && (size <= BOOT_ERASE_MAX);
}

static void __attribute__((noreturn)) enterBootloader()
{
    __disable_irq();

    const void *start = (const void *)(((uintptr_t) bootEraseStart)
                                       & ~((uintptr_t) 1));
    memcpy(bootEraseRam, start, bootEraseSize());
    __DSB();
    __ISB();

    void (*erase)(void) = (void (*)(void))(((uintptr_t) bootEraseRam) | 1);
    erase();

    while(1) ;
}

void eflash_bootloaderTask()
{
    switch(bootReq)
    {
        case BOOTREQ_ASK:
            if((getTick() - bootReqTime) > BOOTREQ_TIMEOUT_MS)
            {
                bootReq = BOOTREQ_IDLE;
                usbReply("ERR TIMEOUT");
            }
            break;

        case BOOTREQ_CANCEL:
            bootReq = BOOTREQ_IDLE;
            usbReply("ERR CANCELLED");
            break;

        case BOOTREQ_GO:
            // Keep the settings, as at a normal power off
            state_saveNow();

            usbReply("OK BOOTLOADER");
            // Let the reply leave and the UI draw its last screen
            sleepFor(0, 300);
            enterBootloader();
            break;

        default:
            break;
    }
}
#else
static bool bootloaderBusy()
{
    return false;
}
#endif

/*
 * Battery report for host tools, which check the charge before long flash
 * operations. mv and pct are the filtered voltage and charge of the battery
 * icon (held while transmitting). raw is a fresh reading, the mean of 16 ADC
 * samples without the filter, for calibration against a multimeter and for
 * logging a discharge curve. The radio cannot tell whether a charger is
 * connected, so the reply has no charger field.
 */
static void usbSendBattery()
{
    uint32_t raw = 0;
    for(int i = 0; i < 16; i++)
        raw += platform_getVbat();
    raw = (raw + 8) / 16;

    char line[48];
    snprintf(line, sizeof(line), "BATT mv=%u pct=%u raw=%u",
             (unsigned) state.v_bat, (unsigned) state.charge, (unsigned) raw);
    usbReply(line);
}

#if defined(BOOTLOADER_ENTRY)
/*
 * Reset flags of the MCU (top byte of RCC_CSR), read once at startup and
 * cleared, so they tell what caused the last reset only: 0x10 a software
 * reset, as after a kernel error or a fault, 0x08 power on, 0x02 brown-out,
 * 0x04 the reset pin, which is set along with each of the others.
 */
static uint8_t resetFlags = 0;

static void __attribute__((constructor)) readResetFlags()
{
    resetFlags = (uint8_t)(RCC->CSR >> 24);
    RCC->CSR |= RCC_CSR_RMVF;
}
#endif

/*
 * Live values for host tools ("ORTX-STAT"), the same as on the test page, in
 * one line of key=value pairs. Allowed while transmitting. Only values that
 * other threads have already measured are read here: this runs in the main
 * thread, which must not talk to the radio chip (the RTX thread owns the I2C
 * bus to the AT1846S). Fresh readings are only taken from the ADC (MCU
 * temperature, raw battery voltage), as "ORTX-BATT" does. Keys that the
 * radio cannot measure are left out, so host tools must ignore unknown keys
 * and accept missing ones.
 */
static void usbSendStatus()
{
    pthread_mutex_lock(&state_mutex);
    uint32_t upSec  = (uint32_t)(getTick() / 1000);
    rssi_t   rssi   = state.rssi;
    uint16_t mv     = state.v_bat;
    uint8_t  pct    = state.charge;
    uint8_t  volume = state.volume;
    pthread_mutex_unlock(&state_mutex);

    const rtxStatus_t *rtx = rtx_getStatus();
    uint8_t opMode = rtx->opMode;
    bool    tx     = (rtx->opStatus == TX);

    const char *mode = "none";
    if(opMode == OPMODE_FM)
        mode = (rtx->bandwidth == BW_25) ? "fm" : "nfm";
    else if(opMode == OPMODE_M17)
        mode = "m17";
    else if(opMode == OPMODE_DMR)
        mode = "dmr";

    char   line[704];
    size_t len = 0;
    #define STAT_ADD(...) \
        do { \
            if(len < sizeof(line)) \
                len += snprintf(line + len, sizeof(line) - len, __VA_ARGS__); \
        } while(0)

    STAT_ADD("STAT up=%lu mode=%s tx=%d ptt=%d rx=%lu txf=%lu",
             (unsigned long) upSec, mode, tx ? 1 : 0,
             platform_getPttStatus() ? 1 : 0,
             (unsigned long) rtx->rxFrequency,
             (unsigned long) rtx->txFrequency);
    STAT_ADD(" rssi=%ld sql=%d ctcss=%d", (long) rssi,
             rtx_rxSquelchOpen() ? 1 : 0, (int) rtx_fmRxToneDetected());

    // Mic level only while transmitting, as on the level bar: FM from the
    // radio (read by the RTX thread), M17 from the voice encoder
    if(tx)
    {
        int8_t micDb = -90;
        if(opMode == OPMODE_FM)
        {
            #ifdef CONFIG_FM_MIC_LEVEL
            micDb = rtx_fmMicLevelDb();
            #endif
        }
        else
        {
            micDb = codec_micLevelDb();
        }
        STAT_ADD(" mic=%d", (int) micDb);
    }

    #ifdef CONFIG_M17
    struct m17RxQuality q;
    rtx_m17RxQuality(&q);
    STAT_ADD(" m17sync=%d ber=%d frames=%u bad=%u bert_bits=%lu bert_err=%lu"
             " clip=%lu",
             q.locked ? 1 : 0, (int) q.berPermille, (unsigned) q.frames,
             (unsigned) q.badFrames, (unsigned long) q.bertBits,
             (unsigned long) q.bertErrors,
             (unsigned long) codec_clippedFrames());
    // BERT since power-on, over every new lock (fades) and resync
    STAT_ADD(" bert_bits_sum=%lu bert_err_sum=%lu bert_locks=%lu",
             (unsigned long) q.bertBitsSum, (unsigned long) q.bertErrorsSum,
             (unsigned long) q.bertLocks);
    #endif

    #ifdef CONFIG_CTCSS_TAIL
    // Raw AT1846S CTCSS flags (0x1C), last read in RX with tone squelch and
    // tail elimination on: test bench diagnostics of the RX tail detection
    STAT_ADD(" at1c=0x%04x", (unsigned) radio_rxTailFlags());
    #endif

    #ifdef CONFIG_RSSI_MEASURE
    uint8_t raw;
    uint8_t noise;
    radio_getRssiNoiseRaw(&raw, &noise);
    STAT_ADD(" rssi_raw=%u noise_raw=%u pll=%d", (unsigned) raw,
             (unsigned) noise, radio_pllLocked() ? 1 : 0);
    #endif

    // Battery as in "ORTX-BATT": filtered value of the icon and a fresh mean
    // of 16 ADC samples, so a log of these lines can replace battlog
    uint32_t vraw = 0;
    for(int i = 0; i < 16; i++)
        vraw += platform_getVbat();
    vraw = (vraw + 8) / 16;
    STAT_ADD(" mv=%u pct=%u mv_raw=%lu", (unsigned) mv, (unsigned) pct,
             (unsigned long) vraw);

    #ifdef CONFIG_MCU_TEMP
    STAT_ADD(" temp=%d", (int) platform_getMcuTemp());
    #endif

    STAT_ADD(" vol=%u", (unsigned) volume);
    #if defined(BOOTLOADER_ENTRY)
    STAT_ADD(" rst=0x%02x", (unsigned) resetFlags);
    #endif
    #ifdef _MIOSIX
    // Free heap now and the lowest so far: at zero the radio restarts
    STAT_ADD(" heap=%u heap_min=%u", getCurrentFreeHeap(),
             getAbsoluteFreeHeap());
    #endif
    #ifdef CONFIG_USB_TEST
    if(len < sizeof(line))
        len += usbTest_statFields(line + len, sizeof(line) - len);
    #endif
    #ifdef CONFIG_USB_SMS
    if(len < sizeof(line))
        len += usbSms_statFields(line + len, sizeof(line) - len);
    #endif
    #undef STAT_ADD

    usbReply(line);
}

static void usbHandleCommand(const char *cmd)
{
    if(strcmp(cmd, "ORTX?") == 0)
    {
        usbReply(USB_ID_STRING);
        return;
    }

    if(strcmp(cmd, "ORTX-GET") == 0)
    {
        usbSendSettings();
        return;
    }

    if(strcmp(cmd, "ORTX-DEFAULTS") == 0)
    {
        usbSendDefaults();
        return;
    }

    if(strncmp(cmd, "ORTX-SET ", 9) == 0)
    {
        usbSetSetting(cmd + 9);
        return;
    }

    if(strcmp(cmd, "ORTX-BATT") == 0)
    {
        usbSendBattery();
        return;
    }

    if(strcmp(cmd, "ORTX-STAT") == 0)
    {
        #ifdef CONFIG_USB_TEST
        usbTest_touch();
        #endif
        usbSendStatus();
        return;
    }

    #ifdef CONFIG_USB_SMS
    if(strncmp(cmd, "ORTX-SMS", 8) == 0)
    {
        const char *arg = cmd + 8;
        while(*arg == ' ')
            arg++;

        char reply[USB_SMS_REPLY_MAX];
        usbSms_command(arg, reply, sizeof(reply));
        usbReply(reply);
        return;
    }
    #endif

    #ifdef CONFIG_USB_TEST
    if(strncmp(cmd, "ORTX-TEST", 9) == 0)
    {
        const char *arg = cmd + 9;
        while(*arg == ' ')
            arg++;

        char reply[USB_TEST_REPLY_MAX];
        usbTest_command(arg, reply, sizeof(reply));
        usbReply(reply);
        return;
    }
    #endif

    #ifdef CONFIG_C5000_PROBE
    if(strncmp(cmd, "ORTX-PROBE ", 11) == 0)
    {
        c5000Probe_command(cmd + 11);
        return;
    }
    #endif

#if defined(BOOTLOADER_ENTRY)
    if(strcmp(cmd, "ORTX-BOOTLOADER") == 0)
    {
        if(radioTransmitting() || bootloaderBusy() || state.backup_eflash
           || state.restore_eflash)
        {
            usbReply("BUSY");
            return;
        }

        if(enterBootloaderPossible() == false)
        {
            usbReply("ERR LAYOUT");
            return;
        }

        bootReqTime = getTick();
        bootReq     = BOOTREQ_ASK;
        usbReply("OK ASK");
        return;
    }
#endif

    bool full = false;
#if SECREG_NUM > 0
    full = (strcmp(cmd, "ORTX-READ-FULL") == 0);
#endif
    bool fw = false;
#if FW_BACKUP
    fw = (strcmp(cmd, "ORTX-READ-FW") == 0);
#endif
    bool range = false;
    if(strncmp(cmd, "ORTX-READ-RANGE ", 16) == 0)
    {
        if(parseRange(cmd + 16) == false)
        {
            usbReply("ERR RANGE");
            return;
        }
        range = true;
    }
    bool backup  = (strcmp(cmd, "ORTX-READ") == 0) || full || fw || range;
    bool restore = (strcmp(cmd, "ORTX-WRITE") == 0);
    if((backup == false) && (restore == false))
        return;

    if(radioTransmitting() || state.backup_eflash || state.restore_eflash
       || bootloaderBusy())
    {
        usbReply("BUSY");
        return;
    }

    // The radio restarts after the transfer, without its normal shutdown. Before
    // the reply: a backup shall hold the latest settings, and the host starts
    // the transfer with the reply.
    state_saveNow();

    if(fw)
        usbReply("OK FW");
    else if(range)
        usbReply("OK RANGE");
    else
        usbReply(full ? "OK FULL" : (backup ? "OK BACKUP" : "OK RESTORE"));
    fullDump        = full;
    fwDump          = fw;
    rangeDump       = range;
    state.devStatus = DATATRANSFER;
    if(backup)
        state.backup_eflash = true;
    else
        state.restore_eflash = true;
}

void eflash_pollUsbCommand()
{
    char c;
    while(vcom_readBlock(&c, 1) == 1)
    {
        if((c == '\r') || (c == '\n'))
        {
            if(usbCmdLen == 0)
                continue;

            usbCmd[usbCmdLen] = '\0';
            usbCmdLen = 0;
            usbHandleCommand(usbCmd);

            // Leave the rest of the input to the transfer, if one starts
            if(state.backup_eflash || state.restore_eflash)
                return;
        }
        else if(usbCmdLen < (sizeof(usbCmd) - 1))
        {
            usbCmd[usbCmdLen++] = c;
        }
        else
        {
            // Too long for any command: drop it
            usbCmdLen = 0;
        }
    }
}
