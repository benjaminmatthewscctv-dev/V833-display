/* view_deck.c - DECK: the home dashboard. Links, live front camera, rea
 * thumbnail, BIMO quick telemetry, system meters, radar status, event feed. */
#include "ui_internal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define PREV_W 600
#define PREV_H 338
#define THUMB_W 292
#define THUMB_H 164

static lv_obj_t *cv_prev, *cv_thumb, *pill_prev, *pill_thumb;
static uint32_t *buf_prev, *buf_thumb;
static uint32_t seq_prev, seq_thumb;
static lv_obj_t *kv_wifi, *kv_wifi2, *kv_usb, *kv_mirror, *kv_nodes, *kv_sd;
static lv_obj_t *node_rows[6]; static lv_obj_t *node_lbl[6][3];
static lv_obj_t *ev_lbl[7];
static lv_obj_t *bar_cpu, *bar_mem, *bar_net, *val_cpu, *val_mem, *val_net;
static lv_obj_t *kv_temp, *kv_up, *kv_load;
static lv_obj_t *lbl_radar_state, *lbl_radar_last, *kv_radar_count, *kv_radar_mode, *kv_gps;
static lv_obj_t *bimo_name, *bimo_tiles[4][2];
static lv_obj_t *btn_mute;

static void go_mirror(lv_event_t *e) { (void)e; ui_show_view(V_MIRROR); }
static void go_cams(lv_event_t *e) { (void)e; ui_show_view(V_CAMS); }
static void go_radar(lv_event_t *e) { (void)e; ui_show_view(V_RADAR); }
static void go_bimo(lv_event_t *e) { (void)e; ui_show_view(V_BIMO); }
static void mute_cb(lv_event_t *e) { (void)e; radar_t r; hub_radar(&r); hub_radar_mute(!r.muted); }

static lv_obj_t *cam_box(lv_obj_t *parent, int w, int h, const char *title, lv_obj_t **cv, uint32_t **buf, lv_obj_t **pill)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, w + 2, h + 30);
    lv_obj_set_style_bg_color(p, lv_color_hex(0x05070a), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, C_LINE, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_radius(p, 4, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t = ui_caption(p, title); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 8);
    *pill = ui_pill(p, "NO SIGNAL", C_MUTED); lv_obj_align(*pill, LV_ALIGN_TOP_RIGHT, -6, 4);
    *buf = calloc((size_t)w * h, 4);
    *cv = lv_canvas_create(p);
    lv_canvas_set_buffer(*cv, *buf, w, h, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_align(*cv, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(*cv, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_clear_flag(*cv, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    return p;
}

static lv_obj_t *section(lv_obj_t *p, const char *t)
{
    lv_obj_t *l = ui_caption(p, t);
    lv_obj_set_style_text_color(l, C_FG2, 0);
    return l;
}

void view_deck_build(lv_obj_t *c)
{
    /* ---- left column: links + nodes + events ---- */
    lv_obj_t *left = ui_panel(c, 418, CONTENT_H);
    lv_obj_set_pos(left, 0, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(left, 6, 0);
    section(left, "LINKS");
    ui_kv(left, "WIFI", &kv_wifi);
    ui_kv(left, "", &kv_wifi2);
    ui_kv(left, "USB-C", &kv_usb);
    ui_kv(left, "MIRROR", &kv_mirror);
    ui_kv(left, "SD CARD", &kv_sd);
    ui_divider(left);
    section(left, "NODES");
    for (int i = 0; i < 6; i++) {
        lv_obj_t *r = lv_obj_create(left);
        lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(r, 0, 0);
        lv_obj_set_style_pad_all(r, 0, 0); lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(r, lv_pct(100), 22);
        node_lbl[i][0] = ui_label(r, "", F_SM, C_FG); lv_obj_align(node_lbl[i][0], LV_ALIGN_LEFT_MID, 0, 0);
        node_lbl[i][1] = ui_pill(r, "", C_MUTED); lv_obj_align(node_lbl[i][1], LV_ALIGN_LEFT_MID, 150, 0);
        node_lbl[i][2] = ui_label(r, "", F_XS, C_MUTED); lv_obj_align(node_lbl[i][2], LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
        node_rows[i] = r;
    }
    kv_nodes = ui_label(left, "no nodes connected", F_SM, C_MUTED);
    ui_divider(left);
    section(left, "EVENTS");
    for (int i = 0; i < 7; i++) {
        ev_lbl[i] = ui_label(left, "", F_XS, C_FG2);
        lv_label_set_long_mode(ev_lbl[i], LV_LABEL_LONG_DOT);
        lv_obj_set_width(ev_lbl[i], lv_pct(100));
    }

    /* ---- centre: front camera + rear thumb + bimo quick telemetry ---- */
    lv_obj_t *fp = cam_box(c, PREV_W, PREV_H, "FRONT  ·  GC2083", &cv_prev, &buf_prev, &pill_prev);
    lv_obj_set_pos(fp, 430, 0);
    lv_obj_add_event_cb(fp, go_cams, LV_EVENT_CLICKED, NULL);

    lv_obj_t *rp = cam_box(c, THUMB_W, THUMB_H, "REAR  ·  AV IN", &cv_thumb, &buf_thumb, &pill_thumb);
    lv_obj_set_pos(rp, 430, PREV_H + 40);
    lv_obj_add_event_cb(rp, go_cams, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bp = ui_panel(c, 296, THUMB_H + 30);
    lv_obj_set_pos(bp, 430 + THUMB_W + 12, PREV_H + 40);
    lv_obj_set_style_pad_all(bp, 10, 0);
    lv_obj_add_flag(bp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(bp, go_bimo, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bt = ui_caption(bp, "BIMO"); lv_obj_align(bt, LV_ALIGN_TOP_LEFT, 0, 0);
    bimo_name = ui_label(bp, "offline", F_SM, C_MUTED); lv_obj_align(bimo_name, LV_ALIGN_TOP_RIGHT, 0, -2);
    for (int i = 0; i < 4; i++) {
        int x = (i % 2) * 140, y = 30 + (i / 2) * 72;
        bimo_tiles[i][0] = ui_caption(bp, ""); lv_obj_set_pos(bimo_tiles[i][0], x, y);
        bimo_tiles[i][1] = ui_label(bp, "", F_LG, C_FG); lv_obj_set_pos(bimo_tiles[i][1], x, y + 18);
    }

    /* ---- right column: system + radar + actions ---- */
    lv_obj_t *right = ui_panel(c, CONTENT_W - 430 - PREV_W - 14, CONTENT_H);
    lv_obj_set_pos(right, 430 + PREV_W + 14, 0);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(right, 6, 0);
    section(right, "SYSTEM  ·  V833");
    ui_meter(right, "CPU  A7 @1.2GHz", C_ACCENT, &bar_cpu, &val_cpu);
    ui_meter(right, "MEMORY", C_INFO, &bar_mem, &val_mem);
    ui_meter(right, "NETWORK", C_OK, &bar_net, &val_net);
    ui_kv(right, "SOC TEMP", &kv_temp);
    ui_kv(right, "UPTIME", &kv_up);
    ui_kv(right, "LOAD", &kv_load);
    ui_divider(right);
    section(right, "RADAR");
    lbl_radar_state = ui_label(right, "no detector", F_LG, C_MUTED);
    lbl_radar_last = ui_label(right, "", F_XS, C_MUTED);
    lv_label_set_long_mode(lbl_radar_last, LV_LABEL_LONG_DOT); lv_obj_set_width(lbl_radar_last, lv_pct(100));
    ui_kv(right, "ALERTS", &kv_radar_count);
    ui_kv(right, "MODE", &kv_radar_mode);
    ui_kv(right, "GPS", &kv_gps);
    ui_divider(right);
    section(right, "ACTIONS");
    lv_obj_t *row = ui_flex_row(right, lv_pct(100), 40, 8);
    lv_obj_add_event_cb(ui_button(row, "MIRROR", 90, 36, C_ACCENT), go_mirror, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_button(row, "CAMERAS", 90, 36, C_ACCENT), go_cams, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_button(row, "RADAR", 90, 36, C_ACCENT), go_radar, LV_EVENT_CLICKED, NULL);
    lv_obj_t *row2 = ui_flex_row(right, lv_pct(100), 40, 8);
    btn_mute = ui_toggle(row2, "MUTE RADAR", 140, 36, C_ALERT);
    lv_obj_add_event_cb(btn_mute, mute_cb, LV_EVENT_CLICKED, NULL);
}

static void update_cam(cam_t *cam, lv_obj_t *cv, uint32_t *buf, uint32_t *seq, int w, int h, lv_obj_t *pill, int slot)
{
    static int8_t was[2] = { -1, -1 };
    int sig = cam_has_signal(cam);
    if (sig) {
        uint32_t s; uint32_t *f = cam_frame(cam, &s);
        if (f && s != *seq) {
            *seq = s;
            int sw, sh; cam_size(cam, &sw, &sh);
            cam_blit_fit(f, sw, sh, buf, w, h);
            lv_obj_invalidate(cv); lv_refr_now(NULL);
        }
    }
    if (was[slot] != sig) {
        was[slot] = sig;
        if (!sig) { for (int i = 0; i < w * h; i++) buf[i] = 0xff05070au; lv_obj_invalidate(cv); }
        ui_set_pill(pill, sig ? "LIVE" : "NO SIGNAL", sig ? C_OK : C_MUTED);
        ui_mark_dirty();
    }
}

static void update_deck_radar(int force)
{
    static uint32_t seen_r = 0;
    radar_t r; hub_radar(&r);
    if (!force && r.gen == seen_r) return;
    seen_r = r.gen;
    hub_client_t rn;
    int has = hub_client_by_role("radar", &rn) == 0 || (r.band[0] && strcmp(r.band, "-"));
    char b[96];
    if (r.alert) {
        if (!strcasecmp(r.band, "Laser")) snprintf(b, sizeof b, "LASER ALERT  ·  %s", r.dir);
        else snprintf(b, sizeof b, "ALERT: %s  %.3f GHz  %s  [%d/9]", r.band, r.freq, r.dir, r.str);
        lv_label_set_text(lbl_radar_state, b);
        lv_obj_set_style_text_color(lbl_radar_state, (!strcasecmp(r.band, "Ka") || !strcasecmp(r.band, "Laser")) ? C_ALERT : C_WARN, 0);
        lv_label_set_text(lbl_radar_last, r.text[0] ? r.text : b);
        lv_obj_set_style_text_color(lbl_radar_last, C_FG, 0);
    } else if (has) {
        if (r.band[0] && strcmp(r.band, "-") && r.freq > 0.001)
            snprintf(b, sizeof b, "%s  %.3f GHz  ·  %s", r.band, r.freq, r.muted ? "muted" : "scanning");
        else
            snprintf(b, sizeof b, "%s", r.muted ? "armed  ·  muted" : "armed  ·  scanning");
        lv_label_set_text(lbl_radar_state, b);
        lv_obj_set_style_text_color(lbl_radar_state, C_OK, 0);
        if (r.text[0]) {
            lv_label_set_text(lbl_radar_last, r.text);
            lv_obj_set_style_text_color(lbl_radar_last, C_FG2, 0);
        } else if (r.count) {
            char ag[16], lb[96];
            snprintf(lb, sizeof lb, "last: %s %.3f GHz %s (%s ago)", r.band, r.freq, r.dir, fmt_age(tick_ms() - r.ms, ag, sizeof ag));
            lv_label_set_text(lbl_radar_last, lb);
            lv_obj_set_style_text_color(lbl_radar_last, C_MUTED, 0);
        } else {
            lv_label_set_text(lbl_radar_last, "no alerts since boot");
            lv_obj_set_style_text_color(lbl_radar_last, C_MUTED, 0);
        }
    } else {
        lv_label_set_text(lbl_radar_state, "no detector");
        lv_obj_set_style_text_color(lbl_radar_state, C_MUTED, 0);
        lv_label_set_text(lbl_radar_last, "no alerts since boot");
        lv_obj_set_style_text_color(lbl_radar_last, C_MUTED, 0);
    }
    lv_label_set_text_fmt(kv_radar_count, "%u", r.count);
    lv_label_set_text(kv_radar_mode, r.mode[0] ? r.mode : "-");
    if (r.muted) lv_obj_add_state(btn_mute, LV_STATE_CHECKED); else lv_obj_clear_state(btn_mute, LV_STATE_CHECKED);
    ui_mark_dirty();
}

void view_deck_tick(void)
{
    update_cam(g_front, cv_prev, buf_prev, &seq_prev, PREV_W, PREV_H, pill_prev, 0);
    update_cam(g_rear, cv_thumb, buf_thumb, &seq_thumb, THUMB_W, THUMB_H, pill_thumb, 1);
    update_deck_radar(0);
}

void view_deck_slow(void)
{
    char b[96];
    /* links */
    if (!strcmp(g_net.wifi_mode, "ap")) {
        lv_label_set_text_fmt(kv_wifi, "AP  %s", g_net.wifi_ssid);
        lv_label_set_text_fmt(kv_wifi2, "%s  ·  %d client%s", g_net.wifi_up ? g_net.wifi_ip : "starting", g_net.wifi_clients, g_net.wifi_clients == 1 ? "" : "s");
    } else if (!strcmp(g_net.wifi_mode, "sta")) {
        lv_label_set_text_fmt(kv_wifi, "STA  %s", g_net.wifi_ssid[0] ? g_net.wifi_ssid : "-");
        lv_label_set_text_fmt(kv_wifi2, "%s  ·  %d dBm", g_net.sta_connected ? g_net.wifi_ip : "not connected", g_net.wifi_rssi);
    } else { lv_label_set_text(kv_wifi, "off"); lv_label_set_text(kv_wifi2, g_net.phase); }
    lv_obj_set_style_text_color(kv_wifi, g_net.wifi_up && (strcmp(g_net.wifi_mode, "sta") || g_net.sta_connected) ? C_OK : C_WARN, 0);
    if (g_net.usb_up) { lv_label_set_text_fmt(kv_usb, "NCM %s  ·  %s", g_net.usb_ip, g_net.usb_link ? "host attached" : "no host"); lv_obj_set_style_text_color(kv_usb, g_net.usb_link ? C_OK : C_FG2, 0); }
    else { lv_label_set_text(kv_usb, "tether off"); lv_obj_set_style_text_color(kv_usb, C_MUTED, 0); }

    mirror_src_t ms[6]; int n = mirror_sources(ms, 6); int act = mirror_active(); int found = 0;
    for (int i = 0; i < n; i++) if (ms[i].id == act) {
        lv_label_set_text_fmt(kv_mirror, "%s  %dx%d  %d.%d fps", ms[i].name, ms[i].src_w, ms[i].src_h, ms[i].fps_x10 / 10, ms[i].fps_x10 % 10);
        lv_obj_set_style_text_color(kv_mirror, C_OK, 0); found = 1;
    }
    if (!found) { lv_label_set_text_fmt(kv_mirror, "listening  :%d", PORT_MIRROR); lv_obj_set_style_text_color(kv_mirror, C_MUTED, 0); }

    sd_status_t sd; sd_status(&sd);
    if (sd.mounted) { lv_label_set_text_fmt(kv_sd, "%s  %u.%u GB free of %u.%u", sd.fstype, sd.free_mb / 1024, (sd.free_mb % 1024) / 103, sd.total_mb / 1024, (sd.total_mb % 1024) / 103); lv_obj_set_style_text_color(kv_sd, C_OK, 0); }
    else { lv_label_set_text(kv_sd, sd.present ? "card not mounted" : "no card"); lv_obj_set_style_text_color(kv_sd, C_MUTED, 0); }
    /* nodes */
    hub_client_t hc[HUB_MAX_CLIENTS]; int nh = hub_clients(hc, HUB_MAX_CLIENTS);
    for (int i = 0; i < 6; i++) {
        if (i < nh) {
            lv_obj_clear_flag(node_rows[i], LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(node_lbl[i][0], hc[i].name);
            ui_set_pill(node_lbl[i][1], hc[i].role, !strcmp(hc[i].role, "radar") ? C_ALERT : !strcmp(hc[i].role, "bimo") ? C_ACCENT : !strcmp(hc[i].role, "studio") ? C_INFO : C_FG2);
            lv_label_set_text_fmt(node_lbl[i][2], "%s  ·  %s", hc[i].ip, fmt_age(tick_ms() - hc[i].last_ms, b, sizeof b));
        } else lv_obj_add_flag(node_rows[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (nh) lv_obj_add_flag(kv_nodes, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(kv_nodes, LV_OBJ_FLAG_HIDDEN);

    /* events */
    hub_event_t ev[7]; int ne = hub_events(ev, 7);
    for (int i = 0; i < 7; i++) {
        if (i < ne) {
            lv_label_set_text_fmt(ev_lbl[i], "%s  %s  %s", fmt_age(tick_ms() - ev[i].ms, b, sizeof b), ev[i].title, ev[i].msg);
            lv_obj_set_style_text_color(ev_lbl[i], color_by_name(ev[i].lvl, C_FG2), 0);
        } else lv_label_set_text(ev_lbl[i], "");
    }

    /* bimo quick telemetry */
    hub_client_t bc;
    if (hub_client_by_role("bimo", &bc) == 0) {
        lv_label_set_text(bimo_name, bc.name); lv_obj_set_style_text_color(bimo_name, C_OK, 0);
        for (int i = 0; i < 4; i++) {
            if (i < bc.ntelem) {
                lv_label_set_text(bimo_tiles[i][0], bc.telem[i].label);
                if (bc.telem[i].is_text) lv_label_set_text(bimo_tiles[i][1], bc.telem[i].text);
                else { snprintf(b, sizeof b, "%.*f%s", bc.telem[i].v == (int)bc.telem[i].v ? 0 : 1, bc.telem[i].v, bc.telem[i].unit); lv_label_set_text(bimo_tiles[i][1], b); }
            } else { lv_label_set_text(bimo_tiles[i][0], ""); lv_label_set_text(bimo_tiles[i][1], ""); }
        }
    } else {
        lv_label_set_text(bimo_name, "offline"); lv_obj_set_style_text_color(bimo_name, C_MUTED, 0);
        for (int i = 0; i < 4; i++) { lv_label_set_text(bimo_tiles[i][0], ""); lv_label_set_text(bimo_tiles[i][1], ""); }
        lv_label_set_text(bimo_tiles[0][0], "waiting for hub client");
    }

    /* system */
    lv_bar_set_value(bar_cpu, g_sys.cpu_pct, LV_ANIM_OFF); lv_label_set_text_fmt(val_cpu, "%d%%", g_sys.cpu_pct);
    lv_bar_set_value(bar_mem, g_sys.mem_pct, LV_ANIM_OFF); lv_label_set_text_fmt(val_mem, "%d / %d MB", g_sys.mem_used_mb, g_sys.mem_total_mb);
    int np = g_sys.net_kbps / 200; if (np > 100) np = 100;
    lv_bar_set_value(bar_net, np, LV_ANIM_OFF);
    if (g_sys.net_kbps >= 1000) lv_label_set_text_fmt(val_net, "%d.%d Mbps", g_sys.net_kbps / 1000, (g_sys.net_kbps / 100) % 10);
    else lv_label_set_text_fmt(val_net, "%d kbps", g_sys.net_kbps);
    lv_label_set_text_fmt(kv_temp, "%d \xC2\xB0" "C", g_sys.temp_c);
    lv_obj_set_style_text_color(kv_temp, g_sys.temp_c > 75 ? C_ALERT : g_sys.temp_c > 60 ? C_WARN : C_FG, 0);
    lv_label_set_text(kv_up, fmt_uptime(g_sys.uptime_s, b, sizeof b));
    lv_label_set_text_fmt(kv_load, "%d.%02d  ·  %d proc", g_sys.load_x100 / 100, g_sys.load_x100 % 100, g_sys.procs);

    /* radar */
    update_deck_radar(1);
    { gps_fix_t g; int st = hub_gps_best(&g, "");
      if (st < 0) { lv_label_set_text(kv_gps, "no source"); lv_obj_set_style_text_color(kv_gps, C_MUTED, 0); }
      else if (st == 0) { lv_label_set_text_fmt(kv_gps, "%s  no fix  %d/%d sats", g.src, g.sats, g.vis); lv_obj_set_style_text_color(kv_gps, C_WARN, 0); }
      else { lv_label_set_text_fmt(kv_gps, "%s  %d mph  %d sats", g.src, (int)(g.mph + 0.5), g.sats); lv_obj_set_style_text_color(kv_gps, C_OK, 0); } }
}
