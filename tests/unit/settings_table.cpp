/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Table of the settings for host tools (core/settings_table.c): every setting
 * kept by the radio must be readable and changeable, whatever the operating
 * mode. Built twice: with the functions of the MD-UV3x0 and with those of the
 * MD-3x0, see meson.build.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <set>
#include <string>

extern "C" {
#include "core/settings_table.h"
#include "core/state.h"
}

state_t state;

static const size_t LEN = sizeof(struct settings);

// Bits of the settings block, one byte after the other
struct Bits {
    uint8_t b[LEN] = {};
};

// Mark the bits which differ between two settings blocks
static void addDiff(Bits &bits, const struct settings &x,
                    const struct settings &y)
{
    const uint8_t *p = reinterpret_cast<const uint8_t *>(&x);
    const uint8_t *q = reinterpret_cast<const uint8_t *>(&y);
    for (size_t i = 0; i < LEN; i++)
        bits.b[i] |= p[i] ^ q[i];
}

// Bits an entry of the table can change
static Bits reach(size_t idx)
{
    const struct settingInfo *info = settingsTable_info(idx);
    Bits bits;

    if (info->kind == SETTING_KIND_TEXT) {
        struct settings s = default_settings;
        size_t size = 0;
        char *field = settingsTable_text(idx, &s, &size);
        if (field != nullptr)
            memset(bits.b + (field - reinterpret_cast<char *>(&s)), 0xFF, size);
        return bits;
    }

    // From all bits clear and from all bits set
    for (int fill : { 0x00, 0xFF }) {
        for (int v = info->min; v <= info->max; v++) {
            struct settings before, after;
            memset(&before, fill, LEN);
            after = before;
            settingsTable_set(idx, &after, v);
            addDiff(bits, before, after);
        }
    }

    return bits;
}

// Bits of a field, bit fields included
#define FIELD(name)           \
    []() {                    \
        struct settings x, y; \
        memset(&x, 0, LEN);   \
        y = x;                \
        y.name = ~y.name;     \
        Bits bits;            \
        addDiff(bits, x, y);  \
        return bits;          \
    }()

TEST_CASE("Every setting is in the table", "[settings]")
{
    state.gpsDetected = true;

    Bits seen;
    for (size_t i = 0; i < SETTINGS_TABLE_NUM; i++) {
        if (settingsTable_info(i) == nullptr)
            continue;
        const Bits bits = reach(i);
        for (size_t k = 0; k < LEN; k++)
            seen.b[k] |= bits.b[k];
    }

    /*
     * Fields without an entry, on purpose. A new setting does not belong here:
     * give it an entry in core/settings_table.c.
     */
    const Bits without[] = {
        // Not used any more or never used, the bits are kept
        FIELD(voxLevel),
        FIELD(m17MicGain),
        FIELD(_unusedTxStart),
        FIELD(fmMicGainWide),
        FIELD(_unusedDtmf),
        FIELD(fmMicGain),
        FIELD(_reserved2),
        FIELD(_reserved3),
        // Where the radio was, live values
        FIELD(lastChannel),
        FIELD(lastBank),
        FIELD(lastBankOn),
        FIELD(lastMemMode),
        // Function not on this radio
        FIELD(contrast),
#ifdef TEST_MD3X0
        FIELD(fmDeEmphOff),
        FIELD(fmMicAgc),
        FIELD(fmAgcLevel),
        FIELD(m17DcTrim),
        FIELD(m17TxEq),
        FIELD(rxTrimVhf),
        FIELD(rxTrimUhf),
#endif
    };
    for (const Bits &bits : without) {
        for (size_t k = 0; k < LEN; k++) {
            CHECK((seen.b[k] & bits.b[k]) == 0); // Has an entry after all
            seen.b[k] |= bits.b[k];
        }
    }

    for (size_t k = 0; k < LEN; k++) {
        INFO("Byte " << k
                     << " of struct settings has a field without an entry");
        CHECK(seen.b[k] == 0xFF);
    }
}

TEST_CASE("No two entries change the same setting", "[settings]")
{
    state.gpsDetected = true;

    Bits seen;
    for (size_t i = 0; i < SETTINGS_TABLE_NUM; i++) {
        const struct settingInfo *info = settingsTable_info(i);
        if (info == nullptr)
            continue;
        INFO(info->key);
        const Bits bits = reach(i);
        bool shared = false;
        for (size_t k = 0; k < LEN; k++) {
            shared |= (seen.b[k] & bits.b[k]) != 0;
            seen.b[k] |= bits.b[k];
        }
        CHECK_FALSE(shared);
    }
}

TEST_CASE("Settings are read back as written in both modes", "[settings]")
{
    state.gpsDetected = true;

    for (uint8_t mode : { OPMODE_FM, OPMODE_M17 }) {
        state.channel.mode = mode;
        for (size_t i = 0; i < SETTINGS_TABLE_NUM; i++) {
            const struct settingInfo *info = settingsTable_info(i);
            if ((info == nullptr) || (info->kind == SETTING_KIND_TEXT))
                continue;
            INFO(info->key);
            bool same = true;
            for (int v = info->min; v <= info->max; v++) {
                struct settings s = default_settings;
                settingsTable_set(i, &s, v);
                // Stored as single by radios with one stage
                const int want = ((i == SETTING_FM_PREEMPH)
                                  && (v < FM_PREEMPH_FIRST)) ?
                                     FM_PREEMPH_FIRST :
                                     v;
                same &= (settingsTable_get(i, &s) == want);
            }
            CHECK(same);

            const int def = settingsTable_get(i, &default_settings);
            CHECK(def >= info->min);
            CHECK(def <= info->max);
        }
    }
}

TEST_CASE("Entries have a key and a short description", "[settings]")
{
    state.gpsDetected = true;

    std::set<std::string> keys;
    for (size_t i = 0; i < SETTINGS_TABLE_NUM; i++) {
        const struct settingInfo *info = settingsTable_info(i);
        char line[80];
        CHECK(settingsTable_describe(i, line, sizeof(line))
              == (info != nullptr));
        if (info == nullptr)
            continue;

        INFO(info->key);
        CHECK(keys.insert(info->key).second);
        CHECK(settingsTable_find(info->key, strlen(info->key)) == (int)i);
        CHECK(strlen(info->label) > 0);
        CHECK(strlen(info->label) <= 20);
        CHECK(strchr(info->label, ',') == nullptr);
        CHECK(strlen(line) < sizeof(line) - 1);
        if (info->kind == SETTING_KIND_BOOL) {
            CHECK(info->min == 0);
            CHECK(info->max == 1);
        }
    }

    char line[80];
    REQUIRE(settingsTable_describe(SETTING_TIMEZONE, line, sizeof(line)));
    CHECK(std::string(line) == "timezone=int,all,-24,28,UTC Timezone");
    CHECK(settingsTable_find("step", 3) == -1);
    CHECK(settingsTable_find("nonsense", 8) == -1);
}

TEST_CASE("Settings of missing hardware are left out", "[settings]")
{
    state.gpsDetected = false;
    CHECK(settingsTable_info(SETTING_GPS) == nullptr);
    CHECK(settingsTable_find("gps", 3) == -1);
    CHECK(settingsTable_info(SETTINGS_TABLE_NUM) == nullptr);
}

TEST_CASE("Text settings", "[settings]")
{
    struct settings s = default_settings;

    CHECK(settingsTable_setText(SETTING_CALLSIGN, &s, "db2oe/p"));
    CHECK(std::string(s.callsign) == "DB2OE/P");
    CHECK_FALSE(settingsTable_setText(SETTING_CALLSIGN, &s, "ABCDEFGHIJ"));
    CHECK_FALSE(settingsTable_setText(SETTING_CALLSIGN, &s, "DB 2OE"));
    CHECK(std::string(s.callsign) == "DB2OE/P");

    CHECK(settingsTable_setText(SETTING_LOCATOR, &s, "JO41ab"));
    CHECK(std::string(s.locator) == "JO41ab");

    // 16 digits, letters also in lower case; the neighbours stay
    CHECK(settingsTable_setText(SETTING_DTMF1, &s, "1"));
    CHECK(settingsTable_setText(SETTING_DTMF3, &s, "3"));
    CHECK(settingsTable_setText(SETTING_DTMF2, &s, "0123456789*#abcd"));
    CHECK(std::string(s.dtmfMem[0]) == "1");
    CHECK(std::string(s.dtmfMem[1]) == "0123456789*#ABCD");
    CHECK(std::string(s.dtmfMem[2]) == "3");
    CHECK_FALSE(settingsTable_setText(SETTING_DTMF2, &s, "0123456789*#ABCD1"));
    CHECK_FALSE(settingsTable_setText(SETTING_DTMF2, &s, "12E"));
    CHECK(std::string(s.dtmfMem[1]) == "0123456789*#ABCD");
    CHECK(settingsTable_setText(SETTING_DTMF2, &s, ""));
    CHECK(s.dtmfMem[1][0] == '\0');

    // Of the channel, not of the settings
    CHECK_FALSE(settingsTable_setText(SETTING_META_TEXT, &s, "x"));
}
