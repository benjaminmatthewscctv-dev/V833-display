/* camera.h - V4L2 capture engine for BIMO Face OS (sunxi-vin, NV12).
 * Each camera runs a capture thread that decodes NV12 -> XRGB8888 (downscaled
 * to the requested pane size, auto white-balanced) into a double buffer, and
 * also exposes vision signals (luma + motion) so BIMO can "see". */
#ifndef BIMO_CAMERA_H
#define BIMO_CAMERA_H
#include <stdint.h>

typedef struct cam cam_t;

/* user picture controls, applied in the NV12->RGB conversion (persisted in bimo.conf) */
typedef struct {
    int wb_auto;                 /* 1 = mid-tone gray-world, 0 = manual gains */
    int gain_r, gain_g, gain_b;  /* percent, 25..400 (manual) */
    int bright;                  /* -100..100 */
    int contrast;                /* percent, 50..200 */
    int sat;                     /* percent, 0..200 */
    int flip_h, flip_v;
} cam_params_t;
void cam_params_default(cam_params_t *p);
void cam_set_params(cam_t *c, const cam_params_t *p);
void cam_get_auto_gains(cam_t *c, int *r, int *g, int *b);   /* current auto WB gains in percent */
void cam_set_ae(cam_t *c, int on);                            /* software auto-exposure on the sensor controls (default on) */
int  cam_get_ae(cam_t *c, int *exp, int *gain);               /* 1 if AE is running; current sensor exposure / gain */

/* Open camera `dev` (e.g. "/dev/video0") and start capture, producing frames
 * scaled to ow x oh in XRGB8888. Returns a handle or NULL. Non-fatal if the
 * sensor has no signal yet - it keeps retrying in the background. */
cam_t *cam_open(const char *dev, int ow, int oh);
void   cam_close(cam_t *c);

/* Latest ready RGB buffer (ow*oh XRGB8888). Do not free. *seq changes per new
 * frame; pass the previous *seq to detect updates. Returns NULL if no frame
 * yet. The buffer stays valid until the next few frames are produced. */
uint32_t *cam_frame(cam_t *c, uint32_t *seq);

/* Output geometry. */
void cam_size(cam_t *c, int *ow, int *oh);

/* Vision signals (thread-safe reads): average luma 0..255, motion metric
 * (0..~100), and whether a live signal is present (frames arriving). */
int  cam_luma(cam_t *c);
int  cam_luma_ok(cam_t *c);  /* luma above the Schmitt-triggered threshold (anti-flicker) */
int  cam_motion(cam_t *c);
int  cam_signal(cam_t *c);   /* 1 if analog input reports signal lock (tp9950) */
int  cam_live(cam_t *c);     /* 1 if a frame arrived in the last ~1s */
uint32_t cam_seq(cam_t *c);
/* What the camera is doing. A camera is created in standby and costs nothing there.
 *   CAM_OFF    standby: the device is closed (no capture interrupts, no conversion; the driver powers the sensor down)
 *   CAM_WATCH  streaming, but only a sparse luma probe 4 times a second: enough for cam_live / cam_signal / cam_luma_ok
 *              (the rear auto-takeover's signal test), no picture
 *   CAM_LIVE   streaming + conversion: cam_frame delivers pictures
 * Leaving standby takes as long as the sensor needs to start (a fraction of a second). */
enum { CAM_OFF = 0, CAM_WATCH = 1, CAM_LIVE = 2 };
void cam_set_mode(cam_t *c, int mode);
int  cam_mode(cam_t *c);
void cam_request_dump(cam_t *c);   /* debug: next raw V4L2 frame -> /tmp/cam<N>.raw */

#endif
