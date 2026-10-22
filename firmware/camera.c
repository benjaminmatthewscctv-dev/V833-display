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
#include <time.h>
#include <linux/videodev2.h>
#include "bimo.h"

#define NBUF 4

struct cam {
    char dev[48];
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
    volatile int enabled;       /* 0 = keep streaming but skip conversion */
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
};

#define GRID_W 48
#define GRID_H 27

static uint32_t now_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint32_t)(t.tv_sec*1000u + t.tv_nsec/1000000u); }
static int xioctl(int fd,int req,void*arg){ int r; do{ r=ioctl(fd,req,arg);}while(r==-1&&errno==EINTR); return r; }
static inline int clamp8(int v){ return v<0?0:(v>255?255:v); }

/* Decode NV12 (Y plane then interleaved UV), downscale to ow x oh, auto-WB,
 * write XRGB8888 into dst. Also compute luma + motion vs prevY grid. */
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
    }
    const int flip_h = c->prm.flip_h, flip_v = c->prm.flip_v, sat256 = c->sat256;
    const uint8_t *ylut = c->ylut;
    int gr, gg, gb;
    if (c->prm.wb_auto) { gr = c->gr; gg = c->gg; gb = c->gb; }
    else { gr = c->prm.gain_r * 256 / 100; gg = c->prm.gain_g * 256 / 100; gb = c->prm.gain_b * 256 / 100; }
    long sr=0, sg=0, sb=0; int npx=0;
    int gi = 0; int gacc[GRID_W*GRID_H]; int gcnt[GRID_W*GRID_H];
    memset(gacc,0,sizeof gacc); memset(gcnt,0,sizeof gcnt);
    long lumaSum=0;

    for (int oy=0; oy<oh; oy++){
        int sy = inset + (oy*vh)/oh; if (flip_v) sy = h - 1 - sy;
        int cy = sy>>1;
        uint32_t *drow = dst + (size_t)oy*ow;
        int gy = (oy*GRID_H)/oh;
        for (int ox=0; ox<ow; ox++){
            int sx = inset + (ox*vw)/ow; if (flip_h) sx = w - 1 - sx;
            int yv = Y[(size_t)sy*w + sx];
            int cx = sx & ~1;
            int U = ((UV[(size_t)cy*w + cx] - 128) * sat256) >> 8;
            int V = ((UV[(size_t)cy*w + cx + 1] - 128) * sat256) >> 8;
            int Cc = ylut[yv];
            int r = (298*Cc + 409*V + 128) >> 8;
            int g = (298*Cc - 100*U - 208*V + 128) >> 8;
            int b = (298*Cc + 516*U + 128) >> 8;
            r = clamp8(r); g = clamp8(g); b = clamp8(b);
            if (yv > 40 && yv < 215) { sr += r; sg += g; sb += b; npx++; }   /* mid-tones only for AWB */
            /* apply 3-channel gray-world WB gains */
            int rr = clamp8((r*gr)>>8);
            int ggc = clamp8((g*gg)>>8);
            int bb = clamp8((b*gb)>>8);
            drow[ox] = 0xff000000u | (rr<<16) | (ggc<<8) | bb;
            lumaSum += yv;
            int gx = (ox*GRID_W)/ow;
            gacc[gy*GRID_W+gx] += yv; gcnt[gy*GRID_W+gx]++;
        }
    }
    (void)gi;
    /* update WB gains from gray-world of THIS frame (applied next frame):
     * normalise each channel toward the overall gray average. */
    if (c->prm.wb_auto && npx>200 && sr>0 && sg>0 && sb>0){
        long long gray = ((long long)sr + sg + sb) / 3;   /* 64-bit: gray<<8 overflowed 32-bit long on ARM and pinned the gains at the minimum */
        int ngr = (int)((gray * 256) / sr);
        int ngg = (int)((gray * 256) / sg);
        int ngb = (int)((gray * 256) / sb);
        if (ngr<64) ngr=64; if (ngr>2048) ngr=2048;
        if (ngg<64) ngg=64; if (ngg>2048) ngg=2048;
        if (ngb<64) ngb=64; if (ngb>2048) ngb=2048;
        /* the per-frame gray-world estimate is noisy (the mid-tone pixel set changes every frame, more so while AE is
         * still stepping), and a 3/4 blend chased it: visible colour flicker at dusk / indoor light. Track it slowly:
         * ignore changes under 3 %, move 1/16 of the way per frame, never more than 2 % per frame. */
        int *cg[3] = { &c->gr, &c->gg, &c->gb }; int ng[3] = { ngr, ngg, ngb };
        for (int k = 0; k < 3; k++) {
            int cur = *cg[k], d = ng[k] - cur, lim = cur / 50 + 1;          /* 2 % of the current gain */
            if (d > -(cur * 3 / 100) && d < cur * 3 / 100) continue;         /* dead band: 3 % */
            d /= 16; if (d > lim) d = lim; if (d < -lim) d = -lim; if (!d) d = ng[k] > cur ? 1 : -1;
            *cg[k] = cur + d;
        }
    }
    c->luma = (int)(lumaSum / ((long)ow * oh));            /* mean Y of the whole frame, 0..255 */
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

/* one AE step (~4 Hz): aim for a mid-grey scene, exposure first, gain only when exposure is pinned.
 * Steps are multiplicative (x0.75 / x1.3) so bright daylight converges within ~2 s. */
#define AE_TARGET 105
#define AE_EXP_CAP 18000             /* ~one 1080p frame in lines*16: exposure is preferred up to here, gain beyond */
/* Allwinner vin private ioctl the stock ISP library uses on the sensor subdev
 * ("set sensor exp gain, exp_val, gain_val, r_gain, b_gain"): _IOWR('V', 0xfd, 16 bytes) = 0xc01056fd
 * as found in the stock sdvcam binary. exp_val = lines*16, gain_val = analog gain*16. */
#define VIDIOC_VIN_SENSOR_EXP_GAIN 0xc01056fd
struct vin_exp_gain { int exp_val, gain_val, r_gain, b_gain; };
static void sensor_exp_gain(struct cam *c, int exp, int gain)
{
    if (c->sd_fd < 0) return;
    struct vin_exp_gain eg = { exp, gain, 0, 0 };
    if (xioctl(c->sd_fd, VIDIOC_VIN_SENSOR_EXP_GAIN, &eg) < 0 && (c->ae_frames % 120) == 0)
        blog("cam %s: VIN_SENSOR_EXP_GAIN failed (%d)", c->dev, errno);
}
static void cam_ae_step(struct cam *c, int fd)
{
    int l = c->luma, hi = AE_TARGET + 18, lo = AE_TARGET - 18;
    int ne = c->exp_cur, ng = c->gain_cur;
    if (l <= hi && l >= lo) {
        /* in band: trade gain for exposure time (less noise) while exposure is under one frame, slowly */
        if (c->ae_gain_id && ng > c->gain_min && ne < AE_EXP_CAP) {
            int ng2 = ng * 92 / 100; if (ng2 < c->gain_min) ng2 = c->gain_min;
            int ne2 = (int)((long long)ne * ng / ng2); if (ne2 > AE_EXP_CAP) ne2 = AE_EXP_CAP;
            sensor_exp_gain(c, ne2, ng2); c->exp_cur = ne2; c->gain_cur = ng2;
        }
        return;
    }
    /* proportional: the change is a fraction of the error, never more than 10 % per step (a sensor applies a new exposure
     * one or two frames later; big multiplicative jumps overshoot and the picture pumps bright / dark) */
    int pct = (AE_TARGET - l) * 100 / (l > 0 ? l : 1);                       /* % change of light needed */
    if (pct > 10) pct = 10; if (pct < -10) pct = -10;
    if (l > 235) pct = -20;                                                    /* blown out: a bigger step down is safe */
    if (pct < 0) {
        if (ne > c->exp_min) { ne = ne * (100 + pct) / 100; if (ne < c->exp_min) ne = c->exp_min; }
        else if (c->ae_gain_id && ng > c->gain_min) { ng = ng * (100 + pct) / 100; if (ng < c->gain_min) ng = c->gain_min; }
    } else {
        if (ne < AE_EXP_CAP) { ne = ne * (100 + pct) / 100 + 1; if (ne > AE_EXP_CAP) ne = AE_EXP_CAP; }
        else if (c->ae_gain_id && ng < c->gain_max) { ng = ng * (100 + pct) / 100 + 1; if (ng > c->gain_max) ng = c->gain_max; }
        else if (ne < c->exp_max) { ne = ne * (100 + pct) / 100 + 1; if (ne > c->exp_max) ne = c->exp_max; }
    }
    if (pct < 0 && ne == c->exp_cur && ne > c->exp_min) ne--;                 /* integer floor: always make progress */
    if (ne != c->exp_cur || ng != c->gain_cur) sensor_exp_gain(c, ne, ng);
    if (ne != c->exp_cur && c->sd_fd >= 0) { struct v4l2_control cv; cv.id = V4L2_CID_EXPOSURE; cv.value = ne; xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv); }
    if (ng != c->gain_cur && c->sd_fd >= 0) { struct v4l2_control cv; cv.id = V4L2_CID_GAIN; cv.value = ng; xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv); }
    if (ne != c->exp_cur) { struct v4l2_control cv; cv.id = c->ae_exp_id; cv.value = ne; if (xioctl(fd, VIDIOC_S_CTRL, &cv) == 0) c->exp_cur = ne; else if ((c->ae_frames % 60) == 0) blog("cam %s: exposure S_CTRL %d failed (%d)", c->dev, ne, errno); }
    if ((c->ae_frames % 120) == 0) blog("cam %s: AE luma %d exp %d gain %d", c->dev, l, c->exp_cur, c->gain_cur);
    if (ng != c->gain_cur) { struct v4l2_control cv; cv.id = c->ae_gain_id; cv.value = ng; if (xioctl(fd, VIDIOC_S_CTRL, &cv) == 0) c->gain_cur = ng; }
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
    {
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
    /* AE controls */
    c->ae_exp_id = c->ae_gain_id = 0;
    { const int exp_ids[] = { V4L2_CID_EXPOSURE, V4L2_CID_EXPOSURE_ABSOLUTE };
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
      if (xioctl(fd, VIDIOC_QUERYCTRL, &qa) == 0) { struct v4l2_control cv; cv.id = V4L2_CID_EXPOSURE_AUTO; cv.value = V4L2_EXPOSURE_MANUAL; xioctl(fd, VIDIOC_S_CTRL, &cv); }
      c->ae_frames = 0;
      c->sd_fd = -1;
      for (int i = 0; i < 8 && c->sd_fd < 0 && c->ae_exp_id; i++) {
          char sdp[32]; snprintf(sdp, sizeof sdp, "/dev/v4l-subdev%d", i);
          int sfd = open(sdp, O_RDWR | O_CLOEXEC); if (sfd < 0) continue;
          struct v4l2_queryctrl q; memset(&q, 0, sizeof q); q.id = V4L2_CID_EXPOSURE;
          struct v4l2_control cv; cv.id = V4L2_CID_GAIN;
          if (xioctl(sfd, VIDIOC_QUERYCTRL, &q) == 0 && q.maximum > q.minimum) {
              int g = xioctl(sfd, VIDIOC_G_CTRL, &cv) == 0 ? cv.value : -1;
              blog("cam %s: subdev %s has exposure [%d..%d], gain cur %d", c->dev, sdp, q.minimum, q.maximum, g);
              c->sd_fd = sfd;
          } else close(sfd);
      }
      /* the driver reports 0 for a control that was never set: seed a daylight-ish start and push it,
       * the loop below then walks it to the scene (exposure unit on Allwinner sensors ~ lines*16) */
      if (c->ae_exp_id) {
          c->exp_cur = c->exp_max / 256 > 4000 ? 4000 : c->exp_max / 4; if (c->exp_cur < c->exp_min) c->exp_cur = c->exp_min;
          struct v4l2_control cv; cv.id = c->ae_exp_id; cv.value = c->exp_cur; if (xioctl(fd, VIDIOC_S_CTRL, &cv) < 0) blog("cam %s: exposure S_CTRL failed (%d)", c->dev, errno);
          if (c->sd_fd >= 0) { cv.id = V4L2_CID_EXPOSURE; if (xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv) < 0) blog("cam %s: subdev exposure S_CTRL failed (%d)", c->dev, errno); }
      }
      if (c->ae_gain_id) {
          c->gain_cur = c->gain_min;
          struct v4l2_control cv; cv.id = c->ae_gain_id; cv.value = c->gain_cur; if (xioctl(fd, VIDIOC_S_CTRL, &cv) < 0) blog("cam %s: gain S_CTRL failed (%d)", c->dev, errno);
          if (c->sd_fd >= 0) { cv.id = V4L2_CID_GAIN; xioctl(c->sd_fd, VIDIOC_S_CTRL, &cv); }
      }
      if (c->ae_exp_id) sensor_exp_gain(c, c->exp_cur, c->gain_cur > 0 ? c->gain_cur : 16);
      blog("cam %s: AE %s exp 0x%x [%d..%d] cur %d, gain 0x%x [%d..%d] cur %d", c->dev, c->ae_exp_id ? "on" : "unavailable",
           c->ae_exp_id, c->exp_min, c->exp_max, c->exp_cur, c->ae_gain_id, c->gain_min, c->gain_max, c->gain_cur);
    }
    *pw=w; *ph=h; *ppadH=padH;
    return 0;
}

#include <sys/resource.h>
#include <sys/syscall.h>
static void *cam_thread(void *arg)
{
    struct cam *c = arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 8);   /* conversion yields to the UI thread */
    while (c->run){
        int fd = open(c->dev, O_RDWR | O_CLOEXEC);
        if (fd<0){ usleep(300000); continue; }
        int w,h,padH;
        if (setup_stream(c,fd,&w,&h,&padH)<0){ close(fd); usleep(300000); continue; }

        struct v4l2_requestbuffers rb; memset(&rb,0,sizeof rb);
        rb.count=NBUF; rb.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rb.memory=V4L2_MEMORY_MMAP;
        if (xioctl(fd,VIDIOC_REQBUFS,&rb)<0){ close(fd); usleep(300000); continue; }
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
            for(int b=0;b<mapped;b++) munmap(map[b],maplen[b]);
            close(fd); usleep(300000); continue;
        }

        uint32_t last_conv = 0, last_sig = 0;
        const uint32_t MIN_INTERVAL = 80;   /* ~12fps cap: drop extra frames cheaply */
        while (c->run){
            struct v4l2_buffer buf; struct v4l2_plane pl; memset(&buf,0,sizeof buf); memset(&pl,0,sizeof pl);
            buf.type=type; buf.memory=V4L2_MEMORY_MMAP; buf.length=1; buf.m.planes=&pl;
            if (xioctl(fd,VIDIOC_DQBUF,&buf)<0){ if(errno==EINVAL||errno==ENODEV) break; usleep(10000); continue; }
            uint32_t t = now_ms();
            if (t - last_sig >= 500) {       /* poll analog signal-lock status */
                last_sig = t;
                struct v4l2_input vi; memset(&vi,0,sizeof vi); vi.index = 0;
                if (xioctl(fd, VIDIOC_ENUMINPUT, &vi) == 0)
                    c->sig_ok = (vi.status & V4L2_IN_ST_NO_SIGNAL) ? 0 : 1;
                else c->sig_ok = 1;
            }
            if (c->dump_req) {
                c->dump_req = 0;
                char pth[64]; snprintf(pth, sizeof pth, "/tmp/cam%c.raw", c->dev[strlen(c->dev)-1]);
                FILE *df = fopen(pth, "wb");
                if (df) { fwrite(map[buf.index], 1, maplen[buf.index], df); fclose(df); blog("cam %s: raw frame -> %s (%u bytes, used %u)", c->dev, pth, maplen[buf.index], pl.bytesused); }
            }
            if (c->enabled && t - last_conv >= MIN_INTERVAL) {
                last_conv = t;
                int back = (c->cur+1)%3; if(back==c->cur) back=(back+1)%3;
                convert_nv12(c, map[buf.index], w, h, padH, c->rgb[back]);
                c->cur = back; c->seq++;
                c->last_ms = t; c->live = 1;
                /* luma Schmitt trigger: need >18 to arm, <10 to drop (anti-flicker) */
                if (c->luma > 18) c->luma_ok = 1; else if (c->luma < 10) c->luma_ok = 0;
                if (c->ae_exp_id && c->ae_on && (++c->ae_frames % 6) == 0) cam_ae_step(c, fd);
            }
            xioctl(fd,VIDIOC_QBUF,&buf);   /* always requeue to keep stream flowing */
        }
        xioctl(fd,VIDIOC_STREAMOFF,&type);
        if (c->sd_fd >= 0) { close(c->sd_fd); c->sd_fd = -1; }
        for(int b=0;b<mapped;b++) munmap(map[b],maplen[b]);
        close(fd);
    }
    return NULL;
}

cam_t *cam_open(const char *dev, int ow, int oh)
{
    struct cam *c = calloc(1,sizeof *c);
    if(!c) return NULL;
    strncpy(c->dev,dev,sizeof(c->dev)-1);
    c->ow=ow; c->oh=oh; c->cur=-1; c->run=1; c->gr=256; c->gg=256; c->gb=256; c->sig_ok=1; c->enabled=1; c->ae_on=(strstr(dev,"video0")!=NULL);   /* AE: the sensor only; the rear is an AV decoder */ cam_params_default(&c->prm); c->prm_gen=1; c->lut_gen=0;
    for(int i=0;i<3;i++){ c->rgb[i]=calloc((size_t)ow*oh,4); if(!c->rgb[i]){ cam_close(c); return NULL; } }
    c->prevY = calloc(GRID_W*GRID_H,1);
    if(pthread_create(&c->th,NULL,cam_thread,c)!=0){ cam_close(c); return NULL; }
    return c;
}

void cam_close(cam_t *c)
{
    if(!c) return;
    if(c->run){ c->run=0; pthread_join(c->th,NULL); }
    for(int i=0;i<3;i++) free(c->rgb[i]);
    free(c->prevY);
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
void cam_set_enabled(cam_t *c, int on){ if(c) c->enabled = on; }
int  cam_enabled(cam_t *c){ return c ? c->enabled : 0; }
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
    c->prm = *p;
    if (c->prm.contrast < 50) c->prm.contrast = 50; if (c->prm.contrast > 200) c->prm.contrast = 200;
    if (c->prm.sat < 0) c->prm.sat = 0; if (c->prm.sat > 200) c->prm.sat = 200;
    c->prm_gen++;
}
void cam_get_auto_gains(cam_t *c, int *r, int *g, int *b)
{
    if (!c) return;
    if (r) *r = c->gr * 100 / 256; if (g) *g = c->gg * 100 / 256; if (b) *b = c->gb * 100 / 256;
}
