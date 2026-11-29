/*
 * bimo.h - shared definitions for BIMO Command OS (V833 display firmware)
 * ----------------------------------------------------------------------
 * One header for the theme, cross-module config, and the small helpers
 * every view uses. Modules: main.c (display/touch/boot), ui.c (shell +
 * views), net.c (wifi/usb/beacon), mirror.c (screen mirror server),
 * hub.c (control bus), camera.c, audio.c, sysmon.c, json.c.
 */
#ifndef BIMO_H
#define BIMO_H
#include <stdint.h>
#include <stddef.h>
#include "lvgl/lvgl.h"
#include "camera.h"

#define BIMO_VERSION      "1.5.0"
#define BIMO_NAME         "BIMO-DISPLAY"

/* logical UI geometry (landscape) */
#define UI_W 1600
#define UI_H 720

/* network ports */
#define PORT_BEACON  5832   /* UDP broadcast: display announces itself */
#define PORT_MIRROR  5833   /* TCP: MJPEG / framed mirror stream in     */
#define PORT_HUB     5834   /* TCP: JSON-lines control bus              */
#define PORT_AUDIO   5835   /* TCP: raw PCM in (S16LE mono 16 kHz) -> speaker, see audio.c */
#define PORT_UPDATE  5836   /* TCP: firmware update (update.c), needs cfg update_key */
/* 5837 = the DECK's voice port (voice.h): this display streams its microphone there */

/* ---------- theme: graphite + amber, "mission control" ---------- */
#define C_BG       lv_color_hex(0x090b0f)
#define C_BG2      lv_color_hex(0x0e1117)
#define C_PANEL    lv_color_hex(0x12161d)
#define C_PANEL2   lv_color_hex(0x171c25)
#define C_LINE     lv_color_hex(0x232a36)
#define C_LINE2    lv_color_hex(0x2f3846)
#define C_FG       lv_color_hex(0xdfe5ee)
#define C_FG2      lv_color_hex(0xb3bcc9)
#define C_MUTED    lv_color_hex(0x6f7a89)
#define C_DIM      lv_color_hex(0x3c4553)
#define C_ACCENT   lv_color_hex(0xf2a33a)   /* amber */
#define C_ACCENT2  lv_color_hex(0xffc46b)
#define C_OK       lv_color_hex(0x35d07f)
#define C_WARN     lv_color_hex(0xf2a33a)
#define C_ALERT    lv_color_hex(0xf04e4e)
#define C_INFO     lv_color_hex(0x4cc2ff)
#define C_INK      lv_color_hex(0x0a0c10)

/* fonts enabled in lv_conf.h */
#define F_XS   (&lv_font_montserrat_12)
#define F_SM   (&lv_font_montserrat_14)
#define F_MD   (&lv_font_montserrat_16)
#define F_LG   (&lv_font_montserrat_20)
#define F_XL   (&lv_font_montserrat_28)
#define F_XXL  (&lv_font_montserrat_40)
#define F_HUGE F_XXL                     /* the speed on HOME, the rail and tile icons. Montserrat 48 would look better and costs
                                          * 100 KB: the binary has to fit the 1 MB flash slot (update.c MAX_BIN), see HANDOFF 8p */

/* ---------- common widget helpers (ui.c) ---------- */
lv_obj_t *ui_panel(lv_obj_t *parent, int w, int h);           /* bordered card */
lv_obj_t *ui_flex_col(lv_obj_t *parent, int w, int h, int gap);
lv_obj_t *ui_flex_row(lv_obj_t *parent, int w, int h, int gap);
lv_obj_t *ui_label(lv_obj_t *p, const char *txt, const lv_font_t *f, lv_color_t col);
lv_obj_t *ui_caption(lv_obj_t *p, const char *txt);           /* small uppercase muted */
lv_obj_t *ui_button(lv_obj_t *p, const char *txt, int w, int h, lv_color_t accent);
lv_obj_t *ui_toggle(lv_obj_t *p, const char *txt, int w, int h, lv_color_t accent);
lv_obj_t *ui_pill(lv_obj_t *p, const char *txt, lv_color_t col);
lv_obj_t *ui_meter(lv_obj_t *p, const char *name, lv_color_t col, lv_obj_t **bar, lv_obj_t **val);
lv_obj_t *ui_kv(lv_obj_t *p, const char *k, lv_obj_t **v_out);  /* key/value row */
lv_obj_t *ui_divider(lv_obj_t *p);
void      ui_set_pill(lv_obj_t *pill, const char *txt, lv_color_t col);
void      ui_toast(const char *title, const char *msg, lv_color_t col);
void      ui_mark_dirty(void);                                /* request a frame */
void      ui_show_view(int idx);
void      ui_tap_done(void);                                  /* end of a touch-down action: ignore the rest of this touch, optional tick */
int       ui_current_view(void);
void      ui_build(void);
void      ui_set_cam_pause_for_view(void);

enum { V_DECK = 0, V_MIRROR, V_CAMS, V_RADAR, V_GPS, V_BIMO, V_CYBERDECK, V_STUDIO, V_SYSTEM, V_DISPATCH, V_COUNT };

/* ---------- persisted settings (sysmon.c) ---------- */
#define NAV_PLACES 6
typedef struct {
    char wifi_mode[8];      /* "ap" | "sta" | "off" */
    char ap_ssid[33];
    char ap_pass[65];
    char sta_ssid[33];
    char sta_pass[65];
    char sta_bssid[20];     /* optional: lock to one access point (same SSID can be several routers) */
    char sta_avoid[80];     /* optional: space-separated BSSIDs never to join (rogue AP with the same SSID) */
    int  usb_tether;        /* 1 = bring up CDC-NCM usb0 */
    int  brightness;        /* 10..255 */
    int  rear_takeover;     /* auto fullscreen rear cam on signal */
    int  mirror_touch;      /* forward touches to mirror source */
    int  radar_tone;        /* audible radar alerts */
    int  mirror_fit;        /* 0 = fit, 1 = fill */
    char hostname[32];
    int   tcal_valid;       /* touch calibration: lx = a*rx + b*ry + c ; ly = d*rx + e*ry + f */
    float tcal[6];
    int   touch_hi_sens;    /* GT911 touch/leave thresholds: 0 factory, 1 = 60 %, 2 = 42 % (lightest touch) */
    int   gps_src;          /* GPS view source: 0 auto, 1 deck, 2 phone */
    int   gps_log;          /* 1 = log fixes to the SD card (1 Hz CSV) */
    int   gps_map;          /* GPS view: 1 = MAP (the deck's map stream), 0 = DETAILS */
    int   vdec_copy;        /* 1 = CPU-copy the decoder's picture into our own ION buffer before the G2D blit (diagnostic / workaround) */
    int   vdec_settle;      /* ms to wait after the decoder reports a picture before G2D reads it (0 = none) */
    int   vdec_import;      /* 1 = map the decoder's buffer through our own cedar handle per frame; 0 = use the helper's stable IOMMU address (default) */
    int   vdec_fmt;         /* G2D source format code for the decoder's NV12 pictures (0 = default 0x29); NV21 = fmt-1 */
    int   vdec;             /* 1 = use the video engine + G2D for mirror/map frames when the helper is on the card (default) */
    int   jack_hunt;        /* 1 = log every input event / GPIO change while looking for a 3.5 mm plug signal (diagnostics) */
    int   audio_out;        /* stream/tone output: 0 = speaker + car line-out, 1 = speaker only, 2 = line-out only */
    int   volume;           /* 0..100 master output volume */
    char  update_key[48];   /* shared secret for wireless updates on PORT_UPDATE (empty = updates disabled) */
    int   cam_standby;      /* 1 (default) = a camera nobody looks at is closed (sensor off); 0 = it keeps streaming without conversion, as before 1.2.0 (fallback if the driver dislikes being reopened) */
    int   ui_click;         /* 1 = a short tick from the speaker when a rail button or HOME tile is selected (default off) */
    char  nav_recent[NAV_PLACES][64];   /* the last lookups (destinations sent to the deck's navigation from here), newest first */
    char  nav_fav[NAV_PLACES][64];      /* saved favourites, in the order they were saved: HOME shows the first three, PLACES all */
    int   front_cam;        /* 0 = the front camera is switched off: it never starts, not even in the CAMS view (default 1) */
    int   gps_full;         /* GPS view MAP mode: 1 = the map fills the whole screen (rail + top bar hidden), 0 = beside the readout */
    cam_params_t cam[2];    /* 0 front, 1 rear */
} bimo_cfg_t;
int disp_g2d_blit_rbuf(unsigned long long src_iommu, int sw, int sh, int dx, int dy);
int touch_set_sensitivity(int hi);                 /* main.c: rewrites the GT911 thresholds; 0 ok */
int touch_sensitivity_levels(int *touch_level, int *leave_level);
extern bimo_cfg_t g_cfg;
void cfg_load(void);
void cfg_save(void);

/* ---------- internal log ring (sysmon.c) ---------- */
void  blog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int   blog_count(void);
const char *blog_line(int idx_from_newest);   /* 0 = newest */
uint32_t blog_gen(void);

/* ---------- misc ---------- */
uint32_t tick_ms(void);
void     ui_wake(void);                    /* main.c: wake the UI loop now (any thread): a frame, a touch or a state change is waiting */
void     ui_screenshot_request(void);

/* touch calibration (main.c provides raw access, ui.c runs the target screen) */
void touch_raw(int *rx, int *ry, int *down);
uint32_t touch_press_seq(int *rx, int *ry);
int  wifi_set_power_save(const char *ifname, int on);   /* nl80211ps.c: 0 ok */   /* press-edge counter + latched raw point */
void touch_set_cal_mode(int on);          /* 1 = LVGL sees no touches; calibration reads raw */
void ui_calibrate_start(void);
int  ui_calibrating(void);

#endif
