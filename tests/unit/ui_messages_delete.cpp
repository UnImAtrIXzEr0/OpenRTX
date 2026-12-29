/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * "Delete all" at the end of the message list, with its confirmation.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>

extern "C" {
#include "core/graphics.h"
#include "core/state.h"
#include "core/input.h"
#include "core/messages.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

extern state_t last_state;
extern void _ui_fsmMessagesList(ui_state_t *ui_state, kbd_msg_t msg);
}

static ui_state_t ui;

static int noRx(const struct pktDesc *)
{
    return 0;
}

static int noTx(const struct message *, struct pktDesc *)
{
    return 0;
}

static const struct messageSrc src = { noRx, noTx, "ALL", "Test", OPMODE_M17 };

static void press(keyboard_t k)
{
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = k;
    _ui_fsmMessagesList(&ui, msg);
}

static uint32_t store(const char *body)
{
    struct message msg = {};
    strcpy(msg.sender, "DL1ABC");
    strcpy(msg.recipient, "DB2OE");
    msg.body = body;
    msg.bodyLen = strlen(body);
    msg.mode = OPMODE_M17;
    msg.direction = MSG_DIR_RX;
    msg.status = MSG_STATUS_RECEIVED;
    msg.unread = 1;
    const int32_t seq = messages_store(&msg);
    REQUIRE(seq > 0);
    return (uint32_t)seq;
}

static void start(int count)
{
    static pthread_mutex_t rtxMutex = PTHREAD_MUTEX_INITIALIZER;
    rtx_init(&rtxMutex); // Takes the packets of the inbox
    messages_init();
    REQUIRE(messages_registerSource(&src) == 0);
    messages_task(OPMODE_M17);
    memset(&ui, 0, sizeof(ui));
    last_state.channel.mode = OPMODE_M17;
    state.settings.vpLevel = 0;
    state.ui_screen = MESSAGES_LIST;
    for (int i = 0; i < count; i++)
        store("text");
    REQUIRE(messages_count() == (size_t)count);
}

TEST_CASE("Messages: delete all asks first", "[ui][messages]")
{
    start(3);

    // Up from the first row wraps around to the last one
    press(KEY_UP);
    press(KEY_ENTER);
    REQUIRE(ui.msg_popup != 0);
    CHECK(messages_count() == 3);

    // The harmless answer is preselected
    press(KEY_ENTER);
    CHECK(ui.msg_popup == 0);
    CHECK(messages_count() == 3);

    // Red closes the question, not the list, whatever is selected
    press(KEY_ENTER);
    press(KEY_DOWN);
    press(KEY_ESC);
    CHECK(ui.msg_popup == 0);
    CHECK(messages_count() == 3);
    CHECK(state.ui_screen == MESSAGES_LIST);

    // Still on "Delete all": confirmed now, with one message arriving before
    press(KEY_ENTER);
    press(KEY_DOWN);
    const uint32_t late = store("late");
    press(KEY_ENTER);
    CHECK(ui.msg_popup == 0);
    REQUIRE(messages_count() == 1);
    CHECK(messages_get(0)->sequence == late);
    CHECK(state.ui_screen == MESSAGES_LIST);
}

TEST_CASE("Messages: the longest question fits its box", "[ui][messages]")
{
    CHECK(gfx_getTextWidth(FONT_SIZE_6PT, "32 SMS, 32 unread")
          <= (CONFIG_SCREEN_WIDTH - 24 - 4));
}

TEST_CASE("Messages: delete all is offered with messages only",
          "[ui][messages]")
{
    start(0);

    // Only "New Message"
    press(KEY_UP);
    press(KEY_UP);
    press(KEY_DOWN);
    CHECK(ui.msg_popup == 0);
    CHECK(ui.messages_list_seq == UINT32_MAX);

    // Reached from above too, after the oldest message
    store("one");
    press(KEY_DOWN);
    CHECK(ui.messages_list_seq == messages_get(0)->sequence);
    press(KEY_DOWN);
    press(KEY_ENTER);
    REQUIRE(ui.msg_popup != 0);
    press(KEY_DOWN);
    press(KEY_ENTER);
    CHECK(messages_count() == 0);

    // On the first row again
    press(KEY_DOWN);
    CHECK(ui.messages_list_seq == UINT32_MAX);
}
