/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <array>
#include "drivers/audio/C5000_speaker.h"
#include "drivers/baseband/HR_C5000.h"

/*
 * Set-up of the physical layer transmission, in order. The values are those
 * proven on the HR_C6000 (HR_C6000::startSymbolTx()); the HR_C5000 datasheet
 * documents the same mode in register 0x10 (bits 4:3 = 00), the 30 ms
 * interrupt and 36 bytes of physical layer data in the data page.
 *
 * System clock (0xB9), IF (0x07, 0x08) and 0x35 have the values of the vendor's
 * DMR mode: with the clock of the FM mode the symbols go out at 4000 instead of
 * 4800 per second (measured on an MD-380). 0x0D, 0x0E and 0x36 connect the
 * microphone to the codec and its samples to the I2S port.
 */
static constexpr struct HR_C5000::RegValue SYMBOL_TX_DEFAULT[] = {
    { 0xB9, 0x32 }, { 0x07, 0x0B }, { 0x08, 0xB8 }, { 0x41, 0x00 },
    { 0x10, 0x66 }, { 0x20, 0x00 }, { 0x21, 0x02 }, { 0x22, 0x86 },
    { 0x35, 0x1E }, { 0x0D, 0x8C }, { 0x0E, 0x44 }, { 0x36, 0x00 },
    { 0x40, 0xE3 }
};

HR_C5000::HR_C5000(const struct spiDevice *uSpi, const struct gpioPin uCs) :
    HR_Cx000<C5000_SpiOpModes>(uSpi, uCs)
{
    resetSymbolSetup();
}

void HR_C5000::resetSymbolSetup()
{
    std::copy(std::begin(SYMBOL_TX_DEFAULT), std::end(SYMBOL_TX_DEFAULT),
              setup.begin());
    setupLen = sizeof(SYMBOL_TX_DEFAULT) / sizeof(SYMBOL_TX_DEFAULT[0]);
}

bool HR_C5000::changeSymbolSetup(const uint8_t reg, const uint8_t value)
{
    for (size_t i = 0; i < setupLen; i++) {
        if (setup[i].reg == reg) {
            setup[i].value = value;
            return true;
        }
    }

    if (setupLen >= setup.size())
        return false;

    // Before the last entry, which starts the slot clock
    setup[setupLen] = setup[setupLen - 1];
    setup[setupLen - 1] = { reg, value };
    setupLen += 1;

    return true;
}

void HR_C5000::startSymbolTx()
{
    // Speech playback changes the same registers: it has to put them back
    // before they are saved here, and must not start until they are restored
    symbolTx = true;
    C5000speaker_release();

    // The set-up may be changed over USB while the symbols are sent
    active = setup;
    activeLen = setupLen;

    for (size_t i = 0; i < activeLen; i++)
        savedRegs[i] = writtenCfgRegister(active[i].reg);

    std::array<uint8_t, SYMBOL_SLOT_BYTES> idle;
    idle.fill(SYMBOL_IDLE);

    for (size_t i = 0; i < activeLen; i++) {
        if (i == (activeLen - 1)) {
            writeRam(0, idle.data(), idle.size());
            writeRam(SYMBOL_SLOT_BYTES, idle.data(), idle.size());
        }

        writeCfgRegister(active[i].reg, active[i].value);
    }
}

void HR_C5000::writeSymbolSlot(const uint32_t interrupt, const uint8_t *symbols)
{
    // As on the HR_C6000: two halves, taken in turn. The datasheet of the
    // HR_C5000 names only the first one, but it sends both (measured).
    const uint8_t addr = ((interrupt & 1) != 0) ? 0 : SYMBOL_SLOT_BYTES;

    writeRam(oneHalf ? 0 : addr, symbols, SYMBOL_SLOT_BYTES);
    writeCfgRegister(0x41, 0x80); // Send in the next slot
}

void HR_C5000::stopSymbolTx()
{
    writeCfgRegister(0x41, 0x00); // No more slots

    for (size_t i = activeLen; i > 0; i--)
        writeCfgRegister(active[i - 1].reg, savedRegs[i - 1]);

    symbolTx = false;
}

void HR_C5000::writeRam(const uint8_t addr, const uint8_t *data,
                        const size_t len)
{
    const uint8_t cmd[2] = { static_cast<uint8_t>(C5000_SpiOpModes::DATA),
                             addr };

    ScopedChipSelect cs(uSpi, uCs);
    spi_send(uSpi, cmd, sizeof(cmd));
    spi_send(uSpi, data, len);
}
