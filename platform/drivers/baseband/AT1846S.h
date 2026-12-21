/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AT1846S_H
#define AT1846S_H

#include <stdint.h>
#include <stdbool.h>
#include "core/datatypes.h"

/**
 * Enumeration type defining the bandwidth settings supported by the AT1846S chip.
 */
enum class AT1846S_BW : uint8_t
{
    _12P5 = 0,    ///< 12.5kHz bandwidth.
    _25   = 1     ///< 25kHz bandwidth.
};

/**
 * Enumeration type defining the possible operating mode configurations for the
 * AT1846S chip.
 */
enum class AT1846S_OpMode : uint8_t
{
    FM  = 0,      ///< Analog FM operation.
    DMR = 1       ///< DMR operation.
};

/**
 * Enumeration type defining the AT1846S functional modes.
 */
enum class AT1846S_FuncMode : uint8_t
{
    OFF = 0,      ///< Both TX and RX off.
    RX  = 1,      ///< RX enabled.
    TX  = 2,      ///< TX enabled.
};

/**
 * Low-level driver for AT1846S "radio on a chip" integrated circuit.
 */

class AT1846S
{
public:

    /**
     * \return a reference to the instance of the AT1846S class (singleton).
     */
    static AT1846S& instance()
    {
        static AT1846S instance;
        return instance;
    }

    /**
     * Destructor.
     * When called it implicitly shuts down the AT146S chip.
     */
    ~AT1846S()
    {
        terminate();
    }

    /**
     * Initialise the AT146S chip.
     */
    void init();

    /**
     * Shut down the AT146S chip.
     */
    inline void terminate()
    {
        disableCtcss();
        setFuncMode(AT1846S_FuncMode::OFF);
    }

    /**
     * Set the VCO frequency, either for transmission or reception.
     *
     * @param freq: VCO frequency.
     */
    void setFrequency(const freq_t freq)
    {
        // AT1846S datasheet specifies a frequency step of 1/16th of kHz per bit.
        // Computation of register value is done using 64 bit to avoid overflows,
        // result is then truncated to 32 bits to fit it into the registers.
        uint64_t val = ((uint64_t) freq * 16) / 1000;
        val &= 0xFFFFFFFF;

        uint16_t fHi = (val >> 16) & 0xFFFF;
        uint16_t fLo = val & 0xFFFF;

        i2c_writeReg16(0x29, fHi);
        i2c_writeReg16(0x2A, fLo);

        reloadConfig();
    }

    /**
     * Set the transmission and reception bandwidth.
     *
     * @param band: bandwidth.
     */
    void setBandwidth(const AT1846S_BW band);

    /**
     * Set the operating mode.
     *
     * @param mode: operating mode.
     */
    void setOpMode(const AT1846S_OpMode mode);

    /**
     * Set the functional mode.
     *
     * @param mode: functional mode.
     */
    void setFuncMode(const AT1846S_FuncMode mode)
    {
        /*
         * Functional mode is controlled by bits 5 (RX on) and 6 (TX on) in
         * register 0x30. With a cast and shift we can set it easily.
         */

        uint16_t value = static_cast< uint16_t >(mode) << 5;
        maskSetRegister(0x30, 0x0060, value);
    }

    /**
     * Setup and enable tone output
     * @param freq frequency in 1/10 Hz
     */
    void enableTone(const tone_t freq)
    {
        i2c_writeReg16(0x35, freq); // Set tone 1 freq
        maskSetRegister(0x3A, 0x7000, 0x1000); // Use tone 1
        maskSetRegister(0x79, 0xF000, 0xC000); // Enable tone output
    }

    /**
     * Setup and enable a dual tone output, e.g. a DTMF digit. The microphone
     * is not transmitted while the tones are on.
     *
     * @param freq1: frequency of the first tone, in 1/10 Hz.
     * @param freq2: frequency of the second tone, in 1/10 Hz.
     */
    void enableDualTone(const tone_t freq1, const tone_t freq2)
    {
        i2c_writeReg16(0x35, freq1);           // Set tone 1 freq
        i2c_writeReg16(0x36, freq2);           // Set tone 2 freq
        maskSetRegister(0x3A, 0x7000, 0x3000); // Use tone 1 + tone 2
        maskSetRegister(0x79, 0xF000, 0xC000); // Enable tone output
    }

    /**
     * Change output back to microphone
     */
    void disableTone()
    {
        maskSetRegister(0x3A, 0x7000, 0x4000); // Use microphone
    }

    /**
     * Enable or disable the DTMF decoder for reception.
     *
     * @param enable: true to enable the decoder.
     */
    void enableRxDtmf(const bool enable)
    {
        maskSetRegister(0x7A, 0x8000, enable ? 0x8000 : 0x0000);
    }

    /**
     * Enable or disable the FM pre-emphasis (TX) and de-emphasis (RX) of the
     * AT1846S. The FM operating mode turns it on.
     *
     * @param enable: true to enable pre/de-emphasis.
     */
    void setEmphasis(const bool enable)
    {
        maskSetRegister(0x58, 0x0080, enable ? 0x0000 : 0x0080);
    }

    /**
     * Read a DTMF code detected during reception, if one is ready.
     *
     * @return the DTMF character ('0'-'9', 'A'-'D', '*', '#') or 0 if no
     * new code is available.
     */
    char readRxDtmf()
    {
        uint16_t reg = i2c_readReg16(0x7E);
        if((reg & 0x0010) == 0)
            return 0;

        // Code table from the AT1846S programming guide, chapter 10:
        // 1-9, A-D as hex, E = '*', F = '#', 0 = '0'.
        static const char codes[] = "0123456789ABCD*#";
        return codes[reg & 0x000F];
    }

    /**
     * Enable the CTCSS tone for transmission.
     *
     * @param freq: CTCSS tone frequency.
     */
    void enableTxCtcss(const tone_t freq)
    {
        i2c_writeReg16(0x4A, freq*10);          // Set CTCSS1 frequency reg.
        i2c_writeReg16(0x4B, 0x0000);           // Clear CDCSS bits
        i2c_writeReg16(0x4C, 0x0000);
        maskSetRegister(0x4E, 0xC600, 0x0600);  // Enable CTCSS TX, no phase shift
    }

    /**
     * Enable or disable the squelch tail elimination function, register 0x30
     * bit 11 (tail_elim_en). Without it the chip neither shifts the phase of
     * the transmitted tone (0x4E shift_sel) nor detects a shift in RX
     * (AT1846S programming guide 1.4).
     *
     * @param enable: true to enable the function.
     */
    inline void enableTailElim(const bool enable)
    {
        maskSetRegister(0x30, 0x0800, enable ? 0x0800 : 0x0000);
    }

    /**
     * Shift the phase of the transmitted CTCSS tone, for squelch tail
     * elimination at the end of a transmission (register 0x4E, shift_sel).
     *
     * @param shift: 0 = none, 1 = 120, 2 = 180, 3 = 240 degrees.
     */
    inline void setCtcssPhaseShift(const uint8_t shift)
    {
        maskSetRegister(0x4E, 0xC000, static_cast< uint16_t >(shift & 0x03) << 14);
    }

    /**
     * Enable or disable the detection of a CTCSS phase shift (squelch tail
     * elimination) during reception, register 0x3A bit 4.
     *
     * @param enable: true to enable the detection.
     */
    inline void enableRxCtcssShiftDetect(const bool enable)
    {
        maskSetRegister(0x3A, 0x0010, enable ? 0x0010 : 0x0000);
    }

    /**
     * Read the level of the audio entering the TX path (mic_db, register
     * 0x1A bits 7:0), in steps of 0.5 dB.
     *
     * @return mic level, 0.5 dB per step.
     */
    inline uint8_t readMicLevel()
    {
        // mic_db: register 0x1A bits 7:0, mic signal strength in 0.5 dB
        return static_cast< uint8_t >(i2c_readReg16(0x1A) & 0x00FF);
    }

    /**
     * Check for a CTCSS phase shift in the received tone (flag register
     * 0x1C, invert_det and ctcss_shift).
     *
     * @return true if a phase shift has been detected.
     */
    inline bool rxCtcssShiftDetected()
    {
        return ctcssShiftInFlags(readCtcssFlags());
    }

    /**
     * Read the CTCSS/CDCSS flag register 0x1C.
     *
     * @return register value.
     */
    inline uint16_t readCtcssFlags()
    {
        return i2c_readReg16(0x1C);
    }

    /**
     * @param flags: value of register 0x1C.
     * @return true if it reports a CTCSS phase shift: bit 5 invert_det or
     * bits 4:3 ctcss_shift (0, 120, 180 or 240 degrees detected).
     */
    static inline bool ctcssShiftInFlags(const uint16_t flags)
    {
        return (flags & 0x0038) != 0;
    }

    /**
     * Also detect the RX tone on CTCSS1 (0x4A, 0x3A bit 0), next to the
     * CTCSS2 detection of enableRxCtcss(). The programming guide gives 0x4A
     * as the CTCSS1 frequency "for tx and rx"; the phase shift detection of
     * the tail elimination is assumed to work on CTCSS1 (not verified).
     *
     * @param freq: CTCSS tone frequency.
     */
    void enableRxCtcss1(const tone_t freq)
    {
        i2c_writeReg16(0x4A, freq*10);          // Set CTCSS1 frequency reg.
        maskSetRegister(0x3A, 0x0001, 0x0001);  // CTCSS1 freq. detection
    }

    /**
     * Write a register for a test bench experiment.
     *
     * @param addr: register, 0x100 + register for page 1 (selected by 0x7F).
     * @param value: value to write.
     */
    void writeTestRegister(const uint16_t addr, const uint16_t value)
    {
        if(addr & 0x100)
        {
            i2c_writeReg16(0x7F, 0x0001);
            i2c_writeReg16(addr & 0xFF, value);
            i2c_writeReg16(0x7F, 0x0000);
        }
        else
        {
            i2c_writeReg16(addr & 0xFF, value);
        }
    }

    /**
     * Enable the CTCSS tone detection during reception.
     *
     * @param freq: CTCSS tone frequency.
     */
    void enableRxCtcss(const tone_t freq)
    {
        i2c_writeReg16(0x4D, freq*10);          // Set CTCSS2 frequency reg.
        i2c_writeReg16(0x5B, getCtcssThreshFromTone(freq));
        maskSetRegister(0x3A, 0x001F, 0x0008);  // Enable CTCSS2 freq. detection
    }

    /**
     * Check if CTCSS tone is detected when in RX mode.
     *
     * @return true if the RX CTCSS tone is being detected.
     */
    inline bool rxCtcssDetected()
    {
        // Check if CTCSS detection is enabled: if not, return false.
        if((i2c_readReg16(0x3A) & 0x0008) == 0) return false;

        // Check CTCSS2 compare flag
        uint16_t reg  = i2c_readReg16(0x1C);
        return ((reg & 0x100) != 0);
    }

    /**
     * Turn off both transmission CTCSS tone and reception CTCSS tone decoding.
     */
    inline void disableCtcss()
    {
        maskSetRegister(0x4E, 0x0600, 0x0000);  // Disable TX CTCSS
        maskSetRegister(0x3A, 0x001F, 0x0000);  // Disable CTCSS freq. detection
        i2c_writeReg16(0x4A, 0x0000);           // Clear CTCSS1 frequency reg.
        i2c_writeReg16(0x4D, 0x0000);           // Clear CTCSS2 frequency reg.
    }

    /**
     * Get current RSSI value.
     *
     * @return current RSSI in dBm.
     */
    inline int16_t readRSSI()
    {
        // RSSI value is contained in the upper 8 bits of register 0x1B.
        return -137 + static_cast< int16_t >(i2c_readReg16(0x1B) >> 8);
    }

    /**
     * Read the raw signal strength register: RSSI in the upper byte, noise
     * in the lower byte, both in 1 dB steps without a fixed reference.
     *
     * @return content of register 0x1B.
     */
    inline uint16_t readRssiNoise()
    {
        return i2c_readReg16(0x1B);
    }

    /**
     * Read the PLL lock detection flag (register 0x0D, bit 15).
     *
     * @return true if the PLL is locked.
     */
    inline bool pllLocked()
    {
        return (i2c_readReg16(0x0D) & 0x8000) != 0;
    }

    /**
     * Set the gain of internal programmable gain amplifier.
     *
     * @param gain: PGA gain.
     */
    inline void setPgaGain(const uint8_t gain)
    {
        uint16_t pga = (gain & 0x1F) << 6;
        maskSetRegister(0x0A, 0x07C0, pga);
    }

    /**
     * Set microphone gain for transmission.
     *
     * @param gain: microphone gain.
     */
    inline void setMicGain(const uint8_t gain)
    {
        maskSetRegister(0x41, 0x007F, static_cast< uint16_t >(gain));
    }

    /**
     * Set maximum FM transmission deviation.
     *
     * @param dev: maximum allowed deviation.
     */
    inline void setTxDeviation(const uint16_t dev)
    {
        uint16_t value = (dev & 0x03FF) << 6;
        maskSetRegister(0x59, 0xFFC0, value);
    }

    /**
     * Set the gain for internal automatic gain control system.
     *
     * @param gain: AGC gain.
     */
    inline void setAgcGain(const uint8_t gain)
    {
        uint16_t agc = (gain & 0x0F) << 8;
        maskSetRegister(0x44, 0x0F00, agc);
    }

    /**
     * Set audio gain for recepion.
     *
     * @param analogDacGain: "analog DAC gain" in AT1846S manual.
     * @param digitalGain: "digital voice gain" in AT1846S manual.
     */
    inline void setRxAudioGain(const uint8_t analogDacGain,
                               const uint8_t digitalGain)
    {
        uint16_t value = (analogDacGain & 0x0F) << 4;
        maskSetRegister(0x44, 0x00F0, value);
        maskSetRegister(0x44, 0x000F, static_cast< uint16_t >(digitalGain));
    }

    /**
     * Set noise1 thresholds for squelch opening and closing.
     *
     * @param highTsh: upper threshold.
     * @param lowTsh: lower threshold.
     */
    inline void setNoise1Thresholds(const uint8_t highTsh, const uint8_t lowTsh)
    {
        uint16_t value = ((highTsh & 0x1F) << 8) | (lowTsh & 0x1F);
        i2c_writeReg16(0x48, value);
    }

    /**
     * Set noise2 thresholds for squelch opening and closing.
     *
     * @param highTsh: upper threshold.
     * @param lowTsh: lower threshold.
     */
    inline void setNoise2Thresholds(const uint8_t highTsh, const uint8_t lowTsh)
    {
        uint16_t value = ((highTsh & 0x1F) << 8) | (lowTsh & 0x1F);
        i2c_writeReg16(0x60, value);
    }

    /**
     * Set RSSI thresholds for squelch opening and closing.
     *
     * @param highTsh: upper threshold.
     * @param lowTsh: lower threshold.
     */
    inline void setRssiThresholds(const uint8_t highTsh, const uint8_t lowTsh)
    {
        uint16_t value = ((highTsh & 0x1F) << 8) | (lowTsh & 0x1F);
        i2c_writeReg16(0x3F, value);
    }

    /**
     * Set PA drive control bits.
     *
     * @param value: PA drive value.
     */
    inline void setPaDrive(const uint8_t value)
    {
        uint16_t pa = value << 11;
        maskSetRegister(0x0A, 0x7800, pa);
    }

    /**
     * Set threshold for analog FM squelch opening.
     *
     * @param thresh: squelch threshold.
     */
    inline void setAnalogSqlThresh(const uint8_t thresh)
    {
        i2c_writeReg16(0x49, static_cast< uint16_t >(thresh));
    }

    /**
     * Mute the RX audio output while keeping the chip in RX mode.
     */
    inline void muteRxOutput()
    {
        // Setting bit 7 of register 0x30 mutes the RX audio output
        maskSetRegister(0x30, 0x0080, 0x0080);
    }

    /**
     * Unmute the RX audio output.
     */
    inline void unmuteRxOutput()
    {
        // Clearing bit 7 of register 0x30 unmutes the RX audio output
        maskSetRegister(0x30, 0x0080, 0x0000);
    }

private:

    /**
     * Constructor.
     */
    AT1846S()
    {
        i2c_init();
    }

    /**
     * Helper function to set/clear some specific bits in a register.
     *
     * @param reg: address of the register to be changed.
     * @param mask: bitmask to select which bits to change. To modify the i-th
     * bit in the register, set its value to "1" in the bitmask.
     * @param value: New value for the masked bits.
     */
    inline void maskSetRegister(const uint8_t reg, const uint16_t mask,
                                const uint16_t value)
    {
        uint16_t regVal = i2c_readReg16(reg);
        regVal = (regVal & ~mask) | (value & mask);
        i2c_writeReg16(reg, regVal);
    }

    /**
     * Helper function to be called to make effective some of the AT1846S
     * configuration, when changed with TX or RX active.
     * It has been observed that, to make effective a change in some of the main
     * AT1846S parameters, the chip must be "power cycled" by turning it off and
     * then switching back the previous functionality.
     */
    inline void reloadConfig()
    {
        uint16_t funcMode = i2c_readReg16(0x30) & 0x0060;   // Get current op. status
        maskSetRegister(0x30, 0x0060, 0x0000);              // RX and TX off
        maskSetRegister(0x30, 0x0060, funcMode);            // Restore op. status
    }

    /**
     * Initialise the I2C interface.
     */
    void i2c_init();

    /**
     * Write one register via I2C interface.
     *
     * @param reg: address of the register to be written.
     * @param value: value to be written to the register.
     */
    void i2c_writeReg16(const uint8_t reg, const uint16_t value);

    /**
     * Read one register via I2C interface.
     *
     * @param reg: address of the register to be read.
     */
    uint16_t i2c_readReg16(const uint8_t reg);

    /**
     * This function returns the value to be written into the AT1846S CTCSS
     * threshold register when enabling the detection in RX mode.
     * Values were obtained from the function contained in TYT firmware for
     * MD-UV380 version S18.16 at address 0x0806ba2c.
     *
     * @param tone: tone_t variable specifying the CTCSS tone.
     * @return an uint16_t value to be written directly into AT1846S
     *         CTCSS threshold register.
     */
    uint16_t getCtcssThreshFromTone(const tone_t tone)
    {
        switch(tone)
        {
            case 670:  return 0x0C0D; break;    // 67.0 Hz
            case 693:  return 0x0C0C; break;    // 69.3 Hz
            case 719:  return 0x0B0B; break;    // 71.9 Hz
            case 744:                           // 74.4 Hz
            case 770:  return 0x0A0A; break;    // 77.0 Hz
            case 797:                           // 79.7 Hz
            case 825:  return 0x0909; break;    // 82.5 Hz
            case 854:                           // 85.4 Hz
            case 885:  return 0x0808; break;    // 88.5 Hz
            case 915:                           // 91.5 Hz
            case 948:  return 0x0707; break;    // 94.8 Hz
            case 974:  return 0x0706; break;    // 97.4 Hz
            case 1000:                          // 100.0Hz
            case 1034: return 0x0606; break;    // 103.4Hz
            case 1072:                          // 107.2Hz
            case 1109: return 0x0605; break;    // 110.9Hz
            case 1148: return 0x0505; break;    // 114.8Hz
            case 1188:                          // 118.8Hz
            case 1230: return 0x0504; break;    // 123.0Hz
            case 1273:                          // 127.3Hz
            case 1318: return 0x0404; break;    // 131.8Hz
            case 1365:                          // 136.5Hz
            case 1413:                          // 141.3Hz
            case 1462: return 0x0403; break;    // 146.2Hz
            case 1514: return 0x0504; break;    // 151.4Hz
            case 1567:                          // 156.7Hz
            case 1622:                          // 162.2Hz
            case 1679:                          // 167.9Hz
            case 1713:                          // 171.3Hz
            case 1799: return 0x0403; break;    // 179.9Hz
            case 1862: return 0x0400; break;    // 186.2Hz
            case 1928: return 0x0302; break;    // 192.8Hz
            case 2035:                          // 203.5Hz
            case 2107:                          // 210.7Hz
            case 2181:                          // 218.1Hz
            case 2257: return 0x0302; break;    // 225.7Hz
            case 2336:                          // 233.6Hz
            case 2418:                          // 241.8Hz
            case 2503: return 0x0300; break;    // 250.3Hz

                                                // 159.8Hz, 165.5Hz, 173.8Hz,
                                                // 177.3Hz, 183.5Hz, 189.9Hz,
                                                // 196.6Hz, 199.5Hz, 206.5Hz,
            default:   return 0x0505; break;    // 229.1Hz, 254.1Hz
        }
    }
};

#endif /* AT1846S_H */
