/* view_dispatch.c - DISPATCH: the cyberdeck's dispatcher from the driver's seat. The deck node (deck_agent.py) reports the
 * requests it holds as a hub "tasks" message (hub.h); this view lists the newest five, takes a new request typed or
 * spoken, and answers the ones that wait for a yes or no:
 *   left   DISPATCH + which model is doing the work, five 88 px rows (state, request, latest status); a touch selects one
 *   right  the request box with SPEAK and SEND (all of it above the keyboard, which covers the bottom 300 px), then the
 *          selected request in full with APPROVE / DENY (state "ask") and CANCEL (wait, run, ask)
 * display -> deck: cmd dispatch_new "<request>", cmd dispatch_act "approve|deny|cancel <id>". SPEAK is a microphone take
 * marked for=dispatch (voice.c): the deck answers with "heard" and the text lands in the box; SEND is still the driver's.
 * Nothing is redrawn unless the tasks message, the deck's presence or the selection changed. */
#pragma GCC optimize ("Os")             /* nothing here is hot, and the binary has to fit the 1 MB flash slot (HANDOFF 8p) */
#include "ui_internal.h"
#include "voice.h"
#include <stdio.h>
#include <string.h>

#define DL_W  780                       /* the list: 55 % of the content area */
#define DR_X  796                       /* the request box and the selected request */
#define DR_W  (CONTENT_W - DR_X)        /* 628 */
#define ROWS  5
#define ROW_H 88
#define ROW_Y 60
#define ROW_P 100                       /* row pitch */
#define DET_Y 200
#define DET_W (DR_W - 30)               /* inside the detail panel (14 px padding, 1 px border) */

static lv_obj_t *hd_model, *hd_count, *row[ROWS], *row_pill[ROWS], *row_x[ROWS], *row_m[ROWS];
static lv_obj_t *ta, *sp_btn, *dt_head, *dt_x, *dt_m, *bt_ok, *bt_no, *bt_cancel;
static char sel_id[12];                 /* the request the driver touched ("" = none: the newest is shown) */
static char shown_id[12];               /* the request in the detail panel: what APPROVE / DENY / CANCEL act on */
static char ask_prev[HUB_TASKS_N][12];  /* the requests that were asking in the last message: a new one selects itself */
static char act_id[12];                 /* the request an answer was just sent for: its buttons are away until the deck reports again (or 4 s) */
static uint32_t seen_tasks = 0, seen_hub = 0, act_ms = 0;
static int have_deck = 0, dirty = 1;
static int sp_on = 0, sp_last = 0; static uint32_t sp_sent_ms = 0, sp_gen = 0;      /* SPEAK: see speak_cb */
static const char HINT[] = "type or SPEAK a request";

static void show(lv_obj_t *o, int on)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == !on) return;
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}
/* the states of a request: WAIT blue, RUN amber, ASK and FAIL red, DONE green, STOP grey (an unknown one reads WAIT) */
enum { S_WAIT, S_RUN, S_ASK, S_DONE, S_FAIL, S_STOP, S_N };
static const char S_KEY[S_N][5] = { "wait", "run", "ask", "done", "fail", "stop" }, S_NAME[S_N][5] = { "WAIT", "RUN", "ASK", "DONE", "FAIL", "STOP" };
static const uint32_t S_COL[S_N] = { 0x4cc2ff, 0xf2a33a, 0xf04e4e, 0x35d07f, 0xf04e4e, 0x6f7a89 };   /* C_INFO, C_ACCENT, C_ALERT, C_OK, C_ALERT, C_MUTED */
static int state_of(const char *s)
{
    for (int i = 1; i < S_N; i++) if (!strcmp(s, S_KEY[i])) return i;
    return S_WAIT;
}
static int deck(hub_client_t *dn)
{
    if (hub_client_by_role("deck", dn) == 0) return 0;
    ui_toast("DISPATCH", "the cyberdeck is not on the hub", C_WARN);
    return -1;
}

static void refresh(void)
{
    hub_tasks_t t; hub_tasks(&t);
    uint32_t g = hub_tasks_gen();
    if (g != seen_tasks) {              /* a request that starts asking selects itself: APPROVE / DENY are then one touch away */
        char now[HUB_TASKS_N][12]; int k = 0, picked = 0;
        memset(now, 0, sizeof now);
        for (int i = 0; i < t.n; i++) {
            if (strcmp(t.it[i].s, "ask")) continue;
            int old = 0;
            for (int j = 0; j < HUB_TASKS_N; j++) if (!strcmp(ask_prev[j], t.it[i].id)) old = 1;
            if (!old && !picked) { strcpy(sel_id, t.it[i].id); picked = 1; }
            strcpy(now[k++], t.it[i].id);
        }
        memcpy(ask_prev, now, sizeof now);
        seen_tasks = g; act_ms = 0;
    }
    int live = have_deck && g;
    int hm = !live ? S_STOP : !strcmp(t.brain, "local") ? S_WAIT : t.online ? S_DONE : S_RUN;      /* borrowed for their colours */
    ui_text(hd_model, !live ? "NO DISPATCHER" : hm == S_WAIT ? "ON-DECK MODEL" : t.online ? "HOME MODEL" : "DISPATCHER OFFLINE");
    ui_text_color(hd_model, lv_color_hex(S_COL[hm]));
    if (g) ui_textf(hd_count, "%d TASK%s", t.total, t.total == 1 ? "" : "S"); else ui_text(hd_count, "");

    int sel = -1;
    for (int i = 0; i < t.n; i++) if (sel_id[0] && !strcmp(t.it[i].id, sel_id)) sel = i;
    if (sel < 0) { sel_id[0] = 0; if (t.n) sel = 0; }
    for (int i = 0; i < ROWS; i++) {
        show(row[i], i < t.n);
        if (i >= t.n) continue;
        int st = state_of(t.it[i].s);
        ui_set_pill(row_pill[i], S_NAME[st], lv_color_hex(S_COL[st]));
        ui_text(row_x[i], t.it[i].x); ui_text(row_m[i], t.it[i].m);
        ui_border_color(row[i], i == sel ? C_ACCENT : st == S_ASK ? C_ALERT : C_LINE2);
        ui_bg_color(row[i], i == sel ? C_LINE : C_PANEL);
    }
    int ask = 0, open = 0;
    if (sel < 0) {
        shown_id[0] = 0;
        ui_text(dt_head, ""); ui_text(dt_x, "");
        ui_text(dt_m, live ? "No requests yet.\nSPEAK or type one, then SEND." : "Waiting for the cyberdeck's dispatcher.");
        ui_text_color(dt_m, C_MUTED);
    } else {
        const hub_task_t *k = &t.it[sel];
        int st = state_of(k->s);
        strcpy(shown_id, k->id);
        ui_textf(dt_head, "%s   %s", S_NAME[st], k->id); ui_text_color(dt_head, lv_color_hex(S_COL[st]));
        ui_text(dt_x, k->x); ui_text(dt_m, k->m); ui_text_color(dt_m, C_FG);
        ask = st == S_ASK; open = st <= S_ASK;
        if (act_ms && !strcmp(act_id, k->id)) ask = open = 0;     /* just answered: a second touch must not send it twice */
    }
    show(bt_ok, ask); show(bt_no, ask); show(bt_cancel, open);
    dirty = 0;
}

static void row_cb(lv_event_t *e)
{
    hub_tasks_t t; hub_tasks(&t);
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < t.n) { strcpy(sel_id, t.it[i].id); refresh(); }
    ui_tap_done();
}
static void act_cb(lv_event_t *e)
{
    hub_client_t dn; char b[32];
    if (!shown_id[0] || deck(&dn)) return;
    snprintf(b, sizeof b, "%s %s", (const char *)lv_event_get_user_data(e), shown_id);
    hub_send_cmd(dn.id, "dispatch_act", b);
    ui_toast("DISPATCH", b, C_INFO);
    act_ms = tick_ms() | 1; strcpy(act_id, shown_id);
    refresh();
}
static void send_cb(lv_event_t *e)
{
    (void)e;
    char b[256]; snprintf(b, sizeof b, "%s", lv_textarea_get_text(ta));
    char *p = b, *q;
    for (q = b; *q; q++) if (*q == '\n' || *q == '\r') *q = ' ';
    while (q > b && q[-1] == ' ') *--q = 0;
    while (*p == ' ') p++;
    if (!*p) { ui_toast("DISPATCH", HINT, C_WARN); return; }
    hub_client_t dn; if (deck(&dn)) return;
    hub_send_cmd(dn.id, "dispatch_new", p);
    lv_textarea_set_text(ta, ""); ui_keyboard_hide();
    ui_toast("DISPATCH", "request sent", C_OK);
}

/* ---- SPEAK: the pattern of view_gps_speak(), with the take marked for=dispatch. What the deck heard goes into the box
 * and stays there: nothing is sent until SEND is pressed. The voice state is one for the whole display, so a take belongs
 * to whoever started it (sp_on here, speak_on in view_gps.c) and neither starts while the other waits for its answer. */
int view_dispatch_speaking(void) { return sp_on; }
static void sp_label(const char *txt, lv_color_t col)
{
    ui_text(lv_obj_get_child(sp_btn, 0), txt); ui_text_color(lv_obj_get_child(sp_btn, 0), col);
}
static void sp_end(const char *msg)     /* the take is over: the button reads SPEAK again */
{
    sp_on = 0; sp_label("SPEAK", C_FG);
    if (msg) ui_toast("SPEAK", msg, C_WARN);
}
static void speak_cb(lv_event_t *e)
{
    (void)e;
    int st = voice_state();
    if (st >= 1 && st <= 3 && sp_on) { voice_stop(); return; }
    if ((st >= 1 && st <= 3) || view_gps_speaking()) { ui_toast("SPEAK", "the microphone is busy", C_WARN); return; }   /* BIMO's take, or the map's */
    hub_client_t cl; if (deck(&cl)) return;
    hub_heard_t h; sp_gen = hub_heard(&h);
    if (voice_start_for(cl.ip, "dispatch") != 0) { ui_toast("SPEAK", voice_error()[0] ? voice_error() : "the microphone would not start", C_WARN); return; }
    sp_on = 1; sp_last = 0; sp_sent_ms = 0;
    ui_toast("SPEAK", "say the request, then pause", C_OK);
}
void view_dispatch_speak_poll(void)
{
    if (!sp_on) return;
    int st = voice_state();
    if (sp_sent_ms) {                                     /* the take is with the deck: wait for what it heard */
        hub_heard_t h; uint32_t g = hub_heard(&h);
        if (g != sp_gen && !strcmp(h.what, "dispatch")) {
            /* heard: the words appear in the box and that is the whole answer (a toast would sit on top of them) */
            if (h.text[0]) lv_textarea_set_text(ta, h.text);
            sp_end(h.text[0] ? NULL : h.msg[0] ? h.msg : "I could not make that out");
        } else if (tick_ms() - sp_sent_ms > 60000) sp_end("no answer from the cyberdeck");
        return;
    }
    if (st == sp_last) return;
    sp_last = st;
    if (st == 2) sp_label("LISTENING", C_OK);
    else if (st == 3) sp_label("HEARING", C_ACCENT);
    else if (st == 4) { sp_sent_ms = tick_ms() | 1; sp_label("WRITING", C_INFO); }
    else if (st == 0 || st == -1) sp_end(voice_error()[0] ? voice_error() : "heard nothing");
}

static lv_obj_t *big(lv_obj_t *p, const char *txt, int x, int y, int w, lv_color_t col, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = ui_button(p, txt, w, 72, col);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, 8, 0); lv_obj_set_style_border_color(b, col, 0); lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), F_LG, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}
void view_dispatch_build(lv_obj_t *c)
{
    lv_obj_t *l = ui_label(c, "DISPATCH", F_XL, C_ACCENT); lv_obj_set_style_text_letter_space(l, 3, 0); lv_obj_set_pos(l, 6, 10);
    hd_model = ui_label(c, "NO DISPATCHER", F_LG, C_MUTED); lv_obj_set_style_text_letter_space(hd_model, 2, 0); lv_obj_set_pos(hd_model, 226, 17);
    hd_count = ui_label(c, "", F_LG, C_MUTED); lv_obj_align(hd_count, LV_ALIGN_TOP_RIGHT, -(CONTENT_W - DL_W) - 6, 17);
    for (int i = 0; i < ROWS; i++) {
        lv_obj_t *b = ui_target(c, 0, ROW_Y + i * ROW_P, DL_W, ROW_H, "", C_ACCENT, row_cb, (void *)(intptr_t)i);
        lv_obj_set_style_border_width(b, 2, 0);
        row_x[i] = lv_obj_get_child(b, 0);
        lv_obj_set_style_text_font(row_x[i], F_XL, 0); lv_obj_set_style_text_letter_space(row_x[i], 0, 0);
        lv_label_set_long_mode(row_x[i], LV_LABEL_LONG_DOT); lv_obj_set_size(row_x[i], DL_W - 138, 34); lv_obj_align(row_x[i], LV_ALIGN_TOP_LEFT, 122, 8);
        row_m[i] = ui_label(b, "", F_LG, C_FG2);
        lv_label_set_long_mode(row_m[i], LV_LABEL_LONG_DOT); lv_obj_set_size(row_m[i], DL_W - 138, 26); lv_obj_align(row_m[i], LV_ALIGN_TOP_LEFT, 122, 48);
        row_pill[i] = ui_pill(b, "WAIT", C_INFO);
        lv_obj_set_style_text_font(row_pill[i], F_LG, 0); lv_obj_set_style_text_align(row_pill[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_ver(row_pill[i], 10, 0); lv_obj_set_width(row_pill[i], 96); lv_obj_align(row_pill[i], LV_ALIGN_LEFT_MID, 12, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
        row[i] = b;
    }

    ta = lv_textarea_create(c); lv_obj_set_size(ta, DR_W, 104); lv_obj_set_pos(ta, DR_X, 0);
    lv_textarea_set_max_length(ta, 255); lv_textarea_set_placeholder_text(ta, HINT);
    lv_obj_set_style_bg_color(ta, C_BG2, 0); ui_text_color(ta, C_FG); lv_obj_set_style_border_color(ta, C_LINE2, 0);
    lv_obj_set_style_text_font(ta, F_LG, 0); ui_keyboard_attach(ta);
    sp_btn = big(c, "SPEAK", DR_X, 116, 300, C_INFO, speak_cb, NULL);
    big(c, "SEND", DR_X + 312, 116, DR_W - 312, C_OK, send_cb, NULL);

    lv_obj_t *d = ui_panel(c, DR_W, CONTENT_H - DET_Y); lv_obj_set_pos(d, DR_X, DET_Y);
    dt_head = ui_label(d, "", F_LG, C_MUTED); lv_obj_set_style_text_letter_space(dt_head, 2, 0); lv_obj_set_pos(dt_head, 0, 0);
    dt_x = ui_label(d, "", F_LG, C_FG2); lv_label_set_long_mode(dt_x, LV_LABEL_LONG_WRAP); lv_obj_set_size(dt_x, DET_W, 50); lv_obj_set_pos(dt_x, 0, 32);
    dt_m = ui_label(d, "", F_XL, C_FG); lv_label_set_long_mode(dt_m, LV_LABEL_LONG_WRAP); lv_obj_set_size(dt_m, DET_W, 240); lv_obj_set_pos(dt_m, 0, 90);
    int bw = (DET_W - 24) / 3, by = CONTENT_H - DET_Y - 30 - 72;
    bt_ok = big(d, "APPROVE", 0, by, bw, C_OK, act_cb, (void *)"approve");
    bt_no = big(d, "DENY", bw + 12, by, bw, C_ALERT, act_cb, (void *)"deny");
    bt_cancel = big(d, "CANCEL", 2 * (bw + 12), by, bw, C_WARN, act_cb, (void *)"cancel");
}

void view_dispatch_tick(void)
{
    if (hub_gen() != seen_hub) {
        seen_hub = hub_gen();
        int have = hub_client_by_role("deck", NULL) == 0;
        if (have != have_deck) { have_deck = have; dirty = 1; }
    }
    if (act_ms && tick_ms() - act_ms > 4000) { act_ms = 0; dirty = 1; }
    if (dirty || hub_tasks_gen() != seen_tasks) refresh();
}
