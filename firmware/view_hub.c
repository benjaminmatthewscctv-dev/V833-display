/* view_hub.c - node panels for BIMO (Pi 5), the cyberdeck and the STUDIO
 * (YouTube / OBS bridge). One generic renderer, instantiated per role:
 * telemetry tiles on the left, controls (grouped) and the node log on the
 * right. Controls are whatever the node registered. */
#include "ui_internal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "voice.h"

#define MAX_TILES HUB_MAX_TELEM
#define MAX_CTL   HUB_MAX_CTRL

typedef struct {
    const char *role, *title, *hint;
    lv_obj_t *root, *hdr_name, *hdr_meta, *hdr_live, *empty, *empty_hint;
    lv_obj_t *tiles, *tile[MAX_TILES][3];          /* label, value, bar */
    lv_obj_t *ctls, *ctl[MAX_CTL], *ctl_lbl[MAX_CTL], *grp_lbl[8];
    char ctl_id[MAX_CTL][24]; char ctl_kind[MAX_CTL][8];
    lv_obj_t *logp, *log_lbl[12];
    int node_id; uint32_t gen_seen; int ctl_layout_gen;
    /* BIMO view only: talk to him through the deck (cmd bimo_chat -> /bimo/converse -> chat lines back) */
    lv_obj_t *chatp, *chat_lbl[6], *chat_ta, *chat_btn, *talk_btn, *talk_bar; uint32_t chat_gen; int chat_pending; uint32_t chat_sent_ms; int talk_seen;
} hubview_t;

static hubview_t hv_bimo = { "bimo", "BIMO  ·  PI 5", "run bimo_agent.py on the Pi (hub role 'bimo')" };
static hubview_t hv_deck = { "deck", "CYBERDECK", "run deck_agent.py on the cyberdeck (hub role 'deck')" };
static hubview_t hv_studio = { "studio", "STUDIO  ·  CHANNEL", "run obs_bridge.py next to OBS (hub role 'studio')" };

static void ctl_cb(lv_event_t *e)
{
    hubview_t *h = (hubview_t *)lv_obj_get_user_data(lv_event_get_target(e));
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *o = lv_event_get_target(e);
    int v;
    if (!strcmp(h->ctl_kind[i], "slider")) { if (lv_event_get_code(e) != LV_EVENT_RELEASED) return; v = (int)lv_slider_get_value(o); }
    else if (!strcmp(h->ctl_kind[i], "toggle")) { if (lv_event_get_code(e) != LV_EVENT_CLICKED) return; v = lv_obj_has_state(o, LV_STATE_CHECKED); }
    else { if (lv_event_get_code(e) != LV_EVENT_CLICKED) return; v = 1; }
    hub_send_ctrl(h->node_id, h->ctl_id[i], v);
}

#define CHAT_H 236
static void chat_send_cb(lv_event_t *e)
{
    hubview_t *h = (hubview_t *)lv_event_get_user_data(e);
    const char *txt = lv_textarea_get_text(h->chat_ta);
    if (!txt || !txt[0]) return;
    hub_client_t cl;
    int id = hub_client_by_role("deck", &cl) == 0 ? cl.id : hub_client_by_role("bimo", &cl) == 0 ? cl.id : -1;
    if (id < 0) { ui_toast("BIMO", "no deck on the hub to carry the chat", C_WARN); return; }
    hub_send_cmd(id, "bimo_chat", txt);
    hub_chat_local("owner", txt);
    h->chat_pending = 1; h->chat_sent_ms = tick_ms();
    lv_textarea_set_text(h->chat_ta, "");
    lv_obj_send_event(h->chat_ta, LV_EVENT_READY, NULL);   /* the keyboard folds away */
}
static void talk_cb(lv_event_t *e)
{
    hubview_t *h = (hubview_t *)lv_event_get_user_data(e);
    int st = voice_state();
    if (st == 1 || st == 2 || st == 3) { voice_stop(); return; }
    hub_client_t cl;
    if (hub_client_by_role("deck", &cl) != 0) { ui_toast("BIMO", "no deck on the hub to listen", C_WARN); return; }
    if (voice_start(cl.ip) == 0) { h->chat_pending = 0; h->talk_seen = 0; }
    else ui_toast("BIMO", voice_error(), C_WARN);
}
static void chat_build(lv_obj_t *c, hubview_t *h)
{
    h->chatp = ui_panel(c, 620, CHAT_H);
    lv_obj_set_pos(h->chatp, 0, 48);
    lv_obj_set_style_pad_all(h->chatp, 10, 0);
    lv_obj_t *cap = ui_caption(h->chatp, "TALK TO BIMO  -  every exchange trains him"); lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 0);
    for (int i = 0; i < 6; i++) {
        h->chat_lbl[i] = ui_label(h->chatp, "", F_XS, C_FG2);
        lv_label_set_long_mode(h->chat_lbl[i], LV_LABEL_LONG_DOT); lv_obj_set_width(h->chat_lbl[i], 600);
        lv_obj_align(h->chat_lbl[i], LV_ALIGN_TOP_LEFT, 0, 22 + i * 22);
    }
    h->talk_btn = ui_button(h->chatp, "TALK", 110, 40, C_OK); lv_obj_align(h->talk_btn, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_add_event_cb(h->talk_btn, talk_cb, LV_EVENT_CLICKED, h);
    h->talk_bar = lv_bar_create(h->chatp); lv_obj_set_size(h->talk_bar, 110, 4); lv_obj_align(h->talk_bar, LV_ALIGN_BOTTOM_LEFT, 0, -44);
    lv_obj_set_style_bg_color(h->talk_bar, C_LINE, LV_PART_MAIN); lv_obj_set_style_bg_color(h->talk_bar, C_OK, LV_PART_INDICATOR);
    lv_bar_set_range(h->talk_bar, 0, 100); lv_obj_add_flag(h->talk_bar, LV_OBJ_FLAG_HIDDEN);
    h->chat_ta = lv_textarea_create(h->chatp); lv_obj_set_size(h->chat_ta, 350, 40); lv_obj_align(h->chat_ta, LV_ALIGN_BOTTOM_LEFT, 120, 0);
    lv_textarea_set_one_line(h->chat_ta, 1); lv_textarea_set_placeholder_text(h->chat_ta, "say something to BIMO");
    lv_obj_set_style_bg_color(h->chat_ta, C_BG2, 0); lv_obj_set_style_text_color(h->chat_ta, C_FG, 0); lv_obj_set_style_border_color(h->chat_ta, C_LINE2, 0);
    lv_obj_set_style_text_font(h->chat_ta, F_SM, 0); ui_keyboard_attach(h->chat_ta);
    h->chat_btn = ui_button(h->chatp, "SEND", 110, 40, C_ACCENT); lv_obj_align(h->chat_btn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_add_event_cb(h->chat_btn, chat_send_cb, LV_EVENT_CLICKED, h);
    h->chat_gen = 0; h->chat_pending = 0;
}
static void talk_refresh(hubview_t *h)
{
    int st = voice_state();
    lv_obj_t *lbl = lv_obj_get_child(h->talk_btn, 0);
    static int shown = -2;
    if (st == 2 || st == 3) { lv_obj_clear_flag(h->talk_bar, LV_OBJ_FLAG_HIDDEN); lv_bar_set_value(h->talk_bar, voice_level(), LV_ANIM_OFF); ui_mark_dirty(); }
    else lv_obj_add_flag(h->talk_bar, LV_OBJ_FLAG_HIDDEN);
    if (st == shown) return;
    shown = st;
    lv_label_set_text(lbl, st == 1 ? "..." : st == 2 ? "LISTEN" : st == 3 ? "STOP" : "TALK");
    if (st == 4 && !h->talk_seen) { h->talk_seen = 1; h->chat_pending = 1; h->chat_sent_ms = tick_ms(); h->chat_gen = 0; }   /* the deck will echo what it heard, then answer */
    if (st == -1) { ui_toast("BIMO", voice_error(), C_WARN); }
    ui_mark_dirty();
}
static void chat_refresh(hubview_t *h)
{
    if (!h->chatp) return;
    talk_refresh(h);
    uint32_t g = hub_chat_gen();
    if (g == h->chat_gen && !(h->chat_pending && tick_ms() - h->chat_sent_ms > 500)) return;
    h->chat_gen = g;
    hub_chat_t lines[HUB_CHAT_N]; int n = hub_chat_all(lines, HUB_CHAT_N);
    if (n && strcmp(lines[n - 1].who, "owner")) h->chat_pending = 0;
    int show = n < 6 ? n : 6, extra = (h->chat_pending && show < 6) ? 1 : 0;
    if (h->chat_pending && show == 6) { show = 5; extra = 1; }
    for (int i = 0; i < 6; i++) {
        if (i < show) {
            hub_chat_t *l = &lines[n - show + i];
            int owner = !strcmp(l->who, "owner");
            lv_label_set_text_fmt(h->chat_lbl[i], "%s  %s", owner ? "YOU " : "BIMO", l->text);
            lv_obj_set_style_text_color(h->chat_lbl[i], owner ? C_FG2 : C_ACCENT, 0);
        } else if (i == show && extra) {
            lv_label_set_text(h->chat_lbl[i], tick_ms() - h->chat_sent_ms > 90000 ? "BIMO  (no answer - is the deck online?)" : voice_state() == 4 ? "BIMO  listening to you..." : "BIMO  thinking...");
            lv_obj_set_style_text_color(h->chat_lbl[i], C_MUTED, 0);
        } else lv_label_set_text(h->chat_lbl[i], "");
    }
    ui_mark_dirty();
}

static void build(lv_obj_t *c, hubview_t *h)
{
    h->root = c;
    /* header */
    lv_obj_t *hdr = ui_flex_row(c, CONTENT_W, 40, 16);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_t *t = ui_label(hdr, h->title, F_LG, C_FG); lv_obj_set_style_text_letter_space(t, 2, 0);
    h->hdr_name = ui_label(hdr, "offline", F_SM, C_MUTED);
    h->hdr_meta = ui_label(hdr, "", F_XS, C_MUTED);
    h->hdr_live = ui_pill(hdr, "LIVE", C_ALERT); lv_obj_add_flag(h->hdr_live, LV_OBJ_FLAG_HIDDEN);

    /* telemetry tiles (the BIMO view keeps the conversation above them) */
    int is_bimo = !strcmp(h->role, "bimo"); int top = 48 + (is_bimo ? CHAT_H + 12 : 0);
    h->chatp = NULL; if (is_bimo) chat_build(c, h);
    h->tiles = ui_panel(c, 620, CONTENT_H - top);
    lv_obj_set_pos(h->tiles, 0, top);
    lv_obj_set_flex_flow(h->tiles, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(h->tiles, 10, 0); lv_obj_set_style_pad_column(h->tiles, 10, 0);
    lv_obj_add_flag(h->tiles, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(h->tiles, LV_SCROLLBAR_MODE_AUTO);
    for (int i = 0; i < MAX_TILES; i++) {
        lv_obj_t *tile = lv_obj_create(h->tiles);
        lv_obj_set_size(tile, 190, 78);
        lv_obj_set_style_bg_color(tile, C_PANEL2, 0); lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(tile, 0, 0); lv_obj_set_style_radius(tile, 4, 0);
        lv_obj_set_style_pad_all(tile, 10, 0); lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
        h->tile[i][0] = ui_caption(tile, ""); lv_obj_align(h->tile[i][0], LV_ALIGN_TOP_LEFT, 0, 0);
        h->tile[i][1] = ui_label(tile, "", F_LG, C_FG); lv_obj_align(h->tile[i][1], LV_ALIGN_TOP_LEFT, 0, 20);
        h->tile[i][2] = lv_bar_create(tile);
        lv_obj_set_size(h->tile[i][2], lv_pct(100), 4); lv_obj_align(h->tile[i][2], LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_set_style_bg_color(h->tile[i][2], C_LINE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(h->tile[i][2], C_ACCENT, LV_PART_INDICATOR);
        lv_obj_add_flag(tile, LV_OBJ_FLAG_HIDDEN);
    }
    /* controls */
    h->ctls = ui_panel(c, CONTENT_W - 632, 360);
    lv_obj_set_pos(h->ctls, 632, 48);
    lv_obj_set_flex_flow(h->ctls, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(h->ctls, 10, 0); lv_obj_set_style_pad_column(h->ctls, 10, 0);
    lv_obj_add_flag(h->ctls, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(h->ctls, LV_SCROLLBAR_MODE_AUTO);
    /* log */
    h->logp = ui_panel(c, CONTENT_W - 632, CONTENT_H - 48 - 372);
    lv_obj_set_pos(h->logp, 632, 48 + 372);
    lv_obj_set_flex_flow(h->logp, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(h->logp, 1, 0);
    lv_obj_set_style_pad_all(h->logp, 10, 0);
    for (int i = 0; i < 12; i++) {
        h->log_lbl[i] = ui_label(h->logp, "", F_XS, C_FG2);
        lv_label_set_long_mode(h->log_lbl[i], LV_LABEL_LONG_DOT); lv_obj_set_width(h->log_lbl[i], lv_pct(100));
    }
    /* empty state */
    h->empty = ui_panel(c, 620, 120);
    lv_obj_align(h->empty, LV_ALIGN_CENTER, 0, is_bimo ? (CHAT_H + 12) / 2 : 0);
    lv_obj_set_flex_flow(h->empty, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(h->empty, 8, 0);
    lv_obj_t *e1 = ui_label(h->empty, "NO NODE CONNECTED", F_LG, C_FG2); lv_obj_set_style_text_letter_space(e1, 2, 0);
    ui_label(h->empty, h->hint, F_SM, C_MUTED);
    h->empty_hint = ui_label(h->empty, "", F_SM, C_ACCENT);
    h->node_id = -1; h->gen_seen = 0; h->ctl_layout_gen = -1;
}

static void rebuild_controls(hubview_t *h, hub_client_t *cl)
{
    lv_obj_clean(h->ctls);
    char cur_group[24] = ""; int ng = 0;
    lv_color_t accents[] = { C_ACCENT, C_INFO, C_OK, C_WARN, C_ALERT };
    for (int i = 0; i < cl->nctrl && i < MAX_CTL; i++) {
        hub_ctrl_t *k = &cl->ctrl[i];
        if (strcmp(k->group, cur_group) != 0 && k->group[0] && ng < 8) {
            strncpy(cur_group, k->group, 23);
            lv_obj_t *g = ui_caption(h->ctls, k->group);
            lv_obj_set_width(g, lv_pct(100));
            lv_obj_set_style_pad_top(g, 6, 0);
            ng++;
        }
        strncpy(h->ctl_id[i], k->id, 23); strncpy(h->ctl_kind[i], k->kind, 7);
        lv_color_t ac = color_by_name(k->color, accents[ng % 5]);
        lv_obj_t *o;
        if (!strcmp(k->kind, "slider")) {
            lv_obj_t *wrap = ui_flex_col(h->ctls, 250, 50, 2);
            h->ctl_lbl[i] = ui_caption(wrap, k->label);
            o = lv_slider_create(wrap);
            lv_obj_set_size(o, 230, 10);
            lv_slider_set_range(o, k->min, k->max); lv_slider_set_value(o, k->v, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(o, C_LINE, LV_PART_MAIN);
            lv_obj_set_style_bg_color(o, ac, LV_PART_INDICATOR);
            lv_obj_set_style_bg_color(o, C_FG, LV_PART_KNOB);
            lv_obj_set_style_pad_all(o, 4, LV_PART_KNOB);
            lv_obj_add_event_cb(o, ctl_cb, LV_EVENT_RELEASED, (void *)(intptr_t)i);
        } else if (!strcmp(k->kind, "toggle")) {
            o = ui_toggle(h->ctls, k->label, 150, 44, ac);
            if (k->v) lv_obj_add_state(o, LV_STATE_CHECKED);
            lv_obj_add_event_cb(o, ctl_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            h->ctl_lbl[i] = lv_obj_get_child(o, 0);
        } else {
            o = ui_button(h->ctls, k->label, 150, 44, ac);
            lv_obj_add_event_cb(o, ctl_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            h->ctl_lbl[i] = lv_obj_get_child(o, 0);
        }
        lv_obj_set_user_data(o, h);
        h->ctl[i] = o;
    }
    if (cl->nctrl == 0) ui_label(h->ctls, "node registered no controls", F_SM, C_MUTED);
}

static void refresh(hubview_t *h)
{
    chat_refresh(h);
    hub_client_t cl;
    int ok = hub_client_by_role(h->role, &cl) == 0;
    if (!ok) {
        if (h->node_id != -1 || h->gen_seen == 0) {
            h->node_id = -1; h->gen_seen = 1;
            lv_label_set_text(h->hdr_name, "offline"); lv_obj_set_style_text_color(h->hdr_name, C_MUTED, 0);
            lv_label_set_text(h->hdr_meta, "");
            lv_obj_add_flag(h->hdr_live, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(h->empty, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(h->empty);
            char ip[24]; net_primary_ip(ip, sizeof ip);
            lv_label_set_text_fmt(h->empty_hint, "hub address  %s : %d", ip, PORT_HUB);
            for (int i = 0; i < MAX_TILES; i++) lv_obj_add_flag(lv_obj_get_parent(h->tile[i][0]), LV_OBJ_FLAG_HIDDEN);
            lv_obj_clean(h->ctls); h->ctl_layout_gen = -1;
            for (int i = 0; i < 12; i++) lv_label_set_text(h->log_lbl[i], "");
            ui_mark_dirty();
        }
        return;
    }
    if (cl.id != h->node_id) { h->node_id = cl.id; h->gen_seen = 0; h->ctl_layout_gen = -1; lv_obj_add_flag(h->empty, LV_OBJ_FLAG_HIDDEN); }
    char b[64];
    lv_label_set_text_fmt(h->hdr_meta, "%s  ·  v%s  ·  up %s", cl.ip, cl.ver, fmt_uptime((tick_ms() - cl.since_ms) / 1000, b, sizeof b));
    if (cl.gen == h->gen_seen) return;
    h->gen_seen = cl.gen;
    lv_label_set_text(h->hdr_name, cl.name); lv_obj_set_style_text_color(h->hdr_name, C_OK, 0);
    /* tiles */
    for (int i = 0; i < MAX_TILES; i++) {
        lv_obj_t *tile = lv_obj_get_parent(h->tile[i][0]);
        if (i < cl.ntelem) {
            hub_telem_t *t = &cl.telem[i];
            lv_obj_clear_flag(tile, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(h->tile[i][0], t->label);
            if (t->is_text) lv_label_set_text(h->tile[i][1], t->text);
            else { char vb[48]; snprintf(vb, sizeof vb, "%.*f %s", (t->v == (int)t->v) ? 0 : 1, t->v, t->unit); lv_label_set_text(h->tile[i][1], vb); }
            if (t->has_range && !t->is_text) {
                lv_obj_clear_flag(h->tile[i][2], LV_OBJ_FLAG_HIDDEN);
                double r = t->max - t->min; int pct = r > 0 ? (int)((t->v - t->min) * 100 / r) : 0;
                if (pct < 0) pct = 0; if (pct > 100) pct = 100;
                lv_bar_set_value(h->tile[i][2], pct, LV_ANIM_OFF);
                lv_obj_set_style_bg_color(h->tile[i][2], pct > 90 ? C_ALERT : pct > 75 ? C_WARN : C_ACCENT, LV_PART_INDICATOR);
            } else lv_obj_add_flag(h->tile[i][2], LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(tile, LV_OBJ_FLAG_HIDDEN);
    }
    /* controls: rebuild when the set changes, else sync values */
    if (h->ctl_layout_gen != cl.nctrl) { rebuild_controls(h, &cl); h->ctl_layout_gen = cl.nctrl; }
    else for (int i = 0; i < cl.nctrl && i < MAX_CTL; i++) {
        hub_ctrl_t *k = &cl.ctrl[i];
        if (!strcmp(k->kind, "toggle")) { if (k->v) lv_obj_add_state(h->ctl[i], LV_STATE_CHECKED); else lv_obj_clear_state(h->ctl[i], LV_STATE_CHECKED); }
        else if (!strcmp(k->kind, "slider") && !lv_obj_has_state(h->ctl[i], LV_STATE_PRESSED)) lv_slider_set_value(h->ctl[i], k->v, LV_ANIM_OFF);
    }
    int live = 0;
    for (int i = 0; i < cl.nctrl; i++) if (!strcmp(cl.ctrl[i].kind, "toggle") && !strcmp(cl.ctrl[i].color, "alert") && cl.ctrl[i].v) live = 1;
    if (live) lv_obj_clear_flag(h->hdr_live, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(h->hdr_live, LV_OBJ_FLAG_HIDDEN);
    /* log (newest at bottom) */
    int n = cl.nlog < 12 ? cl.nlog : 12;
    for (int i = 0; i < 12; i++) {
        if (i < n) {
            int idx = (cl.loghead - n + i + HUB_LOG_N * 2) % HUB_LOG_N;
            lv_label_set_text(h->log_lbl[i], cl.log[idx]);
            lv_obj_set_style_text_color(h->log_lbl[i], strstr(cl.log[idx], " !! ") ? C_ALERT : strstr(cl.log[idx], "  ! ") ? C_WARN : C_FG2, 0);
        } else lv_label_set_text(h->log_lbl[i], "");
    }
    ui_mark_dirty();
}

void view_hub_build_bimo(lv_obj_t *c)   { build(c, &hv_bimo); }
void view_hub_build_deck(lv_obj_t *c)   { build(c, &hv_deck); }
void view_hub_build_studio(lv_obj_t *c) { build(c, &hv_studio); }
void view_hub_tick(void)
{
    int v = ui_current_view();
    static uint32_t last = 0; if (tick_ms() - last < 250) return; last = tick_ms();
    if (v == V_BIMO) refresh(&hv_bimo);
    else if (v == V_CYBERDECK) refresh(&hv_deck);
    else if (v == V_STUDIO) refresh(&hv_studio);
}
