/* ui_internal.h - shared between ui.c (shell) and the view_*.c files. */
#ifndef BIMO_UI_INTERNAL_H
#define BIMO_UI_INTERNAL_H
#include "bimo.h"
#include "camera.h"
#include "net.h"
#include "mirror.h"
#include "hub.h"
#include "sysmon.h"
#include "audio.h"
#include "sdcard.h"

/* shell geometry */
#define TOP_H     52
#define RAIL_W    152
#define CONTENT_X (RAIL_W + 8)
#define CONTENT_Y (TOP_H + 8)
#define CONTENT_W (UI_W - CONTENT_X - 16)   /* 1424 */
#define CONTENT_H (UI_H - CONTENT_Y - 12)   /* 648 */

/* camera engines (owned by main.c) */
#define FRONT_W 800
#define FRONT_H 450
#define REAR_W  440
#define REAR_H  248
extern cam_t *g_front, *g_rear;

/* cached state refreshed by ui.c once per second (views read these) */
extern sysinfo_t    g_sys;
extern net_status_t g_net;

/* each view: build into its container, tick (called every ~66 ms while
 * visible, plus once right after it becomes visible), and an optional
 * slow tick (1 s, always) */
typedef struct {
    const char *name;
    const char *icon;
    void (*build)(lv_obj_t *cont);
    void (*tick)(void);          /* fast, only while visible */
    void (*slow)(void);          /* 1 Hz, always */
    void (*shown)(int visible);  /* visibility change */
} view_def_t;

extern lv_obj_t *g_views[V_COUNT];

void view_deck_build(lv_obj_t *c);     void view_deck_tick(void);   void view_deck_slow(void);   void view_deck_shown(int v);
void view_mirror_build(lv_obj_t *c);   void view_mirror_tick(void); void view_mirror_frame(void); void view_mirror_shown(int v);
void view_mirror_slow(void);           /* phone mirror takeover, from the shell's slow tick */
void view_cams_build(lv_obj_t *c);     void view_cams_tick(void);   void view_cams_shown(int v);
void view_radar_build(lv_obj_t *c);    void view_radar_tick(void);  void view_radar_slow(void);
void view_gps_canvas(int *w, int *h);
void view_gps_build(lv_obj_t *c);      void view_gps_tick(void);    void view_gps_frame(void);    void view_gps_slow(void);   void view_gps_shown(int v);
int  view_gps_go(const char *place);   /* send a destination to the deck's navigation and remember it as a lookup; 0 = sent */
uint32_t places_gen(void);             /* view_gps.c: bumps when the lookups or the favourites change */
int  places_is_fav(const char *place);
int  places_fav_add(const char *place);/* 0 saved, 1 it already was one, -1 all NAV_PLACES slots are taken */
void places_fav_remove(int i);
void view_gps_stop(void);              /* stop the route */
void view_gps_speak(void);             /* start (or end early) a spoken destination: the deck transcribes it and starts the route */
void view_gps_speak_poll(void);        /* every UI tick: follows the take and shows what the deck heard */
lv_obj_t *view_gps_speak_button(lv_obj_t *parent, int w, int h);   /* a SPEAK button whose label follows the take */
int  view_gps_speaking(void);          /* a spoken destination is being taken or is with the deck: the microphone is not free */
void view_gps_search(void);            /* GPS view shown: open the destination box with the keyboard */
int  gps_speed_mph(void);              /* view_gps.c: live speed from the chosen source, -1 when no fix */
void view_hub_build_bimo(lv_obj_t *c); void view_hub_build_deck(lv_obj_t *c); void view_hub_build_studio(lv_obj_t *c);
void view_hub_tick(void);
void view_system_build(lv_obj_t *c);   void view_system_tick(void); void view_system_slow(void);
void view_dispatch_build(lv_obj_t *c); void view_dispatch_tick(void);   /* the dispatcher's requests: view_dispatch.c */
void view_dispatch_speak_poll(void);   /* every UI tick: follows a spoken request and puts what the deck heard into the box */
int  view_dispatch_speaking(void);     /* a spoken request is being taken or is with the deck */

/* shell services */
void ui_frame_poll(void);              /* main loop, every pass: put a new mirror / map / camera frame on screen */
void ui_cam_hold(int ms);              /* keep both cameras live for ms from now, whatever view is shown (snapshot, a recorder) */
void ui_fullscreen(int on);            /* 1 = hide rail + top bar (mirror / cams); 2 = hide the top bar only, rail full height (GPS map) */
int  ui_is_fullscreen(void);
int  ui_overlay_visible(void);
int  ui_canvas_update_fast(lv_obj_t *cv, void *buf, unsigned long long iommu, int w, int h);
int  cam_has_signal(cam_t *c);
void cam_blit_fit(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh);
void ui_keyboard_attach(lv_obj_t *textarea);   /* on-screen keyboard for a textarea */
int  ui_keyboard_shown(void);
void ui_keyboard_hide(void);
void ui_radar_test(void);
void ui_snapshot(int rear);            /* camera frame -> /mnt/sd/bimo/snapshots */
void cams_takeover_check(void);        /* view_cams.c: rear AV signal -> fullscreen rear */

/* helpers */
/* a drive target: a button that acts on touch-down (cb gets LV_EVENT_PRESSED and ends with ui_tap_done()) */
lv_obj_t *ui_target(lv_obj_t *p, int x, int y, int w, int h, const char *name, lv_color_t accent, lv_event_cb_t cb, void *ud);
void ui_text(lv_obj_t *label, const char *txt);                 /* lv_label_set_text, skipped when the text is unchanged */
void ui_textf(lv_obj_t *label, const char *fmt, ...) __attribute__((format(printf, 2, 3)));   /* same, formatted with libc (so %f works) */
void ui_text_color(lv_obj_t *o, lv_color_t c);                  /* local main-part colours, skipped when already set to c */
void ui_border_color(lv_obj_t *o, lv_color_t c);
void ui_bg_color(lv_obj_t *o, lv_color_t c);
const char *fmt_uptime(uint32_t s, char *b, int n);
const char *fmt_age(uint32_t ms_ago, char *b, int n);
lv_color_t  color_by_name(const char *n, lv_color_t def);

#endif
