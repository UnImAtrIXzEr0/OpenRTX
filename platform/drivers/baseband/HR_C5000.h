/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HRC5000_H
#define HRC5000_H

#include <array>
#include "drivers/baseband/HR_Cx000.h"

enum class C5000_SpiOpModes : uint8_t
{
    CONFIG = 0,     ///< Main configuration registers.
    AUX    = 1,     ///< Auxiliary configuration registers.
    DATA   = 2,     ///< Data register.
    SOUND  = 3,     ///< Voice prompt sample register.
    CMX638 = 4,     ///< CMX638 configuration register.
    AMBE3K = 5      ///< AMBE3000 configuration register.
};

class HR_C5000 : public HR_Cx000<C5000_SpiOpModes>
{
public:
    struct RegValue {
        uint8_t reg;
        uint8_t value;
    };

    /**
     * Constructor.
     *
     * @param uSpi: pointer to SPI device for "user" SPI interface.
     * @param uCs: gpioPin object for "user" SPI chip select.
     */
    HR_C5000(const struct spiDevice *uSpi, const struct gpioPin uCs);

    /**
     * Start sending symbols in the physical layer mode, see
     * HR_C6000::startSymbolTx().
     */
    void startSymbolTx();

    /**
     * Give the chip the symbols of one slot, see HR_C6000::writeSymbolSlot().
     *
     * @param interrupt: timeslot interrupts since startSymbolTx(), from 1.
     * @param symbols: SYMBOL_SLOT_BYTES bytes of dibits.
     */
    void writeSymbolSlot(const uint32_t interrupt, const uint8_t *symbols);

    /**
     * Stop sending symbols and put back the registers startSymbolTx() changed.
     */
    void stopSymbolTx();

    /**
     * @return true from the begin of startSymbolTx() to the end of
     * stopSymbolTx().
     */
    bool symbolTxActive() const
    {
        return symbolTx;
    }

    /**
     * Change one register of the set-up startSymbolTx() writes, from the next
     * start on. For measurements.
     *
     * @param reg: register number.
     * @param value: value to be written.
     * @return false if the set-up is full.
     */
    bool changeSymbolSetup(const uint8_t reg, const uint8_t value);

    /**
     * Go back to the default set-up of startSymbolTx().
     */
    void resetSymbolSetup();

    /**
     * Pick where the symbols of a slot are written. For measurements.
     *
     * @param one: true for always the first half of the data RAM.
     */
    void useOneSymbolHalf(const bool one)
    {
        oneHalf = one;
    }

    static constexpr size_t SYMBOL_SLOT_BYTES = 36; ///< 144 symbols, 30 ms
    static constexpr uint8_t SYMBOL_IDLE = 0x77;    ///< +3 -3 +3 -3

private:
    void writeRam(const uint8_t addr, const uint8_t *data, const size_t len);

    std::array<struct RegValue, 20> setup;
    std::array<struct RegValue, 20> active;
    std::array<uint8_t, 20> savedRegs;
    size_t setupLen;
    size_t activeLen = 0;
    bool oneHalf = false;
    volatile bool symbolTx = false;
};

#endif // HRC5000_H
