/* view_deck.c - HOME (view index V_DECK). Three pages:
 *  - the drive page, shown whenever HOME is selected: one big NAVIGATE tile (next turn, speed), six place buttons (three
 *    favourites, two recent lookups, PLACES) and a large tile for every other view with its state in a line or two.
 *    Everything on it is sized to be hit without aiming and acts on touch-down;
 *  - the PLACES page: every favourite and recent lookup as a full-width row, NEW DESTINATION, and EDIT to save a lookup
 *    as a favourite or remove one;
 *  - the status page (the STATUS tile): the former dashboard - links, nodes, events, camera boxes, BIMO quick telemetry,
 *    system meters, radar status. */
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
    ui_text_color(l, C_FG2);
    return l;
}

/* ======================= the drive page ======================= */
#define DL_W   680                      /* left block: navigation */
#define DR_X   692                      /* right block: the other views, 4 x 2 (692 + 4 x 174 + 3 x 12 = CONTENT_W) */
#define TILE_W 174
#define TILE_H 318
#define DEST_W 218                      /* six place buttons under NAVIGATE, 3 x 2 */
#define DEST_H 152
static lv_obj_t *pg_drive, *pg_places, *pg_status;
static lv_obj_t *nv_head, *nv_line1, *nv_line2, *nv_speed, *nv_limit, *nv_stop, *nv_speak;
static lv_obj_t *dest_btn[6], *dest_cap[6], *dest_lbl[6];
static int dest_rec[2] = { -1, -1 };    /* which lookups the two RECENT buttons show (the favourites above them are skipped) */
enum { T_MIRROR, T_CAMS, T_RADAR, T_BIMO, T_DECKPC, T_STUDIO, T_SYSTEM, T_STATUS, T_N };
static const struct { int view; const char *icon, *name; } TILES[T_N] = {
    { V_MIRROR,    LV_SYMBOL_IMAGE,    "MIRROR"  }, { V_CAMS,   LV_SYMBOL_VIDEO, "CAMS" },
    { V_RADAR,     LV_SYMBOL_WARNING,  "RADAR"   }, { V_BIMO,   LV_SYMBOL_EYE_OPEN, "BIMO" },
    { V_CYBERDECK, LV_SYMBOL_KEYBOARD, "DECK PC" }, { V_STUDIO, LV_SYMBOL_AUDIO, "STUDIO" },
    { V_SYSTEM,    LV_SYMBOL_SETTINGS, "SYSTEM"  }, { -1,       LV_SYMBOL_LIST,  "STATUS" },
};
static lv_obj_t *tl_icon[T_N], *tl_sub[T_N];
static void places_refresh(void);
static void drive_refresh(void);

static lv_obj_t *page(lv_obj_t *parent)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, lv_pct(100), lv_pct(100)); lv_obj_set_pos(p, 0, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_pad_all(p, 0, 0); lv_obj_set_style_radius(p, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}
static void show_page(lv_obj_t *pg)
{
    lv_obj_t *all[3] = { pg_drive, pg_places, pg_status };
    for (int i = 0; i < 3; i++) if (all[i]) { if (all[i] == pg) lv_obj_clear_flag(all[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(all[i], LV_OBJ_FLAG_HIDDEN); }
    if (pg == pg_places) places_refresh();
}
/* a drive target: a button that reacts to touch-down. Pressed, it keeps its own colours (lighter panel, accent border)
 * so the coloured icon and the status lines stay readable under the finger. */
static lv_obj_t *target(lv_obj_t *p, int x, int y, int w, int h, const char *name, lv_color_t accent, lv_event_cb_t cb, void *ud)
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
static void go_place(const char *place) { if (view_gps_go(place) == 0) ui_show_view(V_GPS); }
static void nav_tile_cb(lv_event_t *e) { (void)e; ui_show_view(V_GPS); ui_tap_done(); }
static void nav_stop_cb(lv_event_t *e) { (void)e; view_gps_stop(); }
static void tile_cb(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    if (v < 0) show_page(pg_status); else ui_show_view(v);
    ui_tap_done();
}
/* the six place buttons: three favourites, two recent lookups, PLACES. An empty one leads to where it can be filled. */
static void dest_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 3) { if (g_cfg.nav_fav[i][0]) go_place(g_cfg.nav_fav[i]); else show_page(pg_places); }
    else if (i < 5) { int r = dest_rec[i - 3]; if (r >= 0) go_place(g_cfg.nav_recent[r]); else { ui_show_view(V_GPS); view_gps_search(); } }
    else show_page(pg_places);
    ui_tap_done();
}
static void drive_build(lv_obj_t *c)
{
    /* ---- NAVIGATE: the biggest thing on the screen ---- */
    lv_obj_t *nt = target(c, 0, 0, DL_W, 316, "NAVIGATE", C_ACCENT, nav_tile_cb, NULL);
    lv_obj_set_style_border_color(nt, C_ACCENT, 0); lv_obj_set_style_border_width(nt, 2, 0);
    lv_obj_t *l = lv_obj_get_child(nt, 0);
    lv_obj_set_style_text_font(l, F_XL, 0); lv_obj_set_style_text_letter_space(l, 3, 0); lv_obj_align(l, LV_ALIGN_TOP_LEFT, 96, 34);
    l = ui_label(nt, LV_SYMBOL_GPS, F_HUGE, C_ACCENT); lv_obj_align(l, LV_ALIGN_TOP_LEFT, 28, 24);
    nv_speed = ui_label(nt, "--", F_HUGE, C_FG); lv_obj_align(nv_speed, LV_ALIGN_TOP_RIGHT, -96, 22);
    l = ui_label(nt, "MPH", F_MD, C_MUTED); lv_obj_align(l, LV_ALIGN_TOP_RIGHT, -28, 48);
    nv_limit = ui_label(nt, "", F_MD, C_FG2); lv_obj_align(nv_limit, LV_ALIGN_TOP_RIGHT, -28, 84);
    nv_head = ui_label(nt, "Open the map", F_XXL, C_FG);              /* distance to the next turn, or the invitation */
    lv_obj_align(nv_head, LV_ALIGN_TOP_LEFT, 28, 112);
    nv_line1 = ui_label(nt, "", F_XL, C_FG);                          /* the next turn, two lines at most */
    lv_obj_set_width(nv_line1, DL_W - 56); lv_obj_set_height(nv_line1, 70); lv_label_set_long_mode(nv_line1, LV_LABEL_LONG_WRAP);
    lv_obj_align(nv_line1, LV_ALIGN_TOP_LEFT, 28, 170);
    nv_line2 = ui_label(nt, "", F_LG, C_FG2);
    lv_obj_set_width(nv_line2, DL_W - 56); lv_label_set_long_mode(nv_line2, LV_LABEL_LONG_DOT);
    lv_obj_align(nv_line2, LV_ALIGN_TOP_LEFT, 28, 264);
    /* STOP ROUTE sits in the tile while a route runs. It acts on release like the other action buttons: only the
     * view-opening targets fire on touch-down. */
    nv_stop = ui_button(nt, LV_SYMBOL_STOP "  STOP ROUTE", 230, 72, C_ALERT);
    lv_obj_set_style_border_color(nv_stop, C_ALERT, 0); lv_obj_set_style_border_width(nv_stop, 2, 0); lv_obj_set_style_radius(nv_stop, 8, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(nv_stop, 0), F_LG, 0);
    lv_obj_align(nv_stop, LV_ALIGN_BOTTOM_RIGHT, -16, -16);
    lv_obj_add_event_cb(nv_stop, nav_stop_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(nv_stop, LV_OBJ_FLAG_HIDDEN);
    nv_speak = view_gps_speak_button(nt, 230, 72);
    lv_obj_set_style_radius(nv_speak, 8, 0); lv_obj_set_style_text_font(lv_obj_get_child(nv_speak, 0), F_LG, 0);
    lv_obj_align(nv_speak, LV_ALIGN_BOTTOM_RIGHT, -16, -16);

    /* ---- places: FAVORITE x3, RECENT x2, PLACES ---- */
    for (int i = 0; i < 6; i++) {
        lv_color_t col = i < 3 ? C_ACCENT : i < 5 ? C_OK : C_INFO;
        dest_btn[i] = target(c, (i % 3) * (DEST_W + 13), 332 + (i / 3) * (DEST_H + 12), DEST_W, DEST_H, "", col, dest_cb, (void *)(intptr_t)i);
        dest_lbl[i] = lv_obj_get_child(dest_btn[i], 0);
        lv_obj_set_style_text_font(dest_lbl[i], F_LG, 0); lv_obj_set_style_text_letter_space(dest_lbl[i], 0, 0);
        lv_obj_set_width(dest_lbl[i], DEST_W - 28); lv_obj_set_height(dest_lbl[i], 100); lv_label_set_long_mode(dest_lbl[i], LV_LABEL_LONG_WRAP);
        lv_obj_align(dest_lbl[i], LV_ALIGN_TOP_LEFT, 14, 42);
        dest_cap[i] = ui_caption(dest_btn[i], i < 3 ? "FAVORITE" : i < 5 ? "RECENT" : "ALL PLACES");
        ui_text_color(dest_cap[i], col); lv_obj_align(dest_cap[i], LV_ALIGN_TOP_LEFT, 14, 14);
    }

    /* ---- every other view: a tile with its state ---- */
    for (int i = 0; i < T_N; i++) {
        lv_obj_t *b = target(c, DR_X + (i % 4) * (TILE_W + 12), (i / 4) * (TILE_H + 12), TILE_W, TILE_H, TILES[i].name, C_ACCENT, tile_cb, (void *)(intptr_t)TILES[i].view);
        lv_obj_t *nm = lv_obj_get_child(b, 0);
        lv_obj_set_style_text_font(nm, F_XL, 0); lv_obj_set_style_text_letter_space(nm, 0, 0); lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 16, 96);
        tl_icon[i] = ui_label(b, TILES[i].icon, F_HUGE, C_FG2); lv_obj_align(tl_icon[i], LV_ALIGN_TOP_LEFT, 16, 24);
        tl_sub[i] = ui_label(b, "", F_LG, C_FG2);
        lv_obj_set_width(tl_sub[i], TILE_W - 26); lv_obj_set_height(tl_sub[i], 164); lv_label_set_long_mode(tl_sub[i], LV_LABEL_LONG_WRAP);
        lv_obj_align(tl_sub[i], LV_ALIGN_TOP_LEFT, 16, 142);
    }
}
static void tile_set(int i, const char *txt, lv_color_t col) { ui_text(tl_sub[i], txt); ui_text_color(tl_icon[i], col); }
/* the drive page's texts: called once a second and whenever the hub's navigation / position / radar state moves */
static void drive_refresh(void)
{
    char b[160];
    nav_t nv; hub_nav(&nv);
    radar_t r; hub_radar(&r);
    road_t rd; hub_road(&rd);
    gps_fix_t g; int st = hub_gps_best(&g, "");
    int mph = gps_speed_mph();
    if (mph >= 0) ui_textf(nv_speed, "%d", mph); else ui_text(nv_speed, "--");
    int lim = (rd.ms && tick_ms() - rd.ms < 30000 && rd.limit > 0) ? rd.limit : r.limit;
    if (lim > 0) { ui_textf(nv_limit, "LIMIT %d", lim); ui_text_color(nv_limit, (mph > lim + 5) ? C_ALERT : C_FG2); } else ui_text(nv_limit, "");
    ui_text_color(nv_speed, (lim > 0 && mph > lim + 5) ? C_ALERT : C_FG);
    if (nv.active) {
        int nofix = !strncmp(nv.status, "waiting for GPS", 15);          /* a route planned from the last known position: nothing is guided yet */
        ui_text(nv_head, nofix ? "Waiting for GPS" : nv.dist[0] ? nv.dist : "On route"); ui_text_color(nv_head, nofix ? C_FG2 : C_ACCENT);
        ui_text(nv_line1, nv.step[0] && strcmp(nv.step, "--") ? nv.step : "waiting for a fix");
        ui_textf(nv_line2, "ETA %s  ·  %s  ·  to %s", nv.eta, nv.remaining, nv.dest);    /* the name is what gets cut short beside STOP ROUTE */
    } else {
        ui_text(nv_head, "Open the map"); ui_text_color(nv_head, C_FG);
        ui_text(nv_line1, "");
        if (st < 0) ui_text(nv_line2, "no position source yet");
        else if (st == 0) ui_textf(nv_line2, "%s: waiting for a fix  ·  %d satellites", g.src, g.sats);
        else ui_textf(nv_line2, "%s fix  ·  %d satellites%s%s", g.src, g.sats, nv.where[0] ? "  ·  " : "", nv.where);
    }
    int stop_shown = !lv_obj_has_flag(nv_stop, LV_OBJ_FLAG_HIDDEN);
    if (nv.active != stop_shown) {
        if (nv.active) lv_obj_clear_flag(nv_stop, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(nv_stop, LV_OBJ_FLAG_HIDDEN);
        if (nv.active) lv_obj_add_flag(nv_speak, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(nv_speak, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(nv_line2, nv.active ? DL_W - 56 - 246 : DL_W - 56);     /* the line stops short of the button */
    }
    /* places */
    for (int i = 0; i < 3; i++) {
        int have = g_cfg.nav_fav[i][0] != 0;
        ui_text(dest_lbl[i], have ? g_cfg.nav_fav[i] : "save one in PLACES");
        ui_text_color(dest_lbl[i], have ? C_FG : C_MUTED);
    }
    int n = 0; dest_rec[0] = dest_rec[1] = -1;
    for (int k = 0; k < NAV_PLACES && n < 2; k++) {
        const char *t = g_cfg.nav_recent[k]; if (!t[0]) continue;
        int shown = 0; for (int f = 0; f < 3; f++) if (g_cfg.nav_fav[f][0] && !strcasecmp(g_cfg.nav_fav[f], t)) shown = 1;
        if (!shown) dest_rec[n++] = k;
    }
    for (int j = 0; j < 2; j++) {
        ui_text(dest_lbl[3 + j], dest_rec[j] >= 0 ? g_cfg.nav_recent[dest_rec[j]] : LV_SYMBOL_KEYBOARD "  new destination");
        ui_text_color(dest_lbl[3 + j], dest_rec[j] >= 0 ? C_FG : C_MUTED);
    }
    ui_text(dest_lbl[5], LV_SYMBOL_LIST "  PLACES\nfavorites, lookups, new");
    ui_text_color(dest_lbl[5], C_INFO);

    /* tiles */
    mirror_src_t ms[6]; int ns = mirror_sources(ms, 6), act = mirror_active(), shown = 0, screens = 0;
    for (int i = 0; i < ns; i++) {
        if (!strcmp(ms[i].role, "map")) continue;
        screens++;
        if (ms[i].id == act) { snprintf(b, sizeof b, "%s\n%dx%d\n%d.%d fps", ms[i].name, ms[i].src_w, ms[i].src_h, ms[i].fps_x10 / 10, ms[i].fps_x10 % 10); shown = 1; }
    }
    if (shown) tile_set(T_MIRROR, b, C_OK);
    else if (screens) { snprintf(b, sizeof b, "%d screen%s waiting", screens, screens == 1 ? "" : "s"); tile_set(T_MIRROR, b, C_INFO); }
    else tile_set(T_MIRROR, "no phone or screen", C_FG2);

    int rear = cam_mode(g_rear) != CAM_OFF && cam_has_signal(g_rear);
    snprintf(b, sizeof b, "%s%s", rear ? "rear camera has a picture" : g_cfg.rear_takeover ? "standby\nrear opens by itself" : "standby",
             g_cfg.front_cam ? "" : "\nfront: off");
    tile_set(T_CAMS, b, rear ? C_OK : C_FG2);

    hub_client_t hc;
    int has_radar = hub_client_by_role("radar", &hc) == 0 || (r.band[0] && strcmp(r.band, "-"));
    if (r.alert) { snprintf(b, sizeof b, "ALERT\n%s  %s", r.band, r.dir); tile_set(T_RADAR, b, C_ALERT); }
    else if (has_radar) tile_set(T_RADAR, r.muted ? "armed\nmuted" : "armed\nscanning", C_OK);
    else tile_set(T_RADAR, "no detector", C_FG2);
    ui_text_color(tl_sub[T_RADAR], r.alert ? C_ALERT : C_FG2);

    static const struct { int tile; const char *role; } NODE[3] = { { T_BIMO, "bimo" }, { T_DECKPC, "deck" }, { T_STUDIO, "studio" } };
    for (int k = 0; k < 3; k++) {
        if (hub_client_by_role(NODE[k].role, &hc) == 0) {
            int o = snprintf(b, sizeof b, "%s\nonline", hc.name);
            for (int i = 0; i < hc.ntelem && i < 2 && o < (int)sizeof b - 48; i++) {
                if (hc.telem[i].is_text) o += snprintf(b + o, sizeof b - (size_t)o, "\n%s %s", hc.telem[i].label, hc.telem[i].text);
                else o += snprintf(b + o, sizeof b - (size_t)o, "\n%s %.*f%s", hc.telem[i].label, hc.telem[i].v == (int)hc.telem[i].v ? 0 : 1, hc.telem[i].v, hc.telem[i].unit);
            }
            tile_set(NODE[k].tile, b, C_OK);
        } else tile_set(NODE[k].tile, "offline", C_FG2);
    }
    snprintf(b, sizeof b, "%d\xC2\xB0" "C\n%s", g_sys.temp_c,
             g_net.wifi_up && g_net.wifi_ip[0] ? g_net.wifi_ip : !strcmp(g_net.wifi_mode, "off") ? "wifi off" : "wifi starting");
    tile_set(T_SYSTEM, b, g_sys.temp_c >= 75 ? C_ALERT : g_sys.temp_c >= 70 ? C_WARN : C_FG2);
    hub_client_t all[HUB_MAX_CLIENTS]; int nh = hub_clients(all, HUB_MAX_CLIENTS);
    snprintf(b, sizeof b, "%d node%s\nlinks\nevents\nmeters", nh, nh == 1 ? "" : "s");
    tile_set(T_STATUS, b, nh ? C_OK : C_FG2);
}

/* ======================= the PLACES page: favourites and recent lookups ======================= */
#define PL_COL_W 706
#define PL_ROW_H 88
#define PL_Y0    76
#define PL_ACT_W 150
static lv_obj_t *pl_row[2][NAV_PLACES], *pl_act[2][NAV_PLACES], *pl_none[2], *pl_edit;
static int pl_editing = 0;              /* EDIT on: rows do not start a route, each shows REMOVE (favourite) or SAVE (lookup) */
static const char *pl_text(int col, int i) { return col ? g_cfg.nav_recent[i] : g_cfg.nav_fav[i]; }
static void pl_go_cb(lv_event_t *e)
{
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (!pl_editing) go_place(pl_text(k / 10, k % 10));
    ui_tap_done();
}
static void pl_act_cb(lv_event_t *e)
{
    int k = (int)(intptr_t)lv_event_get_user_data(e), col = k / 10, i = k % 10;
    if (col) {
        int r = places_fav_add(g_cfg.nav_recent[i]);
        if (r == 0) ui_toast("PLACES", "saved as a favorite", C_OK);
        else if (r < 0) ui_toast("PLACES", "all six favorites are taken: remove one first", C_WARN);
    } else places_fav_remove(i);
    places_refresh(); drive_refresh();
}
static void pl_edit_cb(lv_event_t *e) { (void)e; pl_editing = lv_obj_has_state(pl_edit, LV_STATE_CHECKED); places_refresh(); }
static void pl_new_cb(lv_event_t *e) { (void)e; ui_show_view(V_GPS); view_gps_search(); }
static void places_build(lv_obj_t *c)
{
    static const char *head[2] = { "FAVORITES", "RECENT LOOKUPS" };
    static const char *none[2] = { "nothing saved yet\nEDIT, then SAVE a recent lookup", "no lookups yet\nNEW DESTINATION starts one" };
    for (int col = 0; col < 2; col++) {
        int x = col * (PL_COL_W + 12);
        lv_color_t ac = col ? C_OK : C_ACCENT;
        lv_obj_t *h = ui_label(c, head[col], F_LG, ac); lv_obj_set_style_text_letter_space(h, 3, 0); lv_obj_set_pos(h, x + 6, 24);
        pl_none[col] = ui_label(c, none[col], F_LG, C_MUTED); lv_obj_set_pos(pl_none[col], x + 24, PL_Y0 + 24);
        for (int i = 0; i < NAV_PLACES; i++) {
            int y = PL_Y0 + i * (PL_ROW_H + 8);
            lv_obj_t *b = target(c, x, y, PL_COL_W, PL_ROW_H, "", ac, pl_go_cb, (void *)(intptr_t)(col * 10 + i));
            lv_obj_t *l = lv_obj_get_child(b, 0);
            lv_obj_set_style_text_font(l, F_XL, 0); lv_obj_set_style_text_letter_space(l, 0, 0);
            lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_size(l, PL_COL_W - 100, 34); lv_obj_align(l, LV_ALIGN_LEFT_MID, 76, 0);
            lv_obj_t *ic = ui_label(b, col ? LV_SYMBOL_REFRESH : LV_SYMBOL_GPS, F_XL, ac); lv_obj_align(ic, LV_ALIGN_LEFT_MID, 24, 0);
            pl_row[col][i] = b;
            pl_act[col][i] = ui_button(c, col ? "SAVE" : "REMOVE", PL_ACT_W, PL_ROW_H, col ? C_ACCENT : C_ALERT);
            lv_obj_set_pos(pl_act[col][i], x + PL_COL_W - PL_ACT_W, y);
            lv_obj_set_style_border_color(pl_act[col][i], col ? C_ACCENT : C_ALERT, 0); lv_obj_set_style_radius(pl_act[col][i], 10, 0);
            lv_obj_set_style_text_font(lv_obj_get_child(pl_act[col][i], 0), F_LG, 0);
            lv_obj_add_event_cb(pl_act[col][i], pl_act_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(col * 10 + i));
        }
    }
    pl_edit = ui_toggle(c, "EDIT", 150, 60, C_ACCENT); lv_obj_set_pos(pl_edit, CONTENT_W - 150, 6);
    lv_obj_set_style_text_font(lv_obj_get_child(pl_edit, 0), F_LG, 0);
    lv_obj_add_event_cb(pl_edit, pl_edit_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *nb = ui_button(c, LV_SYMBOL_KEYBOARD "  NEW DESTINATION", 290, 60, C_INFO); lv_obj_set_pos(nb, CONTENT_W - 150 - 12 - 290, 6);
    lv_obj_set_style_text_font(lv_obj_get_child(nb, 0), F_LG, 0);
    lv_obj_add_event_cb(nb, pl_new_cb, LV_EVENT_CLICKED, NULL);
}
static void places_refresh(void)
{
    for (int col = 0; col < 2; col++) {
        int any = 0;
        for (int i = 0; i < NAV_PLACES; i++) {
            const char *t = pl_text(col, i); int have = t[0] != 0; any |= have;
            int act = pl_editing && have && !(col && places_is_fav(t));          /* a lookup that is already a favourite has nothing to save */
            if (have) lv_obj_clear_flag(pl_row[col][i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(pl_row[col][i], LV_OBJ_FLAG_HIDDEN);
            if (act) lv_obj_clear_flag(pl_act[col][i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(pl_act[col][i], LV_OBJ_FLAG_HIDDEN);
            int w = pl_editing ? PL_COL_W - PL_ACT_W - 10 : PL_COL_W;
            if (lv_obj_get_width(pl_row[col][i]) != w) { lv_obj_set_width(pl_row[col][i], w); lv_obj_set_width(lv_obj_get_child(pl_row[col][i], 0), w - 100); }
            ui_text(lv_obj_get_child(pl_row[col][i], 0), t);
        }
        if (any) lv_obj_add_flag(pl_none[col], LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(pl_none[col], LV_OBJ_FLAG_HIDDEN);
    }
}

/* ======================= the status page (the former dashboard) ======================= */
static void status_build(lv_obj_t *c)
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

/* The cameras are in standby on this view (ui_set_cam_pause_for_view): the boxes show STANDBY and a tap opens CAMS,
 * which starts them. A picture only appears here while something holds the cameras on (a snapshot from the hub). */
static void update_cam(cam_t *cam, lv_obj_t *cv, uint32_t *buf, uint32_t *seq, int w, int h, lv_obj_t *pill, int slot)
{
    static int8_t was[2] = { -1, -1 };
    int sig = cam_mode(cam) != CAM_LIVE ? 2 : cam_has_signal(cam);      /* 2 = standby */
    if (sig == 1) {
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
        if (sig != 1) { for (int i = 0; i < w * h; i++) buf[i] = 0xff05070au; lv_obj_invalidate(cv); *seq = 0; }
        ui_set_pill(pill, sig == 1 ? "LIVE" : sig == 2 ? "STANDBY" : "NO SIGNAL", sig == 1 ? C_OK : C_MUTED);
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
        ui_text(lbl_radar_state, b);
        ui_text_color(lbl_radar_state, (!strcasecmp(r.band, "Ka") || !strcasecmp(r.band, "Laser")) ? C_ALERT : C_WARN);
        ui_text(lbl_radar_last, r.text[0] ? r.text : b);
        ui_text_color(lbl_radar_last, C_FG);
    } else if (has) {
        if (r.band[0] && strcmp(r.band, "-") && r.freq > 0.001)
            snprintf(b, sizeof b, "%s  %.3f GHz  ·  %s", r.band, r.freq, r.muted ? "muted" : "scanning");
        else
            snprintf(b, sizeof b, "%s", r.muted ? "armed  ·  muted" : "armed  ·  scanning");
        ui_text(lbl_radar_state, b);
        ui_text_color(lbl_radar_state, C_OK);
        if (r.text[0]) {
            ui_text(lbl_radar_last, r.text);
            ui_text_color(lbl_radar_last, C_FG2);
        } else if (r.count) {
            char ag[16], lb[96];
            snprintf(lb, sizeof lb, "last: %s %.3f GHz %s (%s ago)", r.band, r.freq, r.dir, fmt_age(tick_ms() - r.ms, ag, sizeof ag));
            ui_text(lbl_radar_last, lb);
            ui_text_color(lbl_radar_last, C_MUTED);
        } else {
            ui_text(lbl_radar_last, "no alerts since boot");
            ui_text_color(lbl_radar_last, C_MUTED);
        }
    } else {
        ui_text(lbl_radar_state, "no detector");
        ui_text_color(lbl_radar_state, C_MUTED);
        ui_text(lbl_radar_last, "no alerts since boot");
        ui_text_color(lbl_radar_last, C_MUTED);
    }
    ui_textf(kv_radar_count, "%u", r.count);
    ui_text(kv_radar_mode, r.mode[0] ? r.mode : "-");
    if (r.muted) lv_obj_add_state(btn_mute, LV_STATE_CHECKED); else lv_obj_clear_state(btn_mute, LV_STATE_CHECKED);
    ui_mark_dirty();
}

void view_deck_build(lv_obj_t *c)
{
    pg_status = page(c); status_build(pg_status); lv_obj_add_flag(pg_status, LV_OBJ_FLAG_HIDDEN);
    pg_places = page(c); places_build(pg_places); lv_obj_add_flag(pg_places, LV_OBJ_FLAG_HIDDEN);
    pg_drive = page(c); drive_build(pg_drive);
}
/* selecting HOME (also while it is already shown) always lands on the drive page, with EDIT off */
void view_deck_shown(int visible)
{
    if (!visible || !pg_drive) return;
    if (pl_editing) { pl_editing = 0; lv_obj_clear_state(pl_edit, LV_STATE_CHECKED); }
    show_page(pg_drive);
}

void view_deck_tick(void)
{
    update_cam(g_front, cv_prev, buf_prev, &seq_prev, PREV_W, PREV_H, pill_prev, 0);
    update_cam(g_rear, cv_thumb, buf_thumb, &seq_thumb, THUMB_W, THUMB_H, pill_thumb, 1);
    update_deck_radar(0);
    static uint32_t s_nav, s_gps, s_hub, s_mir, s_rad, s_road, s_pl;
    radar_t r; hub_radar(&r);
    uint32_t a = hub_nav_gen(), b = hub_gps_gen(), c = hub_gen(), d = mirror_gen(), e = hub_road_gen(), f = places_gen();
    if (a != s_nav || b != s_gps || c != s_hub || d != s_mir || r.gen != s_rad || e != s_road || f != s_pl) {
        s_nav = a; s_gps = b; s_hub = c; s_mir = d; s_rad = r.gen; s_road = e; s_pl = f;
        drive_refresh();
    }
}

void view_deck_slow(void)
{
    char b[96];
    /* links */
    if (!strcmp(g_net.wifi_mode, "ap")) {
        ui_textf(kv_wifi, "AP  %s", g_net.wifi_ssid);
        ui_textf(kv_wifi2, "%s  ·  %d client%s", g_net.wifi_up ? g_net.wifi_ip : "starting", g_net.wifi_clients, g_net.wifi_clients == 1 ? "" : "s");
    } else if (!strcmp(g_net.wifi_mode, "sta")) {
        ui_textf(kv_wifi, "STA  %s", g_net.wifi_ssid[0] ? g_net.wifi_ssid : "-");
        ui_textf(kv_wifi2, "%s  ·  %d dBm", g_net.sta_connected ? g_net.wifi_ip : "not connected", g_net.wifi_rssi);
    } else { ui_text(kv_wifi, "off"); ui_text(kv_wifi2, g_net.phase); }
    ui_text_color(kv_wifi, g_net.wifi_up && (strcmp(g_net.wifi_mode, "sta") || g_net.sta_connected) ? C_OK : C_WARN);
    if (g_net.usb_up) { ui_textf(kv_usb, "NCM %s  ·  %s", g_net.usb_ip, g_net.usb_link ? "host attached" : "no host"); ui_text_color(kv_usb, g_net.usb_link ? C_OK : C_FG2); }
    else { ui_text(kv_usb, "tether off"); ui_text_color(kv_usb, C_MUTED); }

    mirror_src_t ms[6]; int n = mirror_sources(ms, 6); int act = mirror_active(); int found = 0;
    for (int i = 0; i < n; i++) if (ms[i].id == act) {
        ui_textf(kv_mirror, "%s  %dx%d  %d.%d fps", ms[i].name, ms[i].src_w, ms[i].src_h, ms[i].fps_x10 / 10, ms[i].fps_x10 % 10);
        ui_text_color(kv_mirror, C_OK); found = 1;
    }
    if (!found) { ui_textf(kv_mirror, "listening  :%d", PORT_MIRROR); ui_text_color(kv_mirror, C_MUTED); }

    sd_status_t sd; sd_status(&sd);
    if (sd.mounted) { ui_textf(kv_sd, "%s  %u.%u GB free of %u.%u", sd.fstype, sd.free_mb / 1024, (sd.free_mb % 1024) / 103, sd.total_mb / 1024, (sd.total_mb % 1024) / 103); ui_text_color(kv_sd, C_OK); }
    else { ui_text(kv_sd, sd.present ? "card not mounted" : "no card"); ui_text_color(kv_sd, C_MUTED); }
    /* nodes */
    hub_client_t hc[HUB_MAX_CLIENTS]; int nh = hub_clients(hc, HUB_MAX_CLIENTS);
    for (int i = 0; i < 6; i++) {
        if (i < nh) {
            lv_obj_clear_flag(node_rows[i], LV_OBJ_FLAG_HIDDEN);
            ui_text(node_lbl[i][0], hc[i].name);
            ui_set_pill(node_lbl[i][1], hc[i].role, !strcmp(hc[i].role, "radar") ? C_ALERT : !strcmp(hc[i].role, "bimo") ? C_ACCENT : !strcmp(hc[i].role, "studio") ? C_INFO : C_FG2);
            ui_textf(node_lbl[i][2], "%s  ·  %s", hc[i].ip, fmt_age(tick_ms() - hc[i].last_ms, b, sizeof b));
        } else lv_obj_add_flag(node_rows[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (nh) lv_obj_add_flag(kv_nodes, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(kv_nodes, LV_OBJ_FLAG_HIDDEN);

    /* events */
    hub_event_t ev[7]; int ne = hub_events(ev, 7);
    for (int i = 0; i < 7; i++) {
        if (i < ne) {
            ui_textf(ev_lbl[i], "%s  %s  %s", fmt_age(tick_ms() - ev[i].ms, b, sizeof b), ev[i].title, ev[i].msg);
            ui_text_color(ev_lbl[i], color_by_name(ev[i].lvl, C_FG2));
        } else ui_text(ev_lbl[i], "");
    }

    /* bimo quick telemetry */
    hub_client_t bc;
    if (hub_client_by_role("bimo", &bc) == 0) {
        ui_text(bimo_name, bc.name); ui_text_color(bimo_name, C_OK);
        for (int i = 0; i < 4; i++) {
            if (i < bc.ntelem) {
                ui_text(bimo_tiles[i][0], bc.telem[i].label);
                if (bc.telem[i].is_text) ui_text(bimo_tiles[i][1], bc.telem[i].text);
                else { snprintf(b, sizeof b, "%.*f%s", bc.telem[i].v == (int)bc.telem[i].v ? 0 : 1, bc.telem[i].v, bc.telem[i].unit); ui_text(bimo_tiles[i][1], b); }
            } else { ui_text(bimo_tiles[i][0], ""); ui_text(bimo_tiles[i][1], ""); }
        }
    } else {
        ui_text(bimo_name, "offline"); ui_text_color(bimo_name, C_MUTED);
        for (int i = 0; i < 4; i++) { ui_text(bimo_tiles[i][0], ""); ui_text(bimo_tiles[i][1], ""); }
        ui_text(bimo_tiles[0][0], "waiting for hub client");
    }

    /* system */
    lv_bar_set_value(bar_cpu, g_sys.cpu_pct, LV_ANIM_OFF); ui_textf(val_cpu, "%d%%", g_sys.cpu_pct);
    lv_bar_set_value(bar_mem, g_sys.mem_pct, LV_ANIM_OFF); ui_textf(val_mem, "%d / %d MB", g_sys.mem_used_mb, g_sys.mem_total_mb);
    int np = g_sys.net_kbps / 200; if (np > 100) np = 100;
    lv_bar_set_value(bar_net, np, LV_ANIM_OFF);
    if (g_sys.net_kbps >= 1000) ui_textf(val_net, "%d.%d Mbps", g_sys.net_kbps / 1000, (g_sys.net_kbps / 100) % 10);
    else ui_textf(val_net, "%d kbps", g_sys.net_kbps);
    ui_textf(kv_temp, "%d \xC2\xB0" "C", g_sys.temp_c);
    ui_text_color(kv_temp, g_sys.temp_c > 75 ? C_ALERT : g_sys.temp_c > 60 ? C_WARN : C_FG);
    ui_text(kv_up, fmt_uptime(g_sys.uptime_s, b, sizeof b));
    ui_textf(kv_load, "%d.%02d  ·  %d proc", g_sys.load_x100 / 100, g_sys.load_x100 % 100, g_sys.procs);

    /* radar */
    update_deck_radar(1);
    { gps_fix_t g; int st = hub_gps_best(&g, "");
      if (st < 0) { ui_text(kv_gps, "no source"); ui_text_color(kv_gps, C_MUTED); }
      else if (st == 0) { ui_textf(kv_gps, "%s  no fix  %d/%d sats", g.src, g.sats, g.vis); ui_text_color(kv_gps, C_WARN); }
      else { ui_textf(kv_gps, "%s  %d mph  %d sats", g.src, (int)(g.mph + 0.5), g.sats); ui_text_color(kv_gps, C_OK); } }
    drive_refresh();
}
