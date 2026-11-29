/* view_mirror.c - MIRROR: screen mirror viewer with source tabs, fit/fill,
 * touch forwarding, Android keys, fullscreen, stats and connect instructions. */
#include "ui_internal.h"
#include <strings.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define BAR_H 44
#define MCV_W CONTENT_W
#define MCV_H (CONTENT_H - BAR_H - 6)

static lv_obj_t *bar, *tabs, *cv, *stats, *empty, *empty_ip, *btn_fit, *btn_touch, *btn_full, *exit_full;
static lv_obj_t *tab_btn[6]; static int tab_id[6];
/* the cyberdeck window's tabs (pi/cyberdeck/front.html): a row under the toolbar while a deck node is on the hub;
 * a tap drives the deck window through its agent (ctrl tab_<id>) and starts the deck mirror if none is running */
#define DBAR_H 40
#define NDTAB 11
static const char *DTAB_ID[NDTAB]  = { "stats", "radar", "rad", "map", "mapset", "cam", "sniff", "hmmd", "bimo", "studio", "page_next" };
static const char *DTAB_LAB[NDTAB] = { "STATS", "RADAR", "RAD", "MAP", "MAP SET", "CAM", "SNIFF", "HMMD", "BIMO", "STUDIO", "PAGE " LV_SYMBOL_RIGHT };
static lv_obj_t *dbar, *dtab[NDTAB], *navbar, *nav_step, *nav_sub; static int dbar_on = 0; static uint32_t seen_hub = 0, seen_nav = 0;
static uint32_t seen_seq = 0, seen_gen = 0;
static int cur_w = MCV_W, cur_h = MCV_H;
static int img_x0, img_y0, img_w, img_h;
static int touch_down = 0;

static void send_touch(lv_event_t *e, int state)
{
    if (!g_cfg.mirror_touch) return;
    lv_indev_t *in = lv_indev_active(); if (!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    lv_area_t a; lv_obj_get_coords(cv, &a);
    int x = p.x - a.x1 - img_x0, y = p.y - a.y1 - img_y0;
    if (img_w <= 0 || img_h <= 0) return;
    float nx = (float)x / img_w, ny = (float)y / img_h;
    if (nx < 0) nx = 0; if (nx > 1) nx = 1; if (ny < 0) ny = 0; if (ny > 1) ny = 1;
    (void)e;
    mirror_touch(nx, ny, state);
}
static void cv_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) { touch_down = 1; send_touch(e, 1); }
    else if (c == LV_EVENT_PRESSING) { if (touch_down) send_touch(e, 2); }
    else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) { if (touch_down) { send_touch(e, 0); touch_down = 0; } }
}
static void key_cb(lv_event_t *e) { mirror_key((const char *)lv_event_get_user_data(e)); }
static void tab_cb(lv_event_t *e) { mirror_set_active((int)(intptr_t)lv_event_get_user_data(e)); seen_gen = 0; }
static void end_cb(lv_event_t *e) { (void)e; if (mirror_active() >= 0) { mirror_close_active(); ui_toast("MIRROR", "session closed", C_INFO); } }
static void dtab_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    hub_client_t dn; if (hub_client_by_role("deck", &dn) != 0) { ui_toast("CYBERDECK", "deck agent not connected", C_WARN); return; }
    char id[32]; snprintf(id, sizeof id, i == NDTAB - 1 ? "%s" : "tab_%s", DTAB_ID[i]);
    hub_send_ctrl(dn.id, id, 1);
    /* no deck mirror yet: ask the agent to start one so the tab shows up here */
    mirror_src_t ms[6]; int n = mirror_sources(ms, 6); int have = 0;
    for (int k = 0; k < n; k++) if (!strcmp(ms[k].role, "deck")) { have = 1; if (ms[k].id != mirror_active()) mirror_set_active(ms[k].id); }
    if (!have) { hub_send_ctrl(dn.id, "mirror", 1); ui_toast("CYBERDECK", "starting the deck mirror", C_INFO); }
}
static void fit_cb(lv_event_t *e) { (void)e; g_cfg.mirror_fit = lv_obj_has_state(btn_fit, LV_STATE_CHECKED); mirror_set_fill(g_cfg.mirror_fit); cfg_save(); }
static void touch_cb(lv_event_t *e) { (void)e; g_cfg.mirror_touch = lv_obj_has_state(btn_touch, LV_STATE_CHECKED); cfg_save(); }

static void layout(int full)
{
    if (full) {
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(dbar, LV_OBJ_FLAG_HIDDEN);
        cur_w = UI_W - RAIL_W; cur_h = UI_H;            /* full screen keeps the rail (ui_fullscreen(2)): views stay one tap away */
        lv_obj_set_pos(cv, 0, 0);
        lv_obj_clear_flag(exit_full, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_HIDDEN);
        cur_w = MCV_W; cur_h = MCV_H - (dbar_on ? DBAR_H + 6 : 0);
        lv_obj_set_pos(cv, 0, BAR_H + 6 + (dbar_on ? DBAR_H + 6 : 0));
        if (dbar_on) lv_obj_clear_flag(dbar, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(dbar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN);
    }
    mirror_set_output(cur_w, cur_h);
    uint32_t *b = mirror_frame(NULL, NULL, NULL, NULL, NULL);
    if (b) lv_canvas_set_buffer(cv, b, cur_w, cur_h, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_set_size(cv, cur_w, cur_h);
    lv_obj_align(stats, LV_ALIGN_BOTTOM_LEFT, 12, -8);
    lv_obj_align(navbar, LV_ALIGN_BOTTOM_RIGHT, -12, -8);
    seen_seq = 0;
}
static void full_cb(lv_event_t *e) { (void)e; ui_fullscreen(2); layout(1); }
static void exit_full_cb(lv_event_t *e) { (void)e; ui_fullscreen(0); layout(0); }

void view_mirror_build(lv_obj_t *c)
{
    bar = ui_flex_row(c, CONTENT_W, BAR_H, 8);
    lv_obj_set_pos(bar, 0, 0);
    tabs = ui_flex_row(bar, 620, BAR_H, 6);
    for (int i = 0; i < 6; i++) {
        tab_btn[i] = ui_toggle(tabs, "", 150, 36, C_ACCENT);
        lv_obj_add_flag(tab_btn[i], LV_OBJ_FLAG_HIDDEN);
    }
    btn_fit = ui_toggle(bar, "FILL", 70, 36, C_ACCENT);
    lv_obj_add_event_cb(btn_fit, fit_cb, LV_EVENT_CLICKED, NULL);
    btn_touch = ui_toggle(bar, "TOUCH", 80, 36, C_ACCENT);
    lv_obj_add_event_cb(btn_touch, touch_cb, LV_EVENT_CLICKED, NULL);
    static const char *keys[5] = { "back", "home", "recent", "voldown", "volup" };
    static const char *klab[5] = { LV_SYMBOL_LEFT, LV_SYMBOL_HOME, LV_SYMBOL_LIST, LV_SYMBOL_VOLUME_MID, LV_SYMBOL_VOLUME_MAX };
    for (int i = 0; i < 5; i++) {
        lv_obj_t *b = ui_button(bar, klab[i], 56, 36, C_INFO);
        lv_obj_add_event_cb(b, key_cb, LV_EVENT_CLICKED, (void *)keys[i]);
    }
    btn_full = ui_button(bar, "FULL", 70, 36, C_ACCENT);
    lv_obj_add_event_cb(btn_full, full_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_end = ui_button(bar, "END", 70, 36, C_ALERT);
    lv_obj_set_style_border_color(btn_end, C_ALERT, 0);
    lv_obj_add_event_cb(btn_end, end_cb, LV_EVENT_CLICKED, NULL);

    dbar = ui_flex_row(c, CONTENT_W, DBAR_H, 6);
    lv_obj_set_pos(dbar, 0, BAR_H + 6);
    lv_obj_t *dcap = ui_caption(dbar, "CYBERDECK"); lv_obj_set_style_pad_right(dcap, 6, 0);
    for (int i = 0; i < NDTAB; i++) {
        dtab[i] = ui_toggle(dbar, DTAB_LAB[i], i == 4 ? 104 : i == NDTAB - 1 ? 96 : 92, 34, C_INFO);
        lv_obj_add_event_cb(dtab[i], dtab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_add_flag(dbar, LV_OBJ_FLAG_HIDDEN);

    cv = lv_canvas_create(c);
    lv_obj_set_pos(cv, 0, BAR_H + 6);
    lv_obj_set_size(cv, MCV_W, MCV_H);
    lv_obj_set_style_bg_color(cv, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(cv, LV_OPA_COVER, 0);
    lv_obj_add_flag(cv, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(cv, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cv, cv_event, LV_EVENT_ALL, NULL);

    stats = ui_label(c, "", F_XS, C_FG2);
    lv_obj_set_style_bg_color(stats, C_INK, 0); lv_obj_set_style_bg_opa(stats, LV_OPA_70, 0);
    lv_obj_set_style_pad_hor(stats, 8, 0); lv_obj_set_style_pad_ver(stats, 3, 0);
    lv_obj_set_style_radius(stats, 3, 0);
    lv_obj_align(stats, LV_ALIGN_BOTTOM_LEFT, 12, -8);

    /* driving directions over the picture (bottom right) while the deck navigates */
    navbar = ui_flex_col(c, 420, 58, 0);
    lv_obj_set_style_bg_color(navbar, C_INK, 0); lv_obj_set_style_bg_opa(navbar, LV_OPA_80, 0);
    lv_obj_set_style_pad_all(navbar, 8, 0); lv_obj_set_style_radius(navbar, 4, 0);
    lv_obj_set_style_border_color(navbar, C_ACCENT, 0); lv_obj_set_style_border_width(navbar, 1, 0); lv_obj_set_style_border_side(navbar, LV_BORDER_SIDE_LEFT, 0);
    nav_step = ui_label(navbar, "", F_MD, C_FG); lv_obj_set_width(nav_step, 404); lv_label_set_long_mode(nav_step, LV_LABEL_LONG_DOT);
    nav_sub = ui_label(navbar, "", F_XS, C_FG2);
    lv_obj_align(navbar, LV_ALIGN_BOTTOM_RIGHT, -12, -8); lv_obj_add_flag(navbar, LV_OBJ_FLAG_HIDDEN);

    exit_full = ui_button(c, LV_SYMBOL_CLOSE, 44, 36, C_ALERT);
    lv_obj_align(exit_full, LV_ALIGN_TOP_RIGHT, -8, 8);
    lv_obj_set_style_bg_opa(exit_full, LV_OPA_60, 0);
    lv_obj_add_event_cb(exit_full, exit_full_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN);

    /* empty state */
    empty = lv_obj_create(c);
    lv_obj_set_size(empty, 760, 330);
    lv_obj_align(empty, LV_ALIGN_CENTER, 0, BAR_H / 2);
    lv_obj_set_style_bg_color(empty, C_PANEL, 0); lv_obj_set_style_bg_opa(empty, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(empty, C_LINE2, 0); lv_obj_set_style_border_width(empty, 1, 0);
    lv_obj_set_style_radius(empty, 6, 0); lv_obj_set_style_pad_all(empty, 24, 0);
    lv_obj_clear_flag(empty, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(empty, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(empty, 10, 0);
    lv_obj_t *t = ui_label(empty, "WAITING FOR A SCREEN", F_LG, C_FG);
    lv_obj_set_style_text_letter_space(t, 2, 0);
    empty_ip = ui_label(empty, "", F_LG, C_ACCENT);
    ui_label(empty, "Android  ·  open the BIMO Mirror app, enter the address above, tap START", F_SM, C_FG2);
    ui_label(empty, "Pi 5 / cyberdeck  ·  python3 bimo-mirror.py --host <address>", F_SM, C_FG2);
    ui_label(empty, "anything with ffmpeg  ·  ffmpeg -f x11grab -framerate 15 -i :0 -vf scale=1280:-2 -pix_fmt yuvj420p -q:v 6 -f mjpeg tcp://<address>:5833", F_XS, C_MUTED);
    ui_label(empty, "The display announces itself on UDP 5832; clients can auto-discover it.", F_XS, C_MUTED);
}

void view_mirror_shown(int visible)
{
    if (visible) {
        if (g_cfg.mirror_fit) lv_obj_add_state(btn_fit, LV_STATE_CHECKED); else lv_obj_clear_state(btn_fit, LV_STATE_CHECKED);
        if (g_cfg.mirror_touch) lv_obj_add_state(btn_touch, LV_STATE_CHECKED); else lv_obj_clear_state(btn_touch, LV_STATE_CHECKED);
        mirror_set_fill(g_cfg.mirror_fit);
        layout(0);
        seen_gen = 0;
    } else if (ui_is_fullscreen()) { ui_fullscreen(0); layout(0); }
}

/* Android-Auto-like takeover: a phone's screen mirror connecting takes the display (MIRROR view, full screen, fitted at
 * its own proportions); when the phone goes, the view it interrupted comes back. Runs from the shell's slow tick for every
 * view, so it works while the map or anything else is showing. Leaving the MIRROR view by hand is respected until the
 * phone reconnects. */
static int phone_full = 0, phone_prev = -1;
/* The same for any other screen (1.5.0: MIRROR has no rail button, mirroring is started on the cyberdeck): once the deck's
 * mirror, or anything that is not the phone or the map, has sent a picture, the MIRROR view opens with its toolbar and the
 * rail (HOME / MAP / ... leave it, END closes the session); when the last such screen has gone the view it interrupted
 * comes back. A source counts from its first frame: before its hello it has no role yet, and the map's renderer
 * reconnecting must not be taken for a screen. */
static int scr_on = 0, scr_prev = -1;
void view_mirror_slow(void)
{
    mirror_src_t s[6]; int n = mirror_sources(s, 6); int phone = -1, scr = -1;
    for (int k = 0; k < n; k++) {
        if (!strcmp(s[k].role, "phone")) { if (phone < 0) phone = s[k].id; }
        else if (scr < 0 && s[k].frames && strcmp(s[k].role, "map")) scr = s[k].id;
    }
    if (scr >= 0 && !scr_on && !(ui_current_view() == V_CAMS && ui_is_fullscreen())) {   /* never over the rear camera's takeover: it waits */
        scr_on = 1; scr_prev = ui_current_view();
        if (!phone_full && scr_prev != V_MIRROR) {
            ui_show_view(V_MIRROR);
            if (mirror_active() != scr) mirror_set_active(scr);
            seen_gen = 0;
            ui_toast("MIRROR", "screen mirror (the rail or END to leave)", C_INFO);
        }
        blog("mirror: screen takeover from view %d", scr_prev);
    } else if (scr < 0 && scr_on) {
        scr_on = 0;
        if (ui_current_view() == V_MIRROR && phone < 0) {
            if (ui_is_fullscreen()) { ui_fullscreen(0); layout(0); }
            if (scr_prev >= 0 && scr_prev != V_MIRROR) ui_show_view(scr_prev);
        }
        blog("mirror: screen gone, back to view %d", scr_prev);
    }
    if (phone >= 0 && !phone_full) {
        phone_full = 1; phone_prev = ui_current_view();
        if (phone_prev != V_MIRROR) ui_show_view(V_MIRROR);
        if (mirror_active() != phone) mirror_set_active(phone);
        ui_fullscreen(2); layout(1); seen_gen = 0;
        ui_toast("PHONE", "screen mirror (X or the rail to leave)", C_INFO);
        blog("mirror: phone takeover from view %d", phone_prev);
    } else if (phone < 0 && phone_full) {
        phone_full = 0;
        if (ui_current_view() == V_MIRROR) {
            if (ui_is_fullscreen()) { ui_fullscreen(0); layout(0); }
            if (phone_prev >= 0 && phone_prev != V_MIRROR) ui_show_view(phone_prev);
        }
        blog("mirror: phone gone, back to view %d", phone_prev);
    }
}

void view_mirror_tick(void)
{
    /* the cyberdeck's tab row: shown while its agent is on the hub; the lit tab follows the deck window (telemetry "window") */
    if (hub_gen() != seen_hub) {
        seen_hub = hub_gen();
        hub_client_t dn; int have = hub_client_by_role("deck", &dn) == 0;
        if (have != dbar_on && !ui_is_fullscreen()) { dbar_on = have; layout(0); }
        const char *win = "";
        if (have) for (int i = 0; i < dn.ntelem; i++) if (!strcmp(dn.telem[i].key, "window")) win = dn.telem[i].text;
        for (int i = 0; i < NDTAB - 1; i++) {
            int on = win[0] && !strcasecmp(win, DTAB_ID[i]);
            if (on) lv_obj_add_state(dtab[i], LV_STATE_CHECKED); else lv_obj_clear_state(dtab[i], LV_STATE_CHECKED);
        }
    }
    if (hub_nav_gen() != seen_nav) {
        seen_nav = hub_nav_gen(); nav_t nv; hub_nav(&nv);
        if (nv.active) {
            ui_textf(nav_step, "%s  %s", nv.dist[0] ? nv.dist : "", nv.step[0] ? nv.step : "--");
            ui_textf(nav_sub, "to %s  ·  %s left  ·  ETA %s", nv.dest, nv.remaining, nv.eta);
            lv_obj_clear_flag(navbar, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(navbar);
        } else lv_obj_add_flag(navbar, LV_OBJ_FLAG_HIDDEN);
        ui_mark_dirty();
    }
    /* source tabs */
    if (mirror_gen() != seen_gen) {
        seen_gen = mirror_gen();
        mirror_src_t s[6]; int n = mirror_sources(s, 6); int act = mirror_active();
        { int k = 0; for (int i = 0; i < n; i++) if (strcmp(s[i].role, "map")) s[k++] = s[i]; n = k; }   /* the deck's map lives in the GPS view */
        for (int i = 0; i < 6; i++) {
            if (i < n) {
                lv_obj_clear_flag(tab_btn[i], LV_OBJ_FLAG_HIDDEN);
                char b[48]; snprintf(b, sizeof b, "%s", s[i].name);
                ui_text(lv_obj_get_child(tab_btn[i], 0), b);
                tab_id[i] = s[i].id;
                lv_obj_remove_event_cb(tab_btn[i], tab_cb);
                lv_obj_add_event_cb(tab_btn[i], tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)s[i].id);
                if (s[i].id == act) lv_obj_add_state(tab_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(tab_btn[i], LV_STATE_CHECKED);
            } else lv_obj_add_flag(tab_btn[i], LV_OBJ_FLAG_HIDDEN);
        }
        /* no source: the WAITING panel, and the canvas goes too (it kept the last frame of a source that had dropped, drawn
         * under the panel - seen with the phone's mirror coming and going) */
        if (act < 0) { lv_obj_clear_flag(empty, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(empty); lv_obj_add_flag(cv, LV_OBJ_FLAG_HIDDEN); }
        else { lv_obj_add_flag(empty, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(cv, LV_OBJ_FLAG_HIDDEN); }
        char ip[24]; net_primary_ip(ip, sizeof ip);
        ui_textf(empty_ip, "%s   :%d", ip, PORT_MIRROR);
        ui_mark_dirty();
    }
    view_mirror_frame();
}

/* a new frame from the active source onto the canvas. Called from the view's tick AND from ui.c's frame timer (every 8 ms):
 * picking frames up only on the 66 ms view tick capped the mirror at 15 fps and showed them out of step with their arrival */
void view_mirror_frame(void)
{
    uint32_t seq; int x0, y0, iw, ih;
    uint32_t *b = mirror_frame(&seq, &x0, &y0, &iw, &ih);
    if (b && seq != seen_seq) {
        seen_seq = seq;
        img_x0 = x0; img_y0 = y0; img_w = iw; img_h = ih;
        unsigned long long iommu = mirror_frame_iommu();
        int fast = ui_canvas_update_fast(cv, b, iommu, cur_w, cur_h);
        static uint32_t last_stats = 0;
        if (tick_ms() - last_stats > 500) {
            last_stats = tick_ms();
            mirror_src_t s[6]; int n = mirror_sources(s, 6); int act = mirror_active();
            for (int i = 0; i < n; i++) if (s[i].id == act) {
                ui_textf(stats, "%s  ·  %dx%d  ·  %d.%d fps  ·  %d.%d Mbps  ·  decode %d ms  ·  %s",
                    s[i].name, s[i].src_w, s[i].src_h, s[i].fps_x10 / 10, s[i].fps_x10 % 10,
                    s[i].kbps / 1000, (s[i].kbps / 100) % 10, s[i].dec_ms,
                    s[i].framed ? (s[i].touch ? "touch ok" : "framed") : "mjpeg");
            }
        }
        if (fast) {
            if (stats && !lv_obj_has_flag(stats, LV_OBJ_FLAG_HIDDEN)) lv_obj_invalidate(stats);
            if (navbar && !lv_obj_has_flag(navbar, LV_OBJ_FLAG_HIDDEN)) lv_obj_invalidate(navbar);
            if (exit_full && !lv_obj_has_flag(exit_full, LV_OBJ_FLAG_HIDDEN)) lv_obj_invalidate(exit_full);
        }
        lv_refr_now(NULL);
    }
}
