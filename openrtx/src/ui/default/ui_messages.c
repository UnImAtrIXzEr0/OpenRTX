/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "ui/ui_default.h"
#include "ui/ui_strings.h"
#include "core/input.h"
#include "core/messages.h"
#include "core/voicePromptUtils.h"
#include "rtx/rtx.h"
#include "core/msgtemplates.h"

/* Generic menu list renderer, implementation is in "ui_menu.c". Reused here
 * so the message list gets the same scrolling/selection/voice-announcement
 * behaviour as every other list screen (banks, channels, contacts, ...). */
extern void _ui_drawMenuList(uint8_t selected,
                             int (*getCurrentEntry)(char *buf, uint8_t max_len,
                                                    uint8_t index));

/* Keypad text entry, implementation is in "ui.c". These edit the buffer
 * passed in, keeping their cursor in the UI state. */
extern void _ui_textInputReset(char *buf, size_t bufSize);
extern void _ui_textInputKeypad(char *buf, uint16_t max_len, kbd_msg_t msg,
                                bool callsign);
extern void _ui_textInputConfirm(char *buf);
extern void _ui_textInputDel(char *buf);

/* Destinations menu used as recipient picker, implementation is in "ui.c" */
#ifdef CONFIG_M17
extern void _ui_m17OpenDestPicker();
#endif

/* Rows of the compose form, top to bottom, as held in compose_focus. */
enum composeRow {
    COMPOSE_TO = 0,
    COMPOSE_BODY,
    COMPOSE_TEMPLATE,
    COMPOSE_SEND,
    COMPOSE_ROWS,
};

/* Action menus, as held in msg_popup */
enum msgPopup {
    POPUP_NONE = 0,
    POPUP_COMPOSE,
    POPUP_DETAIL,
    POPUP_DELETE_ALL,
};

/* Actions of the compose menu, in the order shown */
enum composeAction {
    ACT_SEND = 0,
    ACT_TEMPLATE,
    ACT_RECIPIENT,
    ACT_DISCARD,
    COMPOSE_ACTIONS,
};

static const char *const composeActions[COMPOSE_ACTIONS] = {
    "Send", "Insert template", "Change recipient", "Discard"
};

/* Confirmation of "Delete all" in the list, the harmless one first */
enum deleteAllAction {
    ACT_KEEP = 0,
    ACT_DELETE_ALL,
    DELETE_ALL_ACTIONS,
};

static const char *const deleteAllActions[DELETE_ALL_ACTIONS] = {
    "Keep", "Delete all"
};

/* Virtual rows of the list, as held in messages_list_seq */
#define SEQ_NEW_MESSAGE UINT32_MAX
#define SEQ_DELETE_ALL (UINT32_MAX - 1)

/* Actions of the message view, for a received and for a sent message */
enum detailAction {
    ACT_REPLY_RESEND = 0,
    ACT_FORWARD_EDIT,
    ACT_DELETE,
    DETAIL_ACTIONS,
};

static const char *const rxActions[DETAIL_ACTIONS] = { "Reply", "Forward",
                                                       "Delete" };
static const char *const txActions[DETAIL_ACTIONS] = { "Send again",
                                                       "Edit and send",
                                                       "Delete" };

/**
 * \internal Callback for _ui_drawMenuList(): formats snapshot entry @p index
 * as "<marker><sender> <body preview>", truncated to fit MAX_ENTRY_LEN. The
 * marker is '!' for a message that failed to send and '*' for an unread one.
 * When compose is available, a virtual "New Message" entry comes first. As
 * long as there are messages, a virtual "Delete all" entry comes last.
 *
 * @return 0 on success, -1 if index is out of range (stops the list).
 */
/* Rows in front of the messages in the list: "New Message" when possible. */
static size_t listOffset(void)
{
    return messages_canCompose(last_state.channel.mode) ? 1 : 0;
}

static int _ui_getMessagesEntryName(char *buf, uint8_t max_len, uint8_t row)
{
    size_t count = messages_count();
    size_t off = listOffset();

    /* Virtual "New Message" item at the top of the list */
    if ((off == 1) && (row == 0)) {
        sniprintf(buf, max_len, "  %s", currentLanguage->newMessage);
        return 0;
    }

    size_t index = row - off;
    if ((count > 0) && (index == count)) {
        sniprintf(buf, max_len, "  %s", deleteAllActions[ACT_DELETE_ALL]);
        return 0;
    }

    if (index < count) {
        const struct message *msg = messages_get(index);
        if (msg == NULL)
            return -1;

        const char *other = (msg->direction == MSG_DIR_TX) ? msg->recipient :
                                                             msg->sender;
        const char *marker = " ";
        if (msg->status == MSG_STATUS_FAILED)
            marker = "!";
        else if (msg->status == MSG_STATUS_SENDING)
            marker = ">";
        else if (msg->status == MSG_STATUS_ECHOED)
            marker = "+";
        else if (msg->unread)
            marker = "*";

        /* Full-length callsign, so that e.g. "N0CALL-1" and "N0CALL-2"
         * stay distinguishable; the preview takes what is left. */
        /* The inbox keeps the text as received (UTF-8): spell out what the
         * fonts lack */
        char text[64];
        messages_displayText(msg->body, text, sizeof(text));
        sniprintf(buf, max_len, "%s%-*.*s %s", marker, MSG_ADDR_MAX_LEN - 1,
                  MSG_ADDR_MAX_LEN - 1, other, text);

        /* The body comes off the air as received: keep a line break in it
         * from moving the rest of the preview onto the next row. */
        for (size_t i = 0; buf[i] != '\0'; i++) {
            if ((uint8_t)buf[i] < ' ')
                buf[i] = ' ';
        }

        return 0;
    }

    return -1;
}

static size_t _ui_messagesListSelection(const ui_state_t *ui_state)
{
    uint32_t pinned = ui_state->messages_list_seq;

    /* Rows: "New Message" first when compose is possible, then the
     * messages, newest first, then "Delete all". The result is a row, not a
     * message index. */
    if ((pinned == SEQ_DELETE_ALL) && (messages_count() > 0))
        return messages_count() + listOffset();

    if ((pinned != 0) && (pinned < SEQ_DELETE_ALL)) {
        size_t idx = messages_findBySequence(pinned);
        if (idx != SIZE_MAX)
            return idx + listOffset();
    }

    /* "New Message", not pinned yet (screen just entered) or the pinned
     * message is gone: land on the top row. */
    return 0;
}

/**
 * \internal Read a message out: the other party's address, then the body.
 * The voice prompt sequence is bounded, so a long body is cut short.
 */
static void announceMessage(const struct message *msg)
{
    const char *other = (msg->direction == MSG_DIR_TX) ? msg->recipient :
                                                         msg->sender;

    vp_flush();
    vp_queueString(other, vpAnnounceCommonSymbols);
    vp_queuePrompt(PROMPT_SILENCE);
    static char text[MSG_BODY_MAX_LEN];
    messages_displayText(msg->body, text, sizeof(text));
    vp_queueString(text, vpAnnounceCommonSymbols);
    vp_play();
}

/**
 * \internal Open entry @p idx in the detail view: pin it, mark it as seen and
 * read it out.
 *
 * @param scroll: initial body scroll offset; INT16_MAX lands on the tail,
 *                since the draw code clamps it to that message's maximum.
 */
static void openMessage(ui_state_t *ui_state, size_t idx, int16_t scroll)
{
    const struct message *msg = messages_get(idx);
    if (msg == NULL)
        return;

    /* Pin by sequence; see messages_detail_seq docs. */
    ui_state->messages_detail_seq = msg->sequence;
    ui_state->messages_list_seq = msg->sequence;
    ui_state->detail_scroll = scroll;
    ui_state->detail_scroll_max = 0;
    ui_state->msg_popup = 0;
    announceMessage(msg);
    messages_markRead(idx, true);
}

/**
 * \internal Recipient as resolved for display and transmission: the one typed
 * (or prefilled) in the To field, or @p broadcast when it is left empty.
 */
static const char *composeRecipient(const ui_state_t *ui_state,
                                    const char *broadcast)
{
    if (ui_state->compose_recipient[0] != '\0')
        return ui_state->compose_recipient;

    return broadcast;
}

/**
 * \internal Announce the compose row that has the focus, with its value.
 */
static void announceComposeFocus(const ui_state_t *ui_state)
{
    vp_flush();

    switch (ui_state->compose_focus) {
        case COMPOSE_TO:
            vp_queueStringTableEntry(&currentLanguage->to);
            if (ui_state->compose_recipient[0] != '\0')
                vp_queueString(ui_state->compose_recipient,
                               vpAnnounceCommonSymbols);
            else
                vp_queueStringTableEntry(&currentLanguage->broadcast);
            break;

        case COMPOSE_BODY:
            vp_queueStringTableEntry(&currentLanguage->message);
            vp_queueString(ui_state->compose_body, vpAnnounceCommonSymbols);
            break;

        case COMPOSE_TEMPLATE:
            vp_queueString("Template", vpAnnounceCommonSymbols);
            break;

        default:
            vp_queueStringTableEntry(&currentLanguage->send);
            break;
    }

    vp_play();
}

/**
 * \internal Reset MESSAGES_COMPOSE state and switch to it, prefilling the
 * recipient. Shared by the "New Message" and "Reply" entry points so a
 * future compose-state field only needs to be initialised in one place.
 *
 * @param recipient: initial recipient string, or NULL to leave it empty.
 * @param is_reply:  whether this compose session was opened via Reply.
 */
static void resumeTyping(ui_state_t *ui_state);

static void startCompose(ui_state_t *ui_state, const char *recipient,
                         bool is_reply, const char *body)
{
    /* The draft buffer exists only while the compose screen is up; the
     * draw and input code rely on it, so stay on the current screen if
     * the allocation fails. */
    if (ui_state->compose_body == NULL)
        ui_state->compose_body = malloc(MSG_BODY_MAX_LEN);
    if (ui_state->compose_body == NULL)
        return;

    memset(ui_state->compose_recipient, 0, sizeof(ui_state->compose_recipient));
    if (recipient != NULL)
        strncpy(ui_state->compose_recipient, recipient,
                sizeof(ui_state->compose_recipient) - 1);
    memset(ui_state->compose_body, 0, MSG_BODY_MAX_LEN);
    /* The draft is typed in ASCII: a forwarded text that came in as UTF-8
     * gets the spelling of the display */
    if (body != NULL)
        messages_displayText(body, ui_state->compose_body, MSG_BODY_MAX_LEN);
    ui_state->compose_editing = false;
    ui_state->compose_is_reply = is_reply;
    ui_state->compose_picking = false;
    ui_state->msg_popup = POPUP_NONE;
    /* Land directly in text entry so the user can type immediately */
    resumeTyping(ui_state);
    state.ui_screen = MESSAGES_COMPOSE;

    vp_flush();
    vp_queueStringTableEntry(is_reply ? &currentLanguage->reply :
                                        &currentLanguage->newMessage);
    vp_queueStringTableEntry(&currentLanguage->message);
    vp_queuePrompt(PROMPT_EDIT);
    vp_play();
}

void _ui_endCompose(ui_state_t *ui_state)
{
    free(ui_state->compose_body);
    ui_state->compose_body = NULL;
    ui_state->compose_picking = false;
    ui_state->msg_popup = POPUP_NONE;
    state.ui_screen = MESSAGES_LIST;
}

/**
 * \internal Go back to typing the text, the cursor after its last character.
 */
static void resumeTyping(ui_state_t *ui_state)
{
    ui_state->compose_focus = COMPOSE_BODY;
    ui_state->compose_body_editing = true;
    size_t blen = strnlen(ui_state->compose_body, MSG_BODY_MAX_LEN);
    if (blen > 0) {
        ui_state->input_position = blen - 1;
        ui_state->last_keypress = 1;
    } else {
        ui_state->input_position = 0;
        ui_state->last_keypress = 0;
    }
    ui_state->input_number = 0;
    ui_state->input_set = 0;
}

/**
 * \internal Open an action menu with @p sel highlighted and read it out.
 */
static void openPopup(ui_state_t *ui_state, uint8_t popup, uint8_t sel,
                      const char *const *items)
{
    ui_state->msg_popup = popup;
    ui_state->msg_popup_sel = sel;
    vp_flush();
    vp_queueString(items[sel], vpAnnounceCommonSymbols);
    vp_play();
}

/**
 * \internal Move the highlight of an open action menu.
 *
 * @return true if the key moved it.
 */
static bool popupNavigate(ui_state_t *ui_state, kbd_msg_t msg, uint8_t count,
                          const char *const *items)
{
    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        ui_state->msg_popup_sel = (ui_state->msg_popup_sel == 0) ?
                                      count - 1 :
                                      ui_state->msg_popup_sel - 1;
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        ui_state->msg_popup_sel = (ui_state->msg_popup_sel + 1) % count;
    } else {
        return false;
    }

    vp_flush();
    vp_queueString(items[ui_state->msg_popup_sel], vpAnnounceCommonSymbols);
    vp_play();
    return true;
}

/**
 * \internal Draw an action menu: a framed box in the middle of the screen,
 * the highlighted action inverted, below a heading unless it is NULL.
 */
static void drawPopup(uint8_t sel, const char *const *items, uint8_t count,
                      const char *heading)
{
    const uint16_t rowH = 13;
    const uint16_t w = CONFIG_SCREEN_WIDTH - 24;
    const uint16_t headH = (heading != NULL) ? rowH : 0;
    const uint16_t h = (uint16_t)(count * rowH + headH + 6);
    point_t box = { 12, (int16_t)((CONFIG_SCREEN_HEIGHT - h) / 2) };

    gfx_drawRect(box, w, h, color_black, true);
    gfx_drawRect(box, w, h, color_white, false);

    if (heading != NULL) {
        point_t pos = { 0, (int16_t)(box.y + rowH) };
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white, "%s",
                  heading);
    }

    for (uint8_t i = 0; i < count; i++) {
        int16_t top = (int16_t)(box.y + 3 + headH + i * rowH);
        if (i == sel) {
            point_t bar = { (int16_t)(box.x + 2), top };
            gfx_drawRect(bar, w - 4, rowH, color_white, true);
        }
        point_t pos = { 0, (int16_t)(top + rowH - 3) };
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
                  (i == sel) ? color_black : color_white, "%s", items[i]);
    }
}

/**
 * \internal Open the To-field editing overlay: seed new_callsign from the
 * current recipient, cursor at its end.
 */
static void openRecipientEditor(ui_state_t *ui_state)
{
    memset(ui_state->new_callsign, 0, sizeof(ui_state->new_callsign));
    strncpy(ui_state->new_callsign, ui_state->compose_recipient,
            sizeof(ui_state->new_callsign) - 1);
    size_t rlen = strnlen(ui_state->new_callsign,
                          sizeof(ui_state->new_callsign));
    if (rlen > 0) {
        ui_state->input_position = rlen - 1;
        ui_state->input_set = 0;
        ui_state->last_keypress = 1;
        ui_state->input_number = 0;
    } else {
        _ui_textInputReset(ui_state->new_callsign,
                           sizeof(ui_state->new_callsign));
    }
    ui_state->compose_editing = true;
    vp_announceBuffer(&currentLanguage->to, true, true,
                      ui_state->compose_recipient);
}

void _ui_composeSetRecipient(ui_state_t *ui_state, const char *recipient)
{
    memset(ui_state->compose_recipient, 0, sizeof(ui_state->compose_recipient));
    /* Broadcast is the empty To field */
    if ((recipient != NULL) && (strcmp(recipient, "ALL") != 0))
        strncpy(ui_state->compose_recipient, recipient,
                sizeof(ui_state->compose_recipient) - 1);

    ui_state->compose_picking = false;
    resumeTyping(ui_state);
    state.ui_screen = MESSAGES_COMPOSE;
    announceComposeFocus(ui_state);
}

void _ui_composeTypeRecipient(ui_state_t *ui_state)
{
    ui_state->compose_picking = false;
    ui_state->compose_focus = COMPOSE_TO;
    state.ui_screen = MESSAGES_COMPOSE;
    openRecipientEditor(ui_state);
}

void _ui_composeCancelPick(ui_state_t *ui_state)
{
    ui_state->compose_picking = false;
    resumeTyping(ui_state);
    state.ui_screen = MESSAGES_COMPOSE;
    announceComposeFocus(ui_state);
}

/**
 * \internal Heading of the "Delete all" confirmation: how many messages would
 * go, and how many of them are unread.
 */
static void deleteAllHeading(char *buf, size_t len, uint32_t last)
{
    unsigned total = 0;
    unsigned unread = 0;

    for (size_t i = 0; i < messages_count(); i++) {
        const struct message *entry = messages_get(i);
        if ((entry == NULL) || (entry->sequence > last))
            continue;

        total++;
        if (entry->unread)
            unread++;
    }

    int n = sniprintf(buf, len, "%u SMS", total);
    if ((unread > 0) && (n > 0) && ((size_t)n < len))
        sniprintf(buf + n, len - n, ", %u unread", unread);
}

/**
 * \internal Ask whether all messages listed now shall be deleted.
 */
static void askDeleteAll(ui_state_t *ui_state)
{
    const struct message *newest = messages_get(0);
    if (newest == NULL)
        return;

    char heading[32];
    ui_state->messages_list_seq = SEQ_DELETE_ALL;
    ui_state->messages_delete_seq = newest->sequence;
    ui_state->msg_popup = POPUP_DELETE_ALL;
    ui_state->msg_popup_sel = ACT_KEEP;
    deleteAllHeading(heading, sizeof(heading), newest->sequence);
    vp_flush();
    vp_queueString(heading, vpAnnounceCommonSymbols);
    vp_queuePrompt(PROMPT_SILENCE);
    vp_queueString(deleteAllActions[ACT_KEEP], vpAnnounceCommonSymbols);
    vp_play();
}

/**
 * \internal Keys while the confirmation of "Delete all" is open.
 */
static void deleteAllInput(ui_state_t *ui_state, kbd_msg_t msg)
{
    if (popupNavigate(ui_state, msg, DELETE_ALL_ACTIONS, deleteAllActions))
        return;

    if (msg.keys & KEY_ENTER) {
        if (ui_state->msg_popup_sel == ACT_DELETE_ALL) {
            messages_deleteUpTo(ui_state->messages_delete_seq);
            ui_state->messages_list_seq = 0;
        }
        ui_state->msg_popup = POPUP_NONE;
    } else if (msg.keys & KEY_ESC) {
        ui_state->msg_popup = POPUP_NONE;
    }
}

void _ui_fsmMessagesList(ui_state_t *ui_state, kbd_msg_t msg)
{
    if (ui_state->msg_popup == POPUP_DELETE_ALL) {
        deleteAllInput(ui_state, msg);
        return;
    }

    uint8_t mode = last_state.channel.mode;
    bool can_compose = messages_canCompose(mode);
    size_t count = messages_count();
    size_t off = can_compose ? 1 : 0;
    size_t total = (count > 0) ? (count + off + 1) : off;

    // Resolve the highlighted row from the pinned sequence number; the
    // messages_list_seq field docs explain why an index cannot be trusted
    // across ticks.
    size_t idx = _ui_messagesListSelection(ui_state);

    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        if (idx > 0)
            idx--;
        else if (total > 0)
            idx = total - 1;
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        if (idx + 1 < total)
            idx++;
        else
            idx = 0;
    } else if (msg.keys & KEY_ENTER) {
        if (can_compose && (idx == 0)) {
            /* Virtual "New Message" item selected. On M17 the channel's
             * destination is the natural default recipient. */
            const char *dest = (mode == OPMODE_M17) ?
                                   last_state.channel.m17_dest :
                                   NULL;
            startCompose(ui_state, dest, false, NULL);
            return;
        }

        if ((idx >= off) && (idx - off < count)) {
            openMessage(ui_state, idx - off, 0);
            state.ui_screen = MESSAGES_DETAIL;
            return;
        }

        if ((count > 0) && (idx == count + off)) {
            askDeleteAll(ui_state);
            return;
        }
    } else if (msg.keys & KEY_ESC) {
        // Unpin, so re-entry starts at the newest message.
        ui_state->messages_list_seq = 0;
        // Back on its entry of the main menu
#ifdef CONFIG_MESSAGES
        ui_state->menu_selected = M_MESSAGES;
#endif
        state.ui_screen = MENU_TOP;
        return;
    }

    // Re-pin the (possibly updated) selection.
    if (can_compose && (idx == 0)) {
        ui_state->messages_list_seq = SEQ_NEW_MESSAGE;
    } else if ((count > 0) && (idx == count + off)) {
        ui_state->messages_list_seq = SEQ_DELETE_ALL;
    } else if ((idx >= off) && (idx - off < count)) {
        const struct message *sel = messages_get(idx - off);
        ui_state->messages_list_seq = (sel != NULL) ? sel->sequence : 0;
    } else {
        ui_state->messages_list_seq = 0;
    }
}

static const char *const *detailActions(const struct message *msg)
{
    return (msg->direction == MSG_DIR_TX) ? txActions : rxActions;
}

/**
 * \internal Send a stored message again, to the same recipient. A copy that
 * failed to go out is replaced by the new one, a sent one is kept.
 *
 * @return true if it was handed over for transmission.
 */
static bool resendMessage(size_t idx)
{
    const struct message *entry = messages_get(idx);
    if ((entry == NULL) || (entry->mode != last_state.channel.mode)
        || !messages_canCompose(entry->mode))
        return false;

    /* The body lives in the inbox pool, which the send rearranges */
    char *body = malloc(MSG_BODY_MAX_LEN);
    if (body == NULL)
        return false;

    memcpy(body, entry->body, entry->bodyLen);
    body[entry->bodyLen] = '\0';

    struct message txMsg = { 0 };
    txMsg.body = body;
    txMsg.bodyLen = entry->bodyLen;
    txMsg.mode = entry->mode;
    strncpy(txMsg.sender, last_state.settings.callsign,
            sizeof(txMsg.sender) - 1);
    memcpy(txMsg.recipient, entry->recipient, sizeof(txMsg.recipient));
    uint32_t oldSeq = entry->sequence;
    bool replace = (entry->status == MSG_STATUS_FAILED);

    int ret = messages_send(&txMsg);
    free(body);

    if (replace && (ret == 0)) {
        size_t oldIdx = messages_findBySequence(oldSeq);
        if (oldIdx != SIZE_MAX)
            messages_delete(oldIdx);
    }

    return ret == 0;
}

/**
 * \internal Keys while the action menu of the message view is open.
 */
static void detailPopupInput(ui_state_t *ui_state, size_t idx, kbd_msg_t msg)
{
    const struct message *entry = messages_get(idx);
    if (entry == NULL) {
        ui_state->msg_popup = POPUP_NONE;
        return;
    }

    const char *const *items = detailActions(entry);
    if (popupNavigate(ui_state, msg, DETAIL_ACTIONS, items))
        return;

    if (msg.keys & KEY_ESC) {
        ui_state->msg_popup = POPUP_NONE;
        return;
    }

    if ((msg.keys & KEY_ENTER) == 0)
        return;

    ui_state->msg_popup = POPUP_NONE;
    bool rx = (entry->direction == MSG_DIR_RX);
    bool canCompose = messages_canCompose(last_state.channel.mode);
    const char *dest = NULL;
#ifdef CONFIG_M17
    if (last_state.channel.mode == OPMODE_M17)
        dest = last_state.channel.m17_dest;
#endif

    switch (ui_state->msg_popup_sel) {
        case ACT_REPLY_RESEND:
            if (rx) {
                if (canCompose && (entry->mode == last_state.channel.mode))
                    startCompose(ui_state, entry->sender, true, NULL);
                else
                    vp_announceError(vpqInit | vpqPlayImmediately);
            } else if (resendMessage(idx)) {
                const struct message *sent = messages_get(0);
                ui_state->messages_list_seq = (sent != NULL) ? sent->sequence :
                                                               0;
                state.ui_screen = MESSAGES_LIST;
            } else {
                vp_announceError(vpqInit | vpqPlayImmediately);
            }
            break;

        case ACT_FORWARD_EDIT:
            if (canCompose)
                startCompose(ui_state, rx ? dest : entry->recipient, false,
                             entry->body);
            else
                vp_announceError(vpqInit | vpqPlayImmediately);
            break;

        default:
            messages_delete(idx);
            ui_state->messages_list_seq = 0;
            state.ui_screen = MESSAGES_LIST;
            break;
    }
}

void _ui_fsmMessagesDetail(ui_state_t *ui_state, kbd_msg_t msg)
{
    size_t idx = messages_findBySequence(ui_state->messages_detail_seq);
    if (idx == SIZE_MAX) {
        // The message was deleted or evicted while being viewed: bounce back
        // to the list rather than showing stale/empty content.
        ui_state->messages_list_seq = 0;
        state.ui_screen = MESSAGES_LIST;
        return;
    }

    if (ui_state->msg_popup == POPUP_DETAIL) {
        detailPopupInput(ui_state, idx, msg);
        return;
    }

    /* Scroll one rendered body line per step. */
    const int16_t scrollStep = (int16_t)gfx_getFontHeight(layout.message_font);

    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        if (ui_state->detail_scroll > 0) {
            ui_state->detail_scroll -= scrollStep;
            if (ui_state->detail_scroll < 0)
                ui_state->detail_scroll = 0;
        } else if (idx > 0) {
            /* Edge: go to the previous message, landing on its tail.
             * Navigate from the freshly resolved idx, so a rebuild while the
             * message is open cannot skip or repeat one. */
            openMessage(ui_state, idx - 1, INT16_MAX);
        }
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        if (ui_state->detail_scroll < ui_state->detail_scroll_max) {
            ui_state->detail_scroll += scrollStep;
            if (ui_state->detail_scroll > ui_state->detail_scroll_max)
                ui_state->detail_scroll = ui_state->detail_scroll_max;
        } else if (idx + 1 < messages_count()) {
            /* Edge: go to the next message, from its top. */
            openMessage(ui_state, idx + 1, 0);
        }
    } else if (msg.keys & KEY_ESC) {
        state.ui_screen = MESSAGES_LIST;
    } else if (msg.keys & KEY_ENTER) {
        const struct message *entry = messages_get(idx);
        if (entry != NULL)
            openPopup(ui_state, POPUP_DETAIL, ACT_REPLY_RESEND,
                      detailActions(entry));
    }
}

/**
 * \internal Input handling for the To-field editing overlay.
 */
static void composeRecipientInput(ui_state_t *ui_state, kbd_msg_t msg)
{
    if (msg.keys & KEY_ENTER) {
        _ui_textInputConfirm(ui_state->new_callsign);
        /* An untouched field is just the "_" reset placeholder; store it as
         * empty, which means broadcast, rather than the literal "_". */
        const char *entered = ui_state->new_callsign;
        if ((entered[0] == '_') && (entered[1] == '\0'))
            entered = "";
        memset(ui_state->compose_recipient, 0,
               sizeof(ui_state->compose_recipient));
        strncpy(ui_state->compose_recipient, entered,
                sizeof(ui_state->compose_recipient) - 1);
        ui_state->compose_editing = false;
        resumeTyping(ui_state);
        announceComposeFocus(ui_state);
    } else if (msg.keys & KEY_ESC) {
        /* Discard: compose_recipient is left unchanged */
        ui_state->compose_editing = false;
        resumeTyping(ui_state);
        announceComposeFocus(ui_state);
    } else if ((msg.keys & KEY_UP) || (msg.keys & KEY_DOWN)
               || (msg.keys & KEY_LEFT) || (msg.keys & KEY_RIGHT)) {
        _ui_textInputDel(ui_state->new_callsign);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(ui_state->new_callsign,
                            sizeof(ui_state->new_callsign) - 1, msg, true);
    }
}

/**
 * \internal Input handling while typing the message body.
 */
static void resumeTypingIfIdle(ui_state_t *ui_state)
{
    if (!ui_state->compose_body_editing)
        resumeTyping(ui_state);
}

static void composeBodyInput(ui_state_t *ui_state, kbd_msg_t msg)
{
    /* Any arrow key deletes the last character, same as M17 destination
     * entry on the VFO screen. The knob does nothing here: turning it by
     * accident must not eat the text. */
    if ((msg.keys & KEY_UP) || (msg.keys & KEY_DOWN) || (msg.keys & KEY_LEFT)
        || (msg.keys & KEY_RIGHT)) {
        _ui_textInputDel(ui_state->compose_body);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(ui_state->compose_body, MSG_BODY_MAX_LEN - 1, msg,
                            false);
    } else if (msg.keys & KEY_ENTER) {
        /* Confirm the pending multi-tap char and offer the actions,
         * sending first: typing, ENT, ENT sends. */
        _ui_textInputConfirm(ui_state->compose_body);
        ui_state->compose_body_editing = false;
        openPopup(ui_state, POPUP_COMPOSE, ACT_SEND, composeActions);
    } else if (msg.keys & KEY_ESC) {
        /* Leave right away with nothing typed, else ask first */
        _ui_textInputConfirm(ui_state->compose_body);
        ui_state->compose_body_editing = false;
        if (ui_state->compose_body[0] == '\0')
            _ui_endCompose(ui_state);
        else
            openPopup(ui_state, POPUP_COMPOSE, ACT_DISCARD, composeActions);
    }
}

/**
 * \internal Hand the draft to the inbox for transmission.
 *
 * @return true if it was handed over and compose can be closed.
 */
static bool composeSend(ui_state_t *ui_state)
{
    size_t len = strnlen(ui_state->compose_body, MSG_BODY_MAX_LEN);
    if (len == 0)
        return false;

    /* An empty To field means broadcast, which goes on the air as the
     * source's wire address, never the localized display string. The mode
     * may have changed since compose was opened: without a source for it
     * the message could not even be stored, so keep the draft. */
    uint8_t mode = last_state.channel.mode;
    const char *rcpt = composeRecipient(ui_state, messages_broadcastAddr(mode));
    if ((rcpt == NULL) || !messages_canCompose(mode)) {
        vp_announceError(vpqInit | vpqPlayImmediately);
        return false;
    }

    struct message txMsg = { 0 };
    txMsg.body = ui_state->compose_body;
    txMsg.bodyLen = len;
    txMsg.mode = mode;
    strncpy(txMsg.sender, last_state.settings.callsign,
            sizeof(txMsg.sender) - 1);
    strncpy(txMsg.recipient, rcpt, sizeof(txMsg.recipient) - 1);

    /* Close compose regardless of the immediate result: the entry records
     * its own SENDING/SENT/FAILED status in the inbox, so leaving compose
     * open on a transient failure (e.g. -EBUSY while a previous send is
     * still in flight) would only strand the user and store a duplicate
     * entry on each retry. */
    messages_send(&txMsg);
    return true;
}

void _ui_fsmMessagesCompose(ui_state_t *ui_state, kbd_msg_t msg)
{
    if (ui_state->compose_editing) {
        composeRecipientInput(ui_state, msg);
        return;
    }

    if (ui_state->msg_popup != POPUP_COMPOSE) {
        resumeTypingIfIdle(ui_state);
        composeBodyInput(ui_state, msg);
        return;
    }

    if (popupNavigate(ui_state, msg, COMPOSE_ACTIONS, composeActions))
        return;

    if (msg.keys & KEY_ESC) {
        ui_state->msg_popup = POPUP_NONE;
        resumeTyping(ui_state);
        announceComposeFocus(ui_state);
        return;
    }

    if ((msg.keys & KEY_ENTER) == 0)
        return;

    ui_state->msg_popup = POPUP_NONE;
    switch (ui_state->msg_popup_sel) {
        case ACT_SEND:
            if (composeSend(ui_state)) {
                _ui_endCompose(ui_state);
                /* Show the list on the message just sent, with its state */
                const struct message *sent = messages_get(0);
                ui_state->messages_list_seq = (sent != NULL) ? sent->sequence :
                                                               0;
            } else {
                resumeTyping(ui_state);
            }
            break;

        case ACT_TEMPLATE:
            ui_state->compose_picking = true;
            ui_state->template_selected = 0;
            state.ui_screen = MESSAGES_TEMPLATES;
            break;

        case ACT_RECIPIENT:
#ifdef CONFIG_M17
            /* On M17 the recipient is picked from the Destinations lists,
             * which also offer typing a callsign. */
            if (last_state.channel.mode == OPMODE_M17) {
                ui_state->compose_picking = true;
                _ui_m17OpenDestPicker();
                break;
            }
#endif
            ui_state->compose_focus = COMPOSE_TO;
            openRecipientEditor(ui_state);
            break;

        default:
            _ui_endCompose(ui_state);
            break;
    }
}

void _ui_drawMessagesList(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              currentLanguage->messages);

    size_t count = messages_count();
    bool can_compose = messages_canCompose(last_state.channel.mode);

    if ((count == 0) && !can_compose) {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noMessages);
        return;
    }

    /* Re-derive the highlighted row on every draw, the same way the FSM does,
     * so a message arriving or being evicted in the background cannot leave
     * the highlight and the next key press on different rows. */
    size_t selected = _ui_messagesListSelection(ui_state);
    _ui_drawMenuList((uint8_t)selected, _ui_getMessagesEntryName);

    if (ui_state->msg_popup == POPUP_DELETE_ALL) {
        char heading[32];
        deleteAllHeading(heading, sizeof(heading),
                         ui_state->messages_delete_seq);
        drawPopup(ui_state->msg_popup_sel, deleteAllActions, DELETE_ALL_ACTIONS,
                  heading);
    }
}

void _ui_drawMessagesDetail(ui_state_t *ui_state)
{
    size_t idx = messages_findBySequence(ui_state->messages_detail_seq);
    const struct message *msg = messages_get(idx);

    gfx_clearScreen();

    if (msg == NULL) {
        /* The pinned message vanished (evicted) between the last FSM check
         * and this draw call; the FSM will bounce back to the list on the
         * next key event. Render a harmless placeholder meanwhile. */
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noMessages);
        return;
    }

    /* ---- Inverted header bar: "SENDER > RECIPIENT" ---- */
    point_t hdr_rect = { 0, 0 };
    gfx_drawRect(hdr_rect, CONFIG_SCREEN_WIDTH, layout.top_h, color_white,
                 true);

    const char *sender = msg->sender;
    const char *recipient = (msg->recipient[0] != '\0') ?
                                msg->recipient :
                                currentLanguage->broadcast;
    char title[32] = { 0 };
    sniprintf(title, sizeof(title), "%.9s > %.9s", sender, recipient);
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
              "%s", title);

    /* ---- Time and path: relay or delivery status ---- */
    {
        char info[40] = { 0 };
        size_t n = 0;

        if (msg->time.month != 0) {
            datetime_t t = utcToLocalTime(msg->time,
                                          last_state.settings.utc_timezone);
            n = sniprintf(info, sizeof(info), "%02d:%02d  ", t.hour, t.minute);
        }

        const char *what = "";
        if (msg->direction == MSG_DIR_RX)
            what = (msg->via[0] != '\0') ? "via " : "RF direct";
        else if (msg->status == MSG_STATUS_SENDING)
            what = "sending";
        else if (msg->status == MSG_STATUS_SENT)
            what = "sent";
        else if (msg->status == MSG_STATUS_ECHOED)
            what = "sent, echo back";
        else if (msg->status == MSG_STATUS_FAILED)
            what = "not sent";

        sniprintf(info + n, sizeof(info) - n, "%s%s", what,
                  ((msg->direction == MSG_DIR_RX) && (msg->via[0] != '\0')) ?
                      msg->via :
                      "");

        point_t info_pos = { (int16_t)layout.horizontal_pad,
                             (int16_t)(layout.top_h + 10) };
        static const color_t infoColor = { 150, 150, 150, 255 };
        gfx_print(info_pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, infoColor, "%s",
                  info);
    }

    /* ---- Scrollable body ---- */
    int16_t clip_top = (int16_t)(layout.top_h + 12);
    int16_t clip_bot = (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h - 1);
    uint8_t font_h = gfx_getFontHeight(layout.message_font);

    /* The inbox keeps the text as received (UTF-8): spell out what the
     * fonts lack */
    static char body[MSG_BODY_MAX_LEN];
    messages_displayText(msg->body, body, sizeof(body));

    uint16_t text_h =
        gfx_measureText(layout.message_font, body, layout.horizontal_pad,
                        CONFIG_SCREEN_WIDTH - layout.horizontal_pad, SIZE_MAX);
    int16_t visible_h = clip_bot - clip_top;
    ui_state->detail_scroll_max = (text_h > (uint16_t)visible_h) ?
                                      (int16_t)(text_h - visible_h) :
                                      0;

    /* Clamp against the max just computed for this message (not a previous
     * one), so a jump-to-tail (detail_scroll = INT16_MAX) lands correctly. */
    if (ui_state->detail_scroll > ui_state->detail_scroll_max)
        ui_state->detail_scroll = ui_state->detail_scroll_max;
    if (ui_state->detail_scroll < 0)
        ui_state->detail_scroll = 0;

    point_t text_start = { (int16_t)layout.horizontal_pad,
                           (int16_t)(clip_top + font_h
                                     - ui_state->detail_scroll) };
    gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                           color_white, body,
                           CONFIG_SCREEN_WIDTH - layout.horizontal_pad,
                           clip_top, clip_bot);

    /* ---- Inverted bottom bar: "Reply" left, "N/M" centre ---- */
    point_t bot_rect = { 0, (int16_t)(CONFIG_SCREEN_HEIGHT - layout.bottom_h) };
    gfx_drawRect(bot_rect, CONFIG_SCREEN_WIDTH, layout.bottom_h, color_white,
                 true);

    point_t bot_pos = { layout.bottom_pos.x,
                        CONFIG_SCREEN_HEIGHT - layout.bottom_h / 2 };
    gfx_print(bot_pos, layout.top_font, TEXT_ALIGN_LEFT, color_black, "Menu");

    char counter[12] = { 0 };
    sniprintf(counter, sizeof(counter), "%u/%u", (unsigned)(idx + 1),
              (unsigned)messages_count());
    gfx_print(bot_pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
              counter);

    if (ui_state->msg_popup == POPUP_DETAIL)
        drawPopup(ui_state->msg_popup_sel, detailActions(msg), DETAIL_ACTIONS,
                  NULL);
}

void _ui_drawMessagesCompose(ui_state_t *ui_state)
{
    gfx_clearScreen();

    /* Title bar */
    const char *title = ui_state->compose_is_reply ?
                            currentLanguage->reply :
                            currentLanguage->newMessage;
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              title);

    /* ---- To row ---- */
    point_t to_rpos = layout.line1_pos;
    bool to_selected = false;

    if (to_selected) {
        point_t rect_pos = { 0, (int16_t)(to_rpos.y - layout.menu_h + 3) };
        gfx_drawRect(rect_pos, CONFIG_SCREEN_WIDTH, layout.menu_h, color_white,
                     true);
    }

    color_t to_col = to_selected ? color_black : color_white;
    {
        const char *rcpt = composeRecipient(ui_state,
                                            currentLanguage->broadcast);
        char val[11] = { 0 };
        sniprintf(val, sizeof(val), "%.10s", rcpt);
        gfx_print(to_rpos, layout.menu_font, TEXT_ALIGN_LEFT, to_col, "%s",
                  currentLanguage->to);
        gfx_print(to_rpos, layout.menu_font, TEXT_ALIGN_RIGHT, to_col, "%s",
                  val);
    }

    /* ---- Body area ---- */
    static const uint8_t BOX_PAD = 2;
    int16_t to_row_top = (int16_t)(to_rpos.y - layout.menu_h + 3);
    int16_t body_top = (int16_t)(to_row_top + layout.menu_h);
    int16_t send_h_top = (int16_t)(layout.bottom_pos.y - layout.menu_h + 3);
    int16_t body_bot = (int16_t)(send_h_top - 1);
    uint16_t body_w =
        (uint16_t)(CONFIG_SCREEN_WIDTH - 2u * layout.horizontal_pad);
    uint16_t body_h = (uint16_t)(body_bot - body_top + 1);
    point_t body_orig = { (int16_t)layout.horizontal_pad, body_top };
    bool body_editing = (ui_state->msg_popup == POPUP_NONE)
                     && !ui_state->compose_editing;

    if (body_editing)
        gfx_drawRect(body_orig, body_w, body_h, color_white, true);
    gfx_drawRect(body_orig, body_w, body_h, color_white, false);

    color_t body_col = body_editing ? color_black : color_white;
    uint8_t font_h = gfx_getFontHeight(layout.message_font);
    uint16_t max_x = (uint16_t)(layout.horizontal_pad + body_w - BOX_PAD);
    int16_t clip_top = (int16_t)(body_top + 1);
    int16_t clip_bot = (int16_t)(body_bot - 1);

    /* input_position is the body cursor only while the body is being
     * edited; otherwise it may belong to the To-field overlay, so keep the
     * end of the text in view instead. */
    size_t cursor = ui_state->input_position;
    if (!body_editing) {
        size_t blen = strnlen(ui_state->compose_body, MSG_BODY_MAX_LEN);
        cursor = (blen > 0) ? blen - 1 : 0;
    }

    int16_t scroll_offset = gfx_scrollOffsetForCursor(
        layout.message_font, ui_state->compose_body, cursor,
        (uint16_t)(layout.horizontal_pad + BOX_PAD), max_x,
        clip_bot - clip_top);

    point_t text_start = { (int16_t)(layout.horizontal_pad + BOX_PAD),
                           (int16_t)(clip_top + font_h - scroll_offset) };
    gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                           body_col, ui_state->compose_body, max_x, clip_top,
                           clip_bot);

    /* ---- Bottom row: what the keys do ---- */
    {
        static const color_t hintColor = { 150, 150, 150, 255 };
        point_t hint_pos = { (int16_t)layout.horizontal_pad,
                             (int16_t)(layout.bottom_pos.y - 2) };
        gfx_print(hint_pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, hintColor,
                  "ENT: Menu");
        gfx_print(hint_pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, hintColor,
                  "Up/Dn: Del");
    }

    /* Characters used, at the bottom right of the text box */
    {
        char used[12];
        sniprintf(used, sizeof(used), "%u/%u",
                  (unsigned)strnlen(ui_state->compose_body, MSG_BODY_MAX_LEN),
                  (unsigned)(MSG_BODY_MAX_LEN - 1));
        point_t used_pos = { (int16_t)layout.horizontal_pad,
                             (int16_t)(body_bot - 2) };
        static const color_t usedColor = { 150, 150, 150, 255 };
        gfx_print(used_pos, FONT_SIZE_5PT, TEXT_ALIGN_RIGHT,
                  body_editing ? color_black : usedColor, "%s", used);
    }

    /* ---- To-field editing overlay ---- */
    if (ui_state->compose_editing) {
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height =
            (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h)) / 2;
        point_t rect_origin = {
            (int16_t)((CONFIG_SCREEN_WIDTH - rect_width) / 2),
            (int16_t)((CONFIG_SCREEN_HEIGHT - rect_height) / 2)
        };
        gfx_drawRect(rect_origin, rect_width, rect_height, color_black, true);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        gfx_printLine(1, 1, layout.top_h,
                      CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_callsign);
    }

    if (ui_state->msg_popup == POPUP_COMPOSE)
        drawPopup(ui_state->msg_popup_sel, composeActions, COMPOSE_ACTIONS,
                  NULL);
}

/*
 * Template list, opened from the compose screen: the green key inserts the
 * selected template, placeholders replaced, at the end of the draft.
 */
static int _ui_getTemplateName(char *buf, uint8_t max_len, uint8_t index)
{
    char text[MSGTEMPLATES_LEN];

    if (msgtemplates_get(index, text) != 0)
        return -1;

    sniprintf(buf, max_len, "%s", text);
    return 0;
}

static void insertTemplate(ui_state_t *ui_state, uint8_t index)
{
    char text[MSGTEMPLATES_LEN];
    char expanded[MSGTEMPLATES_LEN * 2];

    if (msgtemplates_get(index, text) != 0)
        return;

    const char *dest = "ALL";
#ifdef CONFIG_M17
    if (last_state.channel.m17_dest[0] != '\0')
        dest = last_state.channel.m17_dest;
#endif
    const char *loc = "";
#ifdef CONFIG_M17
    loc = last_state.settings.locator;
#endif
    msgtemplates_expand(text, last_state.settings.callsign, dest,
                        last_state.channel.rx_frequency, loc, expanded,
                        sizeof(expanded));

    char *body = ui_state->compose_body;
    size_t len = strnlen(body, MSG_BODY_MAX_LEN);
    if ((len > 0) && (body[len - 1] != ' ') && (len + 1 < MSG_BODY_MAX_LEN))
        body[len++] = ' ';

    size_t room = MSG_BODY_MAX_LEN - 1 - len;
    strncpy(&body[len], expanded, room);
    body[MSG_BODY_MAX_LEN - 1] = '\0';
}

void _ui_fsmMessagesTemplates(ui_state_t *ui_state, kbd_msg_t msg)
{
    uint8_t count = msgtemplates_count();

    if ((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT)) {
        if (ui_state->template_selected > 0)
            ui_state->template_selected--;
        else if (count > 0)
            ui_state->template_selected = count - 1;
    } else if ((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT)) {
        if ((ui_state->template_selected + 1) < count)
            ui_state->template_selected++;
        else
            ui_state->template_selected = 0;
    } else if (msg.keys & KEY_ENTER) {
        insertTemplate(ui_state, ui_state->template_selected);
        ui_state->compose_picking = false;
        resumeTyping(ui_state);
        state.ui_screen = MESSAGES_COMPOSE;
        announceComposeFocus(ui_state);
    } else if (msg.keys & KEY_ESC) {
        _ui_composeCancelPick(ui_state);
    }
}

void _ui_drawMessagesTemplates(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Templates");
    _ui_drawMenuList(ui_state->template_selected, _ui_getTemplateName);
}

/*
 * Arrival notice: a box over the main screen naming the sender of the newest
 * received message, once per arrival while it is unread. The green key opens
 * it, any other key closes the notice for good; the message stays unread and
 * the unread mark on the main screen keeps showing it.
 */
uint32_t _ui_messageNoticeSeq(const ui_state_t *ui_state)
{
    (void)ui_state;

    uint32_t seq = messages_noticeSequence();
    const struct message *msg = messages_get(0);

    // Only while the noticed message is the newest one in the list
    if ((seq == 0) || (msg == NULL) || (msg->sequence != seq))
        return 0;

    return seq;
}

bool _ui_fsmMessageNotice(ui_state_t *ui_state, kbd_msg_t msg)
{
    if ((state.ui_screen != MAIN_VFO) && (state.ui_screen != MAIN_MEM))
        return false;

    uint32_t seq = _ui_messageNoticeSeq(ui_state);
    if ((seq == 0) || ((msg.keys & 0xFFFF) == 0))
        return false;

    messages_clearNotice();
    if (msg.keys & KEY_ENTER) {
        ui_state->last_main_state = state.ui_screen;
        ui_state->messages_list_seq = seq;
        openMessage(ui_state, 0, 0);
        state.ui_screen = MESSAGES_DETAIL;
    }

    return true;
}

void _ui_drawMessageNotice(ui_state_t *ui_state)
{
    uint32_t seq = _ui_messageNoticeSeq(ui_state);
    if (seq == 0)
        return;

    const struct message *msg = messages_get(0);
    const int16_t x = 8;
    const int16_t y = 44;
    const uint16_t w = CONFIG_SCREEN_WIDTH - 16;
    const uint16_t h = 58;
    point_t box = { x, y };

    gfx_drawRect(box, w, h, color_black, true);
    gfx_drawRect(box, w, h, color_white, false);

    point_t pos = { 0, (int16_t)(y + 13) };
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
              "Message from");
    pos.y += 16;
    gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413, "%s",
              msg->sender);

    // First words of the text, cut to the box width
    char preview[24];
    size_t n = messages_displayText(msg->body, preview, sizeof(preview));
    for (size_t i = 0; i < n; i++)
        if (preview[i] == '\n')
            preview[i] = ' ';
    while ((n > 0) && (gfx_getTextWidth(FONT_SIZE_6PT, preview) > (w - 8)))
        preview[--n] = '\0';

    pos.y += 13;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white, "%s",
              preview);
    pos.y += 12;
    static const color_t hintColor = { 150, 150, 150, 255 };
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, hintColor,
              "ENT read   ESC later");
}
