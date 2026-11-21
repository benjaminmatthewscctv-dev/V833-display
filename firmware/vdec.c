/* vdec.c - see vdec.h. Protocol as documented in build/vdec/bimo-vdec.c. */
#include "bimo.h"
#include "vdec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <dirent.h>

#define HELPER   "/mnt/sd/bimo/vdec/bimo-vdec"
#define LIBDIR   "/mnt/sd/bimo/vdec"
#define SOCK     "/tmp/bimo-vdec.sock"
#define MAGIC    0x31434456u
#define G2D_CMD_BITBLT_H 0x55
#define G2D_FMT_ARGB8888 0
#define G2D_FMT_NV12     0x28          /* the decoder's NV12 (Cb first) wants g2d_fmt_enh 0x28 on this chip; 0x29 decodes too but swaps Cb/Cr (blue showed as yellow, the green cast). Overridable with cfg vdec_fmt */
enum { T_FRAME = 1, T_RELEASE = 2, T_RESET = 3, T_H264 = 4, T_PICTURE = 10, T_ERROR = 11, T_DROPPED = 12 };
typedef struct { uint32_t magic, type, len; } hdr_t;
typedef struct { uint32_t w, h, stride, fmt, bufId, phyY, phyC, left, top, right, bottom; } pic_msg_t;
typedef struct { int x, y; unsigned int w, h; } g2d_rect_t;
typedef struct { unsigned int w, h; } g2d_size_t;
typedef struct { int x, y; } g2d_coor_t;
typedef struct {
    int bbuff; unsigned int color; int format; unsigned int laddr[3]; unsigned int haddr[3];
    unsigned int width, height; unsigned int align[3]; g2d_rect_t clip_rect; g2d_size_t resize; g2d_coor_t coor; unsigned int gamut; unsigned int use_phy_addr;
} g2d_image_t;
typedef struct { int flag_h; g2d_image_t src; g2d_image_t dst; } g2d_blt_t;

static int sfd = -1; static pid_t helper = 0;
static volatile int ready = 0;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static unsigned frames = 0, fails = 0, drops = 0, imports = 0; static unsigned last_ms = 0, g2d_ms = 0; static char last_err[64] = "";
static volatile int dump_req = 0;   /* cmd=vdecdump: write the next frame's source NV12 + blitted ARGB to /tmp */
static disp_ion_buf_t cp_src;            /* vdec_copy staging buffer */
static unsigned copies = 0, copy_ms = 0;
static int streak = 0, cycles = 0; static uint32_t off_until = 0;    /* backoff: a failing hardware path must never slow the map */

static int read_all(int fd, void *b, size_t n) { size_t o = 0; while (o < n) { ssize_t r = read(fd, (char *)b + o, n - o); if (r <= 0) { if (r < 0 && errno == EINTR) continue; return -1; } o += r; } return 0; }
static int send_all(int fd, const void *b, size_t n) { size_t o = 0; while (o < n) { ssize_t r = send(fd, (const char *)b + o, n - o, MSG_NOSIGNAL); if (r <= 0) { if (r < 0 && errno == EINTR) continue; return -1; } o += r; } return 0; }

/* a message with an optional fd attached (SCM_RIGHTS) */
static int recv_msg(int fd, hdr_t *h, void *payload, size_t cap, int *pass_fd)
{
    *pass_fd = -1;
    struct iovec iov = { h, sizeof *h };
    char cbuf[CMSG_SPACE(sizeof(int))]; struct msghdr m; memset(&m, 0, sizeof m);
    m.msg_iov = &iov; m.msg_iovlen = 1; m.msg_control = cbuf; m.msg_controllen = sizeof cbuf;
    ssize_t r = recvmsg(fd, &m, MSG_WAITALL);
    if (r != (ssize_t)sizeof *h) return -1;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(pass_fd, CMSG_DATA(c), sizeof(int));
    if (h->magic != MAGIC || h->len > cap) return -1;
    if (h->len && read_all(fd, payload, h->len) != 0) return -1;
    return 0;
}

static void disconnect(void) { if (sfd >= 0) close(sfd); sfd = -1; ready = 0; }

/* files uploaded as <name>.new while the helper ran (bimo-update.py --put x:/mnt/sd/bimo/vdec/x.new) replace the originals at the next start */
static void adopt_staged(void)
{
    DIR *d = opendir(LIBDIR); if (!d) return; struct dirent *e; int n = 0;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name); if (l < 5 || strcmp(e->d_name + l - 4, ".new")) continue;
        char from[160], to[160]; snprintf(from, sizeof from, LIBDIR "/%s", e->d_name); snprintf(to, sizeof to, LIBDIR "/%.*s", (int)(l - 4), e->d_name);
        if (rename(from, to) == 0) n++; else blog("vdec: cannot adopt %s (%d)", e->d_name, errno);
    }
    closedir(d); if (n) blog("vdec: adopted %d staged file(s)", n);
}
static int spawn_helper(void)
{
    adopt_staged();
    if (access(HELPER, X_OK) != 0) return -1;
    pid_t p = fork();
    if (p == 0) {
        setsid(); for (int i = 3; i < 1024; i++) close(i);
        int nul = open("/dev/null", O_RDONLY); dup2(nul, 0);
        int lg = open("/tmp/bimo-vdec.log", O_WRONLY | O_CREAT | O_TRUNC, 0644); if (lg >= 0) { dup2(lg, 1); dup2(lg, 2); }
        setenv("LD_LIBRARY_PATH", LIBDIR, 1);
        execl(HELPER, "bimo-vdec", "--serve", SOCK, (char *)0);
        _exit(127);
    }
    helper = p; return p > 0 ? 0 : -1;
}

static int connect_helper(void)
{
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un sa; memset(&sa, 0, sizeof sa); sa.sun_family = AF_UNIX; strncpy(sa.sun_path, SOCK, sizeof sa.sun_path - 1);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) { close(fd); return -1; }
    struct timeval tv = { 1, 500000 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    sfd = fd; ready = 1; return 0;
}

static void *start_thread(void *a)
{
    (void)a;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (access(HELPER, X_OK) != 0) { if (attempt == 0) blog("vdec: no helper at " HELPER " (software decode)"); sleep(5); continue; }
        if (spawn_helper() != 0) { blog("vdec: cannot start the helper"); return NULL; }
        for (int i = 0; i < 40; i++) { usleep(250000); if (connect_helper() == 0) { blog("vdec: hardware decoder helper up (pid %d)", (int)helper); return NULL; } }
        int st = 0; if (waitpid(helper, &st, WNOHANG) > 0) blog("vdec: helper exited (%d), see /tmp/bimo-vdec.log", WEXITSTATUS(st));
        sleep(2);
    }
    blog("vdec: helper never answered: software decode");
    return NULL;
}
void vdec_start(void) { if (!g_cfg.vdec) { blog("vdec: off (cfg vdec=0)"); return; } pthread_t th; pthread_create(&th, NULL, start_thread, NULL); pthread_detach(th); }
int  vdec_ready(void) { return ready; }

static int decode_common(int type, int flags, const uint8_t *jpg, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                         int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h);
/* the H.264 core writes YUV_MB32_420 (format 7): each plane in 32x32-byte tiles, tiles row-major across the 32-aligned
 * width. G2D reads only linear NV12, so the copy step untiles: 32 bytes at a time into a plane of stride ws. */
static int h264_cw, h264_ch;          /* the size the H.264 source announced (its hello): the decoder pads to 16 and reports no crop */
void vdec_set_h264_size(int w, int h) { h264_cw = w; h264_ch = h; }
static void detile_mb32(uint8_t *dst, const uint8_t *src, int ws, int rows)
{
    int tiles = ws / 32;
    for (int y = 0; y < rows; y++) {
        const uint8_t *t = src + (size_t)(y >> 5) * tiles * 1024 + (size_t)(y & 31) * 32;
        uint8_t *d = dst + (size_t)y * ws;
        for (int k = 0; k < tiles; k++) memcpy(d + k * 32, t + (size_t)k * 1024, 32);
    }
}
int vdec_decode_to(const uint8_t *jpg, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                   int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h)
{ return decode_common(T_FRAME, -1, jpg, n, dst, dst_iommu, dw, dh, fill, x0, y0, iw, ih, src_w, src_h); }
int vdec_decode_h264_to(int flags, const uint8_t *au, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                        int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h)
{ return decode_common(T_H264, flags, au, n, dst, dst_iommu, dw, dh, fill, x0, y0, iw, ih, src_w, src_h); }
static int decode_common(int type, int flags, const uint8_t *jpg, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                         int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h)
{
    if (!ready || disp_g2d_fd() < 0 || !dst_iommu) return -1;
    if (off_until && (int32_t)(tick_ms() - off_until) < 0) return -1;
    pthread_mutex_lock(&mx);
    uint32_t t0 = tick_ms();
    hdr_t h = { MAGIC, (uint32_t)type, (uint32_t)n + (flags >= 0 ? 1 : 0) };
    uint8_t fb = (uint8_t)(flags < 0 ? 0 : flags);
    if (send_all(sfd, &h, sizeof h) != 0 || (flags >= 0 && send_all(sfd, &fb, 1) != 0) || send_all(sfd, jpg, n) != 0) { snprintf(last_err, sizeof last_err, "send failed"); disconnect(); fails++; pthread_mutex_unlock(&mx); return -1; }
    hdr_t rh; char payload[256]; int pfd = -1;
    if (recv_msg(sfd, &rh, payload, sizeof payload, &pfd) != 0) { snprintf(last_err, sizeof last_err, "no answer"); disconnect(); fails++; pthread_mutex_unlock(&mx); return -1; }
    if (rh.type != T_PICTURE) {
        if (rh.type == T_ERROR) { snprintf(last_err, sizeof last_err, "%.*s", (int)(rh.len < 63 ? rh.len : 63), payload); if (type != T_H264) fails++; }
        else drops++;                              /* H.264: the stream config / frames before the first key frame give no picture */
        if (pfd >= 0) close(pfd);
        pthread_mutex_unlock(&mx); return -1;
    }
    pic_msg_t pm; memcpy(&pm, payload, sizeof pm);
    /* map the decoder's buffer through our own cedar handle (the proven path); its own IOMMU address is the fallback */
    unsigned long long src_iommu = 0; int imported = 0;
    if (g_cfg.vdec_import && pfd >= 0 && disp_ion_import(pfd, &src_iommu) == 0) { imported = 1; imports++; }
    else src_iommu = pm.phyY;
    unsigned int ybase = (unsigned int)src_iommu, cbase = ybase + (pm.phyC && pm.phyC > pm.phyY ? pm.phyC - pm.phyY : pm.stride * pm.h);
    if (pm.fmt == 7 && pfd >= 0) {                 /* tiled (H.264): untile into our own linear NV12 buffer, always */
        int ws = (int)(((pm.stride > pm.w ? pm.stride : pm.w) + 31) & ~31u), hs = (int)((pm.h + 31) & ~31u), hc = (int)((pm.h / 2 + 31) & ~31u);
        unsigned long coff = cbase - ybase, map = coff + (unsigned long)ws * hc, ylen = (unsigned long)ws * pm.h, need = ylen + ylen / 2 + 4096;
        (void)hs;
        if (cp_src.len < need) { disp_ion_buf_free(&cp_src); disp_ion_buf_alloc(&cp_src, need); }
        uint8_t *m = cp_src.cpu ? mmap(0, map, PROT_READ, MAP_SHARED, pfd, 0) : MAP_FAILED;
        if (m != MAP_FAILED) {
            uint32_t tc = tick_ms();
            detile_mb32((uint8_t *)cp_src.cpu, m, ws, (int)pm.h);
            detile_mb32((uint8_t *)cp_src.cpu + ylen, m + coff, ws, (int)pm.h / 2);
            munmap(m, map);
            disp_ion_flush(cp_src.cpu, ylen + ylen / 2);
            ybase = (unsigned int)cp_src.iommu; cbase = ybase + ylen; pm.stride = (uint32_t)ws; pm.fmt = 6;
            copy_ms = tick_ms() - tc; copies++;
        } else { if (pfd >= 0) close(pfd); pthread_mutex_unlock(&mx); return -1; }
    } else if (g_cfg.vdec_copy && pfd >= 0) {     /* CPU copy of the picture into our own buffer; G2D reads that instead */
        unsigned long ylen = (unsigned long)pm.stride * pm.h, coff = cbase - ybase, need = ylen + ylen / 2 + 4096;
        if (cp_src.len < need) { disp_ion_buf_free(&cp_src); disp_ion_buf_alloc(&cp_src, need); }
        uint8_t *m = cp_src.cpu ? mmap(0, coff + ylen / 2, PROT_READ, MAP_SHARED, pfd, 0) : MAP_FAILED;
        if (m != MAP_FAILED) {
            uint32_t tc = tick_ms();
            memcpy(cp_src.cpu, m, ylen); memcpy((uint8_t *)cp_src.cpu + ylen, m + coff, ylen / 2);
            munmap(m, coff + ylen / 2);
            disp_ion_flush(cp_src.cpu, ylen + ylen / 2);
            ybase = (unsigned int)cp_src.iommu; cbase = ybase + ylen; copy_ms = tick_ms() - tc; copies++;
        }
    }
    /* the picture size is nWidth x nHeight; the crop rectangle only ever removes MJPEG's 16-px padding, and the decode
     * leaves stale crop values behind after a resolution change (a 960x640 crop on a 1136x720 stream was seen) */
    int pw = (int)(pm.right - pm.left), ph = (int)(pm.bottom - pm.top);
    int crop_ok = pm.left == 0 && pm.top == 0 && pw > 0 && ph > 0 && pw <= (int)pm.w && ph <= (int)pm.h && (int)pm.w - pw < 16 && (int)pm.h - ph < 16;
    if (!crop_ok) { pm.left = 0; pm.top = 0; pm.right = pm.w; pm.bottom = pm.h; pw = (int)pm.w; ph = (int)pm.h; }
    if (type == T_H264 && h264_cw > 0 && h264_ch > 0 && h264_cw <= pw && h264_ch <= ph && pw - h264_cw < 32 && ph - h264_ch < 32) {
        pw = h264_cw; ph = h264_ch; pm.right = pm.left + pw; pm.bottom = pm.top + ph;
    }
    *src_w = pw; *src_h = ph;
    int sw = pw, sh = ph;
    /* fit / fill scaling into dw x dh */
    int tw, th;
    if (!fill) { if ((long)sw * dh > (long)sh * dw) { tw = dw; th = (int)((long)sh * dw / sw); } else { th = dh; tw = (int)((long)sw * dh / sh); } }
    else       { if ((long)sw * dh > (long)sh * dw) { th = dh; tw = (int)((long)sw * dh / sh); } else { tw = dw; th = (int)((long)sh * dw / sw); } }
    if (tw < 2) tw = 2; if (th < 2) th = 2;
    int ox = (dw - tw) / 2, oy = (dh - th) / 2;
    /* the drawn rectangle, clipped to the destination */
    int cx = ox < 0 ? 0 : ox, cy = oy < 0 ? 0 : oy, cw = ox < 0 ? dw : tw, ch = oy < 0 ? dh : th;
    /* G2D: NV12 (stride x h, IOMMU) -> ARGB8888 dst; source crop then resize to tw x th, placed at (ox, oy).
     * A negative origin (fill mode) is expressed as a source crop instead, so the destination rectangle stays inside. */
    g2d_blt_t b; memset(&b, 0, sizeof b);
    int nv12 = g_cfg.vdec_fmt ? g_cfg.vdec_fmt : G2D_FMT_NV12;      /* 0x28 for the decoder's NV12; its NV21 (fmt 5) is the other code */
    b.src.format = pm.fmt == 5 ? (nv12 == 0x28 ? 0x29 : 0x28) : nv12; b.src.use_phy_addr = 1;
    b.src.laddr[0] = ybase; b.src.laddr[1] = cbase;
    b.src.width = pm.stride; b.src.height = pm.h;
    int sx = (int)pm.left, sy = (int)pm.top, scw = sw, sch = sh;
    if (ox < 0) { int cut = (int)((long)(-ox) * sw / tw); sx += cut; scw -= 2 * cut; }
    if (oy < 0) { int cut = (int)((long)(-oy) * sh / th); sy += cut; sch -= 2 * cut; }
    b.src.clip_rect.x = sx; b.src.clip_rect.y = sy; b.src.clip_rect.w = scw; b.src.clip_rect.h = sch;
    b.dst.format = G2D_FMT_ARGB8888; b.dst.use_phy_addr = 1; b.dst.laddr[0] = (unsigned int)dst_iommu;
    b.dst.width = dw; b.dst.height = dh;
    b.dst.clip_rect.x = cx; b.dst.clip_rect.y = cy; b.dst.clip_rect.w = cw; b.dst.clip_rect.h = ch;
    /* Track letterbox geometry per destination ION buffer so we only memset + cache-flush
     * when the source/canvas geometry changes or an LVGL CPU overlay is visible. */
    static struct { unsigned long long iommu; int dw, dh, cx, cy, cw, ch; } lb_state[4];
    int slot = -1;
    for (int i = 0; i < 4; i++) {
        if (lb_state[i].iommu == dst_iommu) { slot = i; break; }
        if (slot < 0 && lb_state[i].iommu == 0) slot = i;
    }
    if (slot < 0) slot = 0;
    int geom_changed = (lb_state[slot].iommu != dst_iommu || lb_state[slot].dw != dw || lb_state[slot].dh != dh ||
                        lb_state[slot].cx != cx || lb_state[slot].cy != cy || lb_state[slot].cw != cw || lb_state[slot].ch != ch);
    if (geom_changed) {
        if (cx > 0 || cy > 0 || cw < dw || ch < dh) {           /* letterbox bars (fit mode) */
            for (int y = 0; y < dh; y++) {
                if (y < cy || y >= cy + ch) { memset(dst + (size_t)y * dw, 0, (size_t)dw * 4); continue; }
                if (cx > 0) memset(dst + (size_t)y * dw, 0, (size_t)cx * 4);
                if (cx + cw < dw) memset(dst + (size_t)y * dw + cx + cw, 0, (size_t)(dw - cx - cw) * 4);
            }
        }
        disp_ion_flush(dst, (unsigned long)dw * dh * 4);
        lb_state[slot].iommu = dst_iommu;
        lb_state[slot].dw = dw; lb_state[slot].dh = dh;
        lb_state[slot].cx = cx; lb_state[slot].cy = cy; lb_state[slot].cw = cw; lb_state[slot].ch = ch;
    }
    if (g_cfg.vdec_settle > 0) usleep(g_cfg.vdec_settle * 1000);
    uint32_t t1 = tick_ms();
    disp_g2d_lock(); int r = ioctl(disp_g2d_fd(), G2D_CMD_BITBLT_H, (unsigned long)&b); int g2d_errno = errno; disp_g2d_unlock();
    g2d_ms = tick_ms() - t1;
    if (dump_req && pfd >= 0) {                 /* the same frame from both sides of the engine */
        dump_req = 0; unsigned long ylen = (unsigned long)pm.stride * pm.h, coff = cbase - ybase, len = coff + ylen / 2;
        uint8_t *m = mmap(0, len, PROT_READ, MAP_SHARED, pfd, 0);
        FILE *f = fopen("/tmp/src.nv12", "wb");
        if (m != MAP_FAILED && f) { fprintf(f, "%u %u %u %lu""\n", pm.stride, pm.h, pm.fmt, coff); fwrite(m, 1, ylen, f); fwrite(m + coff, 1, ylen / 2, f); }
        if (f) fclose(f); if (m != MAP_FAILED) munmap(m, len);
        disp_ion_flush(dst, (unsigned long)dw * dh * 4);
        f = fopen("/tmp/dst.argb", "wb"); if (f) { fprintf(f, "%d %d""\n", dw, dh); fwrite(dst, 4, (size_t)dw * dh, f); fclose(f); }
        f = fopen("/tmp/last.jpg", "wb"); if (f) { fwrite(jpg, 1, n, f); fclose(f); }
        blog("vdec: dumped src %ux%u fmt %u coff %lu, dst %dx%d (r=%d)", pm.stride, pm.h, pm.fmt, coff, dw, dh, r);
    }
    if (imported) disp_ion_unimport(src_iommu, pfd);
    if (pfd >= 0) close(pfd);
    /* give the buffer back to the decoder (unless already released in helper for untiled H.264 linbuf) */
    uint32_t id = pm.bufId;
    if ((id & 0xFFFF0000u) != 0xFFFF0000u) {
        hdr_t rl = { MAGIC, T_RELEASE, 4 };
        send_all(sfd, &rl, sizeof rl); send_all(sfd, &id, 4);
    }
    if (r != 0) {
        snprintf(last_err, sizeof last_err, "g2d %d fmt 0x%x (src %s)", g2d_errno, b.src.format, imported ? "imported" : "helper addr"); fails++;
        if (++streak >= 3) {                     /* three in a row: software path for 30 s; after 5 such cycles, until restart */
            streak = 0; cycles++; off_until = tick_ms() + (cycles >= 5 ? 0x7fffffff / 2 : 30000); if (!off_until) off_until = 1;
            blog("vdec: %s; %s", last_err, cycles >= 5 ? "hardware path disabled" : "software decode for 30 s");
        }
        pthread_mutex_unlock(&mx); return -1;
    }
    streak = 0;
    extern int ui_overlay_visible(void);
    if (ui_overlay_visible()) disp_ion_flush(dst, (unsigned long)dw * dh * 4);
    *x0 = cx; *y0 = cy; *iw = cw; *ih = ch;
    frames++; last_ms = tick_ms() - t0;
    pthread_mutex_unlock(&mx);
    return 0;
}

void vdec_dump_request(void) { dump_req = 1; }
/* diagnostics: a CPU-made NV12 pattern (Y = horizontal ramp, U = vertical ramp, V = 4 bands) through the same G2D job
 * into a fresh ION buffer, written to path as "W H" + ARGB. Tells a G2D/IOMMU read problem from a decoder one. */
static disp_ion_buf_t st_src;          /* kept between runs so realloc_src can free + re-allocate (address reuse test) */
int vdec_g2d_selftest(const char *path, int sw, int sh, int dw, int dh, int pat, int realloc_src)
{
    if (disp_g2d_fd() < 0) return -1;
    uint32_t *dst; unsigned long long di;
    unsigned long slen = (unsigned long)sw * sh * 3 / 2 + 4096;
    if (realloc_src || st_src.len != slen) { disp_ion_buf_free(&st_src); if (disp_ion_buf_alloc(&st_src, slen) != 0) return -2; }
    uint32_t *src = st_src.cpu; unsigned long long si = st_src.iommu;
    if (disp_ion_alloc((unsigned long)dw * dh * 4, &dst, &di, NULL) != 0) return -3;
    uint8_t *y = (uint8_t *)src, *uv = y + (size_t)sw * sh;
    for (int r = 0; r < sh; r++) for (int x = 0; x < sw; x++) y[(size_t)r * sw + x] = (uint8_t)(16 + (x * 220) / sw);
    for (int r = 0; r < sh / 2; r++) for (int x = 0; x < sw / 2; x++) {
        int rr = pat ? (sh / 2 - 1 - r) : r;                 /* pattern 1 = pattern 0 upside down */
        uv[(size_t)r * sw + x * 2] = (uint8_t)(rr * 255 / (sh / 2)); uv[(size_t)r * sw + x * 2 + 1] = (uint8_t)(((rr * 4) / (sh / 2)) * 60 + 40);
    }
    disp_ion_flush(src, (unsigned long)sw * sh * 3 / 2);
    g2d_blt_t b; memset(&b, 0, sizeof b);
    b.src.format = g_cfg.vdec_fmt ? g_cfg.vdec_fmt : G2D_FMT_NV12; b.src.use_phy_addr = 1;
    b.src.laddr[0] = (unsigned int)si; b.src.laddr[1] = (unsigned int)si + sw * sh; b.src.width = sw; b.src.height = sh;
    b.src.clip_rect.w = sw; b.src.clip_rect.h = sh;
    b.dst.format = G2D_FMT_ARGB8888; b.dst.use_phy_addr = 1; b.dst.laddr[0] = (unsigned int)di; b.dst.width = dw; b.dst.height = dh;
    b.dst.clip_rect.w = dw; b.dst.clip_rect.h = dh;
    disp_ion_flush(dst, (unsigned long)dw * dh * 4);
    disp_g2d_lock(); int r = ioctl(disp_g2d_fd(), G2D_CMD_BITBLT_H, (unsigned long)&b); int e = errno; disp_g2d_unlock();
    disp_ion_flush(dst, (unsigned long)dw * dh * 4);
    FILE *f = fopen(path, "wb"); if (f) { fprintf(f, "%d %d""\n", dw, dh); fwrite(dst, 4, (size_t)dw * dh, f); fclose(f); }
    blog("vdec: g2d selftest %dx%d -> %dx%d pat %d src iommu 0x%llx fd %d r=%d errno=%d", sw, sh, dw, dh, pat, si, st_src.fd, r, e);
    return r ? 100 + e : 0;     /* the two ION buffers are left allocated (diagnostics only) */
}
void vdec_retry(void) { pthread_mutex_lock(&mx); streak = 0; cycles = 0; off_until = 0; pthread_mutex_unlock(&mx); }

void vdec_status(char *out, int n)
{
    snprintf(out, n, "helper=%s pid=%d frames=%u imports=%u copies=%u(%ums) fails=%u drops=%u last=%ums g2d=%ums backoff=%d err=%s", ready ? "up" : "down", (int)helper, frames, imports, copies, copy_ms, fails, drops, last_ms, g2d_ms,
             off_until && (int32_t)(tick_ms() - off_until) < 0, last_err[0] ? last_err : "-");
}
