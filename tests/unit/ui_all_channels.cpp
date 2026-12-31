/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * "All channels" holds the channels of the codeplug and, after them, those
 * saved on the radio: channel knob, channel list, scan, Channel Setup and
 * Save Channel. The test provides the codeplug and the device memory.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "core/devmem.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"

extern int _ui_channelListName(char *buf, uint8_t max_len, uint8_t index);
extern bool _ui_scanStatus(bool *holding);
extern bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
}

static std::vector<channel_t> table;
static std::vector<uint32_t> bank;
static channel_t slots[DEVMEM_SLOTS];
static bool used[DEVMEM_SLOTS];
static int slotWrites = 0;

extern "C" {
int devmem_init(void)
{
    return 0;
}

int devmem_read(uint16_t slot, channel_t *channel)
{
    if (slot >= DEVMEM_SLOTS)
        return -1;
    memset(channel, 0, sizeof(channel_t));
    if (!used[slot])
        return 1;
    *channel = slots[slot];
    return 0;
}

int devmem_write(uint16_t slot, const channel_t *channel)
{
    if (slot >= DEVMEM_SLOTS)
        return -1;
    slotWrites++;
    used[slot] = (channel != NULL);
    if (channel != NULL)
        slots[slot] = *channel;
    return 0;
}

int cps_open(char *)
{
    return 0;
}

void cps_close()
{
}

int cps_create(char *)
{
    return -1;
}

int cps_readContact(contact_t *, uint16_t)
{
    return -1;
}

int cps_readChannel(channel_t *channel, uint16_t pos)
{
    if (pos >= table.size())
        return -1;
    *channel = table[pos];
    return 0;
}

int cps_readBankHeader(bankHdr_t *hdr, uint16_t pos)
{
    if (bank.empty() || (pos > 0))
        return -1;
    memset(hdr, 0, sizeof(*hdr));
    strcpy(hdr->name, "Bank");
    hdr->ch_count = bank.size();
    return 0;
}

int cps_readBankData(uint16_t, uint16_t pos)
{
    return (pos < bank.size()) ? (int)bank[pos] : -1;
}
}

static channel_t channel(const char *name, uint32_t freq,
                         uint8_t mode = OPMODE_FM)
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = mode;
    ch.rx_frequency = freq;
    ch.tx_frequency = freq;
    strcpy(ch.name, name);
    return ch;
}

static void save(uint16_t slot, const char *name, uint32_t freq)
{
    slots[slot] = channel(name, freq);
    used[slot] = true;
}

static void press(keyboard_t k, bool longPress = false)
{
    bool sync = false;
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = k;
    msg.long_press = longPress ? 1 : 0;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
    msg.value = 0;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
    ui_saveState(); // As the UI thread does after each pass
}

static std::string name()
{
    return state.channel.name;
}

// Open entry "item" of the main menu
static void menu(int item)
{
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_TOP);
    for (int i = 0; i < item; i++) {
        if (!_ui_menuItemHidden(MENU_TOP, i))
            press(KEY_DOWN);
    }
    press(KEY_ENTER);
}

static void start()
{
    table = { channel("A", 430100000), channel("DMR", 430200000, OPMODE_DMR),
              channel("B", 430300000) };
    bank = { 2, 0 };
    memset(used, 0, sizeof(used));
    slotWrites = 0;

    ui_init();
    state.charge = 100;
    state.settings = default_settings;
    state.settings.vpLevel = 0;
    state.gpsDetected = true;
    state.channel = channel("VFO", 433500000, OPMODE_M17);
    state.vfo_channel = state.channel;
    state.bank_enabled = false;
    state.bank = 0;
    state.channel_index = 0;
    state.reverse = false;
    state.memMode = false;
    state.ui_screen = MAIN_VFO;
}

TEST_CASE("All channels: the knob goes on into the device memory",
          "[ui][channels]")
{
    start();
    save(4, "Five", 431000000);
    save(9, "Ten", 432000000);

    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "A");
    press(KEY_DOWN); // Start of the list
    CHECK(name() == "A");
    press(KEY_UP);   // Past the DMR channel
    CHECK(name() == "B");
    press(KEY_UP);
    CHECK(name() == "Five");
    CHECK(devmem_slotOf(state.bank_enabled, state.bank, state.channel_index)
          == 4);
    press(KEY_UP);
    CHECK(name() == "Ten");
    press(KEY_UP); // End of the list
    CHECK(name() == "Ten");
    press(KEY_DOWN);
    CHECK(name() == "Five");
    press(KEY_DOWN);
    CHECK(name() == "B");

    // To the VFO and back: still there
    press(KEY_UP);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_VFO);
    press(KEY_ESC);
    CHECK(name() == "Five");

    // Cleared meanwhile: the next one
    press(KEY_ESC);
    used[4] = false;
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Ten");

    // Nothing saved: the codeplug ends as before
    memset(used, 0, sizeof(used));
    press(KEY_DOWN);
    CHECK(name() == "B");
    press(KEY_UP);
    CHECK(name() == "B");
}

TEST_CASE("All channels: saved channels without a codeplug", "[ui][channels]")
{
    start();
    table.clear();
    bank.clear();
    press(KEY_ESC); // Nothing to show at all
    CHECK(state.ui_screen == MAIN_VFO);

    save(3, "Four", 431000000);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Four");
    press(KEY_DOWN);
    CHECK(name() == "Four");
}

TEST_CASE("All channels: channel list and banks", "[ui][channels]")
{
    start();
    save(4, "Five", 431000000);
    char buf[24];

    menu(M_CHANNEL);
    REQUIRE(state.ui_screen == MENU_CHANNEL);
    REQUIRE(_ui_channelListName(buf, sizeof(buf), 0) == 0);
    CHECK(std::string(buf) == "A");
    REQUIRE(_ui_channelListName(buf, sizeof(buf), 1) == 0);
    CHECK(std::string(buf) == "B");
    REQUIRE(_ui_channelListName(buf, sizeof(buf), 2) == 0);
    CHECK(std::string(buf) == "M05 Five");
    CHECK(_ui_channelListName(buf, sizeof(buf), 3) == -1);
    press(KEY_DOWN);
    press(KEY_DOWN);
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Five");

    // A codeplug bank does not get them
    menu(M_BANK);
    press(KEY_DOWN);
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "B");
    press(KEY_UP);
    CHECK(name() == "A");
    press(KEY_UP);
    CHECK(name() == "A");

    // Device Memory as a bank, as before
    menu(M_BANK);
    press(KEY_DOWN);
    press(KEY_DOWN);
    press(KEY_ENTER);
    CHECK(name() == "Five");
    CHECK(state.bank == DEVMEM_BANK);

    // Back to all channels
    menu(M_BANK);
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK_FALSE(state.bank_enabled);
    CHECK(name() == "A");
    press(KEY_ESC);

    // A large codeplug does not push them off the list
    table.assign(300, channel("X", 430100000));
    menu(M_CHANNEL);
    REQUIRE(_ui_channelListName(buf, sizeof(buf), 254) == 0);
    CHECK(std::string(buf) == "X");
    REQUIRE(_ui_channelListName(buf, sizeof(buf), 255) == 0);
    CHECK(std::string(buf) == "M05 Five");
}

TEST_CASE("All channels: the scan includes the device memory", "[ui][channels]")
{
    start();
    save(4, "Five", 431000000);
    save(9, "Ten", 432000000);
    press(KEY_ESC);
    menu(M_SCAN);
    REQUIRE(_ui_scanStatus(NULL));

    std::vector<std::string> seen;
    bool sync = false;
    for (int i = 0; (i < 400) && (seen.size() < 5); i++) {
        ui_updateFSM(&sync);
        if (seen.empty() || (seen.back() != name()))
            seen.push_back(name());
        delayMs(5);
    }
    CHECK(seen == std::vector<std::string>({ "A", "B", "Five", "Ten", "A" }));
    press(KEY_ESC);
    CHECK_FALSE(_ui_scanStatus(NULL));
}

TEST_CASE("All channels: Channel Setup and Save Channel use the slot",
          "[ui][channels]")
{
    start();
    save(0, "One", 431000000);
    save(4, "Five", 431500000);

    // From the VFO: Channel Setup never touches a slot
    press(KEY_ESC);
    press(KEY_UP);
    press(KEY_UP);
    press(KEY_UP);
    CHECK(name() == "Five");
    press(KEY_ESC);
    menu(M_CHANNEL_SETUP);
    REQUIRE(state.ui_screen == MENU_CHANNEL_SETUP);
    press(KEY_ESC);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_VFO);
    CHECK(slotWrites == 0);
    CHECK(slots[4].rx_frequency == 431500000);

    // From the VFO, Save Channel proposes a free slot
    menu(M_SAVE_MEM);
    REQUIRE(state.ui_screen == MENU_DEVMEM_SAVE);
    press(KEY_ENTER);
    press(KEY_ENTER);
    CHECK(slotWrites == 1);
    CHECK(used[1]);
    CHECK(slots[1].rx_frequency == 433500000);
    CHECK(slots[0].rx_frequency == 431000000);
    press(KEY_ESC);
    press(KEY_ESC);

    // On the saved channel: a change goes to its slot
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Five");
    menu(M_CHANNEL_SETUP);
    state.channel.power = 2000;
    press(KEY_ESC);
    CHECK(slotWrites == 2);
    CHECK(slots[4].power == 2000);
    press(KEY_ESC);

    // Save Channel opens on it: holding '#' clears it
    menu(M_SAVE_MEM);
    press(KEY_HASH, true);
    CHECK_FALSE(used[4]);
    press(KEY_ESC);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    press(KEY_DOWN);
    CHECK(state.channel.rx_frequency == 433500000);
}

// Switch off and on: what state.c stores and loads
static void restart()
{
    ui_saveState();
    ui_init();
    state.channel = state.memMode ? state.vfo_channel : state.channel;
    state.vfo_channel = state.channel;
    state.ui_screen = MAIN_VFO;
    ui_restoreChannel();
    ui_saveState();
}

TEST_CASE("The radio starts where it was", "[ui][channels]")
{
    start();
    save(4, "Five", 431000000);

    // VFO mode
    restart();
    CHECK(state.ui_screen == MAIN_VFO);
    CHECK(name() == "VFO");

    // Channel mode, all channels, the VFO is still there
    press(KEY_ESC);
    press(KEY_UP);
    REQUIRE(name() == "B");
    restart();
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "B");
    press(KEY_UP);
    CHECK(name() == "Five");
    restart();
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Five");
    press(KEY_ESC);
    CHECK(state.ui_screen == MAIN_VFO);
    CHECK(name() == "VFO");

    // The channel is remembered in VFO mode as well
    restart();
    CHECK(state.ui_screen == MAIN_VFO);
    press(KEY_ESC);
    CHECK(name() == "Five");

    // Switched off in a menu: the mode it was opened from counts
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_TOP);
    restart();
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "Five");

    // Bank of the codeplug
    menu(M_BANK);
    press(KEY_DOWN);
    press(KEY_ENTER);
    press(KEY_UP);
    REQUIRE(name() == "A");
    restart();
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(state.bank_enabled);
    CHECK(name() == "A");

    // A new codeplug without that bank: VFO, and all channels from there
    bank.clear();
    restart();
    CHECK(state.ui_screen == MAIN_VFO);
    CHECK(name() == "VFO");
    CHECK_FALSE(state.bank_enabled);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_MEM);
    CHECK(name() == "A");
}

TEST_CASE("Low battery warning in channel mode", "[ui][channels]")
{
    start();
    press(KEY_ESC);
    ui_saveState();
    REQUIRE(state.memMode);

    state.charge = 0;
    state.emergency = false;
    press(KEY_ENTER);
    ui_saveState();
    CHECK(state.ui_screen == MAIN_MEM);
    CHECK(state.memMode);
    CHECK(state.vfo_channel.rx_frequency == 433500000);
    state.emergency = false;
}
