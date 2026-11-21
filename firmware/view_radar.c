/* view_radar.c - RADAR: detector status fed by the radar agent on the
 * cyberdeck (hub role "radar"). Big band/strength readout, direction,
 * speed vs limit, history, mute / mode / test controls. */
#include "ui_internal.h"
#include <stdio.h>
#include <string.h>

static lv_obj_t *lbl_band, *lbl_freq, *lbl_dir, *lbl_text, *lbl_state, *bars[9], *lbl_speed, *lbl_limit, *lbl_mode;
static lv_obj_t *hist[10], *kv_node, *kv_count, *kv_last, *btn_mute, *btn_tone, *mode_btn[3];
static lv_obj_t *dir_ind[3];
static uint32_t seen = 0;

static void mute_cb(lv_event_t *e) { (void)e; hub_radar_mute(lv_obj_has_state(btn_mute, LV_STATE_CHECKED)); }
static void tone_cb(lv_event_t *e) { (void)e; g_cfg.radar_tone = lv_obj_has_state(btn_tone, LV_STATE_CHECKED); cfg_save(); }
static void test_cb(lv_event_t *e) { (void)e; ui_radar_test(); }
static void mode_cb(lv_event_t *e)
{
    int m = (int)(intptr_t)lv_event_get_user_data(e);
    hub_client_t rn;
    if (hub_client_by_role("radar", &rn) == 0) hub_send_ctrl(rn.id, "mode", m);
    for (int i = 0; i < 3; i++) { if (i == m) lv_obj_add_state(mode_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(mode_btn[i], LV_STATE_CHECKED); }
}

void view_radar_build(lv_obj_t *c)
{
    lv_obj_t *main = ui_panel(c, 920, 400);
    lv_obj_set_pos(main, 0, 0);
    lv_obj_t *t = ui_caption(main, "DETECTOR"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    lbl_state = ui_label(main, "NO DETECTOR CONNECTED", F_LG, C_MUTED);
    lv_obj_set_style_text_letter_space(lbl_state, 2, 0);
    lv_obj_align(lbl_state, LV_ALIGN_TOP_RIGHT, 0, -4);

    lbl_band = ui_label(main, "--", F_XXL, C_FG);
    lv_obj_set_style_text_font(lbl_band, F_XXL, 0);
    lv_obj_align(lbl_band, LV_ALIGN_TOP_LEFT, 0, 50);
    lbl_freq = ui_label(main, "", F_XL, C_FG2);
    lv_obj_align(lbl_freq, LV_ALIGN_TOP_LEFT, 170, 58);
    lbl_text = ui_label(main, "", F_MD, C_MUTED);
    lv_obj_align(lbl_text, LV_ALIGN_TOP_LEFT, 0, 110);

    lv_obj_t *cap = ui_caption(main, "SIGNAL"); lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 160);
    lv_obj_t *row = ui_flex_row(main, 9 * 70, 120, 10);
    lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 180);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    for (int i = 0; i < 9; i++) {
        bars[i] = lv_obj_create(row);
        lv_obj_set_size(bars[i], 60, 30 + i * 10);
        lv_obj_set_style_bg_color(bars[i], i < 4 ? C_OK : i < 7 ? C_WARN : C_ALERT, 0);
        lv_obj_set_style_bg_opa(bars[i], LV_OPA_20, 0);
        lv_obj_set_style_border_width(bars[i], 0, 0);
        lv_obj_set_style_radius(bars[i], 2, 0);
    }
    lv_obj_t *dcap = ui_caption(main, "DIRECTION"); lv_obj_align(dcap, LV_ALIGN_TOP_LEFT, 680, 160);
    static const char *dn[3] = { "FRONT", "SIDE", "REAR" };
    for (int i = 0; i < 3; i++) {
        dir_ind[i] = ui_pill(main, dn[i], C_DIM);
        lv_obj_align(dir_ind[i], LV_ALIGN_TOP_LEFT, 680, 185 + i * 34);
    }
    lbl_dir = ui_label(main, "", F_XS, C_MUTED); lv_obj_add_flag(lbl_dir, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *bottom = ui_flex_row(main, lv_pct(100), 60, 40);
    lv_obj_align(bottom, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t *s1 = ui_flex_col(bottom, 160, 60, 0); ui_caption(s1, "SPEED"); lbl_speed = ui_label(s1, "--", F_XL, C_FG);
    lv_obj_t *s2 = ui_flex_col(bottom, 160, 60, 0); ui_caption(s2, "LIMIT"); lbl_limit = ui_label(s2, "--", F_XL, C_FG2);
    lv_obj_t *s3 = ui_flex_col(bottom, 200, 60, 0); ui_caption(s3, "MODE");  lbl_mode = ui_label(s3, "--", F_XL, C_FG2);

    /* controls */
    lv_obj_t *ctl = ui_panel(c, 920, CONTENT_H - 412);
    lv_obj_set_pos(ctl, 0, 412);
    lv_obj_t *ct = ui_caption(ctl, "CONTROLS"); lv_obj_align(ct, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *crow = ui_flex_row(ctl, lv_pct(100), 50, 10);
    lv_obj_align(crow, LV_ALIGN_TOP_LEFT, 0, 24);
    btn_mute = ui_toggle(crow, "MUTE", 110, 44, C_ALERT); lv_obj_add_event_cb(btn_mute, mute_cb, LV_EVENT_CLICKED, NULL);
    btn_tone = ui_toggle(crow, "TONES", 110, 44, C_ACCENT); lv_obj_add_event_cb(btn_tone, tone_cb, LV_EVENT_CLICKED, NULL);
    static const char *mn[3] = { "CITY", "HIGHWAY", "AUTO" };
    for (int i = 0; i < 3; i++) { mode_btn[i] = ui_toggle(crow, mn[i], 110, 44, C_INFO); lv_obj_add_event_cb(mode_btn[i], mode_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i); }
    lv_obj_t *bt = ui_button(crow, "TEST ALERT", 130, 44, C_WARN); lv_obj_add_event_cb(bt, test_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *crow2 = ui_flex_col(ctl, lv_pct(100), 120, 2);
    lv_obj_align(crow2, LV_ALIGN_TOP_LEFT, 0, 84);
    ui_kv(crow2, "NODE", &kv_node);
    ui_kv(crow2, "ALERTS SINCE BOOT", &kv_count);
    ui_kv(crow2, "LAST", &kv_last);

    /* history */
    lv_obj_t *hp = ui_panel(c, CONTENT_W - 932, CONTENT_H);
    lv_obj_set_pos(hp, 932, 0);
    lv_obj_set_flex_flow(hp, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(hp, 6, 0);
    ui_caption(hp, "ALERT HISTORY");
    for (int i = 0; i < 10; i++) {
        hist[i] = ui_label(hp, "", F_SM, C_FG2);
        lv_label_set_long_mode(hist[i], LV_LABEL_LONG_DOT);
        lv_obj_set_width(hist[i], lv_pct(100));
    }
}

void view_radar_tick(void)
{
    radar_t r; hub_radar(&r);
    if (r.gen == seen) return;
    seen = r.gen;
    int is_laser = !strcasecmp(r.band, "Laser");
    if (r.alert) {
        lv_label_set_text(lbl_band, r.band[0] ? r.band : "ALERT");
        lv_obj_set_style_text_color(lbl_band, (!strcasecmp(r.band, "Ka") || is_laser) ? C_ALERT : C_WARN, 0);
        if (is_laser || r.freq <= 0.001) {
            lv_label_set_text(lbl_freq, is_laser ? "LASER PULSE" : "ACTIVE ALERT");
        } else {
            char fb[24]; snprintf(fb, sizeof fb, "%.3f GHz", r.freq);
            lv_label_set_text(lbl_freq, fb);
        }
        lv_obj_set_style_text_color(lbl_freq, is_laser ? C_ALERT : C_FG, 0);
        lv_label_set_text(lbl_text, r.text);
        lv_obj_set_style_text_color(lbl_text, C_FG, 0);
        lv_label_set_text(lbl_state, is_laser ? "LASER ALERT" : "RADAR ALERT");
        lv_obj_set_style_text_color(lbl_state, C_ALERT, 0);
    } else if (r.band[0] && strcmp(r.band, "-")) {
        lv_label_set_text(lbl_band, r.band);
        lv_obj_set_style_text_color(lbl_band, C_OK, 0);
        if (r.freq > 0.001) {
            char fb[24]; snprintf(fb, sizeof fb, "%.3f GHz", r.freq);
            lv_label_set_text(lbl_freq, fb);
        } else {
            lv_label_set_text(lbl_freq, "SCANNING");
        }
        lv_obj_set_style_text_color(lbl_freq, C_FG2, 0);
        lv_label_set_text(lbl_text, r.text);
        lv_obj_set_style_text_color(lbl_text, C_MUTED, 0);
        lv_label_set_text(lbl_state, r.muted ? "ARMED  ·  MUTED" : "ARMED  ·  SCANNING");
        lv_obj_set_style_text_color(lbl_state, C_OK, 0);
    } else {
        lv_label_set_text(lbl_band, "--"); lv_obj_set_style_text_color(lbl_band, C_DIM, 0);
        lv_label_set_text(lbl_freq, ""); lv_label_set_text(lbl_text, "");
    }
    for (int i = 0; i < 9; i++) {
        lv_obj_set_style_bg_opa(bars[i], (i < r.str) ? LV_OPA_COVER : LV_OPA_20, 0);
    }
    for (int i = 0; i < 3; i++) {
        const char *k = i == 0 ? "front" : i == 1 ? "side" : "rear";
        int on = !strcasecmp(r.dir, k) && (r.alert || (r.band[0] && strcmp(r.band, "-")));
        ui_set_pill(dir_ind[i], i == 0 ? "FRONT" : i == 1 ? "SIDE" : "REAR",
                    on ? (r.alert ? C_ALERT : C_ACCENT) : C_DIM);
    }
    if (!r.speed) { int gs = gps_speed_mph(); if (gs >= 0) r.speed = gs; }   /* the GPS view's source when the detector sends none */
    if (r.speed) lv_label_set_text_fmt(lbl_speed, "%d", r.speed); else lv_label_set_text(lbl_speed, "--");
    if (r.limit) lv_label_set_text_fmt(lbl_limit, "%d", r.limit); else lv_label_set_text(lbl_limit, "--");
    lv_obj_set_style_text_color(lbl_speed, (r.speed && r.limit && r.speed > r.limit + 5) ? C_ALERT : C_FG, 0);
    lv_label_set_text(lbl_mode, r.mode[0] ? r.mode : "--");
    if (r.muted) lv_obj_add_state(btn_mute, LV_STATE_CHECKED); else lv_obj_clear_state(btn_mute, LV_STATE_CHECKED);
    ui_mark_dirty();
}

void view_radar_slow(void)
{
    char b[48];
    radar_t r; hub_radar(&r); hub_client_t rn;
    int has = hub_client_by_role("radar", &rn) == 0;
    if (!r.alert) {
        lv_label_set_text(lbl_state, has ? (r.muted ? "ARMED  ·  MUTED" : "ARMED  ·  SCANNING") : "NO DETECTOR CONNECTED");
        lv_obj_set_style_text_color(lbl_state, has ? C_OK : C_MUTED, 0);
    }
    if (has) lv_label_set_text_fmt(kv_node, "%s  ·  %s  ·  v%s", rn.name, rn.ip, rn.ver); else lv_label_set_text(kv_node, "waiting for radar agent (hub role 'radar')");
    lv_label_set_text_fmt(kv_count, "%u", r.count);
    if (r.count || (r.band[0] && strcmp(r.band, "-"))) {
        char lb[96];
        if (!strcasecmp(r.band, "Laser")) snprintf(lb, sizeof lb, "LASER  %s  ·  %s ago", r.dir, fmt_age(tick_ms() - r.ms, b, sizeof b));
        else snprintf(lb, sizeof lb, "%s  %.3f GHz  %s  ·  %s ago", r.band, r.freq, r.dir, fmt_age(tick_ms() - r.ms, b, sizeof b));
        lv_label_set_text(kv_last, lb);
    }
    else lv_label_set_text(kv_last, "-");
    if (g_cfg.radar_tone) lv_obj_add_state(btn_tone, LV_STATE_CHECKED); else lv_obj_clear_state(btn_tone, LV_STATE_CHECKED);
    hub_event_t ev[24]; int n = hub_events(ev, 24); int k = 0;
    for (int i = 0; i < n && k < 10; i++) if (!strcmp(ev[i].title, "RADAR")) {
        lv_label_set_text_fmt(hist[k], "%s   %s", fmt_age(tick_ms() - ev[i].ms, b, sizeof b), ev[i].msg); k++;
    }
    for (; k < 10; k++) lv_label_set_text(hist[k], "");
    if (k == 0) lv_label_set_text(hist[0], "no alerts yet");
}
