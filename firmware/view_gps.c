/* view_gps.c - GPS: position, speed, heading and fix quality from whichever
 * node publishes a position (hub "gps" messages): the cyberdeck's receivers
 * (deck hub u-blox, cyberbuff's road-scout module, the phone through the
 * deck) or the phone directly (DeckD). Source choice, trip meter, compass,
 * and a 1 Hz CSV log on the SD card. */
#include "ui_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static lv_obj_t *lbl_speed, *lbl_speed_u, *lbl_speed_sub, *lbl_hdg, *lbl_hdg_sub, *lbl_lat, *lbl_lon, *lbl_alt, *pill_fix, *lbl_fix_sub;
static lv_obj_t *lbl_utc, *lbl_src, *lbl_trip, *lbl_trip_sub, *needle, *needle_tail, *lbl_limit, *lbl_limit_sub, *rose_deg;
static lv_obj_t *src_row[HUB_MAX_GPS][2], *src_btn[3], *btn_log, *lbl_log, *lbl_state;
static lv_obj_t *nav_dest, *nav_step, *nav_dist, *nav_rem, *nav_ta, *btn_go, *btn_stop; static uint32_t seen_nav = 0;
/* MAP mode: the deck's rendered map (deck_map.py) arrives on the mirror port as a 'map' source and is shown here, natively */
#define MAP_X 494
#define MAP_W 960                            /* the deck renders 960x640 (JPEG MCU multiples) and it is blitted 1:1 */
#define MAP_H 640
static lv_obj_t *panel_m, *panel_r, *map_cv, *map_empty, *map_nav, *map_nav_step, *map_nav_sub, *btn_map, *btn_details, *btn_full, *exit_full;
#define SIDE_W 312                           /* the column beside the full-screen map: next turn, speed, what is ahead */
static lv_obj_t *side_ta, *side_go, *side_stop, *side_cap;   /* WHERE TO? in the full-screen map's column */
static lv_obj_t *side, *side_step, *side_dist, *side_eta, *side_speed, *side_limit, *side_road, *side_row[6]; static uint32_t side_road_gen = 0, side_nav_gen = 0;
static int map_mode = 0, map_prev_active = -1, map_bound = 0, map_built = 0, map_cw = MAP_W, map_ch = MAP_H; static uint32_t map_seq = 0;
static uint32_t seen_gen = 0, last_paint = 0;
static int compass_cx, compass_cy;

/* trip meter (since boot or RESET): haversine between consecutive live fixes while moving */
static double trip_m = 0, last_lat = 0, last_lon = 0; static int have_last = 0;
static int max_mph = 0; static uint32_t moving_s = 0; static double speed_sum = 0; static uint32_t speed_n = 0;
static uint32_t log_rows = 0; static char log_path[64];

static const char *prefer_name(void) { return g_cfg.gps_src == 1 ? "deck" : g_cfg.gps_src == 2 ? "phone" : ""; }

int gps_speed_mph(void)
{
    gps_fix_t g;
    if (hub_gps_best(&g, prefer_name()) != 1) return -1;
    return (int)(g.mph + 0.5);
}

static const char *cardinal(double d)
{
    static const char *n[16] = { "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW" };
    int i = (int)((d + 11.25) / 22.5) & 15;
    return n[i];
}

static double hav_m(double la1, double lo1, double la2, double lo2)
{
    double R = 6371000.0, p1 = la1 * M_PI / 180, p2 = la2 * M_PI / 180, dp = (la2 - la1) * M_PI / 180, dl = (lo2 - lo1) * M_PI / 180;
    double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}

static void src_cb(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    g_cfg.gps_src = v; cfg_save();
    for (int i = 0; i < 3; i++) { if (i == v) lv_obj_add_state(src_btn[i], LV_STATE_CHECKED); else lv_obj_clear_state(src_btn[i], LV_STATE_CHECKED); }
    seen_gen = 0;
}
static void log_cb(lv_event_t *e) { (void)e; g_cfg.gps_log = lv_obj_has_state(btn_log, LV_STATE_CHECKED); cfg_save(); }
static void reset_cb(lv_event_t *e) { (void)e; trip_m = 0; max_mph = 0; moving_s = 0; speed_sum = 0; speed_n = 0; have_last = 0; seen_gen = 0; }

static void go_text(lv_obj_t *ta)
{
    const char *txt = lv_textarea_get_text(ta);
    hub_client_t dn; if (hub_client_by_role("deck", &dn) != 0) { ui_toast("NAVIGATE", "the cyberdeck is not on the hub", C_WARN); return; }
    if (!txt || !txt[0]) { ui_toast("NAVIGATE", "type a place or address first", C_WARN); return; }
    hub_send_cmd(dn.id, "nav_go", txt); ui_toast("NAVIGATE", "routing on the cyberdeck...", C_INFO);
}
static void go_cb(lv_event_t *e) { (void)e; go_text(nav_ta); }
static void side_go_cb(lv_event_t *e) { (void)e; go_text(side_ta); }
/* the keyboard covers the bottom 300 px: while the column's box is being typed in, lift it above the keyboard
 * (view_gps_tick drops it back once the keyboard folds) */
static int side_ta_lifted = 0;
static void side_ta_ev(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED && !side_ta_lifted) { side_ta_lifted = 1; lv_obj_align(side_ta, LV_ALIGN_TOP_LEFT, 0, 372); lv_obj_move_foreground(side_ta); ui_mark_dirty(); }
}
static void stop_cb(lv_event_t *e)
{
    (void)e; hub_client_t dn; if (hub_client_by_role("deck", &dn) != 0) return;
    hub_send_ctrl(dn.id, "nav_stop", 1); ui_toast("NAVIGATE", "stopping", C_INFO);
}
/* MAP mode geometry: full screen (gps_full: the rail and the top bar go away, 1600x720, the deck renders that size) or the
 * 960x640 panel beside the readout. Only called once the view is built and shown (ui_fullscreen touches the shell). */
static const char *kind_word(const char *k)
{
    if (!strcmp(k, "alpr")) return "PLATE READER";
    if (!strcmp(k, "camera") || !strcmp(k, "speed")) return "SPEED CAMERA";
    if (!strcmp(k, "detection")) return "RADAR";
    if (!strcmp(k, "report")) return "REPORTED";
    if (!strcmp(k, "event")) return "TRAFFIC";
    if (!strcmp(k, "police")) return "POLICE";
    if (!strcmp(k, "crash")) return "CRASH";
    if (!strcmp(k, "hazard")) return "HAZARD";
    if (!strcmp(k, "emergency")) return "EMERGENCY";
    return k;
}
static void side_refresh(void)
{
    if (!side || lv_obj_has_flag(side, LV_OBJ_FLAG_HIDDEN)) return;
    uint32_t ng = hub_nav_gen(), rg = hub_road_gen();
    if (ng == side_nav_gen && rg == side_road_gen) return;
    side_nav_gen = ng; side_road_gen = rg;
    nav_t nv; hub_nav(&nv);
    if (nv.active) {
        lv_label_set_text(side_dist, nv.dist[0] ? nv.dist : "");
        lv_label_set_text(side_step, nv.step[0] && strcmp(nv.step, "--") ? nv.step : "waiting for a fix");
        lv_label_set_text_fmt(side_eta, "%s left  ·  ETA %s\n%s", nv.remaining, nv.eta, nv.dest);
    } else { lv_label_set_text(side_dist, ""); lv_label_set_text(side_step, "no route"); lv_label_set_text(side_eta, ""); }
    road_t rd; hub_road(&rd);
    int fresh = rd.ms && tick_ms() - rd.ms < 30000;
    if (fresh && rd.mph >= 0) lv_label_set_text_fmt(side_speed, "%d mph", rd.mph); else lv_label_set_text(side_speed, "--");
    lv_obj_set_style_text_color(side_speed, fresh && rd.over ? C_ALERT : C_FG, 0);
    if (fresh && rd.limit > 0) { lv_label_set_text_fmt(side_limit, "limit %d", rd.limit); lv_obj_set_style_text_color(side_limit, rd.over ? C_ALERT : C_FG2, 0); }
    else lv_label_set_text(side_limit, "");
    lv_label_set_text(side_road, fresh ? rd.name : "");
    int n = fresh ? rd.n : 0;
    for (int i = 0; i < 6; i++) {
        if (i < n) {
            road_item_t *it = &rd.it[i];
            char dist[16]; if (it->m >= 1609) snprintf(dist, sizeof dist, "%.1f mi", it->m / 1609.34); else snprintf(dist, sizeof dist, "%d ft", (int)(it->m * 3.281));
            lv_label_set_text_fmt(side_row[i], "%s  %s  %s", dist, kind_word(it->kind), it->text);
            int warn = !strcmp(it->kind, "police") || !strcmp(it->kind, "emergency") || !strcmp(it->kind, "crash") || !strcmp(it->kind, "detection") || !strcmp(it->kind, "hazard");
            lv_obj_set_style_text_color(side_row[i], warn ? C_ALERT : !strcmp(it->kind, "alpr") ? C_WARN : C_FG2, 0);
        } else lv_label_set_text(side_row[i], i == 0 && fresh ? "nothing reported ahead" : "");
    }
    ui_mark_dirty();
}
static void map_layout(void)
{
    int full = map_mode && g_cfg.gps_full;
    if (map_built) ui_fullscreen(full ? 2 : 0);       /* 2: the rail stays, the top bar goes */
    if (full) { map_cw = UI_W - RAIL_W - SIDE_W; map_ch = UI_H; lv_obj_set_pos(map_cv, 0, 0); }
    else      { map_cw = MAP_W; map_ch = MAP_H; lv_obj_set_pos(map_cv, MAP_X, 0); }
    lv_obj_set_size(map_cv, map_cw, map_ch);
    lv_obj_set_style_radius(map_cv, full ? 0 : 6, 0);
    lv_obj_set_pos(map_empty, (full ? 0 : MAP_X) + (map_cw - 520) / 2, (map_ch - 120) / 2);
    lv_obj_set_pos(map_nav, (full ? 0 : MAP_X) + 12, map_ch - 70);
    lv_obj_set_pos(btn_full, (full ? 0 : MAP_X) + map_cw - 78, 8);
    lv_obj_set_pos(exit_full, map_cw - 52, 8);
    if (side) { lv_obj_set_pos(side, map_cw, 0); if (map_mode && full) lv_obj_clear_flag(side, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(side, LV_OBJ_FLAG_HIDDEN); }
    if (map_mode && full) { lv_obj_clear_flag(exit_full, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(btn_full, LV_OBJ_FLAG_HIDDEN); }
    else if (map_mode) { lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(btn_full, LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(btn_full, LV_OBJ_FLAG_HIDDEN); }
    lv_obj_move_foreground(map_nav); lv_obj_move_foreground(btn_full); lv_obj_move_foreground(exit_full);
}
static void map_apply(void)
{
    int ms = mirror_map_source();
    map_layout();
    if (map_mode) {
        lv_obj_add_flag(panel_m, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(panel_r, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(map_cv, LV_OBJ_FLAG_HIDDEN);
        if (ms >= 0) { lv_obj_add_flag(map_empty, LV_OBJ_FLAG_HIDDEN); if (mirror_active() != ms) { map_prev_active = mirror_active(); mirror_set_active(ms); } mirror_set_output(map_cw, map_ch); mirror_set_fill(0); }
        else { lv_obj_clear_flag(map_empty, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(map_empty); }
        lv_obj_add_state(btn_map, LV_STATE_CHECKED); lv_obj_clear_state(btn_details, LV_STATE_CHECKED);
    } else {
        lv_obj_clear_flag(panel_m, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(panel_r, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(map_cv, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(map_empty, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(map_nav, LV_OBJ_FLAG_HIDDEN);
        if (ms >= 0 && mirror_active() == ms) mirror_set_active(map_prev_active);
        lv_obj_clear_state(btn_map, LV_STATE_CHECKED); lv_obj_add_state(btn_details, LV_STATE_CHECKED);
    }
    map_seq = 0; seen_gen = 0; ui_mark_dirty();
}
static void full_cb(lv_event_t *e) { (void)e; g_cfg.gps_full = 1; cfg_save(); map_apply(); }
static void exit_full_cb(lv_event_t *e) { (void)e; g_cfg.gps_full = 0; cfg_save(); map_apply(); }
static void map_cb(lv_event_t *e) { map_mode = (int)(intptr_t)lv_event_get_user_data(e); if (g_cfg.gps_map != map_mode) { g_cfg.gps_map = map_mode; cfg_save(); } map_apply(); }
/* the map canvas the GPS view will use with the current settings (main.c announces it to the renderer at boot, so the
 * deck renders at that size from its first frame and nothing is scaled) */
void view_gps_canvas(int *w, int *h)
{
    if (g_cfg.gps_full) { *w = UI_W - RAIL_W - SIDE_W; *h = UI_H; } else { *w = MAP_W; *h = MAP_H; }
}
void view_gps_shown(int visible)
{
    if (visible) { map_built = 1; map_mode = g_cfg.gps_map; map_apply(); }
    else { int ms = mirror_map_source(); if (ms >= 0 && mirror_active() == ms) mirror_set_active(map_prev_active); }
}
static void set_needle(double deg, int has)
{
    static lv_point_precise_t p[2], q[2];
    double r = deg * M_PI / 180.0;
    int L = has ? 118 : 0, T = has ? 34 : 0;
    p[0].x = compass_cx; p[0].y = compass_cy; p[1].x = compass_cx + (int)(L * sin(r)); p[1].y = compass_cy - (int)(L * cos(r));
    q[0].x = compass_cx; q[0].y = compass_cy; q[1].x = compass_cx - (int)(T * sin(r)); q[1].y = compass_cy + (int)(T * cos(r));
    lv_line_set_points(needle, p, 2); lv_line_set_points(needle_tail, q, 2);
}

void view_gps_build(lv_obj_t *c)
{
    /* ---- left: the readout */
    lv_obj_t *L = ui_panel(c, 486, CONTENT_H); lv_obj_set_pos(L, 0, 0);
    lv_obj_t *t = ui_caption(L, "SPEED"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    lbl_state = ui_label(L, "NO POSITION SOURCE", F_SM, C_MUTED); lv_obj_set_style_text_letter_space(lbl_state, 2, 0);
    lv_obj_align(lbl_state, LV_ALIGN_TOP_RIGHT, 0, -2);
    lbl_speed = ui_label(L, "--", F_XXL, C_FG); lv_obj_align(lbl_speed, LV_ALIGN_TOP_LEFT, 0, 22);
    lbl_speed_u = ui_label(L, "MPH", F_LG, C_MUTED); lv_obj_align(lbl_speed_u, LV_ALIGN_TOP_LEFT, 120, 38);
    lbl_speed_sub = ui_label(L, "", F_XS, C_MUTED); lv_obj_align(lbl_speed_sub, LV_ALIGN_TOP_LEFT, 0, 74);

    t = ui_caption(L, "HEADING"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 104);
    lbl_hdg = ui_label(L, "--", F_XL, C_FG); lv_obj_align(lbl_hdg, LV_ALIGN_TOP_LEFT, 0, 124);
    lbl_hdg_sub = ui_label(L, "", F_XS, C_MUTED); lv_obj_align(lbl_hdg_sub, LV_ALIGN_TOP_LEFT, 0, 162);

    t = ui_caption(L, "POSITION"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 192);
    lbl_lat = ui_label(L, "--", F_LG, C_FG); lv_obj_align(lbl_lat, LV_ALIGN_TOP_LEFT, 0, 212);
    lbl_lon = ui_label(L, "--", F_LG, C_FG); lv_obj_align(lbl_lon, LV_ALIGN_TOP_LEFT, 0, 240);
    t = ui_caption(L, "ALTITUDE"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 250, 192);
    lbl_alt = ui_label(L, "--", F_LG, C_FG); lv_obj_align(lbl_alt, LV_ALIGN_TOP_LEFT, 250, 212);

    t = ui_caption(L, "FIX"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 290);
    pill_fix = ui_pill(L, "NO FIX", C_DIM); lv_obj_align(pill_fix, LV_ALIGN_TOP_LEFT, 0, 310);
    lbl_fix_sub = ui_label(L, "", F_SM, C_FG2); lv_obj_align(lbl_fix_sub, LV_ALIGN_TOP_LEFT, 110, 316);

    t = ui_caption(L, "TIME (UTC)"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 364);
    lbl_utc = ui_label(L, "--", F_LG, C_FG); lv_obj_align(lbl_utc, LV_ALIGN_TOP_LEFT, 0, 384);
    t = ui_caption(L, "SOURCE"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 250, 364);
    lbl_src = ui_label(L, "--", F_SM, C_FG2); lv_obj_align(lbl_src, LV_ALIGN_TOP_LEFT, 250, 388);

    t = ui_caption(L, "TRIP"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 436);
    lbl_trip = ui_label(L, "0.0 mi", F_XL, C_FG); lv_obj_align(lbl_trip, LV_ALIGN_TOP_LEFT, 0, 456);
    lbl_trip_sub = ui_label(L, "", F_XS, C_MUTED); lv_obj_align(lbl_trip_sub, LV_ALIGN_TOP_LEFT, 0, 494);
    lv_obj_t *rb = ui_button(L, "RESET TRIP", 130, 40, C_INFO); lv_obj_align(rb, LV_ALIGN_TOP_LEFT, 250, 452);
    lv_obj_add_event_cb(rb, reset_cb, LV_EVENT_CLICKED, NULL);

    /* ---- MAP / DETAILS switch (top right of the readout) */
    btn_map = ui_toggle(L, "MAP", 80, 32, C_ACCENT); lv_obj_align(btn_map, LV_ALIGN_TOP_RIGHT, -90, 24); lv_obj_add_event_cb(btn_map, map_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    btn_details = ui_toggle(L, "DETAILS", 84, 32, C_ACCENT); lv_obj_align(btn_details, LV_ALIGN_TOP_RIGHT, 0, 24); lv_obj_add_event_cb(btn_details, map_cb, LV_EVENT_CLICKED, (void *)(intptr_t)0);

    /* ---- MAP: the deck's map stream, full height to the right of the readout */
    map_cv = lv_canvas_create(c); lv_obj_set_pos(map_cv, MAP_X, 0); lv_obj_set_size(map_cv, MAP_W, MAP_H);
    lv_obj_set_style_bg_color(map_cv, C_BG2, 0); lv_obj_set_style_bg_opa(map_cv, LV_OPA_COVER, 0); lv_obj_set_style_radius(map_cv, 6, 0);
    lv_obj_clear_flag(map_cv, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(map_cv, LV_OBJ_FLAG_HIDDEN);
    map_empty = ui_panel(c, 520, 120); lv_obj_set_pos(map_empty, MAP_X + (MAP_W - 520) / 2, (MAP_H - 120) / 2);
    lv_obj_set_flex_flow(map_empty, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(map_empty, 8, 0);
    ui_label(map_empty, "WAITING FOR THE CYBERDECK'S MAP", F_LG, C_FG);
    ui_label(map_empty, "deck_agent.py on the Pi renders the map (tiles, route, position) and streams it here", F_XS, C_MUTED);
    ui_label(map_empty, "MAP STREAM toggle: DECK PC view  ·  zoom: ZOOM + / ZOOM -  ·  HEADING UP", F_XS, C_MUTED);
    lv_obj_add_flag(map_empty, LV_OBJ_FLAG_HIDDEN);
    map_nav = ui_flex_col(c, 460, 58, 0); lv_obj_set_pos(map_nav, MAP_X + 12, MAP_H - 70);
    lv_obj_set_style_bg_color(map_nav, C_INK, 0); lv_obj_set_style_bg_opa(map_nav, LV_OPA_80, 0); lv_obj_set_style_pad_all(map_nav, 8, 0); lv_obj_set_style_radius(map_nav, 4, 0);
    lv_obj_set_style_border_color(map_nav, C_ACCENT, 0); lv_obj_set_style_border_width(map_nav, 1, 0); lv_obj_set_style_border_side(map_nav, LV_BORDER_SIDE_LEFT, 0);
    map_nav_step = ui_label(map_nav, "", F_MD, C_FG); lv_obj_set_width(map_nav_step, 444); lv_label_set_long_mode(map_nav_step, LV_LABEL_LONG_DOT);
    map_nav_sub = ui_label(map_nav, "", F_XS, C_FG2); lv_obj_add_flag(map_nav, LV_OBJ_FLAG_HIDDEN);
    /* FULL (map fills the screen) and X (back to the map beside the readout) float over the map */
    btn_full = ui_button(c, "FULL", 70, 32, C_ACCENT); lv_obj_set_style_bg_opa(btn_full, LV_OPA_70, 0);
    lv_obj_add_event_cb(btn_full, full_cb, LV_EVENT_CLICKED, NULL); lv_obj_add_flag(btn_full, LV_OBJ_FLAG_HIDDEN);
    exit_full = ui_button(c, LV_SYMBOL_CLOSE, 44, 36, C_ALERT); lv_obj_set_style_bg_opa(exit_full, LV_OPA_60, 0);
    lv_obj_add_event_cb(exit_full, exit_full_cb, LV_EVENT_CLICKED, NULL); lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN);
    /* the column beside the full-screen map */
    side = ui_panel(c, SIDE_W, UI_H); lv_obj_set_pos(side, UI_W - RAIL_W - SIDE_W, 0);
    lv_obj_set_style_pad_all(side, 12, 0); lv_obj_set_style_radius(side, 0, 0); lv_obj_clear_flag(side, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *cap = ui_caption(side, "NEXT"); lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 0);
    side_dist = ui_label(side, "", F_XL, C_ACCENT); lv_obj_align(side_dist, LV_ALIGN_TOP_LEFT, 0, 18);
    side_step = ui_label(side, "no route", F_MD, C_FG); lv_obj_set_width(side_step, SIDE_W - 24); lv_label_set_long_mode(side_step, LV_LABEL_LONG_WRAP); lv_obj_align(side_step, LV_ALIGN_TOP_LEFT, 0, 62);
    side_eta = ui_label(side, "", F_XS, C_FG2); lv_obj_set_width(side_eta, SIDE_W - 24); lv_label_set_long_mode(side_eta, LV_LABEL_LONG_DOT); lv_obj_align(side_eta, LV_ALIGN_TOP_LEFT, 0, 150);
    cap = ui_caption(side, "SPEED"); lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 184);
    side_speed = ui_label(side, "--", F_XL, C_FG); lv_obj_align(side_speed, LV_ALIGN_TOP_LEFT, 0, 202);
    side_limit = ui_label(side, "", F_MD, C_FG2); lv_obj_align(side_limit, LV_ALIGN_TOP_LEFT, 120, 214);
    side_road = ui_label(side, "", F_XS, C_MUTED); lv_obj_set_width(side_road, SIDE_W - 24); lv_label_set_long_mode(side_road, LV_LABEL_LONG_DOT); lv_obj_align(side_road, LV_ALIGN_TOP_LEFT, 0, 250);
    cap = ui_caption(side, "AHEAD"); lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 284);
    for (int i = 0; i < 6; i++) {
        side_row[i] = ui_label(side, "", F_SM, C_FG2); lv_obj_set_width(side_row[i], SIDE_W - 24); lv_label_set_long_mode(side_row[i], LV_LABEL_LONG_DOT);
        lv_obj_align(side_row[i], LV_ALIGN_TOP_LEFT, 0, 304 + i * 30);
    }
    /* WHERE TO?: start / stop a route from the full-screen map (same path as the DETAILS box: cmd nav_go to the deck) */
    side_cap = ui_caption(side, "WHERE TO?"); lv_obj_align(side_cap, LV_ALIGN_TOP_LEFT, 0, 500);
    side_ta = lv_textarea_create(side); lv_obj_set_size(side_ta, SIDE_W - 24, 44); lv_obj_align(side_ta, LV_ALIGN_TOP_LEFT, 0, 522);
    lv_textarea_set_one_line(side_ta, 1); lv_textarea_set_placeholder_text(side_ta, "place or address");
    lv_obj_set_style_bg_color(side_ta, C_BG2, 0); lv_obj_set_style_text_color(side_ta, C_FG, 0); lv_obj_set_style_border_color(side_ta, C_LINE2, 0);
    lv_obj_set_style_text_font(side_ta, F_SM, 0); ui_keyboard_attach(side_ta); lv_obj_add_event_cb(side_ta, side_ta_ev, LV_EVENT_ALL, NULL);
    side_go = ui_button(side, "GO", (SIDE_W - 24) / 2 - 4, 48, C_OK); lv_obj_align(side_go, LV_ALIGN_TOP_LEFT, 0, 576); lv_obj_add_event_cb(side_go, side_go_cb, LV_EVENT_CLICKED, NULL);
    side_stop = ui_button(side, "STOP", (SIDE_W - 24) / 2 - 4, 48, C_ALERT); lv_obj_align(side_stop, LV_ALIGN_TOP_LEFT, (SIDE_W - 24) / 2 + 4, 576); lv_obj_add_event_cb(side_stop, stop_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(side, LV_OBJ_FLAG_HIDDEN);

    /* ---- middle: compass + limit */
    lv_obj_t *M = ui_panel(c, 486, CONTENT_H); lv_obj_set_pos(M, 494, 0); panel_m = M;
    t = ui_caption(M, "COMPASS"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *rose = lv_obj_create(M);
    lv_obj_set_size(rose, 330, 330); lv_obj_align(rose, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_style_radius(rose, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(rose, C_BG2, 0); lv_obj_set_style_bg_opa(rose, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(rose, C_LINE2, 0); lv_obj_set_style_border_width(rose, 2, 0); lv_obj_set_style_pad_all(rose, 0, 0);
    lv_obj_clear_flag(rose, LV_OBJ_FLAG_SCROLLABLE);
    static const char *cn[4] = { "N", "E", "S", "W" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *l = ui_label(rose, cn[i], F_LG, i == 0 ? C_ACCENT : C_FG2);
        lv_obj_align(l, i == 0 ? LV_ALIGN_TOP_MID : i == 1 ? LV_ALIGN_RIGHT_MID : i == 2 ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_LEFT_MID,
                     i == 1 ? -10 : i == 3 ? 10 : 0, i == 0 ? 8 : i == 2 ? -8 : 0);
    }
    for (int d = 0; d < 360; d += 30) {                       /* tick marks */
        if (d % 90 == 0) continue;
        lv_obj_t *k = lv_obj_create(rose); lv_obj_set_size(k, 4, 4);
        lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(k, C_MUTED, 0); lv_obj_set_style_border_width(k, 0, 0);
        double r = d * M_PI / 180.0;
        lv_obj_align(k, LV_ALIGN_CENTER, (int)(150 * sin(r)), (int)(-150 * cos(r)));
    }
    compass_cx = 165; compass_cy = 165;
    needle_tail = lv_line_create(rose); lv_obj_set_style_line_width(needle_tail, 6, 0); lv_obj_set_style_line_color(needle_tail, C_DIM, 0); lv_obj_set_style_line_rounded(needle_tail, 1, 0);
    needle = lv_line_create(rose); lv_obj_set_style_line_width(needle, 6, 0); lv_obj_set_style_line_color(needle, C_ACCENT, 0); lv_obj_set_style_line_rounded(needle, 1, 0);
    lv_obj_t *hub = lv_obj_create(rose); lv_obj_set_size(hub, 16, 16); lv_obj_center(hub);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(hub, C_FG, 0); lv_obj_set_style_border_width(hub, 0, 0);
    set_needle(0, 0);
    rose_deg = ui_label(M, "--", F_XL, C_FG); lv_obj_align(rose_deg, LV_ALIGN_TOP_MID, 0, 376);

    t = ui_caption(M, "DIRECTIONS  (cyberdeck)"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 420);
    nav_dest = ui_label(M, "not navigating", F_SM, C_MUTED); lv_obj_align(nav_dest, LV_ALIGN_TOP_LEFT, 0, 440); lv_obj_set_width(nav_dest, 460); lv_label_set_long_mode(nav_dest, LV_LABEL_LONG_DOT);
    nav_step = ui_label(M, "", F_LG, C_FG); lv_obj_align(nav_step, LV_ALIGN_TOP_LEFT, 0, 462); lv_obj_set_width(nav_step, 460); lv_label_set_long_mode(nav_step, LV_LABEL_LONG_DOT);
    nav_dist = ui_label(M, "", F_SM, C_ACCENT); lv_obj_align(nav_dist, LV_ALIGN_TOP_LEFT, 0, 490);
    nav_rem = ui_label(M, "", F_XS, C_MUTED); lv_obj_align(nav_rem, LV_ALIGN_TOP_LEFT, 0, 510);
    nav_ta = lv_textarea_create(M); lv_obj_set_size(nav_ta, 300, 40); lv_obj_align(nav_ta, LV_ALIGN_TOP_LEFT, 0, 536);
    lv_textarea_set_one_line(nav_ta, 1); lv_textarea_set_placeholder_text(nav_ta, "place or address");
    lv_obj_set_style_bg_color(nav_ta, C_BG2, 0); lv_obj_set_style_text_color(nav_ta, C_FG, 0); lv_obj_set_style_border_color(nav_ta, C_LINE2, 0);
    lv_obj_set_style_text_font(nav_ta, F_SM, 0); ui_keyboard_attach(nav_ta);
    btn_go = ui_button(M, "GO", 70, 40, C_OK); lv_obj_align(btn_go, LV_ALIGN_TOP_LEFT, 308, 536); lv_obj_add_event_cb(btn_go, go_cb, LV_EVENT_CLICKED, NULL);
    btn_stop = ui_button(M, "STOP", 76, 40, C_ALERT); lv_obj_align(btn_stop, LV_ALIGN_TOP_LEFT, 384, 536); lv_obj_add_event_cb(btn_stop, stop_cb, LV_EVENT_CLICKED, NULL);
    t = ui_caption(M, "LIMIT"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 380, 376);
    lbl_limit = ui_label(M, "--", F_XL, C_FG2); lv_obj_align(lbl_limit, LV_ALIGN_TOP_LEFT, 380, 396);
    lbl_limit_sub = ui_label(M, "", F_XS, C_MUTED); lv_obj_add_flag(lbl_limit_sub, LV_OBJ_FLAG_HIDDEN);

    /* ---- right: sources, choice, logging */
    lv_obj_t *R = ui_panel(c, CONTENT_W - 988, CONTENT_H); lv_obj_set_pos(R, 988, 0); panel_r = R;
    t = ui_caption(R, "SOURCES"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    for (int i = 0; i < HUB_MAX_GPS; i++) {
        src_row[i][0] = ui_label(R, "", F_SM, C_FG); lv_obj_align(src_row[i][0], LV_ALIGN_TOP_LEFT, 0, 24 + i * 46);
        src_row[i][1] = ui_label(R, "", F_XS, C_MUTED); lv_obj_align(src_row[i][1], LV_ALIGN_TOP_LEFT, 0, 44 + i * 46);
        lv_obj_add_flag(src_row[i][0], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(src_row[i][1], LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(src_row[0][0], "waiting for a position source"); lv_obj_clear_flag(src_row[0][0], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_color(src_row[0][0], C_MUTED, 0);
    lv_label_set_text(src_row[0][1], "cyberdeck: deck_agent.py publishes its receivers  ·  phone: DeckD > BIMO display > GPS");
    lv_obj_clear_flag(src_row[0][1], LV_OBJ_FLAG_HIDDEN); lv_obj_set_width(src_row[0][1], 440); lv_label_set_long_mode(src_row[0][1], LV_LABEL_LONG_WRAP);

    t = ui_caption(R, "USE"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 330);
    lv_obj_t *row = ui_flex_row(R, lv_pct(100), 50, 10); lv_obj_align(row, LV_ALIGN_TOP_LEFT, 0, 352);
    static const char *sn[3] = { "AUTO", "DECK", "PHONE" };
    for (int i = 0; i < 3; i++) {
        src_btn[i] = ui_toggle(row, sn[i], 120, 44, C_INFO);
        lv_obj_add_event_cb(src_btn[i], src_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        if (g_cfg.gps_src == i) lv_obj_add_state(src_btn[i], LV_STATE_CHECKED);
    }
    lv_obj_t *note = ui_label(R, "AUTO: the freshest live fix, best quality first", F_XS, C_MUTED); lv_obj_align(note, LV_ALIGN_TOP_LEFT, 0, 406);

    t = ui_caption(R, "SD CARD LOG"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 446);
    btn_log = ui_toggle(R, "LOG 1 Hz", 150, 44, C_OK); lv_obj_align(btn_log, LV_ALIGN_TOP_LEFT, 0, 468);
    lv_obj_add_event_cb(btn_log, log_cb, LV_EVENT_CLICKED, NULL);
    if (g_cfg.gps_log) lv_obj_add_state(btn_log, LV_STATE_CHECKED);
    lbl_log = ui_label(R, "/mnt/sd/bimo/gps/YYYYMMDD.csv  ·  utc,src,fix,sats,lat,lon,alt_m,mph,hdg,hdop", F_XS, C_MUTED);
    lv_obj_align(lbl_log, LV_ALIGN_TOP_LEFT, 170, 474); lv_obj_set_width(lbl_log, 270); lv_label_set_long_mode(lbl_log, LV_LABEL_LONG_WRAP);
    map_mode = g_cfg.gps_map; map_apply();
}

static void paint(void)
{
    gps_fix_t g; int st = hub_gps_best(&g, prefer_name());
    uint32_t now = tick_ms(); char b[128], ag[16];
    if (st < 0) {
        lv_label_set_text(lbl_state, "NO POSITION SOURCE"); lv_obj_set_style_text_color(lbl_state, C_MUTED, 0);
        lv_label_set_text(lbl_speed, "--"); lv_label_set_text(lbl_hdg, "--"); lv_label_set_text(lbl_lat, "--"); lv_label_set_text(lbl_lon, "--");
        lv_label_set_text(lbl_alt, "--"); lv_label_set_text(lbl_utc, "--"); lv_label_set_text(lbl_src, "--"); lv_label_set_text(rose_deg, "--");
        lv_label_set_text(pill_fix, "NO SOURCE"); lv_obj_set_style_text_color(pill_fix, C_MUTED, 0); lv_obj_set_style_border_color(pill_fix, C_DIM, 0); lv_label_set_text(lbl_fix_sub, "");
        set_needle(0, 0);
    } else {
        int live = st == 1;
        lv_label_set_text(lbl_state, live ? "LIVE" : g.fix > 0 ? "STALE" : "NO FIX");
        lv_obj_set_style_text_color(lbl_state, live ? C_OK : g.fix > 0 ? C_WARN : C_ALERT, 0);
        if (live) lv_label_set_text_fmt(lbl_speed, "%d", (int)(g.mph + 0.5)); else lv_label_set_text(lbl_speed, "--");
        lv_obj_set_style_text_color(lbl_speed, live ? C_FG : C_MUTED, 0);
        double hd = g.has_hdg ? g.hdg : g.course; int has = g.has_hdg || g.course >= 0;
        if (has && live) {
            lv_label_set_text_fmt(lbl_hdg, "%03d\xC2\xB0  %s", (int)(hd + 0.5) % 360, cardinal(hd));
            lv_label_set_text(lbl_hdg_sub, g.has_hdg ? "compass heading" : "course over ground (from motion)");
            lv_label_set_text_fmt(rose_deg, "%03d\xC2\xB0", (int)(hd + 0.5) % 360);
        } else { lv_label_set_text(lbl_hdg, "--"); lv_label_set_text(lbl_hdg_sub, ""); lv_label_set_text(rose_deg, "--"); }
        set_needle(hd, has && live);
        if (g.fix > 0) {
            snprintf(b, sizeof b, "%.5f%s", fabs(g.lat), g.lat < 0 ? " S" : " N"); lv_label_set_text(lbl_lat, b);   /* libc: LVGL's own fmt has no %f */
            snprintf(b, sizeof b, "%.5f%s", fabs(g.lon), g.lon < 0 ? " W" : " E"); lv_label_set_text(lbl_lon, b);
            if (g.has_alt) lv_label_set_text_fmt(lbl_alt, "%d ft", (int)(g.alt_m * 3.28084 + 0.5)); else lv_label_set_text(lbl_alt, "--");
        } else { lv_label_set_text(lbl_lat, "--"); lv_label_set_text(lbl_lon, "--"); lv_label_set_text(lbl_alt, "--"); }
        const char *fx = g.fix >= 3 ? "3D FIX" : g.fix == 2 ? "DGPS FIX" : g.fix == 1 ? "FIX" : "NO FIX";
        lv_label_set_text(pill_fix, live ? fx : g.fix > 0 ? "STALE" : "NO FIX");
        { lv_color_t pc = live ? C_OK : g.fix > 0 ? C_WARN : C_ALERT; lv_obj_set_style_text_color(pill_fix, pc, 0); lv_obj_set_style_border_color(pill_fix, pc, 0); }
        int o = snprintf(b, sizeof b, "%d", g.sats); if (g.vis) o += snprintf(b + o, sizeof b - o, " / %d", g.vis); o += snprintf(b + o, sizeof b - o, " sats");
        if (g.hdop > 0) o += snprintf(b + o, sizeof b - o, "  ·  HDOP %.1f", g.hdop);
        if (g.acc_m > 0) o += snprintf(b + o, sizeof b - o, "  ·  \xC2\xB1%d m", (int)(g.acc_m + 0.5));
        lv_label_set_text(lbl_fix_sub, b);
        lv_label_set_text(lbl_utc, g.utc[0] ? g.utc : "--");
        snprintf(b, sizeof b, "%s  (%s%s%s)\n%s ago", g.src, g.node, g.recv[0] ? " · " : "", g.recv, fmt_age(now - g.ms, ag, sizeof ag));
        lv_label_set_text(lbl_src, b);
    }
    snprintf(b, sizeof b, "max %d  ·  avg %d  ·  moving %u:%02u", max_mph, speed_n ? (int)(speed_sum / speed_n + 0.5) : 0, moving_s / 3600, (moving_s / 60) % 60);
    lv_label_set_text(lbl_speed_sub, b);
    lv_label_set_text_fmt(lbl_trip, "%d.%d mi", (int)(trip_m / 1609.344), (int)(trip_m / 160.9344) % 10);
    lv_label_set_text_fmt(lbl_trip_sub, "%d.%02d km  ·  since boot or RESET", (int)(trip_m / 1000), (int)(trip_m / 10) % 100);

    nav_t nv; hub_nav(&nv);
    if (map_mode) {
        if (nv.active) {
            lv_label_set_text_fmt(map_nav_step, "%s  %s", nv.dist[0] ? nv.dist : "", nv.step[0] && strcmp(nv.step, "--") ? nv.step : "waiting for a fix");
            lv_label_set_text_fmt(map_nav_sub, "to %s  ·  %s left  ·  ETA %s", nv.dest, nv.remaining, nv.eta);
            if (map_mode && g_cfg.gps_full) lv_obj_add_flag(map_nav, LV_OBJ_FLAG_HIDDEN); else { lv_obj_clear_flag(map_nav, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(map_nav); }
        } else lv_obj_add_flag(map_nav, LV_OBJ_FLAG_HIDDEN);
    }
    if (nv.active) {
        lv_label_set_text_fmt(nav_dest, "to %s", nv.dest); lv_obj_set_style_text_color(nav_dest, C_FG2, 0);
        lv_label_set_text(nav_step, nv.step[0] ? nv.step : "--");
        lv_label_set_text_fmt(nav_dist, "in %s", nv.dist[0] ? nv.dist : "--");
        lv_label_set_text_fmt(nav_rem, "%s remaining  ·  ETA %s  ·  %s", nv.remaining, nv.eta, nv.status);
    } else {
        lv_label_set_text(nav_dest, nv.where[0] ? nv.where : "not navigating"); lv_obj_set_style_text_color(nav_dest, C_MUTED, 0);
        lv_label_set_text(nav_step, ""); lv_label_set_text(nav_dist, ""); lv_label_set_text(nav_rem, nv.status[0] ? nv.status : "");
    }
    radar_t r; hub_radar(&r);
    if (r.limit) {
        lv_label_set_text_fmt(lbl_limit, "%d", r.limit);
        int sp = gps_speed_mph(); lv_obj_set_style_text_color(lbl_limit, (sp > r.limit + 5) ? C_ALERT : C_FG2, 0);
    } else lv_label_set_text(lbl_limit, "--");

    /* the source list */
    gps_fix_t all[HUB_MAX_GPS]; int n = hub_gps_all(all, HUB_MAX_GPS);
    for (int i = 0; i < HUB_MAX_GPS; i++) {
        if (i >= n) { if (n) { lv_obj_add_flag(src_row[i][0], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(src_row[i][1], LV_OBJ_FLAG_HIDDEN); } continue; }
        gps_fix_t *s = &all[i]; int live = s->fix > 0 && now - s->ms <= 10000;
        lv_obj_clear_flag(src_row[i][0], LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(src_row[i][1], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(src_row[i][1], LV_SIZE_CONTENT); lv_label_set_long_mode(src_row[i][1], LV_LABEL_LONG_CLIP);
        snprintf(b, sizeof b, "%s  %s%s%s%s", s->src, s->node, s->recv[0] ? "  ·  " : "", s->recv, (st >= 0 && !strcmp(s->src, g.src) && !strcmp(s->node, g.node)) ? "   <" : "");
        lv_label_set_text(src_row[i][0], b); lv_obj_set_style_text_color(src_row[i][0], live ? C_OK : s->fix > 0 ? C_WARN : C_FG2, 0);
        if (s->fix > 0) snprintf(b, sizeof b, "%s  ·  %d sats  ·  %d mph  ·  %s ago", live ? "fix" : "stale fix", s->sats, (int)(s->mph + 0.5), fmt_age(now - s->ms, ag, sizeof ag));
        else snprintf(b, sizeof b, "no fix  ·  %d/%d sats  ·  %s ago", s->sats, s->vis, fmt_age(now - s->ms, ag, sizeof ag));
        lv_label_set_text(src_row[i][1], b);
    }
    sd_status_t sd; sd_status(&sd);
    if (!g_cfg.gps_log) lv_label_set_text(lbl_log, "off  ·  /mnt/sd/bimo/gps/YYYYMMDD.csv\nutc,src,fix,sats,lat,lon,alt_m,mph,hdg,hdop");
    else if (!sd.mounted) lv_label_set_text(lbl_log, "no SD card mounted");
    else lv_label_set_text_fmt(lbl_log, "%s\n%u rows this boot", log_path[0] ? log_path + 13 : "waiting for a fix", log_rows);
}

/* the deck's map stream onto the map canvas: from the view tick and from ui.c's 8 ms frame timer (see view_mirror_frame) */
void view_gps_frame(void)
{
    if (!map_mode) return;
    static int had = -2; int ms = mirror_map_source();
    if (ms != had) { had = ms; map_apply(); }
    if (ms >= 0) {
        uint32_t seq; int x0, y0, iw, ih; uint32_t *b = mirror_frame(&seq, &x0, &y0, &iw, &ih);
        if (b && seq != map_seq) { map_seq = seq; lv_canvas_set_buffer(map_cv, b, map_cw, map_ch, LV_COLOR_FORMAT_XRGB8888); lv_obj_invalidate(map_cv); ui_mark_dirty(); }
    }
}

void view_gps_tick(void)
{
    side_refresh();
    if (side_ta_lifted && !ui_keyboard_shown()) { side_ta_lifted = 0; lv_obj_align(side_ta, LV_ALIGN_TOP_LEFT, 0, 522); ui_mark_dirty(); }
    view_gps_frame();
    uint32_t now = tick_ms(), gen = hub_gps_gen();
    if (gen == seen_gen && hub_nav_gen() == seen_nav && now - last_paint < 1000) return;
    seen_gen = gen; seen_nav = hub_nav_gen(); last_paint = now;
    paint();
}

/* 1 Hz, always: trip meter + SD log */
void view_gps_slow(void)
{
    gps_fix_t g; int st = hub_gps_best(&g, prefer_name());
    if (st != 1) return;
    static uint32_t last_ms = 0;
    if (g.ms == last_ms) return;            /* no new fix this second */
    last_ms = g.ms;
    int mph = (int)(g.mph + 0.5);
    if (mph > max_mph) max_mph = mph;
    if (mph >= 2) {
        moving_s++; speed_sum += g.mph; speed_n++;
        if (have_last) { double d = hav_m(last_lat, last_lon, g.lat, g.lon); if (d < 1000) trip_m += d; }
    }
    last_lat = g.lat; last_lon = g.lon; have_last = 1;

    if (g_cfg.gps_log) {
        sd_status_t sd; sd_status(&sd);
        if (!sd.mounted) return;
        time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm);
        char path[64]; snprintf(path, sizeof path, "/mnt/sd/bimo/gps/%04d%02d%02d.csv", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
        mkdir("/mnt/sd/bimo", 0777); mkdir("/mnt/sd/bimo/gps", 0777);
        int fresh = !file_exists(path);
        FILE *f = fopen(path, "a");
        if (!f) return;
        if (fresh) fputs("utc,src,fix,sats,lat,lon,alt_m,mph,hdg,hdop\n", f);
        char utc[12]; if (g.utc[0]) strncpy(utc, g.utc, 11), utc[11] = 0; else snprintf(utc, sizeof utc, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
        fprintf(f, "%s,%s,%d,%d,%.6f,%.6f,%.1f,%.1f,%.1f,%.1f\n", utc, g.src, g.fix, g.sats, g.lat, g.lon, g.has_alt ? g.alt_m : 0.0, g.mph, g.has_hdg ? g.hdg : g.course, g.hdop);
        fclose(f);
        strncpy(log_path, path, sizeof log_path - 1); log_rows++;
    }
}
