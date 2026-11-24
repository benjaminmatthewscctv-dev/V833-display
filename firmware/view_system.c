/* view_system.c - SYSTEM: network (wifi AP/STA, USB tether), display &
 * behaviour settings, about + internal log. */
#include "ui_internal.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static lv_obj_t *tabs[4], *pages[4];
static lv_obj_t *aout_btn[3];
static lv_obj_t *mode_btn[3], *ta_ap_ssid, *ta_ap_pass, *ta_sta_ssid, *ta_sta_pass, *sw_usb, *lbl_net_phase, *kv_ip, *kv_mac, *kv_usb, *scan_list;
static lv_obj_t *sl_bright, *sl_vol, *sw_take, *sw_touch, *sw_tone, *sw_fill, *sw_sens, *sw_sens2, *sw_click, *sw_front;
static lv_obj_t *kv_bssid, *kv_ver, *kv_up, *kv_mem, *kv_cpu, *kv_build, *kv_touch, *kv_sd, *log_lbl, *chart;
void touch_stats(int *presses, int *x, int *y, int *down);   /* main.c */
static lv_chart_series_t *ser_cpu;
static int cur_tab = 0; static uint32_t log_seen = 0;

static void select_tab(int t)
{
    cur_tab = t;
    for (int i = 0; i < 4; i++) {
        if (i == cur_tab) { lv_obj_add_state(tabs[i], LV_STATE_CHECKED); lv_obj_clear_flag(pages[i], LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_clear_state(tabs[i], LV_STATE_CHECKED); lv_obj_add_flag(pages[i], LV_OBJ_FLAG_HIDDEN); }
    }
    ui_mark_dirty();
}
static void tab_cb(lv_event_t *e) { select_tab((int)(intptr_t)lv_event_get_user_data(e)); }
static void mode_cb(lv_event_t *e)
{
    int m = (int)(intptr_t)lv_event_get_user_data(e);
    for (int i = 0; i < 3; i++) { if (i == m) lv_obj_add_state(mode_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(mode_btn[i], LV_STATE_CHECKED); }
    strcpy(g_cfg.wifi_mode, m == 0 ? "ap" : m == 1 ? "sta" : "off");
}
static void apply_cb(lv_event_t *e)
{
    (void)e;
    strncpy(g_cfg.ap_ssid, lv_textarea_get_text(ta_ap_ssid), 32);
    strncpy(g_cfg.ap_pass, lv_textarea_get_text(ta_ap_pass), 64);
    strncpy(g_cfg.sta_ssid, lv_textarea_get_text(ta_sta_ssid), 32);
    strncpy(g_cfg.sta_pass, lv_textarea_get_text(ta_sta_pass), 64);
    g_cfg.usb_tether = lv_obj_has_state(sw_usb, LV_STATE_CHECKED);
    cfg_save();
    net_apply();
    ui_toast("NETWORK", "applying settings", C_INFO);
}
static void scan_pick(lv_event_t *e)
{
    lv_obj_t *b = lv_event_get_target(e);
    lv_textarea_set_text(ta_sta_ssid, lv_label_get_text(lv_obj_get_child(b, 0)));
}
static void scan_cb(lv_event_t *e)
{
    (void)e;
    if (strcmp(g_net.wifi_mode, "sta") != 0) { ui_toast("SCAN", "switch to STA mode and apply first", C_WARN); return; }
    static char ssids[12][40];
    int n = net_scan(ssids, 12);
    lv_obj_clean(scan_list);
    if (n <= 0) { ui_label(scan_list, "no networks found", F_SM, C_MUTED); return; }
    for (int i = 0; i < n; i++) {
        lv_obj_t *b = ui_button(scan_list, ssids[i], 200, 32, C_INFO);
        lv_obj_add_event_cb(b, scan_pick, LV_EVENT_CLICKED, NULL);
    }
    ui_mark_dirty();
}
static void bright_cb(lv_event_t *e) { (void)e; g_cfg.brightness = (int)lv_slider_get_value(sl_bright); set_brightness(g_cfg.brightness); if (lv_event_get_code(e) == LV_EVENT_RELEASED) cfg_save(); }
static void vol_cb(lv_event_t *e) { (void)e; audio_set_volume((int)lv_slider_get_value(sl_vol)); if (lv_event_get_code(e) == LV_EVENT_RELEASED) audio_pattern("ok"); }
static void sw_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e); int on = lv_obj_has_state(o, LV_STATE_CHECKED);
    if (o == sw_take) { g_cfg.rear_takeover = on; ui_set_cam_pause_for_view(); }
    else if (o == sw_touch) g_cfg.mirror_touch = on;
    else if (o == sw_tone) g_cfg.radar_tone = on;
    else if (o == sw_click) g_cfg.ui_click = on;
    else if (o == sw_front) { g_cfg.front_cam = on; ui_set_cam_pause_for_view(); }
    else if (o == sw_fill) { g_cfg.mirror_fit = on; mirror_set_fill(on); }
    else if (o == sw_sens || o == sw_sens2) {
        /* two switches, three levels: off/off = factory, HIGH = 60 %, + LIGHTEST = 42 % of the factory thresholds */
        int hi = lv_obj_has_state(sw_sens, LV_STATE_CHECKED), mx = lv_obj_has_state(sw_sens2, LV_STATE_CHECKED);
        if (o == sw_sens2 && mx && !hi) { lv_obj_add_state(sw_sens, LV_STATE_CHECKED); hi = 1; }
        if (o == sw_sens && !hi && mx) { lv_obj_clear_state(sw_sens2, LV_STATE_CHECKED); mx = 0; }
        on = hi ? (mx ? 2 : 1) : 0;
        g_cfg.touch_hi_sens = on;
        int r = touch_set_sensitivity(on), tl = 0, ll = 0; touch_sensitivity_levels(&tl, &ll);
        char b[64]; snprintf(b, sizeof b, r == 0 ? "thresholds now %d / %d" : "controller refused the change (%d)", r == 0 ? tl : r, ll);
        ui_toast("TOUCH SENSITIVITY", b, r == 0 ? C_OK : C_ALERT);
    }
    cfg_save();
}
static void aout_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    g_cfg.audio_out = i; cfg_save(); audio_apply_route();
    for (int k = 0; k < 3; k++) { if (k == i) lv_obj_add_state(aout_btn[k], LV_STATE_CHECKED); else lv_obj_clear_state(aout_btn[k], LV_STATE_CHECKED); }
    audio_pattern("ok");
    ui_toast("AUDIO OUTPUT", i == 0 ? "auto: 3.5 mm line-out (speaker muted) on hub, else speaker" : i == 1 ? "speaker + 3.5 mm" : "3.5 mm line-out only (internal speaker muted)", C_INFO);
}
static uint32_t fmt_armed_ms = 0; static volatile int fmt_busy = 0; static char fmt_result[80] = "";
static void *fmt_thread(void *a) { (void)a; char m[80]; int r = sd_format(m, sizeof m); snprintf(fmt_result, sizeof fmt_result, "%s%s", r == 0 ? "" : "! ", m); fmt_busy = 0; return NULL; }
static void fmt_cb(lv_event_t *e)
{
    (void)e;
    if (fmt_busy) return;
    if (tick_ms() - fmt_armed_ms > 6000) { fmt_armed_ms = tick_ms(); ui_toast("FORMAT SD CARD", "erases everything on the card - tap again within 6 s to go ahead", C_WARN); return; }
    fmt_armed_ms = 0; fmt_busy = 1; ui_toast("FORMAT SD CARD", "formatting...", C_INFO);
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64 * 1024); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &at, fmt_thread, NULL);
}
static void restart_cb(lv_event_t *e) { (void)e; blog("ui: restart requested"); cfg_save(); exit(3); }
/* bring wifi down first: a plain 'reboot' hung the board once while bcmdhd/hostapd
 * were torn down by init's stop scripts; reboot -f skips init entirely. */
static void reboot_cb(lv_event_t *e) { (void)e; blog("ui: reboot requested"); cfg_save(); sys_safe_reboot(); }
static void beep_cb(lv_event_t *e) { (void)e; audio_pattern("notify"); }
static void cal_cb(lv_event_t *e) { (void)e; ui_calibrate_start(); }
static void calreset_cb(lv_event_t *e) { (void)e; g_cfg.tcal_valid = 0; cfg_save(); ui_toast("TOUCH", "default mapping restored", C_INFO); }

static lv_obj_t *ta(lv_obj_t *p, const char *label, const char *val, int pw)
{
    lv_obj_t *wrap = ui_flex_col(p, 300, 60, 2);
    ui_caption(wrap, label);
    lv_obj_t *t = lv_textarea_create(wrap);
    lv_obj_set_size(t, 300, 38);
    lv_textarea_set_one_line(t, 1);
    lv_textarea_set_text(t, val);
    lv_textarea_set_password_mode(t, pw);
    lv_obj_set_style_bg_color(t, C_BG2, 0); lv_obj_set_style_border_color(t, C_LINE2, 0);
    ui_text_color(t, C_FG); lv_obj_set_style_radius(t, 4, 0);
    lv_obj_set_style_pad_all(t, 8, 0);
    ui_keyboard_attach(t);
    return t;
}
static lv_obj_t *sw(lv_obj_t *p, const char *label, int on)
{
    lv_obj_t *row = ui_flex_row(p, 620, 36, 12);
    lv_obj_t *s = lv_switch_create(row);
    lv_obj_set_size(s, 54, 28);
    lv_obj_set_style_bg_color(s, C_LINE2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, C_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s, C_FG, LV_PART_KNOB);
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s, sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
    ui_label(row, label, F_SM, C_FG);
    return s;
}

/* ---------------- CAMERAS tab ----------------
 * Per camera: auto/manual white balance, RGB gains, brightness, contrast,
 * saturation, flips. Applied live to the conversion and saved to bimo.conf. */
typedef struct { lv_obj_t *sw_auto, *sl[6], *val[6], *sw_fh, *sw_fv, *lbl_auto; int idx; } campanel_t;
static campanel_t cpan[2];
static const char *CAM_SL_NAMES[6] = { "RED GAIN %", "GREEN GAIN %", "BLUE GAIN %", "BRIGHTNESS", "CONTRAST %", "SATURATION %" };
static const int CAM_SL_MIN[6] = { 25, 25, 25, -100, 50, 0 }, CAM_SL_MAX[6] = { 400, 400, 400, 100, 200, 200 };
static int *cam_field(cam_params_t *p, int i)
{
    switch (i) { case 0: return &p->gain_r; case 1: return &p->gain_g; case 2: return &p->gain_b; case 3: return &p->bright; case 4: return &p->contrast; default: return &p->sat; }
}
static void cam_apply(int idx) { cam_set_params(idx ? g_rear : g_front, &g_cfg.cam[idx]); }
static void cam_sl_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e); campanel_t *cp = (campanel_t *)lv_obj_get_user_data(o);
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    int v = (int)lv_slider_get_value(o);
    *cam_field(&g_cfg.cam[cp->idx], i) = v;
    ui_textf(cp->val[i], "%d", v);
    cam_apply(cp->idx);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) cfg_save();
}
static void cam_sw_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e); campanel_t *cp = (campanel_t *)lv_obj_get_user_data(o);
    int on = lv_obj_has_state(o, LV_STATE_CHECKED);
    cam_params_t *p = &g_cfg.cam[cp->idx];
    if (o == cp->sw_auto) {
        if (!on) {   /* going manual: start from the gains auto had settled on */
            int r, g, b; cam_get_auto_gains(cp->idx ? g_rear : g_front, &r, &g, &b);
            p->gain_r = r; p->gain_g = g; p->gain_b = b;
            for (int i = 0; i < 3; i++) { lv_slider_set_value(cp->sl[i], *cam_field(p, i), LV_ANIM_OFF); ui_textf(cp->val[i], "%d", *cam_field(p, i)); }
        }
        p->wb_auto = on;
    } else if (o == cp->sw_fh) p->flip_h = on;
    else if (o == cp->sw_fv) p->flip_v = on;
    cam_apply(cp->idx); cfg_save();
}
static void cam_reset_cb(lv_event_t *e)
{
    campanel_t *cp = (campanel_t *)lv_event_get_user_data(e);
    cam_params_default(&g_cfg.cam[cp->idx]);
    cam_params_t *p = &g_cfg.cam[cp->idx];
    lv_obj_add_state(cp->sw_auto, LV_STATE_CHECKED); lv_obj_clear_state(cp->sw_fh, LV_STATE_CHECKED); lv_obj_clear_state(cp->sw_fv, LV_STATE_CHECKED);
    for (int i = 0; i < 6; i++) { lv_slider_set_value(cp->sl[i], *cam_field(p, i), LV_ANIM_OFF); ui_textf(cp->val[i], "%d", *cam_field(p, i)); }
    cam_apply(cp->idx); cfg_save();
}
static lv_obj_t *cam_switch(lv_obj_t *parent, const char *label, int on, campanel_t *cp)
{
    lv_obj_t *row = ui_flex_row(parent, 300, 32, 10);
    lv_obj_t *s = lv_switch_create(row);
    lv_obj_set_size(s, 50, 26);
    lv_obj_set_style_bg_color(s, C_LINE2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, C_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(s, C_FG, LV_PART_KNOB);
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
    lv_obj_set_user_data(s, cp);
    lv_obj_add_event_cb(s, cam_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
    ui_label(row, label, F_SM, C_FG);
    return s;
}
static void build_cam_page(lv_obj_t *p)
{
    for (int idx = 0; idx < 2; idx++) {
        campanel_t *cp = &cpan[idx]; cp->idx = idx;
        cam_params_t *prm = &g_cfg.cam[idx];
        lv_obj_t *col = ui_flex_col(p, 690, CONTENT_H - 80, 6);
        lv_obj_set_pos(col, idx * 710, 0);
        lv_obj_t *hdr = ui_flex_row(col, 690, 32, 12);
        lv_obj_t *t = ui_label(hdr, idx ? "REAR  ·  AV IN" : "FRONT  ·  GC2083", F_MD, C_FG); lv_obj_set_style_text_letter_space(t, 2, 0);
        lv_obj_t *rb = ui_button(hdr, "RESET", 80, 28, C_INFO);
        lv_obj_add_event_cb(rb, cam_reset_cb, LV_EVENT_CLICKED, cp);
        cp->lbl_auto = ui_label(hdr, "", F_XS, C_MUTED);
        lv_obj_t *swrow = ui_flex_row(col, 690, 34, 20);
        cp->sw_auto = cam_switch(swrow, "Auto white balance", prm->wb_auto, cp);
        cp->sw_fh = cam_switch(swrow, "Flip H", prm->flip_h, cp);
        lv_obj_set_width(lv_obj_get_parent(cp->sw_fh), 140);
        cp->sw_fv = cam_switch(swrow, "Flip V", prm->flip_v, cp);
        lv_obj_set_width(lv_obj_get_parent(cp->sw_fv), 140);
        for (int i = 0; i < 6; i++) {
            lv_obj_t *row = ui_flex_col(col, 690, 44, 2);
            lv_obj_t *lr = ui_flex_row(row, 690, 18, 8);
            ui_caption(lr, CAM_SL_NAMES[i]);
            cp->val[i] = ui_label(lr, "", F_XS, C_FG2);
            ui_textf(cp->val[i], "%d", *cam_field(prm, i));
            lv_obj_t *sl = lv_slider_create(row);
            lv_obj_set_size(sl, 660, 10);
            lv_slider_set_range(sl, CAM_SL_MIN[i], CAM_SL_MAX[i]);
            lv_slider_set_value(sl, *cam_field(prm, i), LV_ANIM_OFF);
            lv_obj_set_style_bg_color(sl, C_LINE, LV_PART_MAIN);
            lv_obj_set_style_bg_color(sl, i == 0 ? C_ALERT : i == 1 ? C_OK : i == 2 ? C_INFO : C_ACCENT, LV_PART_INDICATOR);
            lv_obj_set_style_bg_color(sl, C_FG, LV_PART_KNOB);
            lv_obj_set_style_pad_all(sl, 6, LV_PART_KNOB);
            lv_obj_set_user_data(sl, cp);
            lv_obj_add_event_cb(sl, cam_sl_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
            lv_obj_add_event_cb(sl, cam_sl_cb, LV_EVENT_RELEASED, (void *)(intptr_t)i);
            cp->sl[i] = sl;
        }
        ui_label(col, "Gains apply only in manual mode; turning auto off starts from the gains auto settled on.", F_XS, C_MUTED);
    }
}

void view_system_build(lv_obj_t *c)
{
    lv_obj_t *tb = ui_flex_row(c, CONTENT_W, 40, 8);
    static const char *tn[4] = { "NETWORK", "DISPLAY & BEHAVIOUR", "CAMERAS", "ABOUT & LOG" };
    for (int i = 0; i < 4; i++) {
        tabs[i] = ui_toggle(tb, tn[i], 200, 36, C_ACCENT);
        lv_obj_add_event_cb(tabs[i], tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        pages[i] = ui_panel(c, CONTENT_W, CONTENT_H - 48);
        lv_obj_set_pos(pages[i], 0, 48);
        lv_obj_add_flag(pages[i], LV_OBJ_FLAG_HIDDEN);
    }
    /* ---- NETWORK ---- */
    lv_obj_t *p = pages[0];
    lv_obj_t *colL = ui_flex_col(p, 680, CONTENT_H - 80, 10); lv_obj_set_pos(colL, 0, 0);
    ui_caption(colL, "WIFI MODE");
    lv_obj_t *mrow = ui_flex_row(colL, 600, 44, 8);
    static const char *mn[3] = { "ACCESS POINT", "JOIN NETWORK", "OFF" };
    for (int i = 0; i < 3; i++) { mode_btn[i] = ui_toggle(mrow, mn[i], 160, 40, C_ACCENT); lv_obj_add_event_cb(mode_btn[i], mode_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i); }
    ui_caption(colL, "ACCESS POINT  (phones / Pi / deck join this network)");
    lv_obj_t *r1 = ui_flex_row(colL, 660, 64, 16);
    ta_ap_ssid = ta(r1, "SSID", g_cfg.ap_ssid, 0);
    ta_ap_pass = ta(r1, "PASSWORD  (8+ chars, blank = open)", g_cfg.ap_pass, 1);
    ui_caption(colL, "JOIN NETWORK  (display joins the deck's hotspot / home wifi)");
    lv_obj_t *r2 = ui_flex_row(colL, 660, 64, 16);
    ta_sta_ssid = ta(r2, "SSID", g_cfg.sta_ssid, 0);
    ta_sta_pass = ta(r2, "PASSWORD", g_cfg.sta_pass, 1);
    lv_obj_t *r3 = ui_flex_row(colL, 660, 44, 10);
    lv_obj_add_event_cb(ui_button(r3, "SCAN", 100, 40, C_INFO), scan_cb, LV_EVENT_CLICKED, NULL);
    scan_list = ui_flex_row(r3, 540, 40, 6); lv_obj_add_flag(scan_list, LV_OBJ_FLAG_SCROLLABLE);
    ui_caption(colL, "USB-C");
    sw_usb = sw(colL, "USB tether (CDC-NCM network to a Linux host, next to adb)", g_cfg.usb_tether);
    lv_obj_remove_event_cb(sw_usb, sw_cb);
    lv_obj_t *r4 = ui_flex_row(colL, 660, 50, 10);
    lv_obj_add_event_cb(ui_button(r4, "APPLY NETWORK", 180, 44, C_OK), apply_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *colR = ui_panel(p, CONTENT_W - 720, 240); lv_obj_set_pos(colR, 700, 0);
    lv_obj_set_flex_flow(colR, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(colR, 4, 0);
    ui_caption(colR, "STATUS");
    lbl_net_phase = ui_label(colR, "", F_SM, C_FG2);
    ui_kv(colR, "WIFI IP", &kv_ip);
    ui_kv(colR, "WIFI MAC", &kv_mac);
    ui_kv(colR, "JOINED AP", &kv_bssid);
    ui_kv(colR, "USB IP", &kv_usb);
    ui_label(colR, "mirror :5833   hub :5834   beacon udp :5832", F_XS, C_MUTED);

    /* ---- DISPLAY & BEHAVIOUR ---- */
    p = pages[1];
    lv_obj_t *d1 = ui_flex_col(p, 600, CONTENT_H - 80, 14); lv_obj_set_pos(d1, 0, 0);
    ui_caption(d1, "BRIGHTNESS");
    sl_bright = lv_slider_create(d1); lv_obj_set_size(sl_bright, 500, 12);
    lv_slider_set_range(sl_bright, 10, 255); lv_slider_set_value(sl_bright, g_cfg.brightness, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl_bright, C_LINE, LV_PART_MAIN); lv_obj_set_style_bg_color(sl_bright, C_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl_bright, C_FG, LV_PART_KNOB);
    lv_obj_add_event_cb(sl_bright, bright_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl_bright, bright_cb, LV_EVENT_RELEASED, NULL);
    ui_caption(d1, "SPEAKER VOLUME");
    lv_obj_t *vr = ui_flex_row(d1, 600, 40, 12);
    sl_vol = lv_slider_create(vr); lv_obj_set_size(sl_vol, 500, 12);
    lv_slider_set_range(sl_vol, 0, 100); lv_slider_set_value(sl_vol, 79, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl_vol, C_LINE, LV_PART_MAIN); lv_obj_set_style_bg_color(sl_vol, C_INFO, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl_vol, C_FG, LV_PART_KNOB);
    lv_obj_add_event_cb(sl_vol, vol_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl_vol, vol_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(ui_button(vr, "TEST", 70, 32, C_INFO), beep_cb, LV_EVENT_CLICKED, NULL);
    ui_caption(d1, "BEHAVIOUR");
    sw_take = sw(d1, "Rear camera auto-takeover when an AV signal appears", g_cfg.rear_takeover);
    sw_touch = sw(d1, "Forward touches to the mirrored device", g_cfg.mirror_touch);
    sw_fill = sw(d1, "Mirror: fill the screen (crop) instead of fit (letterbox)", g_cfg.mirror_fit);
    sw_tone = sw(d1, "Audible radar alerts", g_cfg.radar_tone);
    sw_front = sw(d1, "Front camera (off: it never starts, not even in CAMS)", g_cfg.front_cam);
    sw_click = sw(d1, "Tick sound when a rail button or HOME tile is selected", g_cfg.ui_click);
    ui_caption(d1, "AUDIO OUTPUT  (BIMO's voice, phone media, alerts)");
    lv_obj_t *arow = ui_flex_row(d1, 620, 40, 8);
    static const char *an[3] = { "AUTO", "SPEAKER", "CAR 3.5 mm" };
    for (int i = 0; i < 3; i++) {
        aout_btn[i] = ui_toggle(arow, an[i], 180, 40, C_ACCENT);
        if (g_cfg.audio_out == i) lv_obj_add_state(aout_btn[i], LV_STATE_CHECKED);
        lv_obj_add_event_cb(aout_btn[i], aout_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *d2 = ui_flex_col(p, 700, 360, 10); lv_obj_set_pos(d2, 700, 0);
    ui_caption(d2, "TOUCH");
    sw_sens = sw(d2, "High touch sensitivity (lower GT911 thresholds)", g_cfg.touch_hi_sens >= 1);
    sw_sens2 = sw(d2, "Lightest touch (a brush of the finger registers)", g_cfg.touch_hi_sens >= 2);
    lv_obj_add_event_cb(ui_button(d2, "CALIBRATE TOUCH", 220, 44, C_ACCENT), cal_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_button(d2, "RESET TOUCH MAP", 220, 36, C_INFO), calreset_cb, LV_EVENT_CLICKED, NULL);
    ui_caption(d2, "POWER");
    lv_obj_add_event_cb(ui_button(d2, "RESTART BIMO APP", 220, 44, C_WARN), restart_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_button(d2, "REBOOT BOARD", 220, 44, C_ALERT), reboot_cb, LV_EVENT_CLICKED, NULL);

    /* ---- CAMERAS ---- */
    build_cam_page(pages[2]);

    /* ---- ABOUT & LOG ---- */
    p = pages[3];
    lv_obj_t *a1 = ui_flex_col(p, 420, CONTENT_H - 80, 4); lv_obj_set_pos(a1, 0, 0);
    ui_caption(a1, "BIMO COMMAND OS");
    ui_kv(a1, "VERSION", &kv_ver); ui_text(kv_ver, BIMO_VERSION);
    ui_kv(a1, "BUILD", &kv_build); ui_text(kv_build, __DATE__ " " __TIME__);
    ui_kv(a1, "UPTIME", &kv_up);
    ui_kv(a1, "MEMORY", &kv_mem);
    ui_kv(a1, "CPU", &kv_cpu);
    ui_kv(a1, "TOUCH  (tap anywhere)", &kv_touch);
    ui_kv(a1, "SD CARD", &kv_sd);
    lv_obj_add_event_cb(ui_button(a1, "FORMAT SD CARD (ERASES IT)", 300, 36, C_ALERT), fmt_cb, LV_EVENT_CLICKED, NULL);
    ui_label(a1, "Allwinner V833 · Cortex-A7 · 256 MB · AP6334 wifi\n1600x720 MIPI · GT911 touch · gc2083 + tp9950 cameras\nLVGL 9.2 · static glibc · G2D rotate", F_XS, C_MUTED);
    lv_obj_t *cw = lv_obj_create(a1); lv_obj_set_size(cw, 400, 120);
    lv_obj_set_style_bg_opa(cw, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(cw, 0, 0); lv_obj_set_style_pad_all(cw, 0, 0);
    chart = lv_chart_create(cw);
    lv_obj_set_size(chart, 400, 110);
    lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(chart, 60);
    lv_chart_set_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_chart_set_update_mode(chart, LV_CHART_UPDATE_MODE_SHIFT);
    lv_chart_set_div_line_count(chart, 3, 0);
    lv_obj_set_style_bg_color(chart, C_BG2, 0); lv_obj_set_style_border_color(chart, C_LINE, 0);
    lv_obj_set_style_line_color(chart, C_LINE, 0);
    lv_obj_set_style_size(chart, 0, 0, LV_PART_INDICATOR);
    ser_cpu = lv_chart_add_series(chart, C_ACCENT, LV_CHART_AXIS_PRIMARY_Y);
    lv_obj_t *a2 = ui_panel(p, CONTENT_W - 460, CONTENT_H - 80); lv_obj_set_pos(a2, 440, 0);
    lv_obj_set_style_pad_all(a2, 10, 0);
    lv_obj_t *lc = ui_caption(a2, "INTERNAL LOG  (newest first)"); lv_obj_align(lc, LV_ALIGN_TOP_LEFT, 0, 0);
    log_lbl = ui_label(a2, "", F_XS, C_FG2);
    lv_obj_set_width(log_lbl, lv_pct(100));
    lv_obj_align(log_lbl, LV_ALIGN_TOP_LEFT, 0, 20);
    lv_label_set_long_mode(log_lbl, LV_LABEL_LONG_CLIP);
    select_tab(0);
}

void view_system_tick(void) { }

void view_system_slow(void)
{
    int m = !strcmp(g_cfg.wifi_mode, "ap") ? 0 : !strcmp(g_cfg.wifi_mode, "sta") ? 1 : 2;
    static int inited = 0;
    if (!inited) { inited = 1; for (int i = 0; i < 3; i++) { if (i == m) lv_obj_add_state(mode_btn[i], LV_STATE_CHECKED); } if (g_cfg.usb_tether) lv_obj_add_state(sw_usb, LV_STATE_CHECKED); }
    ui_text(lbl_net_phase, g_net.phase);
    for (int i = 0; i < 2; i++) { int r, g, b; cam_get_auto_gains(i ? g_rear : g_front, &r, &g, &b);
        ui_textf(cpan[i].lbl_auto, g_cfg.cam[i].wb_auto ? "auto gains  R %d  G %d  B %d" : "manual", r, g, b); }
    ui_text(kv_ip, g_net.wifi_ip[0] ? g_net.wifi_ip : "-");
    ui_text(kv_mac, g_net.wifi_mac[0] ? g_net.wifi_mac : "-");
    if (g_net.sta_connected) ui_textf(kv_bssid, "%s  %d MHz  %d dBm", g_net.wifi_bssid, g_net.wifi_freq, g_net.wifi_rssi); else ui_text(kv_bssid, g_cfg.sta_bssid[0] ? g_cfg.sta_bssid : "-");
    ui_textf(kv_usb, "%s%s", g_net.usb_ip[0] ? g_net.usb_ip : "-", g_net.usb_link ? "  (host attached)" : "");
    char b[48];
    ui_text(kv_up, fmt_uptime(g_sys.uptime_s, b, sizeof b));
    ui_textf(kv_mem, "%d / %d MB", g_sys.mem_used_mb, g_sys.mem_total_mb);
    ui_textf(kv_cpu, "%d%%  ·  %d\xC2\xB0" "C", g_sys.cpu_pct, g_sys.temp_c);
    lv_chart_set_next_value(chart, ser_cpu, g_sys.cpu_pct);
    if (fmt_result[0]) { ui_toast("SD CARD", fmt_result + (fmt_result[0] == '!' ? 2 : 0), fmt_result[0] == '!' ? C_ALERT : C_OK); fmt_result[0] = 0; }
    { sd_status_t sd; sd_status(&sd);
      if (sd.mounted) ui_textf(kv_sd, "%s  %u MB free / %u MB  ·  %u snapshots", sd.fstype, sd.free_mb, sd.total_mb, sd.snapshots);
      else ui_text(kv_sd, sd.present ? sd.last_error : "none"); }
    { int tp, tx, ty, td; touch_stats(&tp, &tx, &ty, &td);
      ui_textf(kv_touch, "%d presses  ·  last %d,%d%s", tp, tx, ty, td ? "  (down)" : "");
      ui_text_color(kv_touch, tp ? C_OK : C_WARN); }
    if (blog_gen() != log_seen && cur_tab == 3) {
        log_seen = blog_gen();
        static char buf[24 * 170]; int o = 0; int n = blog_count(); if (n > 24) n = 24;
        for (int i = 0; i < n && o < (int)sizeof buf - 170; i++) o += snprintf(buf + o, sizeof buf - (size_t)o, "%s\n", blog_line(i));
        ui_text(log_lbl, buf);
    }
}
