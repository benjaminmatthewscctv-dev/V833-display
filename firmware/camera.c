/* camera.c - see camera.h */
#include "camera.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <poll.h>
#include <time.h>
#include <linux/videodev2.h>
#include "bimo.h"

#define NBUF 4

struct cam {
    char dev[48];
    int is_front;               /* 1 = /dev/video0 (gc2083_mipi), 0 = /dev/video1 (tp9950 rear AV) */
    int ow, oh;                 /* output size */
    uint32_t *rgb[3];           /* triple buffer XRGB8888 */
    volatile int cur;           /* index of latest ready buffer, -1 none */
    volatile uint32_t seq;
    pthread_t th;
    volatile int run;
    /* vision */
    volatile int luma, motion, live;
    volatile int luma_ok;       /* luma Schmitt-triggered (anti-flicker) */
    volatile int sig_ok;        /* V4L2 input not reporting NO_SIGNAL */
    volatile uint32_t last_ms;
    uint8_t *prevY;             /* GRID_W*GRID_H downsampled luma */
    /* white balance gains (8.8 fixed), seeded neutral */
    int gr, gg, gb;
    volatile int mode;          /* CAM_OFF: device closed (sensor powered down) / CAM_WATCH: streaming, signal probe only /
                                 * CAM_LIVE: streaming + conversion */
    volatile int dump_req;      /* 1 = write next raw frame to /tmp/<name>.raw */
    cam_params_t prm; volatile int prm_gen, lut_gen;
    uint8_t ylut[256];          /* contrast/brightness LUT on Y */
    /* software AE: the stock ISP daemon is not running, so the sensor sits at its default
     * exposure/gain and saturates in daylight (white-washed, green cast). We steer the
     * sensor's own V4L2 exposure + gain controls from the measured luma instead. */
    int ae_exp_id, ae_gain_id;  /* 0 = control not available (rear AV-in has none) */
    int exp_min, exp_max, exp_cur, gain_min, gain_max, gain_cur;
    int ae_frames; volatile int ae_on;
    int sd_fd;                  /* the sensor's v4l2 subdev node when it has its own exposure control (-1 = none) */
    int sat256;                 /* saturation 8.8 */
    int ytab[256];              /* 298 * ylut[y] + 128: the luma term of the BT.601 conversion */
    int cstab[256];             /* chroma scale 8.8 per luma: saturation, faded out in deep shadows */
    uint16_t *xmap; uint8_t *gxmap; int map_w, map_vw, map_flip;   /* per output column: source x, motion-grid column */
    int saved_exp, saved_gain;  /* exposure / gain when the camera last went to standby: the next start resumes from there */
    int opened;                 /* the control list is logged on the first open only */
    int fails;                  /* failed attempts to start the stream since it last ran (logged: the first, then every 20th) */
    pthread_mutex_t wmx; pthread_cond_t wcv;   /* standby wait: cam_set_mode wakes the thread */
};

#define GRID_W 48
#define GRID_H 27

static uint32_t now_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint32_t)(t.tv_sec*1000u + t.tv_nsec/1000000u); }
static int xioctl(int fd,int req,void*arg){ int r; do{ r=ioctl(fd,req,arg);}while(r==-1&&errno==EINTR); return r; }
static inline int clamp8(int v){ return v<0?0:(v>255?255:v); }

/* Decode NV12 (Y plane then interleaved UV), downscale to ow x oh, auto-WB,
 * write XRGB8888 into dst. Also compute luma + motion vs prevY grid.
 * The per-pixel divisions (source column, grid column, shadow chroma fade) and the luma multiply come from tables
 * built when the geometry or the picture controls change; the arithmetic is otherwise the same as before. */
static void convert_nv12(struct cam *c, const uint8_t *buf, int w, int h, int padH,
                         uint32_t *dst)
{
    const uint8_t *Y  = buf;
    const uint8_t *UV = buf + w * padH;      /* chroma starts after padded Y */
    int ow = c->ow, oh = c->oh;
    /* crop a few border px (ISP dummy region) */
    const int inset = 8;
    int vw = w - 2*inset, vh = h - 2*inset;
    if (vw < 16) { vw = w; }
    if (vh < 16) { vh = h; }
    if (c->lut_gen != c->prm_gen) {
        c->lut_gen = c->prm_gen;
        for (int i = 0; i < 256; i++) {
            int v = ((i - 16) * c->prm.contrast) / 100 + (c->prm.bright * 220) / 100;
            c->ylut[i] = (uint8_t)(v < 0 ? 0 : v > 219 ? 219 : v);       /* keep in 0..219 (BT.601 range) */
        }
        c->sat256 = c->prm.sat * 256 / 100;
        for (int i = 0; i < 256; i++) {
            c->ytab[i] = 298 * c->ylut[i] + 128;
            c->cstab[i] = i < 28 ? (i * c->sat256) / 28 : c->sat256;     /* chroma fades out below Y 28: dark sensor noise stays neutral */
        }
    }
    const int flip_h = c->prm.flip_h, flip_v = c->prm.flip_v;
    if (!c->xmap || c->map_w != w || c->map_vw != vw || c->map_flip != flip_h) {
        if (!c->xmap) { c->xmap = malloc(sizeof(uint16_t) * (size_t)ow); c->gxmap = malloc((size_t)ow); }
        for (int ox = 0; ox < ow; ox++) {
            int sx = inset + (ox*vw)/ow; if (flip_h) sx = w - 1 - sx;
            c->xmap[ox] = (uint16_t)sx; c->gxmap[ox] = (uint8_t)((ox*GRID_W)/ow);
        }
        c->map_w = w; c->map_vw = vw; c->map_flip = flip_h;
    }
    const uint16_t *xmap = c->xmap; const uint8_t *gxmap = c->gxmap;
    const int *ytab = c->ytab, *cstab = c->cstab;
    int gr, gg, gb;
    if (c->prm.wb_auto) { gr = c->gr; gg = c->gg; gb = c->gb; }
    else { gr = c->prm.gain_r * 256 / 100; gg = c->prm.gain_g * 256 / 100; gb = c->prm.gain_b * 256 / 100; }
    long sr=0, sg=0, sb=0; int npx=0;
    int gi = 0; int gacc[GRID_W*GRID_H]; int gcnt[GRID_W*GRID_H];
    memset(gacc,0,sizeof gacc); memset(gcnt,0,sizeof gcnt);
    long lumaSum=0;

    for (int oy=0; oy<oh; oy++){
        int sy = inset + (oy*vh)/oh; if (flip_v) sy = h - 1 - sy;
        const uint8_t *yrow = Y + (size_t)sy*w;
        const uint8_t *uvrow = UV + (size_t)(sy>>1)*w;
        uint32_t *drow = dst + (size_t)oy*ow;
        int gy = (oy*GRID_H)/oh;
        int *garow = gacc + gy*GRID_W, *gcrow = gcnt + gy*GRID_W;
        for (int ox=0; ox<ow; ox++){
            int sx = xmap[ox];
            int yv = yrow[sx];
            int cx = sx & ~1;
            int u_raw = uvrow[cx] - 128;
            int v_raw = uvrow[cx + 1] - 128;
            int c_scale = cstab[yv];
            int U = (u_raw * c_scale) >> 8;
            int V = (v_raw * c_scale) >> 8;
            int yc = ytab[yv];
            int r = (yc + 409*V) >> 8;
            int g = (yc - 100*U - 208*V) >> 8;
            int b = (yc + 516*U) >> 8;
            r = clamp8(r); g = clamp8(g); b = clamp8(b);
            /* only accumulate well-lit, near-neutral pixels for gray-world AWB (reject colored LEDs/lights in dark scenes) */
            if (yv >= 65 && yv <= 205 && u_raw > -32 && u_raw < 32 && v_raw > -32 && v_raw < 32) {
                sr += r; sg += g; sb += b; npx++;
            }
            /* apply 3-channel gray-world WB gains */
            int rr = clamp8((r*gr)>>8);
            int ggc = clamp8((g*gg)>>8);
            int bb = clamp8((b*gb)>>8);
            drow[ox] = 0xff000000u | (rr<<16) | (ggc<<8) | bb;
            lumaSum += yv;
            int gx = gxmap[ox];
            garow[gx] += yv; gcrow[gx]++;
        }
    }
    (void)gi;
    c->luma = (int)(lumaSum / ((long)ow * oh));            /* mean Y of the whole frame, 0..255 */
    /* update WB gains from gray-world of THIS frame (applied next frame):
     * normalise each channel toward the overall gray average in bright/daylight scenes;
     * in low light (luma < 65 or too few neutral mid-tones), relax smoothly back to neutral 256 (100%). */
    if (c->prm.wb_auto) {
        if (c->luma >= 65 && npx > (ow * oh) / 5 && sr > 0 && sg > 0 && sb > 0) {
            long long gray = ((long long)sr + sg + sb) / 3;
            int ngr = (int)((gray * 256) / sr);
            int ngg = (int)((gray * 256) / sg);
            int ngb = (int)((gray * 256) / sb);
            /* clamp auto-WB range to +-15% (218..294) to prevent extreme magenta/green casts */
            if (ngr < 218) ngr = 218; if (ngr > 294) ngr = 294;
            if (ngg < 218) ngg = 218; if (ngg > 294) ngg = 294;
            if (ngb < 218) ngb = 218; if (ngb > 294) ngb = 294;
            int *cg[3] = { &c->gr, &c->gg, &c->gb }; int ng[3] = { ngr, ngg, ngb };
            for (int k = 0; k < 3; k++) {
                int cur = *cg[k], d = ng[k] - cur;
                if (d > -8 && d < 8) continue;             /* ~3% deadband */
                *cg[k] = cur + (d > 0 ? 1 : -1);           /* at most 1 step (~0.4%) per frame */
            }
            /* normalize sum to 3*256 so WB never pumps overall scene luminance */
            int sum = c->gr + c->gg + c->gb;
            if (sum > 0 && sum != 768) {
                c->gr = (c->gr * 768 + sum / 2) / sum;
                c->gg = (c->gg * 768 + sum / 2) / sum;
                c->gb = 768 - c->gr - c->gg;
            }
        } else {
            /* low light: relax WB gains back to neutral (256/256/256 = 100/100/100) to prevent low-light flashing */
            if (c->gr > 256) c->gr--; else if (c->gr < 256) c->gr++;
            if (c->gg > 256) c->gg--; else if (c->gg < 256) c->gg++;
            if (c->gb > 256) c->gb--; else if (c->gb < 256) c->gb++;
        }
    }
    /* motion: mean abs diff of grid luma vs prev */
    long md=0; int gN=GRID_W*GRID_H;
    for (int i=0;i<gN;i++){
        int v = gcnt[i]? gacc[i]/gcnt[i] : 0;
        int d = v - c->prevY[i]; if(d<0) d=-d;
        md += d; c->prevY[i] = (uint8_t)v;
    }
    int m = (int)(md/gN);           /* avg per-cell delta 0..255 */
    c->motion = m>100?100:m;
}

/* one AE step (~2 Hz): aim for a mid-grey scene in daylight and a clean, non-flashing low-light target at night.
 * Exposure is preferred up to AE_EXP_CAP (~1 frame), then moderate analog gain up to AE_GAIN_CAP.
 * When stepping down (scene brighter), shed elevated gain FIRST before reducing exposure time. */
#define AE_TARGET_DAY 96
#define AE_TARGET_LOW 56
#define AE_EXP_CAP    18000          /* ~one 1080p frame in lines*16 */
#define AE_GAIN_CAP   96             /* 6x analog gain ceiling (16 = 1x) to avoid low-light noise/flash hunting */
/* Allwinner vin private ioctl the stock ISP library uses on the sensor subdev
 * ("set sensor exp gain, exp_val, gain_val, r_gain, b_gain"): _IOWR('V', 0xfd, 16 bytes) = 0xc01056fd
 * as found in the stock sdvcam binary. exp_val = lines*16, gain_val = analog gain*16, r_gain/b_gain = 256 (1.0x). */
#define VIDIOC_VIN_SENSOR_EXP_GAIN 0xc01056fd
struct vin_exp_gain { int exp_val, gain_val, r_gain, b_gain; };
static void apply_sensor_exp_gain(struct cam *c, int fd, int exp, int gain)
{
    if (c->sd_fd >= 0) {
        struct vin_exp_gain eg = { exp, gain, 256, 256 };
        if (xioctl(c->sd_fd, VIDIOC_VIN_SENSOR_EXP_GAIN, &eg) < 0 && (c->ae_frames % 120) == 0)
            blog("cam %s: VIN_SENSOR_EXP_GAIN failed (%d)", c->dev, errno);
        if (exp != c->exp_cur) {
            struct v4l2_control cv = { .id = V4L2_CID_EXPOSURE, .value = exp };
            (void)xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv);
        }
        if (gain != c->gain_cur) {
            struct v4l2_control cv = { .id = V4L2_CID_GAIN, .value = gain };
            (void)xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv);
        }
    }
    if (fd >= 0) {
        if (exp != c->exp_cur && c->ae_exp_id) {
            struct v4l2_control cv = { .id = c->ae_exp_id, .value = exp };
            (void)xioctl(fd, VIDIOC_S_CTRL, &cv);
        }
        if (gain != c->gain_cur && c->ae_gain_id) {
            struct v4l2_control cv = { .id = c->ae_gain_id, .value = gain };
            (void)xioctl(fd, VIDIOC_S_CTRL, &cv);
        }
    }
    c->exp_cur = exp;
    c->gain_cur = gain;
}

static void cam_ae_step(struct cam *c, int fd)
{
    int l = c->luma;
    int ne = c->exp_cur, ng = c->gain_cur;
    int low_light = (ne >= AE_EXP_CAP || ng > c->gain_min);
    int target = low_light ? AE_TARGET_LOW : AE_TARGET_DAY;
    int lo     = low_light ? 38 : 72;
    int hi     = low_light ? 90 : 120;
    int gmax   = c->gain_max < AE_GAIN_CAP ? c->gain_max : AE_GAIN_CAP;

    if (l <= hi && l >= lo) {
        /* in band: trade gain for exposure time (less noise) while exposure is under one frame, slowly */
        if (c->ae_gain_id && ng > c->gain_min && ne < AE_EXP_CAP) {
            int ng2 = ng * 92 / 100; if (ng2 < c->gain_min) ng2 = c->gain_min;
            int ne2 = (int)((long long)ne * ng / ng2); if (ne2 > AE_EXP_CAP) ne2 = AE_EXP_CAP;
            apply_sensor_exp_gain(c, fd, ne2, ng2);
        }
        return;
    }
    int pct = (target - l) * 100 / (l > 4 ? l : 4);
    if (pct > 10) pct = 10;
    if (pct < -10) pct = -10;
    if (l > 200) pct = -25;          /* fast step-down recovery from bright headlights / overexposure */
    else if (l > 150 && low_light) pct = -18;

    if (pct < 0) {
        /* step down: shed analog gain back to gain_min FIRST before reducing exposure time */
        if (c->ae_gain_id && ng > c->gain_min) {
            ng = ng * (100 + pct) / 100;
            if (ng == c->gain_cur) ng--;
            if (ng < c->gain_min) ng = c->gain_min;
        } else if (ne > c->exp_min) {
            ne = ne * (100 + pct) / 100;
            if (ne == c->exp_cur) ne--;
            if (ne < c->exp_min) ne = c->exp_min;
        }
    } else {
        /* step up: increase exposure up to AE_EXP_CAP first, then analog gain up to gmax */
        if (ne < AE_EXP_CAP) {
            ne = ne * (100 + pct) / 100 + 1;
            if (ne > AE_EXP_CAP) ne = AE_EXP_CAP;
        } else if (c->ae_gain_id && ng < gmax) {
            ng = ng * (100 + pct) / 100 + 1;
            if (ng > gmax) ng = gmax;
        }
    }
    if (ne != c->exp_cur || ng != c->gain_cur) {
        apply_sensor_exp_gain(c, fd, ne, ng);
    }
    if ((c->ae_frames % 120) == 0) blog("cam %s: AE luma %d exp %d gain %d wb %d/%d/%d", c->dev, l, c->exp_cur, c->gain_cur, c->gr * 100 / 256, c->gg * 100 / 256, c->gb * 100 / 256);
}

static int setup_stream(struct cam *c, int fd, int *pw, int *ph, int *ppadH)
{
    int inp=0; (void)xioctl(fd,VIDIOC_S_INPUT,&inp);
    struct v4l2_format f; memset(&f,0,sizeof f);
    f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    (void)xioctl(fd,VIDIOC_G_FMT,&f);
    /* try a list of sizes; first that S_FMTs wins */
    int sizes[][2] = { {1920,1080},{1280,720},{1280,800},{720,576},{720,480},{640,480},{0,0} };
    int ok=0, w=0,h=0;
    for (int i=0; sizes[i][0]; i++){
        memset(&f,0,sizeof f); f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        f.fmt.pix_mp.width=sizes[i][0]; f.fmt.pix_mp.height=sizes[i][1];
        f.fmt.pix_mp.pixelformat=V4L2_PIX_FMT_NV12; f.fmt.pix_mp.field=V4L2_FIELD_NONE;
        f.fmt.pix_mp.num_planes=1;
        if (xioctl(fd,VIDIOC_S_FMT,&f)==0){ ok=1; w=f.fmt.pix_mp.width; h=f.fmt.pix_mp.height; break; }
    }
    if(!ok) return -1;
    uint32_t sizeimage = f.fmt.pix_mp.plane_fmt[0].sizeimage;
    if(!sizeimage) sizeimage = w*h*3/2;
    int padH = (int)((sizeimage*2/3)/w);
    if(padH < h) padH = h;
    int first = !c->opened; c->opened = 1;       /* the format and control list are logged once: the camera now starts each time it is shown */
    if (first) {
        uint32_t pf = f.fmt.pix_mp.pixelformat;
        blog("cam %s: fmt %c%c%c%c %dx%d planes=%d bpl=%u sizeimage=%u padH=%d field=%d cs=%d",
             c->dev, pf & 0xff, (pf >> 8) & 0xff, (pf >> 16) & 0xff, (pf >> 24) & 0xff, w, h,
             f.fmt.pix_mp.num_planes, f.fmt.pix_mp.plane_fmt[0].bytesperline, sizeimage, padH,
             f.fmt.pix_mp.field, f.fmt.pix_mp.colorspace);
        struct v4l2_queryctrl q; memset(&q, 0, sizeof q); q.id = V4L2_CTRL_FLAG_NEXT_CTRL; int nctl = 0;
        while (xioctl(fd, VIDIOC_QUERYCTRL, &q) == 0 && nctl < 40) {
            if (!(q.flags & V4L2_CTRL_FLAG_DISABLED)) {
                struct v4l2_control cv; cv.id = q.id; int have = xioctl(fd, VIDIOC_G_CTRL, &cv) == 0;
                blog("cam %s: ctrl 0x%08x '%s' [%d..%d] step %d def %d cur %d", c->dev, q.id, q.name, q.minimum, q.maximum, q.step, q.default_value, have ? cv.value : -1);
            }
            q.id |= V4L2_CTRL_FLAG_NEXT_CTRL; nctl++;
        }
        if (!nctl) blog("cam %s: no V4L2 controls", c->dev);
    }
    /* AE controls: ONLY on the front CMOS sensor (/dev/video0 -> /dev/v4l-subdev0).
     * Never let /dev/video1 (tp9950 rear analog decoder) open /dev/v4l-subdev0 and clobber the front sensor! */
    c->ae_exp_id = c->ae_gain_id = 0;
    c->ae_frames = 0;
    c->sd_fd = -1;
    if (c->is_front) {
        const int exp_ids[] = { V4L2_CID_EXPOSURE, V4L2_CID_EXPOSURE_ABSOLUTE };
        const int gain_ids[] = { V4L2_CID_GAIN, V4L2_CID_ANALOGUE_GAIN };
        for (int i = 0; i < 2 && !c->ae_exp_id; i++) {
            struct v4l2_queryctrl q; memset(&q, 0, sizeof q); q.id = exp_ids[i];
            if (xioctl(fd, VIDIOC_QUERYCTRL, &q) == 0 && !(q.flags & V4L2_CTRL_FLAG_DISABLED) && q.maximum > q.minimum) {
                c->ae_exp_id = q.id; c->exp_min = q.minimum; c->exp_max = q.maximum;
                struct v4l2_control cv; cv.id = q.id; c->exp_cur = xioctl(fd, VIDIOC_G_CTRL, &cv) == 0 ? cv.value : q.default_value;
            }
        }
        for (int i = 0; i < 2 && !c->ae_gain_id; i++) {
            struct v4l2_queryctrl q; memset(&q, 0, sizeof q); q.id = gain_ids[i];
            if (xioctl(fd, VIDIOC_QUERYCTRL, &q) == 0 && !(q.flags & V4L2_CTRL_FLAG_DISABLED) && q.maximum > q.minimum) {
                c->ae_gain_id = q.id; c->gain_min = q.minimum; c->gain_max = q.maximum;
                struct v4l2_control cv; cv.id = q.id; c->gain_cur = xioctl(fd, VIDIOC_G_CTRL, &cv) == 0 ? cv.value : q.default_value;
            }
        }
        struct v4l2_queryctrl qa; memset(&qa, 0, sizeof qa); qa.id = V4L2_CID_EXPOSURE_AUTO;
        if (xioctl(fd, VIDIOC_QUERYCTRL, &qa) == 0) {
            struct v4l2_control cv = { .id = V4L2_CID_EXPOSURE_AUTO, .value = V4L2_EXPOSURE_MANUAL };
            (void)xioctl(fd, VIDIOC_S_CTRL, &cv);
        }
        int sfd = open("/dev/v4l-subdev0", O_RDWR | O_CLOEXEC);
        if (sfd >= 0) {
            struct v4l2_queryctrl q; memset(&q, 0, sizeof q); q.id = V4L2_CID_EXPOSURE;
            if (xioctl(sfd, VIDIOC_QUERYCTRL, &q) == 0 && q.maximum > q.minimum) {
                if (first) blog("cam %s: subdev /dev/v4l-subdev0 has exposure [%d..%d]", c->dev, q.minimum, q.maximum);
                c->sd_fd = sfd;
            } else close(sfd);
        }
        int init_exp  = c->exp_max / 256 > 8000 ? 8000 : 4000;
        if (init_exp < c->exp_min) init_exp = c->exp_min;
        int init_gain = c->gain_min > 0 ? c->gain_min : 16;
        if (c->saved_exp > 0 && c->saved_gain > 0) { init_exp = c->saved_exp; init_gain = c->saved_gain; }   /* back from standby: resume where the exposure was */
        c->exp_cur = -1; c->gain_cur = -1;
        apply_sensor_exp_gain(c, fd, init_exp, init_gain);
        if (first) blog("cam %s: AE %s exp 0x%x [%d..%d] cur %d, gain 0x%x [%d..%d] cur %d", c->dev, c->ae_exp_id ? "on" : "unavailable",
             c->ae_exp_id, c->exp_min, c->exp_max, c->exp_cur, c->ae_gain_id, c->gain_min, c->gain_max, c->gain_cur);
    } else if (first) {
        blog("cam %s: AE disabled (rear analog decoder)", c->dev);
    }
    *pw=w; *ph=h; *ppadH=padH;
    return 0;
}

#include <sys/resource.h>
#include <sys/syscall.h>
/* CAM_WATCH: mean luma from a sparse grid of the raw Y plane (every 16th pixel of every 16th line), enough for the
 * signal test the rear auto-takeover needs. No conversion, no picture. */
static int probe_luma(const uint8_t *buf, int w, int h)
{
    long sum = 0; int n = 0;
    for (int y = 8; y < h - 8; y += 16) { const uint8_t *row = buf + (size_t)y * w; for (int x = 8; x < w - 8; x += 16) { sum += row[x]; n++; } }
    return n ? (int)(sum / n) : 0;
}
/* Starting and stopping a capture device is done by one camera at a time, with a pause between two such operations.
 * Found on the display (2026-11-21): with the two capture threads closing /dev/video0 and /dev/video1 13 ms apart the
 * kernel stopped dead (nothing more in the log, the watchdog reset the board 16 s later), and once the rear device would
 * not start again after a close. The sunxi-vin pipelines share their core; the stock app never does this in parallel. */
static pthread_mutex_t cam_dev_mx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t cam_dev_done = 0;
static uint32_t now_ms(void);
static void cam_dev_lock(void)
{
    pthread_mutex_lock(&cam_dev_mx);
    uint32_t since = now_ms() - cam_dev_done;
    if (cam_dev_done && since < 250) usleep((250 - since) * 1000);
}
static void cam_dev_unlock(void) { cam_dev_done = now_ms(); if (!cam_dev_done) cam_dev_done = 1; pthread_mutex_unlock(&cam_dev_mx); }
static void cam_fail(struct cam *c, const char *step)
{
    int e = errno;
    if ((c->fails++ % 20) == 0) blog("cam %s: %s failed (errno %d: %s), attempt %d", c->dev, step, e, strerror(e), c->fails);
}
static void cam_standby_wait(struct cam *c)
{
    pthread_mutex_lock(&c->wmx);
    while (c->run && c->mode == CAM_OFF) pthread_cond_wait(&c->wcv, &c->wmx);
    pthread_mutex_unlock(&c->wmx);
}
static void *cam_thread(void *arg)
{
    struct cam *c = arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 8);   /* conversion yields to the UI thread */
    while (c->run){
        /* standby: the device stays closed (no capture interrupts, no conversion, the driver powers the sensor down)
         * until a view or the takeover watch asks for the camera */
        if (c->mode == CAM_OFF) { cam_standby_wait(c); continue; }
        cam_dev_lock();
        int fd = open(c->dev, O_RDWR | O_CLOEXEC);
        if (fd<0){ cam_fail(c, "open"); cam_dev_unlock(); usleep(300000); continue; }
        int w,h,padH;
        if (setup_stream(c,fd,&w,&h,&padH)<0){ cam_fail(c, "set format"); if (c->sd_fd >= 0) { close(c->sd_fd); c->sd_fd = -1; } close(fd); cam_dev_unlock(); usleep(300000); continue; }

        struct v4l2_requestbuffers rb; memset(&rb,0,sizeof rb);
        rb.count=NBUF; rb.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rb.memory=V4L2_MEMORY_MMAP;
        if (xioctl(fd,VIDIOC_REQBUFS,&rb)<0){ cam_fail(c, "REQBUFS"); if (c->sd_fd >= 0) { close(c->sd_fd); c->sd_fd = -1; } close(fd); cam_dev_unlock(); usleep(300000); continue; }
        void *map[NBUF]; uint32_t maplen[NBUF]; int mapped=0;
        for (unsigned b=0;b<rb.count;b++){
            struct v4l2_buffer buf; struct v4l2_plane pl; memset(&buf,0,sizeof buf); memset(&pl,0,sizeof pl);
            buf.type=rb.type; buf.memory=V4L2_MEMORY_MMAP; buf.index=b; buf.length=1; buf.m.planes=&pl;
            if (xioctl(fd,VIDIOC_QUERYBUF,&buf)<0) break;
            maplen[b]=pl.length;
            map[b]=mmap(0,pl.length,PROT_READ|PROT_WRITE,MAP_SHARED,fd,pl.m.mem_offset);
            if (map[b]==MAP_FAILED) break;
            mapped++;
            xioctl(fd,VIDIOC_QBUF,&buf);
        }
        int type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (mapped!=(int)rb.count || xioctl(fd,VIDIOC_STREAMON,&type)<0){
            cam_fail(c, mapped!=(int)rb.count ? "buffer map" : "STREAMON");
            for(int b=0;b<mapped;b++) munmap(map[b],maplen[b]);
            if (c->sd_fd >= 0) { close(c->sd_fd); c->sd_fd = -1; }
            close(fd); cam_dev_unlock(); usleep(300000); continue;
        }
        cam_dev_unlock();
        blog("cam %s: streaming (%s)%s", c->dev, c->mode == CAM_LIVE ? "live" : "signal watch", c->fails ? " after failed attempts" : "");
        c->fails = 0;

        uint32_t last_conv = 0, last_sig = 0, last_probe = 0;
        const uint32_t MIN_INTERVAL = 50;   /* ~20fps cap: smooth camera preview while leaving CPU headroom */
        int use_poll = 1;
        while (c->run && c->mode != CAM_OFF){
            uint32_t t = now_ms();
            if (t - last_sig >= 500) {       /* poll analog signal-lock status */
                last_sig = t;
                struct v4l2_input vi; memset(&vi,0,sizeof vi); vi.index = 0;
                if (xioctl(fd, VIDIOC_ENUMINPUT, &vi) == 0)
                    c->sig_ok = (vi.status & V4L2_IN_ST_NO_SIGNAL) ? 0 : 1;
                else c->sig_ok = 1;
            }
            /* wait for a frame with a timeout, so a standby request is seen even when the input delivers nothing
             * (a rear AV input without a signal may never complete a buffer) */
            if (use_poll) {
                struct pollfd pf = { fd, POLLIN, 0 };
                int pr = poll(&pf, 1, 200);
                if (pr == 0) continue;
                if (pr < 0 && errno == EINTR) continue;
                if (pr < 0 || (pf.revents & (POLLERR | POLLNVAL))) { use_poll = 0; blog("cam %s: poll not usable (%d, 0x%x): blocking reads", c->dev, pr < 0 ? errno : 0, (unsigned)pf.revents); }
            }
            struct v4l2_buffer buf; struct v4l2_plane pl; memset(&buf,0,sizeof buf); memset(&pl,0,sizeof pl);
            buf.type=type; buf.memory=V4L2_MEMORY_MMAP; buf.length=1; buf.m.planes=&pl;
            if (xioctl(fd,VIDIOC_DQBUF,&buf)<0){ if(errno==EINVAL||errno==ENODEV) break; usleep(10000); continue; }
            t = now_ms();
            if (c->dump_req) {
                c->dump_req = 0;
                char pth[64]; snprintf(pth, sizeof pth, "/tmp/cam%c.raw", c->dev[strlen(c->dev)-1]);
                FILE *df = fopen(pth, "wb");
                if (df) { fwrite(map[buf.index], 1, maplen[buf.index], df); fclose(df); blog("cam %s: raw frame -> %s (%u bytes, used %u)", c->dev, pth, maplen[buf.index], pl.bytesused); }
            }
            int mode = c->mode;
            if (mode == CAM_LIVE && t - last_conv >= MIN_INTERVAL) {
                last_conv = t;
                int back = (c->cur+1)%3; if(back==c->cur) back=(back+1)%3;
                convert_nv12(c, map[buf.index], w, h, padH, c->rgb[back]);
                c->cur = back; c->seq++;
                c->last_ms = t; c->live = 1;
                /* front MIPI sensor is hardwired on the PCB and never loses signal;
                 * rear analog decoder uses a low Schmitt trigger (>6 to arm, <2 to drop) + V4L2_IN_ST_NO_SIGNAL */
                if (c->is_front) c->luma_ok = 1;
                else if (c->luma > 6) c->luma_ok = 1;
                else if (c->luma < 2) c->luma_ok = 0;
                if (c->ae_exp_id && c->ae_on && (++c->ae_frames % 6) == 0) cam_ae_step(c, fd);
                ui_wake();                   /* the UI thread sleeps until there is something to show */
            } else if (mode == CAM_WATCH && t - last_probe >= 250) {
                /* signal watch (rear auto-takeover): 4 probes a second keep live / luma_ok current without a picture */
                last_probe = t;
                c->luma = probe_luma(map[buf.index], w, h);
                c->last_ms = t; c->live = 1;
                int was = c->luma_ok;
                if (c->is_front) c->luma_ok = 1;
                else if (c->luma > 6) c->luma_ok = 1;
                else if (c->luma < 2) c->luma_ok = 0;
                if (was != c->luma_ok) ui_wake();
            }
            xioctl(fd,VIDIOC_QBUF,&buf);   /* always requeue to keep stream flowing */
        }
        cam_dev_lock();
        xioctl(fd,VIDIOC_STREAMOFF,&type);
        if (c->ae_exp_id && c->exp_cur > 0 && c->gain_cur > 0) { c->saved_exp = c->exp_cur; c->saved_gain = c->gain_cur; }
        if (c->sd_fd >= 0) { close(c->sd_fd); c->sd_fd = -1; }
        for(int b=0;b<mapped;b++) munmap(map[b],maplen[b]);
        close(fd);
        cam_dev_unlock();
        c->live = 0; c->luma_ok = c->is_front;      /* no stale "signal" while the camera is off */
        if (c->run && c->mode == CAM_OFF) blog("cam %s: standby", c->dev);
    }
    return NULL;
}

cam_t *cam_open(const char *dev, int ow, int oh)
{
    struct cam *c = calloc(1,sizeof *c);
    if(!c) return NULL;
    strncpy(c->dev,dev,sizeof(c->dev)-1);
    c->is_front = (strstr(dev,"video0")!=NULL);
    c->ow=ow; c->oh=oh; c->cur=-1; c->run=1; c->gr=256; c->gg=256; c->gb=256;
    c->sig_ok=1; c->luma_ok=c->is_front; c->mode=CAM_OFF; c->ae_on=c->is_front; c->sd_fd=-1;
    pthread_mutex_init(&c->wmx,NULL); pthread_cond_init(&c->wcv,NULL);
    cam_params_default(&c->prm); c->prm_gen=1; c->lut_gen=0;
    for(int i=0;i<3;i++){ c->rgb[i]=calloc((size_t)ow*oh,4); if(!c->rgb[i]){ cam_close(c); return NULL; } }
    c->prevY = calloc(GRID_W*GRID_H,1);
    if(pthread_create(&c->th,NULL,cam_thread,c)!=0){ cam_close(c); return NULL; }
    return c;
}

void cam_close(cam_t *c)
{
    if(!c) return;
    if(c->run){ pthread_mutex_lock(&c->wmx); c->run=0; pthread_cond_broadcast(&c->wcv); pthread_mutex_unlock(&c->wmx); pthread_join(c->th,NULL); }
    for(int i=0;i<3;i++) free(c->rgb[i]);
    free(c->prevY); free(c->xmap); free(c->gxmap);
    free(c);
}

uint32_t *cam_frame(cam_t *c, uint32_t *seq)
{
    if(!c || c->cur<0) return NULL;
    if(seq) *seq = c->seq;
    return c->rgb[c->cur];
}
void cam_size(cam_t *c,int*ow,int*oh){ if(ow)*ow=c->ow; if(oh)*oh=c->oh; }
int cam_luma(cam_t *c){ return c?c->luma:0; }
int cam_motion(cam_t *c){ return c?c->motion:0; }
int cam_signal(cam_t *c){ return c?c->sig_ok:0; }
uint32_t cam_seq(cam_t *c){ return c?c->seq:0; }
int cam_live(cam_t *c){
    if(!c) return 0;
    if(!c->live) return 0;
    return (now_ms()-c->last_ms) < 2500 ? 1 : 0;   /* widened: tolerate brief stalls */
}
int cam_luma_ok(cam_t *c){ return c ? c->luma_ok : 0; }
void cam_set_mode(cam_t *c, int mode)
{
    if (!c || c->mode == mode) return;
    pthread_mutex_lock(&c->wmx); c->mode = mode; pthread_cond_broadcast(&c->wcv); pthread_mutex_unlock(&c->wmx);
}
int  cam_mode(cam_t *c){ return c ? c->mode : CAM_OFF; }
void cam_request_dump(cam_t *c){ if(c) c->dump_req = 1; }
void cam_set_ae(cam_t *c, int on){ if(c) c->ae_on = on; }
int  cam_get_ae(cam_t *c, int *exp, int *gain){ if(!c) return 0; if(exp) *exp = c->exp_cur; if(gain) *gain = c->gain_cur; return c->ae_exp_id ? c->ae_on : 0; }
void cam_params_default(cam_params_t *p)
{
    memset(p, 0, sizeof *p); p->wb_auto = 1; p->gain_r = p->gain_g = p->gain_b = 100; p->bright = 0; p->contrast = 100; p->sat = 100;
}
void cam_set_params(cam_t *c, const cam_params_t *p)
{
    if (!c || !p) return;
    int wb_reset = (p->wb_auto != c->prm.wb_auto) || (!p->wb_auto) || (p->gain_r == 100 && p->gain_g == 100 && p->gain_b == 100);
    c->prm = *p;
    if (c->prm.contrast < 50) c->prm.contrast = 50; if (c->prm.contrast > 200) c->prm.contrast = 200;
    if (c->prm.sat < 0) c->prm.sat = 0; if (c->prm.sat > 200) c->prm.sat = 200;
    if (wb_reset) {
        c->gr = 256; c->gg = 256; c->gb = 256;
    }
    c->prm_gen++;
}
void cam_get_auto_gains(cam_t *c, int *r, int *g, int *b)
{
    if (!c) return;
    if (r) *r = c->gr * 100 / 256; if (g) *g = c->gg * 100 / 256; if (b) *b = c->gb * 100 / 256;
}
