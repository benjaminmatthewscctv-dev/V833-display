/* view_cams.c - CAMS: large view of either camera, thumbnails, vision
 * readouts, grid overlay, rear auto-takeover, fullscreen. */
#include "ui_internal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define MAIN_W 1060
#define MAIN_H 596
#define TH_W 332
#define TH_H 187

static lv_obj_t *cv_main, *cv_th[2], *pill_main, *pill_th[2], *lbl_title, *grid[4], *btn_grid, *btn_take, *btn_full, *btn_front, *exit_full;
static lv_obj_t *kv_res, *kv_sig, *th_box[2];
static uint32_t *buf_main, *buf_th[2];
static uint32_t seq_main, seq_th[2];
static int sel = 0;              /* 0 front, 1 rear */
static int main_w = MAIN_W, main_h = MAIN_H;
static int rear_was_sig = 0, auto_focus = 0, take_prev = -1; static uint32_t rear_t0 = 0;   /* take_prev: the view the takeover interrupted */
static uint32_t fps_t0 = 0; static int fps_cnt = 0, fps_val = 0;

static cam_t *cam_of(int i) { return i ? g_rear : g_front; }
static const char *name_of(int i) { return i ? "REAR  ·  TP9950 AV IN" : "FRONT  ·  GC2083 MIPI"; }

static void select_cam(int i)
{
    sel = i;
    ui_text(lbl_title, name_of(i));
    for (int k = 0; k < 2; k++) lv_obj_set_style_border_color(th_box[k], k == i ? C_ACCENT : C_LINE, 0);
    seq_main = 0;
    ui_mark_dirty();
}
static void th_cb(lv_event_t *e) { select_cam((int)(intptr_t)lv_event_get_user_data(e)); }
static void grid_cb(lv_event_t *e) { (void)e; int on = lv_obj_has_state(btn_grid, LV_STATE_CHECKED); for (int i = 0; i < 4; i++) { if (on) lv_obj_clear_flag(grid[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(grid[i], LV_OBJ_FLAG_HIDDEN); } ui_mark_dirty(); }
static void take_cb(lv_event_t *e) { (void)e; g_cfg.rear_takeover = lv_obj_has_state(btn_take, LV_STATE_CHECKED); cfg_save(); ui_set_cam_pause_for_view(); }
/* FRONT CAM: lit = the front camera may run. Off, it stays closed everywhere (cfg front_cam), this view included. */
static void front_cb(lv_event_t *e)
{
    (void)e; g_cfg.front_cam = lv_obj_has_state(btn_front, LV_STATE_CHECKED); cfg_save();
    ui_set_cam_pause_for_view();
    if (!g_cfg.front_cam && sel == 0) select_cam(1);
}
static void place_grid(void)
{
    static lv_point_precise_t pts[4][2];
    int w = main_w, h = main_h;
    for (int i = 0; i < 4; i++) {
        if (i < 2) { pts[i][0].x = w * (i + 1) / 3; pts[i][0].y = 0; pts[i][1].x = w * (i + 1) / 3; pts[i][1].y = h; }
        else       { pts[i][0].x = 0; pts[i][0].y = h * (i - 1) / 3; pts[i][1].x = w; pts[i][1].y = h * (i - 1) / 3; }
        lv_line_set_points(grid[i], pts[i], 2);
        lv_obj_set_pos(grid[i], 0, 0);
    }
}
static void layout(int full)
{
    if (full) { main_w = UI_W; main_h = UI_H; lv_obj_set_pos(cv_main, 0, 0); lv_obj_clear_flag(exit_full, LV_OBJ_FLAG_HIDDEN); }
    else { main_w = MAIN_W; main_h = MAIN_H; lv_obj_set_pos(cv_main, 0, 28); lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN); }
    lv_canvas_set_buffer(cv_main, buf_main, main_w, main_h, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_set_size(cv_main, main_w, main_h);
    place_grid();
    seq_main = 0;
    ui_mark_dirty();
}
static void full_cb(lv_event_t *e) { (void)e; ui_fullscreen(1); layout(1); }
static void snap_cb(lv_event_t *e) { (void)e; ui_snapshot(sel); }
static void exit_full_cb(lv_event_t *e) { (void)e; auto_focus = 0; ui_fullscreen(0); layout(0); }
static void main_cb(lv_event_t *e) { (void)e; if (ui_is_fullscreen()) exit_full_cb(NULL); }

static lv_obj_t *thumb(lv_obj_t *parent, int idx, int y)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, TH_W + 2, TH_H + 30);
    lv_obj_set_pos(p, MAIN_W + 14, y);
    lv_obj_set_style_bg_color(p, lv_color_hex(0x05070a), 0); lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, C_LINE, 0); lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_radius(p, 4, 0); lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(p, th_cb, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    lv_obj_t *t = ui_caption(p, idx ? "REAR" : "FRONT"); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 8);
    pill_th[idx] = ui_pill(p, "NO SIGNAL", C_MUTED); lv_obj_align(pill_th[idx], LV_ALIGN_TOP_RIGHT, -6, 4);
    buf_th[idx] = calloc((size_t)TH_W * TH_H, 4);
    cv_th[idx] = lv_canvas_create(p);
    lv_canvas_set_buffer(cv_th[idx], buf_th[idx], TH_W, TH_H, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_align(cv_th[idx], LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(cv_th[idx], LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_clear_flag(cv_th[idx], LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

void view_cams_build(lv_obj_t *c)
{
    lbl_title = ui_label(c, name_of(0), F_SM, C_FG2);
    lv_obj_set_style_text_letter_space(lbl_title, 2, 0);
    lv_obj_set_pos(lbl_title, 2, 4);
    pill_main = ui_pill(c, "NO SIGNAL", C_MUTED);
    lv_obj_set_pos(pill_main, MAIN_W - 90, 0);

    buf_main = calloc((size_t)UI_W * UI_H, 4);
    cv_main = lv_canvas_create(c);
    lv_canvas_set_buffer(cv_main, buf_main, MAIN_W, MAIN_H, LV_COLOR_FORMAT_XRGB8888);
    lv_obj_set_pos(cv_main, 0, 28);
    lv_obj_add_flag(cv_main, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(cv_main, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cv_main, main_cb, LV_EVENT_CLICKED, NULL);
    for (int i = 0; i < 4; i++) {
        grid[i] = lv_line_create(cv_main);
        lv_obj_set_style_line_width(grid[i], 1, 0);
        lv_obj_set_style_line_color(grid[i], C_ACCENT, 0);
        lv_obj_set_style_line_opa(grid[i], LV_OPA_50, 0);
        lv_obj_add_flag(grid[i], LV_OBJ_FLAG_HIDDEN);
    }
    place_grid();
    exit_full = ui_button(c, LV_SYMBOL_CLOSE, 44, 36, C_ALERT);
    lv_obj_align(exit_full, LV_ALIGN_TOP_RIGHT, -8, 8);
    lv_obj_set_style_bg_opa(exit_full, LV_OPA_60, 0);
    lv_obj_add_event_cb(exit_full, exit_full_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(exit_full, LV_OBJ_FLAG_HIDDEN);

    th_box[0] = thumb(c, 0, 0);
    th_box[1] = thumb(c, 1, TH_H + 42);

    /* readouts on two lines, then six buttons a finger can find (the panel used to cut SNAPSHOT off at the bottom) */
    lv_obj_t *info = ui_panel(c, TH_W + 2, CONTENT_H - 2 * (TH_H + 42));
    lv_obj_set_pos(info, MAIN_W + 14, 2 * (TH_H + 42));
    lv_obj_set_style_pad_all(info, 9, 0);
    kv_res = ui_label(info, "", F_XS, C_FG2); lv_obj_set_pos(kv_res, 0, 0);
    kv_sig = ui_label(info, "", F_XS, C_FG2); lv_obj_set_pos(kv_sig, 0, 17);
    lv_obj_set_width(kv_res, TH_W - 18); lv_label_set_long_mode(kv_res, LV_LABEL_LONG_DOT);
    lv_obj_set_width(kv_sig, TH_W - 18); lv_label_set_long_mode(kv_sig, LV_LABEL_LONG_DOT);
    const int bw = (TH_W - 16 - 2 * 6) / 3, bh = 62;
    lv_obj_t *bt[6];
    bt[0] = btn_grid = ui_toggle(info, "GRID", bw, bh, C_ACCENT);
    bt[1] = btn_take = ui_toggle(info, "REAR AUTO", bw, bh, C_ACCENT);
    bt[2] = btn_full = ui_button(info, "FULL", bw, bh, C_ACCENT);
    bt[3] = ui_button(info, "SNAPSHOT", bw, bh, C_INFO);
    bt[4] = btn_front = ui_toggle(info, "FRONT CAM", bw, bh, C_OK);
    for (int i = 0; i < 5; i++) { lv_obj_set_pos(bt[i], (i % 3) * (bw + 6), 40 + (i / 3) * (bh + 6)); lv_obj_set_style_text_letter_space(lv_obj_get_child(bt[i], 0), 0, 0); }
    lv_obj_add_event_cb(btn_grid, grid_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(btn_take, take_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(btn_full, full_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(bt[3], snap_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(btn_front, front_cb, LV_EVENT_CLICKED, NULL);
    select_cam(0);
}

void view_cams_shown(int visible)
{
    if (visible) {
        if (g_cfg.rear_takeover) lv_obj_add_state(btn_take, LV_STATE_CHECKED); else lv_obj_clear_state(btn_take, LV_STATE_CHECKED);
        if (g_cfg.front_cam) lv_obj_add_state(btn_front, LV_STATE_CHECKED); else lv_obj_clear_state(btn_front, LV_STATE_CHECKED);
        if (!g_cfg.front_cam && sel == 0 && !auto_focus) select_cam(1);
        if (!auto_focus) layout(0);
    } else if (ui_is_fullscreen()) { ui_fullscreen(0); layout(0); }
}

static void update_one(cam_t *cam, lv_obj_t *cv, uint32_t *buf, uint32_t *seq, int w, int h, lv_obj_t *pill, int slot)
{
    static int8_t was[3] = { -1, -1, -1 };
    int sig = cam_mode(cam) != CAM_LIVE ? 2 : cam_has_signal(cam);      /* 2 = switched off (FRONT CAM) */
    if (sig == 1) {
        uint32_t s; uint32_t *f = cam_frame(cam, &s);
        if (f && s != *seq) {
            *seq = s; int sw, sh; cam_size(cam, &sw, &sh);
            cam_blit_fit(f, sw, sh, buf, w, h);
            lv_obj_invalidate(cv); lv_refr_now(NULL);
            if (slot == 2) fps_cnt++;
        }
    }
    if (was[slot] != sig) {
        was[slot] = sig;
        if (sig != 1) { for (int i = 0; i < w * h; i++) buf[i] = 0xff05070au; lv_obj_invalidate(cv); *seq = 0; }
        ui_set_pill(pill, sig == 1 ? "LIVE" : sig == 2 ? "OFF" : "NO SIGNAL", sig == 1 ? C_OK : C_MUTED);
        ui_mark_dirty();
    }
}

/* rear takeover is evaluated from the shell every tick even when this view is
 * hidden (called from view_cams_tick via ui fast timer only when visible), so
 * the slow path below is also run from view_deck_slow-equivalent: we keep it
 * simple and evaluate here plus from the 1 Hz shell timer. */
void cams_takeover_check(void)
{
    if (!g_cfg.rear_takeover) { rear_was_sig = cam_has_signal(g_rear); return; }
    int rsig = cam_has_signal(g_rear);
    if (rear_t0 == 0) rear_t0 = tick_ms();
    if (tick_ms() - rear_t0 < 6000) { rear_was_sig = rsig; return; }    /* boot grace */
    if (rsig && !rear_was_sig && !auto_focus) {
        auto_focus = 1; take_prev = ui_current_view();
        ui_show_view(V_CAMS); select_cam(1); ui_fullscreen(1); layout(1);
        ui_toast("REAR CAMERA", "signal detected - showing rear view", C_WARN);
    } else if (!rsig && rear_was_sig && auto_focus) {
        auto_focus = 0;
        if (ui_is_fullscreen()) { ui_fullscreen(0); layout(0); }
        /* the signal is gone: back to what was on screen (the map, usually), which also puts the cameras back in standby */
        if (ui_current_view() == V_CAMS && take_prev >= 0 && take_prev != V_CAMS) ui_show_view(take_prev);
        take_prev = -1;
    }
    rear_was_sig = rsig;
}

void view_cams_tick(void)
{
    update_one(cam_of(sel), cv_main, buf_main, &seq_main, main_w, main_h, pill_main, 2);
    update_one(g_front, cv_th[0], buf_th[0], &seq_th[0], TH_W, TH_H, pill_th[0], 0);
    update_one(g_rear,  cv_th[1], buf_th[1], &seq_th[1], TH_W, TH_H, pill_th[1], 1);
    uint32_t now = tick_ms();
    if (now - fps_t0 >= 1000) {
        fps_val = fps_cnt; fps_cnt = 0; fps_t0 = now;
        cam_t *cm = cam_of(sel); int sw, sh; cam_size(cm, &sw, &sh);
        ui_textf(kv_res, "%s -> %dx%d  ·  %d fps  ·  luma %d  ·  motion %d", sel ? "AV" : "1920x1080", sw, sh, fps_val, cam_luma(cm), cam_motion(cm));
        ui_text(kv_sig, cam_mode(cm) != CAM_LIVE ? "switched off" : cam_has_signal(cm) ? "signal locked" : !cam_live(cm) ? "no frames" : !cam_signal(cm) ? "no input (decoder: NO SIGNAL)" : "locked, black picture");
    }
}
