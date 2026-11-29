/* ui.c - BIMO Command OS shell: theme helpers, top status bar, nav rail,
 * view switching, toasts, radar alert banner, on-screen keyboard. */
#include "ui_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <time.h>

sysinfo_t    g_sys;
net_status_t g_net;
lv_obj_t    *g_views[V_COUNT];

static lv_obj_t *topbar, *rail, *content;
/* The rail: five large targets, the views wanted while driving. BIMO, DECK PC, STUDIO and SYSTEM open from the HOME tiles.
 * MIRROR left the rail in 1.5.0 (DISPATCH took its place): mirroring is started on the cyberdeck, and the view opens by
 * itself when a screen starts arriving (view_mirror_slow), from HOME's MIRROR tile, or on a hub "view" message. */
static const struct { int view; const char *name; } RAIL[] = { { V_DECK, "HOME" }, { V_GPS, "MAP" }, { V_DISPATCH, "DISPATCH" }, { V_CAMS, "CAMS" }, { V_RADAR, "RADAR" } };
#define RAIL_N ((int)(sizeof RAIL / sizeof RAIL[0]))
static lv_obj_t *rail_btn[sizeof RAIL / sizeof RAIL[0]];
static lv_obj_t *lbl_clock, *lbl_temp;
static lv_obj_t *chip_wifi, *chip_usb, *chip_mirror, *chip_nodes, *chip_radar;
static lv_obj_t *toast, *toast_title, *toast_msg;
static lv_obj_t *banner, *ban_band, *ban_freq, *ban_dir, *ban_bars[9], *ban_text, *ban_mute;
static lv_obj_t *kb;
static int cur_view = -1;
static int fullscreen = 0;
static uint32_t toast_until = 0;
static uint32_t radar_gen_seen = 0, radar_last_tone = 0;
extern volatile int g_dirty;      /* main.c: frame needed */

static const view_def_t VIEWS[V_COUNT] = {
    { "DECK",   LV_SYMBOL_HOME,     view_deck_build,       view_deck_tick,   view_deck_slow,   view_deck_shown },
    { "MIRROR", LV_SYMBOL_IMAGE,    view_mirror_build,     view_mirror_tick, view_mirror_slow,             view_mirror_shown },
    { "CAMS",   LV_SYMBOL_VIDEO,    view_cams_build,       view_cams_tick,   NULL,             view_cams_shown },
    { "RADAR",  LV_SYMBOL_WARNING,  view_radar_build,      view_radar_tick,  view_radar_slow,  NULL },
    { "GPS",    LV_SYMBOL_GPS,      view_gps_build,        view_gps_tick,    view_gps_slow,    view_gps_shown },
    { "BIMO",   LV_SYMBOL_EYE_OPEN, view_hub_build_bimo,   view_hub_tick,    NULL,             NULL },
    { "DECK PC",LV_SYMBOL_KEYBOARD, view_hub_build_deck,   view_hub_tick,    NULL,             NULL },
    { "STUDIO", LV_SYMBOL_AUDIO,    view_hub_build_studio, view_hub_tick,    NULL,             NULL },
    { "SYSTEM", LV_SYMBOL_SETTINGS, view_system_build,     view_system_tick, view_system_slow, NULL },
    { "DISPATCH", LV_SYMBOL_LIST,   view_dispatch_build,   view_dispatch_tick, NULL,           NULL },
};

/* ---------------- helpers ---------------- */
/* flush_cb in main.c sets g_dirty = 1 once LVGL actually renders into g_rbuf;
 * setting it early before refr_timer runs would flip an un-rendered buffer. */
void ui_mark_dirty(void) { (void)0; }

/* Setters that do nothing when the value is already there. LVGL invalidates (and so redraws, and the whole screen is
 * then rotated and flipped) on every lv_label_set_text / style set, changed or not; the views refresh their labels on
 * timers and on every hub message, mostly with the text they already show. */
void ui_text(lv_obj_t *label, const char *txt)
{
    const char *old = lv_label_get_text(label);
    if (txt && old && old != txt && !strcmp(old, txt)) return;
    lv_label_set_text(label, txt);
}
void ui_textf(lv_obj_t *label, const char *fmt, ...)
{
    char b[512];
    va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (n >= (int)sizeof b) b[sizeof b - 1] = 0;
    ui_text(label, b);
}
static int local_color_is(lv_obj_t *o, lv_style_prop_t prop, lv_color_t c)
{
    lv_style_value_t v;
    return lv_obj_get_local_style_prop(o, prop, &v, 0) == LV_STYLE_RES_FOUND && lv_color_eq(v.color, c);
}
void ui_text_color(lv_obj_t *o, lv_color_t c)   { if (!local_color_is(o, LV_STYLE_TEXT_COLOR, c)) lv_obj_set_style_text_color(o, c, 0); }
void ui_border_color(lv_obj_t *o, lv_color_t c) { if (!local_color_is(o, LV_STYLE_BORDER_COLOR, c)) lv_obj_set_style_border_color(o, c, 0); }
void ui_bg_color(lv_obj_t *o, lv_color_t c)     { if (!local_color_is(o, LV_STYLE_BG_COLOR, c)) lv_obj_set_style_bg_color(o, c, 0); }

static void plain(lv_obj_t *o)
{
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}
lv_obj_t *ui_panel(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, w, h);
    lv_obj_set_style_bg_color(p, C_PANEL, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, C_LINE, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_radius(p, 6, 0);
    lv_obj_set_style_pad_all(p, 14, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}
lv_obj_t *ui_flex_col(lv_obj_t *parent, int w, int h, int gap)
{
    lv_obj_t *o = lv_obj_create(parent); plain(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(o, gap, 0);
    return o;
}
lv_obj_t *ui_flex_row(lv_obj_t *parent, int w, int h, int gap)
{
    lv_obj_t *o = lv_obj_create(parent); plain(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(o, gap, 0);
    return o;
}
lv_obj_t *ui_label(lv_obj_t *p, const char *txt, const lv_font_t *f, lv_color_t col)
{
    lv_obj_t *l = lv_label_create(p);
    ui_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    ui_text_color(l, col);
    return l;
}
lv_obj_t *ui_caption(lv_obj_t *p, const char *txt)
{
    lv_obj_t *l = ui_label(p, txt, F_XS, C_MUTED);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}
static void btn_style(lv_obj_t *b, lv_color_t accent)
{
    lv_obj_set_style_radius(b, 4, 0);
    lv_obj_set_style_bg_color(b, C_PANEL2, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, C_LINE2, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, accent, LV_STATE_CHECKED);
    lv_obj_set_style_border_color(b, accent, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(b, C_INK, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(b, C_INK, LV_STATE_PRESSED);
    ui_text_color(b, C_FG);
    lv_obj_set_style_pad_all(b, 0, 0);
}
lv_obj_t *ui_button(lv_obj_t *p, const char *txt, int w, int h, lv_color_t accent)
{
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_size(b, w, h);
    btn_style(b, accent);
    lv_obj_t *l = lv_label_create(b);
    ui_text(l, txt);
    lv_obj_set_style_text_font(l, F_SM, 0);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_center(l);
    return b;
}
/* a drive target: a button that reacts to touch-down. Pressed, it keeps its own colours (lighter panel, accent border)
 * so the coloured icon and the status lines stay readable under the finger. */
lv_obj_t *ui_target(lv_obj_t *p, int x, int y, int w, int h, const char *name, lv_color_t accent, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = ui_button(p, name, w, h, accent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_bg_color(b, C_PANEL, 0);
    lv_obj_set_style_bg_color(b, C_LINE2, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, accent, LV_STATE_PRESSED); lv_obj_set_style_border_width(b, 3, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(b, C_FG, LV_STATE_PRESSED);
    lv_obj_add_event_cb(b, cb, LV_EVENT_PRESSED, ud);
    return b;
}
lv_obj_t *ui_toggle(lv_obj_t *p, const char *txt, int w, int h, lv_color_t accent)
{
    lv_obj_t *b = ui_button(p, txt, w, h, accent);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CHECKABLE);
    return b;
}
lv_obj_t *ui_pill(lv_obj_t *p, const char *txt, lv_color_t col)
{
    lv_obj_t *l = ui_label(p, txt, F_XS, col);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_set_style_pad_hor(l, 8, 0);
    lv_obj_set_style_pad_ver(l, 3, 0);
    lv_obj_set_style_radius(l, 3, 0);
    lv_obj_set_style_border_width(l, 1, 0);
    lv_obj_set_style_border_color(l, col, 0);
    lv_obj_set_style_border_opa(l, LV_OPA_60, 0);
    lv_obj_set_style_bg_color(l, col, 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_10, 0);
    return l;
}
void ui_set_pill(lv_obj_t *pill, const char *txt, lv_color_t col)
{
    ui_text(pill, txt);
    ui_text_color(pill, col);
    ui_border_color(pill, col);
    ui_bg_color(pill, col);
}
lv_obj_t *ui_meter(lv_obj_t *p, const char *name, lv_color_t col, lv_obj_t **bar, lv_obj_t **val)
{
    lv_obj_t *wrap = lv_obj_create(p); plain(wrap);
    lv_obj_set_width(wrap, lv_pct(100)); lv_obj_set_height(wrap, 38);
    lv_obj_t *nm = ui_caption(wrap, name);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 0, 0);
    *val = ui_label(wrap, "-", F_SM, C_FG);
    lv_obj_align(*val, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_t *b = lv_bar_create(wrap);
    lv_obj_set_size(b, lv_pct(100), 6);
    lv_obj_align(b, LV_ALIGN_BOTTOM_LEFT, 0, -4);
    lv_obj_set_style_bg_color(b, C_LINE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, col, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
    lv_bar_set_value(b, 0, LV_ANIM_OFF);
    *bar = b;
    return wrap;
}
lv_obj_t *ui_kv(lv_obj_t *p, const char *k, lv_obj_t **v_out)
{
    lv_obj_t *row = lv_obj_create(p); plain(row);
    lv_obj_set_width(row, lv_pct(100)); lv_obj_set_height(row, 22);
    lv_obj_t *kl = ui_caption(row, k); lv_obj_align(kl, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *vl = ui_label(row, "-", F_SM, C_FG); lv_obj_align(vl, LV_ALIGN_RIGHT_MID, 0, 0);
    if (v_out) *v_out = vl;
    return row;
}
lv_obj_t *ui_divider(lv_obj_t *p)
{
    lv_obj_t *d = lv_obj_create(p); plain(d);
    lv_obj_set_size(d, lv_pct(100), 1);
    lv_obj_set_style_bg_color(d, C_LINE, 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    return d;
}
lv_color_t color_by_name(const char *n, lv_color_t def)
{
    if (!n || !n[0]) return def;
    if (!strcmp(n, "ok")) return C_OK;
    if (!strcmp(n, "warn")) return C_WARN;
    if (!strcmp(n, "alert")) return C_ALERT;
    if (!strcmp(n, "info")) return C_INFO;
    if (!strcmp(n, "accent")) return C_ACCENT;
    return def;
}
const char *fmt_uptime(uint32_t s, char *b, int n)
{
    if (s >= 86400) snprintf(b, (size_t)n, "%ud %02uh %02um", s / 86400, (s / 3600) % 24, (s / 60) % 60);
    else snprintf(b, (size_t)n, "%02u:%02u:%02u", s / 3600, (s / 60) % 60, s % 60);
    return b;
}
const char *fmt_age(uint32_t ms, char *b, int n)
{
    if (ms < 2000) snprintf(b, (size_t)n, "now");
    else if (ms < 60000) snprintf(b, (size_t)n, "%us", ms / 1000);
    else if (ms < 3600000) snprintf(b, (size_t)n, "%um", ms / 60000);
    else snprintf(b, (size_t)n, "%uh", ms / 3600000);
    return b;
}
int cam_has_signal(cam_t *c) { return cam_live(c) && cam_signal(c) && cam_luma_ok(c); }

/* nearest-neighbour fit (letterbox) of src into dst */
void cam_blit_fit(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh)
{
    int ow, oh;
    if ((long)sw * dh > (long)sh * dw) { ow = dw; oh = (int)((long)sh * dw / sw); }
    else { oh = dh; ow = (int)((long)sw * dh / sh); }
    if (ow < 1) ow = 1; if (oh < 1) oh = 1;
    int x0 = (dw - ow) / 2, y0 = (dh - oh) / 2;
    for (int y = 0; y < dh; y++) {
        uint32_t *drow = dst + (size_t)y * dw;
        if (y < y0 || y >= y0 + oh) { for (int x = 0; x < dw; x++) drow[x] = 0xff000000u; continue; }
        int sy = (int)((long)(y - y0) * sh / oh); if (sy >= sh) sy = sh - 1;
        const uint32_t *srow = src + (size_t)sy * sw;
        for (int x = 0; x < x0; x++) drow[x] = 0xff000000u;
        for (int x = 0; x < ow; x++) { int sx = (int)((long)x * sw / ow); if (sx >= sw) sx = sw - 1; drow[x0 + x] = srow[sx]; }
        for (int x = x0 + ow; x < dw; x++) drow[x] = 0xff000000u;
    }
}

/* ---------------- toast ---------------- */
void ui_toast(const char *title, const char *msg, lv_color_t col)
{
    ui_text(toast_title, title);
    ui_text(toast_msg, msg);
    ui_text_color(toast_title, col);
    lv_obj_set_style_border_color(toast, col, 0);
    lv_obj_clear_flag(toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast);
    toast_until = tick_ms() + 4500;
    ui_mark_dirty();
}

/* ---------------- radar banner ---------------- */
static void banner_mute_cb(lv_event_t *e) { (void)e; radar_t r; hub_radar(&r); hub_radar_mute(!r.muted); }
static void banner_click_cb(lv_event_t *e) { (void)e; ui_show_view(V_RADAR); }
static void build_banner(lv_obj_t *scr)
{
    banner = lv_obj_create(scr);
    lv_obj_set_size(banner, UI_W, 64);
    lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(banner, lv_color_hex(0x3a0d0d), 0);
    lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(banner, 0, 0);
    lv_obj_set_style_border_side(banner, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(banner, C_ALERT, 0);
    lv_obj_set_style_border_width(banner, 2, 0);
    lv_obj_set_style_radius(banner, 0, 0);
    lv_obj_set_style_pad_all(banner, 0, 0);
    lv_obj_clear_flag(banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(banner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(banner, banner_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *tag = ui_label(banner, "RADAR", F_SM, C_ALERT);
    lv_obj_set_style_text_letter_space(tag, 3, 0);
    lv_obj_align(tag, LV_ALIGN_LEFT_MID, 24, -14);
    ban_band = ui_label(banner, "Ka", F_XL, C_FG);
    lv_obj_align(ban_band, LV_ALIGN_LEFT_MID, 24, 8);
    ban_freq = ui_label(banner, "34.700 GHz", F_LG, C_FG2);
    lv_obj_align(ban_freq, LV_ALIGN_LEFT_MID, 150, 0);
    ban_dir = ui_label(banner, "FRONT", F_LG, C_ACCENT);
    lv_obj_align(ban_dir, LV_ALIGN_LEFT_MID, 400, 0);
    lv_obj_t *bars = ui_flex_row(banner, 9 * 26, 30, 6);
    lv_obj_align(bars, LV_ALIGN_LEFT_MID, 560, 0);
    for (int i = 0; i < 9; i++) {
        ban_bars[i] = lv_obj_create(bars); plain(ban_bars[i]);
        lv_obj_set_size(ban_bars[i], 20, 10 + i * 2);
        lv_obj_set_style_bg_color(ban_bars[i], C_ALERT, 0);
        lv_obj_set_style_bg_opa(ban_bars[i], LV_OPA_30, 0);
        lv_obj_set_style_radius(ban_bars[i], 1, 0);
    }
    ban_text = ui_label(banner, "", F_SM, C_FG2);
    lv_obj_align(ban_text, LV_ALIGN_LEFT_MID, 830, 0);
    ban_mute = ui_toggle(banner, "MUTE", 120, 40, C_ALERT);
    lv_obj_align(ban_mute, LV_ALIGN_RIGHT_MID, -24, 0);
    lv_obj_add_event_cb(ban_mute, banner_mute_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(banner, LV_OBJ_FLAG_HIDDEN);
}
static void chip_set(lv_obj_t *chip, const char *txt, lv_color_t col);

static void banner_update(void)
{
    radar_t r; hub_radar(&r);
    /* Radar reports in the dedicated RADAR sections (DECK + RADAR view) and on the GPS sidebar;
     * keep the full-screen top banner hidden so it does not cover other views. */
    if (!lv_obj_has_flag(banner, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(banner, LV_OBJ_FLAG_HIDDEN);
        ui_mark_dirty();
    }
    if (r.alert) {
        /* tone: on new alert, then every 4 s while strong */
        uint32_t now = tick_ms();
        if (g_cfg.radar_tone && !r.muted && (r.gen != radar_gen_seen || (r.str >= 7 && now - radar_last_tone > 4000))) {
            if (r.gen != radar_gen_seen || now - radar_last_tone > 1500) {
                audio_pattern(!strcasecmp(r.band, "Laser") ? "laser" : !strcasecmp(r.band, "Ka") ? "radar_ka" : "radar_k");
                radar_last_tone = now;
            }
        }
        if (r.gen != radar_gen_seen && chip_radar) {
            char b[48];
            if (!strcasecmp(r.band, "Laser")) snprintf(b, sizeof b, "LASER  %s", r.dir);
            else snprintf(b, sizeof b, "%s %.3fG", r.band, r.freq);
            chip_set(chip_radar, b, C_ALERT);
            ui_mark_dirty();
        }
        radar_gen_seen = r.gen;
    } else if (r.gen != radar_gen_seen) {
        radar_gen_seen = r.gen;
        ui_mark_dirty();
    }
}
void ui_radar_test(void)
{
    /* local simulation through the same path the radar agent uses */
    extern void hub_inject_test_radar(void);
    hub_inject_test_radar();
}

/* ---------------- touch calibration ----------------
 * Five targets; raw GT911 coordinates are least-squares fitted to an affine
 * map (handles swap, flips, scale and offset). Saved as tcal= in bimo.conf. */
static lv_obj_t *cal_scr, *cal_h, *cal_v, *cal_ring, *cal_txt, *cal_sub;
static int cal_active = 0, cal_step = 0, cal_was_down = 0;
static uint32_t cal_t0 = 0, cal_done_at = 0;
static float cal_raw[5][2];
static const int CAL_PTS[5][2] = { {100, 100}, {1500, 100}, {1500, 620}, {100, 620}, {800, 360} };

int ui_calibrating(void) { return cal_active; }

static void cal_place(int i)
{
    int x = CAL_PTS[i][0], y = CAL_PTS[i][1];
    lv_obj_set_pos(cal_h, x - 30, y);
    lv_obj_set_pos(cal_v, x, y - 30);
    lv_obj_set_pos(cal_ring, x - 22, y - 22);
    ui_textf(cal_txt, "TOUCH CALIBRATION   %d / 5", i + 1);
    ui_text(cal_sub, "tap the centre of the target, lift, wait for the next one");
    ui_mark_dirty();
}
/* solve [sxx sxy sx; sxy syy sy; sx sy n] * [a b c]^T = [sxl syl sl] by Cramer's rule */
static int solve3(double m[3][3], double r[3], float out[3])
{
    double det = m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0]) + m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);
    if (det > -1e-6 && det < 1e-6) return -1;
    for (int k = 0; k < 3; k++) {
        double t[3][3]; memcpy(t, m, sizeof t);
        for (int i = 0; i < 3; i++) t[i][k] = r[i];
        double dk = t[0][0]*(t[1][1]*t[2][2]-t[1][2]*t[2][1]) - t[0][1]*(t[1][0]*t[2][2]-t[1][2]*t[2][0]) + t[0][2]*(t[1][0]*t[2][1]-t[1][1]*t[2][0]);
        out[k] = (float)(dk / det);
    }
    return 0;
}
static void cal_finish(void)
{
    double m[3][3] = {{0}}, rx[3] = {0}, ry[3] = {0};
    for (int i = 0; i < 5; i++) {
        double x = cal_raw[i][0], y = cal_raw[i][1], v[3] = { x, y, 1 };
        for (int a = 0; a < 3; a++) { for (int b = 0; b < 3; b++) m[a][b] += v[a] * v[b]; rx[a] += v[a] * CAL_PTS[i][0]; ry[a] += v[a] * CAL_PTS[i][1]; }
    }
    float tx[3], ty[3];
    if (solve3(m, rx, tx) < 0 || solve3(m, ry, ty) < 0) {
        ui_text(cal_txt, "CALIBRATION FAILED (points too close) - unchanged");
        blog("touchcal: singular fit");
    } else {
        memcpy(g_cfg.tcal, tx, sizeof tx); memcpy(g_cfg.tcal + 3, ty, sizeof ty);
        g_cfg.tcal_valid = 1; cfg_save();
        /* residual at each target */
        float worst = 0;
        for (int i = 0; i < 5; i++) {
            float px = tx[0]*cal_raw[i][0] + tx[1]*cal_raw[i][1] + tx[2], py = ty[0]*cal_raw[i][0] + ty[1]*cal_raw[i][1] + ty[2];
            float ex = px - CAL_PTS[i][0], ey = py - CAL_PTS[i][1]; float e = ex*ex + ey*ey; if (e > worst) worst = e;
        }
        char b[120];
        snprintf(b, sizeof b, "SAVED   x = %.3f rx + %.3f ry + %.0f    y = %.3f rx + %.3f ry + %.0f", tx[0], tx[1], tx[2], ty[0], ty[1], ty[2]);
        ui_text(cal_txt, b);
        snprintf(b, sizeof b, "worst residual %.1f px  -  closing", __builtin_sqrtf(worst));
        ui_text(cal_sub, b);
        blog("touchcal: %s (worst %.1f px)", lv_label_get_text(cal_txt), __builtin_sqrtf(worst));
    }
    lv_obj_add_flag(cal_ring, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(cal_h, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(cal_v, LV_OBJ_FLAG_HIDDEN);
    cal_done_at = tick_ms();
    ui_mark_dirty();
}
void ui_calibrate_start(void)
{
    if (!cal_scr) {
        lv_obj_t *scr = lv_screen_active();
        cal_scr = lv_obj_create(scr); plain(cal_scr);
        lv_obj_set_size(cal_scr, UI_W, UI_H);
        lv_obj_set_style_bg_color(cal_scr, C_BG, 0); lv_obj_set_style_bg_opa(cal_scr, LV_OPA_COVER, 0);
        cal_h = lv_obj_create(cal_scr); plain(cal_h); lv_obj_set_size(cal_h, 60, 2);
        lv_obj_set_style_bg_color(cal_h, C_ACCENT, 0); lv_obj_set_style_bg_opa(cal_h, LV_OPA_COVER, 0);
        cal_v = lv_obj_create(cal_scr); plain(cal_v); lv_obj_set_size(cal_v, 2, 60);
        lv_obj_set_style_bg_color(cal_v, C_ACCENT, 0); lv_obj_set_style_bg_opa(cal_v, LV_OPA_COVER, 0);
        cal_ring = lv_obj_create(cal_scr); plain(cal_ring); lv_obj_set_size(cal_ring, 44, 44);
        lv_obj_set_style_radius(cal_ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(cal_ring, C_ACCENT, 0); lv_obj_set_style_border_width(cal_ring, 2, 0);
        cal_txt = ui_label(cal_scr, "", F_LG, C_FG); lv_obj_align(cal_txt, LV_ALIGN_CENTER, 0, -40);
        lv_obj_set_style_text_letter_space(cal_txt, 2, 0);
        cal_sub = ui_label(cal_scr, "", F_SM, C_MUTED); lv_obj_align(cal_sub, LV_ALIGN_CENTER, 0, 0);
    }
    lv_obj_clear_flag(cal_scr, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(cal_scr);
    lv_obj_clear_flag(cal_ring, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(cal_h, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(cal_v, LV_OBJ_FLAG_HIDDEN);
    cal_active = 1; cal_step = 0; cal_done_at = 0; cal_t0 = tick_ms();
    cal_was_down = -1;                  /* first tick snapshots the press counter */
    touch_set_cal_mode(1);
    cal_place(0);
    blog("touchcal: started");
}
static void cal_tick(void)
{
    if (!cal_active) return;
    uint32_t now = tick_ms();
    if (cal_done_at) {
        if (now - cal_done_at > 3500) { cal_active = 0; touch_set_cal_mode(0); lv_obj_add_flag(cal_scr, LV_OBJ_FLAG_HIDDEN); ui_mark_dirty(); }
        return;
    }
    int rx, ry; uint32_t sq = touch_press_seq(&rx, &ry);
    static uint32_t cal_seen = 0;
    if (cal_step == 0 && cal_was_down == -1) { cal_seen = sq; cal_was_down = 0; }
    if (sq != cal_seen && now - cal_t0 > 400) {
        cal_seen = sq;
        cal_raw[cal_step][0] = (float)rx; cal_raw[cal_step][1] = (float)ry;
        blog("touchcal: target %d at %d,%d -> raw %d,%d", cal_step + 1, CAL_PTS[cal_step][0], CAL_PTS[cal_step][1], rx, ry);
        cal_step++; cal_t0 = now;
        if (cal_step >= 5) cal_finish(); else cal_place(cal_step);
    }
}

/* ---------------- camera snapshot to SD ---------------- */
/* A snapshot asked for while the camera is in standby (the hub's snap_front / snap_rear from another view): the camera is
 * held on for a few seconds and the picture is taken once it has been running long enough to have settled. */
static int snap_pending = -1; static uint32_t snap_t0 = 0;
void ui_snapshot(int rear)
{
    cam_t *c = rear ? g_rear : g_front;
    if (!rear && !g_cfg.front_cam) { ui_toast("SNAPSHOT", "the front camera is switched off (CAMS > FRONT CAM)", C_WARN); return; }
    if (cam_mode(c) != CAM_LIVE && snap_pending < 0) { snap_pending = rear; snap_t0 = tick_ms(); ui_cam_hold(6000); return; }
    uint32_t seq; uint32_t *f = cam_frame(c, &seq);
    int w, h; cam_size(c, &w, &h);
    char path[128];
    if (!cam_has_signal(c) || !f) { ui_toast("SNAPSHOT", rear ? "rear camera has no picture" : "front camera has no picture", C_WARN); return; }
    if (sd_snapshot(f, w, h, rear ? "rear" : "front", path, sizeof path)) {
        ui_toast("SNAPSHOT SAVED", strrchr(path, '/') + 1, C_OK); audio_pattern("ok");
    } else ui_toast("SNAPSHOT", "no SD card mounted", C_ALERT);
}

/* ---------------- keyboard ---------------- */
static void kb_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_READY || c == LV_EVENT_CANCEL) {
        lv_obj_t *ta = lv_keyboard_get_textarea(kb);
        lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(kb, NULL);
        ui_mark_dirty();
        /* the tick: tell the box it was typed into (LVGL would have, had the box still been attached) - a destination
         * box starts its route on it (view_gps.c) */
        if (c == LV_EVENT_READY && ta) lv_obj_send_event(ta, LV_EVENT_READY, NULL);
    }
}
static void ta_focus(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_obj_t *ta = lv_event_get_target(e);
    if (c == LV_EVENT_FOCUSED || c == LV_EVENT_CLICKED) {
        lv_keyboard_set_textarea(kb, ta);
        lv_obj_clear_flag(kb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(kb);
        ui_mark_dirty();
    }
}
int  ui_keyboard_shown(void) { return kb && !lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN); }
void ui_keyboard_hide(void) { if (ui_keyboard_shown()) { lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN); lv_keyboard_set_textarea(kb, NULL); ui_mark_dirty(); } }
void ui_keyboard_attach(lv_obj_t *ta)
{
    lv_obj_add_event_cb(ta, ta_focus, LV_EVENT_ALL, NULL);
}

/* ---------------- shell ---------------- */
/* Rail buttons and HOME tiles act on touch-down, not on release: this panel only reports a release by a 90 ms timeout,
 * and a finger on a moving dashboard does not lift cleanly. ui_tap_done() then makes LVGL ignore the rest of that touch,
 * so it cannot land on whatever the new view puts under the finger. */
void ui_tap_done(void)
{
    lv_indev_t *in = lv_indev_active();
    if (in) lv_indev_wait_release(in);
    if (g_cfg.ui_click) audio_tone(1500, 22, 30);
}
static void rail_cb(lv_event_t *e) { ui_show_view((int)(intptr_t)lv_event_get_user_data(e)); ui_tap_done(); }

static lv_obj_t *mk_chip(lv_obj_t *p, const char *icon)
{
    lv_obj_t *c = lv_obj_create(p); plain(c);
    lv_obj_set_size(c, LV_SIZE_CONTENT, 30);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 6, 0);
    lv_obj_set_style_pad_hor(c, 10, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, C_LINE, 0);
    lv_obj_set_style_radius(c, 4, 0);
    lv_obj_t *ic = ui_label(c, icon, F_SM, C_MUTED);
    lv_obj_t *tx = ui_label(c, "-", F_SM, C_FG2);
    (void)ic; (void)tx;
    return c;
}
static void chip_set(lv_obj_t *chip, const char *txt, lv_color_t col)
{
    lv_obj_t *ic = lv_obj_get_child(chip, 0), *tx = lv_obj_get_child(chip, 1);
    ui_text(tx, txt);
    ui_text_color(ic, col);
    ui_border_color(chip, lv_color_mix(col, C_LINE, 90));
}

static void build_top(lv_obj_t *scr)
{
    topbar = lv_obj_create(scr); plain(topbar);
    lv_obj_set_size(topbar, UI_W, TOP_H);
    lv_obj_set_style_bg_color(topbar, C_BG2, 0); lv_obj_set_style_bg_opa(topbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(topbar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(topbar, C_LINE, 0); lv_obj_set_style_border_width(topbar, 1, 0);

    /* the display's name (SYSTEM > name / cfg hostname, "Nav"), upper-cased: it used to read BIMO COMMAND */
    char bname[34]; snprintf(bname, sizeof bname, "%s", g_cfg.hostname[0] ? g_cfg.hostname : "NAV");
    for (char *q = bname; *q; q++) *q = (char)toupper((unsigned char)*q);
    lv_obj_t *brand = ui_label(topbar, bname, F_LG, C_ACCENT);
    lv_obj_set_style_text_letter_space(brand, 3, 0);
    lv_obj_align(brand, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_t *sub = ui_label(topbar, "DISPLAY", F_LG, C_MUTED);
    lv_obj_set_style_text_letter_space(sub, 3, 0);
    lv_obj_align_to(sub, brand, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

    lv_obj_t *chips = ui_flex_row(topbar, 1000, TOP_H, 8);
    lv_obj_align(chips, LV_ALIGN_LEFT_MID, 240, 0);
    chip_wifi   = mk_chip(chips, LV_SYMBOL_WIFI);
    chip_usb    = mk_chip(chips, LV_SYMBOL_USB);
    chip_mirror = mk_chip(chips, LV_SYMBOL_IMAGE);
    chip_nodes  = mk_chip(chips, LV_SYMBOL_SHUFFLE);
    chip_radar  = mk_chip(chips, LV_SYMBOL_WARNING);

    lbl_clock = ui_label(topbar, "--:--", F_LG, C_FG);
    lv_obj_align(lbl_clock, LV_ALIGN_RIGHT_MID, -22, 0);
    lbl_temp = ui_label(topbar, "--\xC2\xB0", F_SM, C_MUTED);
    lv_obj_align(lbl_temp, LV_ALIGN_RIGHT_MID, -110, 0);
}
static void build_rail(lv_obj_t *scr)
{
    rail = lv_obj_create(scr); plain(rail);
    lv_obj_set_size(rail, RAIL_W, UI_H - TOP_H);
    lv_obj_set_pos(rail, 0, TOP_H);
    lv_obj_set_style_bg_color(rail, C_BG2, 0); lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(rail, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(rail, C_LINE, 0); lv_obj_set_style_border_width(rail, 1, 0);
    lv_obj_set_flex_flow(rail, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rail, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(rail, 6, 0); lv_obj_set_style_pad_bottom(rail, 6, 0);
    lv_obj_set_style_pad_row(rail, 6, 0);
    for (int i = 0; i < RAIL_N; i++) {
        lv_obj_t *b = lv_button_create(rail);
        lv_obj_set_width(b, RAIL_W - 12);
        lv_obj_set_flex_grow(b, 1);                   /* the five share the rail: ~126 px tall, ~137 in the full-screen map */
        lv_obj_set_ext_click_area(b, 3);
        btn_style(b, C_ACCENT);
        lv_obj_set_style_radius(b, 8, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_style_border_width(b, 1, 0); lv_obj_set_style_border_color(b, C_LINE, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_CHECKED);
        lv_obj_t *ic = ui_label(b, VIEWS[RAIL[i].view].icon, F_HUGE, C_FG2);
        lv_obj_align(ic, LV_ALIGN_CENTER, 0, -16);
        lv_obj_t *nm = ui_label(b, RAIL[i].name, F_MD, C_FG2);
        lv_obj_set_style_text_letter_space(nm, 2, 0);
        lv_obj_align(nm, LV_ALIGN_CENTER, 0, 34);
        lv_obj_add_event_cb(b, rail_cb, LV_EVENT_PRESSED, (void *)(intptr_t)RAIL[i].view);
        rail_btn[i] = b;
    }
}
static void build_toast(lv_obj_t *scr)
{
    toast = lv_obj_create(scr);
    lv_obj_set_size(toast, 420, 64);
    lv_obj_align(toast, LV_ALIGN_TOP_RIGHT, -16, TOP_H + 64);   /* below each view's toolbar row */
    lv_obj_set_style_bg_color(toast, C_PANEL2, 0); lv_obj_set_style_bg_opa(toast, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(toast, 1, 0); lv_obj_set_style_border_color(toast, C_INFO, 0);
    lv_obj_set_style_border_side(toast, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(toast, 3, 0);
    lv_obj_set_style_radius(toast, 4, 0); lv_obj_set_style_pad_all(toast, 10, 0);
    lv_obj_clear_flag(toast, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(toast, LV_OBJ_FLAG_CLICKABLE);              /* a toast must not swallow a tap meant for the tile under it */
    toast_title = ui_label(toast, "", F_SM, C_INFO);
    lv_obj_align(toast_title, LV_ALIGN_TOP_LEFT, 6, 0);
    toast_msg = ui_label(toast, "", F_SM, C_FG);
    lv_label_set_long_mode(toast_msg, LV_LABEL_LONG_DOT);
    lv_obj_set_width(toast_msg, 390);
    lv_obj_align(toast_msg, LV_ALIGN_BOTTOM_LEFT, 6, 0);
    lv_obj_add_flag(toast, LV_OBJ_FLAG_HIDDEN);
}
static void build_keyboard(lv_obj_t *scr)
{
    kb = lv_keyboard_create(scr);
    lv_obj_set_size(kb, UI_W - RAIL_W, 300);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(kb, C_BG2, 0);
    lv_obj_set_style_bg_color(kb, C_PANEL2, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C_FG, LV_PART_ITEMS);
    lv_obj_set_style_border_color(kb, C_LINE2, LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 4, LV_PART_ITEMS);
    lv_obj_add_event_cb(kb, kb_event, LV_EVENT_ALL, NULL);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

int ui_current_view(void) { return cur_view; }
void ui_show_view(int v)
{
    if (v < 0 || v >= V_COUNT) return;
    blog("ui: view -> %s", VIEWS[v].name);
    if (fullscreen) ui_fullscreen(0);
    for (int i = 0; i < V_COUNT; i++) {
        int on = (i == v);
        if (on) lv_obj_clear_flag(g_views[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(g_views[i], LV_OBJ_FLAG_HIDDEN);
        if (VIEWS[i].shown && (i == v || i == cur_view)) VIEWS[i].shown(on);
    }
    for (int i = 0; i < RAIL_N; i++) {              /* a view opened from a HOME tile lights no rail button: HOME is the way back */
        int on = (RAIL[i].view == v);
        if (on) lv_obj_add_state(rail_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(rail_btn[i], LV_STATE_CHECKED);
        ui_text_color(lv_obj_get_child(rail_btn[i], 0), on ? C_INK : C_FG2);
        ui_text_color(lv_obj_get_child(rail_btn[i], 1), on ? C_INK : C_FG2);
    }
    cur_view = v;
    ui_set_cam_pause_for_view();
    if (VIEWS[v].slow) VIEWS[v].slow();
    if (VIEWS[v].tick) VIEWS[v].tick();
    if (!lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN)) { lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN); lv_keyboard_set_textarea(kb, NULL); }
    ui_mark_dirty();
}
/* The cameras are in standby (device closed) unless something needs them: the CAMS view is selected, or a hold is
 * running (ui_cam_hold: a snapshot from another view; a recorder would hold them the same way). The one exception is
 * the rear camera while "rear auto-takeover" is on: it must notice an AV signal appearing, so it stays in the cheap
 * signal-watch mode (streaming, a luma probe 4 times a second, no conversion). Turn the takeover off and it is off too.
 * cfg front_cam=0 (the FRONT CAM button in CAMS, or SYSTEM) switches the front camera off altogether: it stays closed in CAMS too.
 * cfg cam_standby=0 (bimo-update.py --set cam_standby=0) keeps an unused camera in that watch mode instead of closing it:
 * the behaviour before 1.2.0 minus the conversion, should the capture driver not like being closed and reopened. */
static uint32_t cam_hold_until = 0;
void ui_cam_hold(int ms)
{
    cam_hold_until = tick_ms() + (uint32_t)ms; if (!cam_hold_until) cam_hold_until = 1;
    ui_set_cam_pause_for_view();
}
void ui_set_cam_pause_for_view(void)
{
    if (cam_hold_until && (int32_t)(cam_hold_until - tick_ms()) <= 0) cam_hold_until = 0;
    int live = (cur_view == V_CAMS) || cam_hold_until;
    int unused = g_cfg.cam_standby ? CAM_OFF : CAM_WATCH;
    cam_set_mode(g_front, !g_cfg.front_cam ? CAM_OFF : live ? CAM_LIVE : unused);
    cam_set_mode(g_rear, live ? CAM_LIVE : g_cfg.rear_takeover ? CAM_WATCH : unused);
    mirror_set_enabled(cur_view == V_MIRROR || cur_view == V_GPS);   /* the GPS view decodes the deck's map stream */
}
void ui_fullscreen(int on)
{
    fullscreen = on;
    if (on == 2) {      /* top bar hidden, the rail stays (full height) so the views remain one tap away */
        lv_obj_add_flag(topbar, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(rail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(rail, 0, 0); lv_obj_set_size(rail, RAIL_W, UI_H);
        lv_obj_set_pos(content, RAIL_W, 0); lv_obj_set_size(content, UI_W - RAIL_W, UI_H);
    } else if (on) {
        lv_obj_add_flag(topbar, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(rail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(content, 0, 0); lv_obj_set_size(content, UI_W, UI_H);
    } else {
        lv_obj_clear_flag(topbar, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(rail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(rail, 0, TOP_H); lv_obj_set_size(rail, RAIL_W, UI_H - TOP_H);
        lv_obj_set_pos(content, CONTENT_X, CONTENT_Y); lv_obj_set_size(content, CONTENT_W, CONTENT_H);
    }
    ui_mark_dirty();
}
int ui_is_fullscreen(void) { return fullscreen; }
int ui_overlay_visible(void)
{
    if (cal_active) return 1;
    if (toast && !lv_obj_has_flag(toast, LV_OBJ_FLAG_HIDDEN)) return 1;
    if (banner && !lv_obj_has_flag(banner, LV_OBJ_FLAG_HIDDEN)) return 1;
    if (kb && !lv_obj_has_flag(kb, LV_OBJ_FLAG_HIDDEN)) return 1;
    return 0;
}
int ui_canvas_update_fast(lv_obj_t *cv, void *buf, unsigned long long iommu, int w, int h)
{
    lv_draw_buf_t *db = lv_canvas_get_draw_buf(cv);
    if (!ui_overlay_visible() && iommu && db && (int)db->header.w == w && (int)db->header.h == h && lv_obj_get_style_radius(cv, 0) == 0) {
        lv_area_t a; lv_obj_get_coords(cv, &a);
        if (a.x1 >= 0 && a.y1 >= 0 && (a.x2 - a.x1 + 1) == w && (a.y2 - a.y1 + 1) == h && a.x2 < UI_W && a.y2 < UI_H) {
            db->data = (uint8_t *)buf;
            db->unaligned_data = buf;
            if (disp_g2d_blit_rbuf(iommu, w, h, a.x1, a.y1) == 0) return 1;
        }
    }
    lv_canvas_set_buffer(cv, buf, w, h, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_invalidate(cv);
    return 0;
}

/* ---------------- timers ---------------- */
/* video frames: main.c calls this on every pass of its loop, and the loop is woken (ui_wake) the moment the decoder or a
 * camera has a new frame, so a frame goes on screen as it arrives. It used to be a 4 ms LVGL timer, which kept the
 * whole UI thread polling 250 times a second with nothing to show. The check is a sequence compare. */
void ui_frame_poll(void)
{
    if (cur_view == V_MIRROR) view_mirror_frame();
    else if (cur_view == V_GPS) view_gps_frame();
    else if (cur_view == V_CAMS) view_cams_tick();
}

static void fast_tick(lv_timer_t *t)
{
    (void)t;
    cal_tick();
    view_gps_speak_poll();
    view_dispatch_speak_poll();
    uint32_t ft0 = tick_ms();
    if (cur_view >= 0 && VIEWS[cur_view].tick) VIEWS[cur_view].tick();
    if (tick_ms() - ft0 > 40) blog("prof: view %s tick took %u ms", VIEWS[cur_view].name, tick_ms() - ft0);
    int tx, ty, tms; void touch_inject(int, int, int);
    if (hub_pop_tap(&tx, &ty, &tms)) touch_inject(tx, ty, tms);
    if (toast_until && tick_ms() > toast_until) { toast_until = 0; lv_obj_add_flag(toast, LV_OBJ_FLAG_HIDDEN); ui_mark_dirty(); }
    hub_event_t ev;
    if (hub_pop_toast(&ev)) {
        char t2[80]; snprintf(t2, sizeof t2, "%s  ·  %s", ev.from, ev.title);
        ui_toast(t2, ev.msg, color_by_name(ev.lvl, C_INFO));
        if (strcmp(ev.lvl, "alert") != 0) audio_pattern("notify");
    }
    banner_update();
    cams_takeover_check();
    if (cam_hold_until && (int32_t)(cam_hold_until - tick_ms()) <= 0) ui_set_cam_pause_for_view();   /* hold over: back to standby */
    if (snap_pending >= 0) {
        cam_t *sc = snap_pending ? g_rear : g_front; uint32_t age = tick_ms() - snap_t0;
        if (age > 1200 && cam_has_signal(sc) && cam_frame(sc, NULL)) { int r = snap_pending; snap_pending = -1; ui_snapshot(r); }
        else if (age > 5000) { snap_pending = -1; ui_toast("SNAPSHOT", "the camera gave no picture", C_WARN); }
    }
    char vn[16];
    if (hub_pop_view(vn, sizeof vn)) {
        if (!strcmp(vn, "calibrate")) ui_calibrate_start();
        if (!strcmp(vn, "snap_front") || !strcmp(vn, "snap_rear")) ui_snapshot(vn[5] == 'r');
        if (!strcmp(vn, "dump_front")) cam_request_dump(g_front);
        { extern volatile int g_bilinear; if (!strcmp(vn, "blit_nn")) g_bilinear = 0; if (!strcmp(vn, "blit_bl")) g_bilinear = 1; }
        if (!strcmp(vn, "dump_rear")) cam_request_dump(g_rear);
        if (!strcmp(vn, "sens_hi") || !strcmp(vn, "sens_lo") || !strcmp(vn, "sens_max")) {   /* remote test hook for the sensitivity setting */
            g_cfg.touch_hi_sens = !strcmp(vn, "sens_max") ? 2 : !strcmp(vn, "sens_hi"); touch_set_sensitivity(g_cfg.touch_hi_sens); cfg_save();
        }
        for (int i = 0; i < V_COUNT; i++) {
            static const char *keys[V_COUNT] = { "deck", "mirror", "cams", "radar", "gps", "bimo", "cyberdeck", "studio", "system", "dispatch" };
            if (!strcmp(vn, keys[i])) { ui_show_view(i); break; }
        }
    }
}
static void slow_tick(lv_timer_t *t)
{
    (void)t;
    uint32_t st0 = tick_ms();
    sysmon_sample(&g_sys);
    net_status(&g_net);
    for (int i = 0; i < V_COUNT; i++) if (VIEWS[i].slow && (i == cur_view || i == V_GPS || i == V_MIRROR)) {
        uint32_t a = tick_ms(); VIEWS[i].slow();
        if (tick_ms() - a > 30) blog("prof: slow %s took %u ms", VIEWS[i].name, tick_ms() - a);
    }
    if (tick_ms() - st0 > 60) blog("prof: slow_tick total %u ms", tick_ms() - st0);

    time_t now = time(NULL); struct tm *tm = localtime(&now);
    ui_textf(lbl_clock, "%02d:%02d", tm->tm_hour, tm->tm_min);
    ui_textf(lbl_temp, "%d\xC2\xB0", g_sys.temp_c);
    ui_text_color(lbl_temp, g_sys.temp_c >= 75 ? C_ALERT : g_sys.temp_c >= 70 ? C_WARN : C_MUTED);
    {   /* thermal warning: SoC passive trip is 80 C; warn at 75, re-arm below 70 */
        static int warned = 0;
        if (g_sys.temp_c >= 75 && !warned) {
            warned = 1; char b[64]; snprintf(b, sizeof b, "SoC at %d C (throttle point 80 C) - check ventilation", g_sys.temp_c);
            ui_toast("TEMPERATURE", b, C_ALERT); audio_pattern("err"); blog("thermal: %s", b);
        } else if (g_sys.temp_c < 70 && warned) { warned = 0; blog("thermal: back to %d C", g_sys.temp_c); }
    }

    char b[64];
    if (!strcmp(g_net.wifi_mode, "ap") && g_net.wifi_up) {
        snprintf(b, sizeof b, "AP %s  %s  %d", g_net.wifi_ssid, g_net.wifi_ip, g_net.wifi_clients);
        chip_set(chip_wifi, b, C_OK);
    } else if (!strcmp(g_net.wifi_mode, "sta")) {
        if (g_net.sta_connected && g_net.wifi_ip[0]) { snprintf(b, sizeof b, "%s  %s  %ddBm", g_net.wifi_ssid, g_net.wifi_ip, g_net.wifi_rssi); chip_set(chip_wifi, b, C_OK); }
        else { snprintf(b, sizeof b, "STA %s", g_net.wifi_ssid[0] ? g_net.wifi_ssid : "no network"); chip_set(chip_wifi, b, C_WARN); }
    } else chip_set(chip_wifi, g_net.phase[0] ? g_net.phase : "WIFI OFF", C_MUTED);
    if (g_net.usb_up) { snprintf(b, sizeof b, "USB %s%s", g_net.usb_ip, g_net.usb_link ? "" : "  no host"); chip_set(chip_usb, b, g_net.usb_link ? C_OK : C_MUTED); }
    else chip_set(chip_usb, "USB off", C_MUTED);

    mirror_src_t ms[6]; int nms = mirror_sources(ms, 6); int act = mirror_active();
    const char *mname = NULL; int fps = 0;
    for (int i = 0; i < nms; i++) if (ms[i].id == act) { mname = ms[i].name; fps = ms[i].fps_x10; }
    if (mname) { snprintf(b, sizeof b, "%s  %d.%d fps", mname, fps / 10, fps % 10); chip_set(chip_mirror, b, C_OK); }
    else chip_set(chip_mirror, nms ? "sources idle" : "no source", C_MUTED);

    hub_client_t hc[HUB_MAX_CLIENTS]; int nh = hub_clients(hc, HUB_MAX_CLIENTS);
    snprintf(b, sizeof b, "%d node%s", nh, nh == 1 ? "" : "s"); chip_set(chip_nodes, b, nh ? C_OK : C_MUTED);

    radar_t r; hub_radar(&r);
    hub_client_t rn; int has_radar = hub_client_by_role("radar", &rn) == 0;
    if (r.alert) chip_set(chip_radar, "ALERT", C_ALERT);
    else if (has_radar) { snprintf(b, sizeof b, "radar %s%s", r.mode[0] ? r.mode : "ready", r.muted ? " (muted)" : ""); chip_set(chip_radar, b, C_OK); }
    else chip_set(chip_radar, "no radar", C_MUTED);
    ui_mark_dirty();
}

void ui_build(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_text_font(scr, F_SM, 0);

    content = lv_obj_create(scr); plain(content);
    lv_obj_set_pos(content, CONTENT_X, CONTENT_Y);
    lv_obj_set_size(content, CONTENT_W, CONTENT_H);
    for (int i = 0; i < V_COUNT; i++) {
        g_views[i] = lv_obj_create(content); plain(g_views[i]);
        lv_obj_set_size(g_views[i], lv_pct(100), lv_pct(100));
        lv_obj_add_flag(g_views[i], LV_OBJ_FLAG_HIDDEN);
        VIEWS[i].build(g_views[i]);
    }
    build_top(scr);
    build_rail(scr);
    build_banner(scr);
    build_toast(scr);
    build_keyboard(scr);

    lv_timer_create(fast_tick, 33, NULL);
    lv_timer_create(slow_tick, 1000, NULL);
    slow_tick(NULL);
    ui_show_view(V_DECK);
    lv_refr_now(NULL);
}
