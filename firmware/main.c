/*
 * BIMO Command OS  -  V833 display firmware (LVGL v9)
 * ----------------------------------------------------------------------
 * main.c owns the hardware pipeline and boot:
 *   - disp2 layer on ION buffers, G2D hardware 90-degree rotate (landscape
 *     1600x720 UI -> portrait 720x1600 MIPI panel), software fallback
 *   - GT911 touch read directly over /dev/i2c-3 (kernel driver reports 0,0)
 *   - camera engines, audio, network, mirror and hub services
 *   - main loop: LVGL timers + frame flip when dirty; it sleeps until the next LVGL timer is due or ui_wake() is
 *     called (a decoded frame, a camera frame, a touch), instead of polling
 * The UI itself lives in ui.c + view_*.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/eventfd.h>
#include <poll.h>
#include <pthread.h>
#include "ui_internal.h"
#include "update.h"
#include "vdec.h"

cam_t *g_front, *g_rear;
volatile int g_dirty = 1;
static volatile int g_dump = 0;
static void on_sigusr1(int s) { (void)s; g_dump = 1; ui_wake(); }

/* crash handler: raw return addresses to /tmp/bimo_crash.txt; resolve on the
 * host with  arm-none-linux-gnueabihf-addr2line -e firmware/bimo.dbg -f -i <addr> */
#include <execinfo.h>
#include <ucontext.h>
static void on_crash(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = (ucontext_t *)ctx;
    int fd = open("/tmp/bimo_crash.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    char line[160];
    int l = snprintf(line, sizeof line, "signal %d addr=%p\npc 0x%lx\nlr 0x%lx\nsp 0x%lx\nfp 0x%lx\n", sig,
                     si ? si->si_addr : NULL, (unsigned long)uc->uc_mcontext.arm_pc, (unsigned long)uc->uc_mcontext.arm_lr,
                     (unsigned long)uc->uc_mcontext.arm_sp, (unsigned long)uc->uc_mcontext.arm_fp);
    if (fd >= 0) write(fd, line, (size_t)l);
    write(2, line, (size_t)l);
    /* crude stack scan: print every word on the stack that looks like a text address */
    unsigned long *sp = (unsigned long *)uc->uc_mcontext.arm_sp;
    extern char __executable_start, etext;
    for (int i = 0; i < 2000; i++) {
        unsigned long v = sp[i];
        if (v >= (unsigned long)&__executable_start && v < (unsigned long)&etext) {
            l = snprintf(line, sizeof line, "0x%lx\n", v);
            if (fd >= 0) write(fd, line, (size_t)l);
        }
    }
    if (fd >= 0) close(fd);
    {   /* /tmp is gone after the reset that follows: keep a copy on the card */
        int in = open("/tmp/bimo_crash.txt", O_RDONLY), out = open("/mnt/sd/bimo/logs/crash_last.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        char buf[512]; ssize_t r;
        if (in >= 0 && out >= 0) { while ((r = read(in, buf, sizeof buf)) > 0) if (write(out, buf, (size_t)r) != r) break; fsync(out); }
        if (in >= 0) close(in); if (out >= 0) close(out);
    }
    signal(sig, SIG_DFL); raise(sig);
}
static void install_crash_handler(void)
{
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL); sigaction(SIGILL, &sa, NULL);
}
void ui_screenshot_request(void) { g_dump = 1; ui_wake(); }

/* ---------- UI loop wake-up ----------
 * The loop blocks in poll() on this descriptor for as long as LVGL has nothing due. Producers (mirror decode, camera
 * conversion, the touch thread) call ui_wake() when there is something to show or read; it is safe from any thread and
 * from a signal handler. An eventfd, or a pipe on a kernel without one. */
static int g_wake_r = -1, g_wake_w = -1;
static void wake_init(void)
{
    int e = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (e >= 0) { g_wake_r = g_wake_w = e; return; }
    int p[2];
    if (pipe(p) == 0) {
        for (int i = 0; i < 2; i++) { fcntl(p[i], F_SETFL, fcntl(p[i], F_GETFL) | O_NONBLOCK); fcntl(p[i], F_SETFD, FD_CLOEXEC); }
        g_wake_r = p[0]; g_wake_w = p[1];
    }
}
void ui_wake(void)
{
    if (g_wake_w < 0) return;
    uint64_t one = 1;
    if (write(g_wake_w, &one, sizeof one) < 0) { /* already signalled (counter or pipe full): nothing to do */ }
}
static void wake_wait(uint32_t ms)
{
    if (g_wake_r < 0) { usleep((ms > 4 ? 4 : ms) * 1000); return; }      /* no descriptor: the old short sleep */
    struct pollfd pf = { g_wake_r, POLLIN, 0 };
    if (poll(&pf, 1, (int)ms) > 0) { uint64_t buf[8]; while (read(g_wake_r, buf, sizeof buf) > 0) { } }
}

/* ---------- PID 1 support (only when used as init of a bare rootfs) ---------- */
static void init_as_pid1(void)
{
    if (getpid() != 1) return;
    mkdir("/proc", 0555); mkdir("/sys", 0555); mkdir("/dev", 0755); mkdir("/tmp", 0777);
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
}

/* ---------- V833 disp2 layer + ION buffers ---------- */
#define PW 720
#define PH 1600
#define LW UI_W
#define LH UI_H

static uint32_t *g_ion[2];
static unsigned long long g_iommu[2];
static int g_cur = 0;
static int g_dispfd = -1;
static uint32_t *g_rbuf = 0;
static unsigned long long g_rbuf_iommu = 0;
static int g_g2dfd = -1;
static int g_ionfd = -1;
static int g_cedarfd = -1;
static pthread_mutex_t g_g2dmx = PTHREAD_MUTEX_INITIALIZER;   /* the engine runs one job at a time: flip rotation + vdec blits share it */

static void ion_flush(void *vaddr, unsigned long len)
{
    struct { unsigned long start, end; } r;
    r.start = (unsigned long)vaddr; r.end = r.start + len;
    if (g_ionfd >= 0) ioctl(g_ionfd, 5, &r);
}
struct bb_ion_alloc { unsigned int len, align, heap_mask, flags, handle; };
struct bb_ion_fd    { int handle, fd; };
struct bb_iommu     { int fd; unsigned int iommu_addr; };

static int ion_alloc_one(int ion, int cedar, unsigned long len, uint32_t **cpu, unsigned long long *iommu)
{
    struct bb_ion_alloc a; memset(&a, 0, sizeof a);
    a.len = len; a.align = 4096; a.heap_mask = 5; a.flags = 3;
    if (ioctl(ion, 0xc0144900, &a)) return -2;
    struct bb_ion_fd f; memset(&f, 0, sizeof f); f.handle = a.handle;
    if (ioctl(ion, 0xc0084902, &f)) return -3;
    uint32_t *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, f.fd, 0);
    if (m == MAP_FAILED) return -4;
    ioctl(cedar, 0x206, 0);
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = f.fd;
    if (ioctl(cedar, 0x502, &ip) || !ip.iommu_addr) return -5;
    *cpu = m; *iommu = ip.iommu_addr; memset(m, 0, len);
    return 0;
}
static int ion_disp_init(void)
{
    int ion = open("/dev/ion", O_RDWR | O_CLOEXEC);
    int cedar = open("/dev/cedar_dev", O_RDWR | O_CLOEXEC);
    if (ion < 0 || cedar < 0) return -1;
    g_ionfd = ion; g_cedarfd = cedar;
    unsigned long len = (unsigned long)PW * PH * 4;
    for (int i = 0; i < 2; i++) { int r = ion_alloc_one(ion, cedar, len, &g_ion[i], &g_iommu[i]); if (r) return r; }
    if (ion_alloc_one(ion, cedar, len, &g_rbuf, &g_rbuf_iommu) == 0) {
        ion_flush(g_rbuf, len);
        g_g2dfd = open("/dev/g2d", O_RDWR | O_CLOEXEC);
    }
    g_dispfd = open("/dev/disp", O_RDWR | O_CLOEXEC);
    return g_dispfd < 0 ? -6 : 0;
}
/* ---- for vdec.c / mirror.c: ION buffers the display engine and G2D can address ---- */
int disp_ion_alloc(unsigned long len, uint32_t **cpu, unsigned long long *iommu, int *fd_out)
{
    if (g_ionfd < 0 || g_cedarfd < 0) return -1;
    struct bb_ion_alloc a; memset(&a, 0, sizeof a);
    a.len = len; a.align = 4096; a.heap_mask = 5; a.flags = 3;
    if (ioctl(g_ionfd, 0xc0144900, &a)) return -2;
    struct bb_ion_fd f; memset(&f, 0, sizeof f); f.handle = a.handle;
    if (ioctl(g_ionfd, 0xc0084902, &f)) return -3;
    uint32_t *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, f.fd, 0);
    if (m == MAP_FAILED) return -4;
    ioctl(g_cedarfd, 0x206, 0);
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = f.fd;
    if (ioctl(g_cedarfd, 0x502, &ip) || !ip.iommu_addr) return -5;
    *cpu = m; *iommu = ip.iommu_addr; if (fd_out) *fd_out = f.fd; memset(m, 0, len);
    return 0;
}
int disp_ion_buf_alloc(disp_ion_buf_t *b, unsigned long len)
{
    memset(b, 0, sizeof *b);
    if (g_ionfd < 0 || g_cedarfd < 0) return -1;
    struct bb_ion_alloc a; memset(&a, 0, sizeof a);
    a.len = len; a.align = 4096; a.heap_mask = 5; a.flags = 3;
    if (ioctl(g_ionfd, 0xc0144900, &a)) return -2;
    struct bb_ion_fd f; memset(&f, 0, sizeof f); f.handle = a.handle;
    if (ioctl(g_ionfd, 0xc0084902, &f)) return -3;
    uint32_t *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, f.fd, 0);
    if (m == MAP_FAILED) return -4;
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = f.fd;
    if (ioctl(g_cedarfd, 0x502, &ip) || !ip.iommu_addr) return -5;
    b->cpu = m; b->len = len; b->iommu = ip.iommu_addr; b->fd = f.fd; b->handle = a.handle;
    return 0;
}
void disp_ion_buf_free(disp_ion_buf_t *b)
{
    if (!b->cpu) return;
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = b->fd; ip.iommu_addr = (unsigned int)b->iommu;
    ioctl(g_cedarfd, 0x503, &ip);
    munmap(b->cpu, b->len); close(b->fd);
    struct { int handle; } h = { b->handle }; ioctl(g_ionfd, 0xc0044901, &h);     /* ION_IOC_FREE */
    memset(b, 0, sizeof *b);
}
int disp_ion_import(int fd, unsigned long long *iommu)
{
    if (g_cedarfd < 0) return -1;
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = fd;
    if (ioctl(g_cedarfd, 0x502, &ip) || !ip.iommu_addr) return -2;
    *iommu = ip.iommu_addr; return 0;
}
void disp_ion_flush(void *cpu, unsigned long len) { ion_flush(cpu, len); }
int  disp_g2d_fd(void) { return g_g2dfd; }
void disp_g2d_lock(void) { pthread_mutex_lock(&g_g2dmx); }
void disp_g2d_unlock(void) { pthread_mutex_unlock(&g_g2dmx); }
void disp_ion_unimport(unsigned long long iommu, int fd)
{
    if (g_cedarfd < 0) return;
    struct bb_iommu ip; memset(&ip, 0, sizeof ip); ip.fd = fd; ip.iommu_addr = (unsigned int)iommu;
    ioctl(g_cedarfd, 0x503, &ip);                                     /* IOCTL_FREE_IOMMU_ADDR */
}

static void disp_commit(unsigned long long addr)
{
    unsigned char cfg[224]; memset(cfg, 0, sizeof cfg);
    *(unsigned int *)(cfg + 0) = 0;
    cfg[4] = 16; cfg[5] = 1; cfg[6] = 0xff;
    *(unsigned int *)(cfg + 16) = PW; *(unsigned int *)(cfg + 20) = PH;
    *(unsigned long long *)(cfg + 32) = addr;
    *(unsigned int *)(cfg + 80) = PW; *(unsigned int *)(cfg + 84) = PH;
    *(unsigned int *)(cfg + 116) = 0;
    *(unsigned long long *)(cfg + 160) = ((unsigned long long)PW) << 32;
    *(unsigned long long *)(cfg + 168) = ((unsigned long long)PH) << 32;
    *(unsigned int *)(cfg + 192) = 1;
    *(unsigned int *)(cfg + 196) = 2;
    *(unsigned int *)(cfg + 200) = 0;
    unsigned int ar[3] = { 0, (unsigned int)(unsigned long)cfg, 1 };
    ioctl(g_dispfd, 0x47, ar);
}
#define ROT_T 16
static void rotate_full(const uint32_t *src, uint32_t *dst)
{
    for (int ly0 = 0; ly0 < LH; ly0 += ROT_T) {
        int lye = ly0 + ROT_T; if (lye > LH) lye = LH;
        for (int lx0 = 0; lx0 < LW; lx0 += ROT_T) {
            int lxe = lx0 + ROT_T; if (lxe > LW) lxe = LW;
            for (int lx = lx0; lx < lxe; lx++) {
                const uint32_t *s = src + (size_t)ly0 * LW + lx;
                uint32_t *d = dst + (size_t)lx * PW + (LH - 1 - ly0);
                for (int ly = ly0; ly < lye; ly++) { *d = *s; s += LW; d -= 1; }
            }
        }
    }
}
/* G2D (cmd 0x55 BITBLT_H, 96-byte image struct, physical/iommu addresses) */
typedef struct { int x, y; unsigned int w, h; } g2d_rect_t;
typedef struct { unsigned int w, h; } g2d_size_t;
typedef struct { int x, y; } g2d_coor_t;
typedef struct {
    int bbuff; unsigned int color; int format; unsigned int laddr[3]; unsigned int haddr[3];
    unsigned int width, height; unsigned int align[3]; g2d_rect_t clip_rect; g2d_size_t resize;
    g2d_coor_t coor; unsigned int gamut; unsigned int use_phy_addr;
} g2d_image_t;
typedef struct { int flag_h; g2d_image_t src; g2d_image_t dst; } g2d_blt_t;
#define G2D_CMD_BITBLT_H  0x55
#define G2D_ROT_90        0x100
static int g2d_rotate(unsigned int src_addr, unsigned int dst_addr)
{
    g2d_blt_t b; memset(&b, 0, sizeof b);
    b.flag_h = G2D_ROT_90;
    b.src.format = 0; b.src.use_phy_addr = 1; b.src.laddr[0] = src_addr;
    b.src.width = LW; b.src.height = LH; b.src.clip_rect.w = LW; b.src.clip_rect.h = LH;
    b.dst.format = 0; b.dst.use_phy_addr = 1; b.dst.laddr[0] = dst_addr;
    b.dst.width = PW; b.dst.height = PH; b.dst.clip_rect.w = PW; b.dst.clip_rect.h = PH;
    pthread_mutex_lock(&g_g2dmx); int r = ioctl(g_g2dfd, G2D_CMD_BITBLT_H, (unsigned long)&b); pthread_mutex_unlock(&g_g2dmx);
    return r;
}
#define MAX_DIRTY_SPANS 12
static struct { int y1, y2; } g_dirty_spans[MAX_DIRTY_SPANS];
static int g_ndirty = 0;
static void flush_dirty_rows(void)
{
    if (g_ndirty > 0 && g_rbuf && g_ionfd >= 0) {
        for (int i = 0; i < g_ndirty; i++) {
            int y1 = g_dirty_spans[i].y1 < 0 ? 0 : g_dirty_spans[i].y1;
            int y2 = g_dirty_spans[i].y2 >= LH ? LH - 1 : g_dirty_spans[i].y2;
            if (y2 >= y1) ion_flush(g_rbuf + (size_t)y1 * LW, (unsigned long)(y2 - y1 + 1) * LW * 4);
        }
    }
    g_ndirty = 0;
}
int disp_g2d_blit_rbuf(unsigned long long src_iommu, int sw, int sh, int dx, int dy)
{
    if (g_g2dfd < 0 || !g_rbuf_iommu || !src_iommu) return -1;
    if (dx < 0 || dy < 0 || sw <= 0 || sh <= 0 || dx + sw > LW || dy + sh > LH) return -1;
    flush_dirty_rows();
    g2d_blt_t b; memset(&b, 0, sizeof b);
    b.flag_h = 0;
    b.src.format = 0; b.src.use_phy_addr = 1; b.src.laddr[0] = (unsigned int)src_iommu;
    b.src.width = sw; b.src.height = sh; b.src.clip_rect.w = sw; b.src.clip_rect.h = sh;
    b.dst.format = 0; b.dst.use_phy_addr = 1; b.dst.laddr[0] = (unsigned int)g_rbuf_iommu;
    b.dst.width = LW; b.dst.height = LH;
    b.dst.clip_rect.x = dx; b.dst.clip_rect.y = dy; b.dst.clip_rect.w = sw; b.dst.clip_rect.h = sh;
    pthread_mutex_lock(&g_g2dmx); int r = ioctl(g_g2dfd, G2D_CMD_BITBLT_H, (unsigned long)&b); pthread_mutex_unlock(&g_g2dmx);
    if (r == 0) g_dirty = 1;
    return r;
}
static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    (void)px;
    if (area) {
        int y1 = area->y1, y2 = area->y2;
        if (g_ndirty > 0 && y1 <= g_dirty_spans[g_ndirty - 1].y2 + 16 && y2 >= g_dirty_spans[g_ndirty - 1].y1 - 16) {
            if (y1 < g_dirty_spans[g_ndirty - 1].y1) g_dirty_spans[g_ndirty - 1].y1 = y1;
            if (y2 > g_dirty_spans[g_ndirty - 1].y2) g_dirty_spans[g_ndirty - 1].y2 = y2;
        } else if (g_ndirty < MAX_DIRTY_SPANS) {
            g_dirty_spans[g_ndirty].y1 = y1;
            g_dirty_spans[g_ndirty].y2 = y2;
            g_ndirty++;
        } else {
            if (y1 < g_dirty_spans[g_ndirty - 1].y1) g_dirty_spans[g_ndirty - 1].y1 = y1;
            if (y2 > g_dirty_spans[g_ndirty - 1].y2) g_dirty_spans[g_ndirty - 1].y2 = y2;
        }
    } else {
        g_dirty_spans[0].y1 = 0; g_dirty_spans[0].y2 = LH - 1; g_ndirty = 1;
    }
    g_dirty = 1;
    lv_display_flush_ready(d);
}

/* ---------- GT911 touch over I2C ---------- */
#define I2C_M_RD   0x0001
#define I2C_RDWR   0x0707
struct i2c_msg_u { uint16_t addr; uint16_t flags; uint16_t len; uint8_t *buf; };
struct i2c_rdwr_u { struct i2c_msg_u *msgs; uint32_t nmsgs; };
static int g_i2cfd = -1, g_gtaddr = 0x14;
static int g_tx = 0, g_ty = 0, g_tpress = 0;
static int g_presses = 0, g_last_x = 0, g_last_y = 0, g_i2c_err = 0;
static volatile int g_cal_mode = 0;
void touch_stats(int *presses, int *x, int *y, int *down)
{
    if (presses) *presses = g_presses; if (x) *x = g_last_x; if (y) *y = g_last_y; if (down) *down = g_tpress;
}
void touch_raw(int *rx, int *ry, int *down) { if (rx) *rx = g_tx; if (ry) *ry = g_ty; if (down) *down = g_tpress; }
void touch_set_cal_mode(int on) { g_cal_mode = on; }
static volatile int g_cal_req = 0;
static void on_sigusr2(int s) { (void)s; g_cal_req = 1; ui_wake(); }   /* kill -USR2 $(pidof bimo) -> calibration screen */
static int gt_rd(uint16_t reg, uint8_t *buf, int len)
{
    uint8_t ra[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xff) };
    struct i2c_msg_u m[2] = { { (uint16_t)g_gtaddr, 0, 2, ra }, { (uint16_t)g_gtaddr, I2C_M_RD, (uint16_t)len, buf } };
    struct i2c_rdwr_u d = { m, 2 };
    return ioctl(g_i2cfd, I2C_RDWR, &d);
}
static int gt_wr1(uint16_t reg, uint8_t v)
{
    uint8_t t[3] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xff), v };
    struct i2c_msg_u m = { (uint16_t)g_gtaddr, 0, 3, t };
    struct i2c_rdwr_u d = { &m, 1 };
    return ioctl(g_i2cfd, I2C_RDWR, &d);
}
static pthread_mutex_t g_i2c_mx = PTHREAD_MUTEX_INITIALIZER;
static int gt_rd_l(uint16_t reg, uint8_t *buf, int len) { pthread_mutex_lock(&g_i2c_mx); int r = gt_rd(reg, buf, len); pthread_mutex_unlock(&g_i2c_mx); return r; }
static int gt_wr_l(uint16_t reg, const uint8_t *v, int len)
{
    uint8_t t[2 + 200]; if (len > 200) return -1;
    t[0] = (uint8_t)(reg >> 8); t[1] = (uint8_t)(reg & 0xff); memcpy(t + 2, v, (size_t)len);
    struct i2c_msg_u m = { (uint16_t)g_gtaddr, 0, (uint16_t)(2 + len), t };
    struct i2c_rdwr_u d = { &m, 1 };
    pthread_mutex_lock(&g_i2c_mx); int r = ioctl(g_i2cfd, I2C_RDWR, &d); pthread_mutex_unlock(&g_i2c_mx);
    return r;
}

/* ---- GT911 configuration block 0x8047..0x8100 (184 cfg bytes + checksum + fresh flag) ----
 * 0x8047 version, 0x8048/49 X max, 0x804A/4B Y max, 0x8053 Screen_Touch_Level,
 * 0x8054 Screen_Leave_Level (lower = more sensitive), 0x80FF checksum, 0x8100 config_fresh. */
#define GT_CFG_BASE 0x8047
#define GT_CFG_LEN  184
#define GT_CFG_BAK  "/etc/gt911_config.bin"
static uint8_t g_gtcfg[GT_CFG_LEN + 2];
static int g_gtcfg_ok = 0;
static uint8_t gt_cfg_checksum(const uint8_t *c) { unsigned s = 0; for (int i = 0; i < GT_CFG_LEN; i++) s += c[i]; return (uint8_t)((~s) + 1); }
static int gt_cfg_read(uint8_t *c)
{
    if (gt_rd_l(GT_CFG_BASE, c, GT_CFG_LEN + 2) < 0) return -1;
    return gt_cfg_checksum(c) == c[GT_CFG_LEN] ? 0 : -2;
}
static int gt_cfg_write(uint8_t *c)
{
    c[GT_CFG_LEN] = gt_cfg_checksum(c); c[GT_CFG_LEN + 1] = 1;     /* checksum + config_fresh */
    if (gt_wr_l(GT_CFG_BASE, c, GT_CFG_LEN + 2) < 0) return -1;
    usleep(100000);
    uint8_t back[GT_CFG_LEN + 2];
    if (gt_cfg_read(back) < 0) return -2;
    return memcmp(back, c, GT_CFG_LEN) == 0 ? 0 : -3;
}
/* a config worth keeping: a version and a real output resolution. An all-zero block passes the checksum (seen 2026-10-25:
 * "cfg ver 0x00 res 0x0" - the sensitivity profile was then written on top of it and the panel stopped reporting touches) */
static int gt_cfg_valid(const uint8_t *c)
{
    int xr = c[1] | (c[2] << 8), yr = c[3] | (c[4] << 8);
    return c[0] != 0 && xr >= 100 && xr <= 4096 && yr >= 100 && yr <= 4096;
}
static int gt_factory(uint8_t *fac)
{
    int fd = open(GT_CFG_BAK, O_RDONLY); if (fd < 0) return -1;
    int n = read(fd, fac, GT_CFG_LEN); close(fd);
    return n == GT_CFG_LEN && gt_cfg_valid(fac) ? 0 : -2;
}
static void gt_cfg_init(void)
{
    int rd = gt_cfg_read(g_gtcfg);
    if (rd == 0 && !gt_cfg_valid(g_gtcfg)) {
        /* the chip holds a broken config (or answered with zeros): put the factory one back */
        uint8_t fac[GT_CFG_LEN + 2];
        blog("touch: chip config invalid (ver 0x%02x res %dx%d)", g_gtcfg[0], g_gtcfg[1] | (g_gtcfg[2] << 8), g_gtcfg[3] | (g_gtcfg[4] << 8));
        if (gt_factory(fac) == 0) {
            int r = gt_cfg_write(fac);
            if (r == -3) { fac[0] = (uint8_t)(fac[0] + 1); r = gt_cfg_write(fac); }
            blog("touch: factory config restored (%d)", r);
            rd = gt_cfg_read(g_gtcfg);
        } else blog("touch: no valid factory config in " GT_CFG_BAK);
    }
    if (rd != 0) { blog("touch: config read failed (checksum?)"); return; }
    if (!gt_cfg_valid(g_gtcfg)) { blog("touch: config still invalid, leaving it alone"); return; }
    g_gtcfg_ok = 1;
    blog("touch: cfg ver 0x%02x res %dx%d touch_level %d leave_level %d",
         g_gtcfg[0], g_gtcfg[1] | (g_gtcfg[2] << 8), g_gtcfg[3] | (g_gtcfg[4] << 8), g_gtcfg[0x8053 - GT_CFG_BASE], g_gtcfg[0x8054 - GT_CFG_BASE]);
    if (!file_exists(GT_CFG_BAK) && gt_cfg_valid(g_gtcfg)) {   /* keep the factory config once, for restore */
        int fd = open(GT_CFG_BAK, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { write(fd, g_gtcfg, GT_CFG_LEN); close(fd); sync(); blog("touch: factory config saved to " GT_CFG_BAK); }
    }
}
/* hi=1: lower the touch/leave thresholds to ~60 % of factory (clamped); hi=2: ~42 % (the lightest touch: a brush of the
 * finger registers; checked for phantom touches with nobody at the panel before it was offered); hi=0: factory values */
int touch_set_sensitivity(int hi)
{
    if (!g_gtcfg_ok) return -1;
    uint8_t fac[GT_CFG_LEN];
    if (gt_factory(fac) != 0) memcpy(fac, g_gtcfg, GT_CFG_LEN);
    if (!gt_cfg_valid(fac)) { blog("touch: no valid config to base the sensitivity on"); return -1; }
    /* build from the factory config, not from what was last read off the chip: a bad read must never be written back */
    uint8_t c[GT_CFG_LEN + 2]; memcpy(c, fac, GT_CFG_LEN); c[0] = g_gtcfg[0] > fac[0] ? g_gtcfg[0] : fac[0];
    int tl = fac[0x8053 - GT_CFG_BASE], ll = fac[0x8054 - GT_CFG_BASE];
    /* factory: 20 ms scan (0x8056=0x0f), first-touch filter 3 frames (0x8050 bits 7:6),
     * low-power after 3 s (0x8055). Together a tap had to last >60 ms to be reported at
     * all, and the first tap after idle hit the slow low-power scan. High profile:
     * 10 ms scan, no first-touch filter, low-power only after 15 s idle. */
    int filt = fac[0x8050 - GT_CFG_BASE], rate = fac[0x8056 - GT_CFG_BASE], lp = fac[0x8055 - GT_CFG_BASE];
    if (hi) {
        int pc = hi >= 2 ? 42 : 60;
        tl = tl * pc / 100; ll = ll * pc / 100; if (tl < 8) tl = 8; if (ll < 5) ll = 5; if (ll >= tl) ll = tl - 2;
        filt = (filt & 0x3f) > 4 ? 4 : (filt & 0x3f);     /* first-touch filter 0, normal filter <= 4 */
        rate = 0x05; lp = 0x0f;                           /* 10 ms scan (was 5): the report register is polled, and a scan whose
                                                             * result finds the last report unread is dropped - at 5 ms that was half of them,
                                                             * the "no fingers" report included (see touch_thread) */
    }
    const uint8_t *cur = g_gtcfg;                       /* what the chip holds now */
    if (gt_cfg_valid(cur) && !memcmp(cur + 1, fac + 1, 4) &&
        cur[0x8053 - GT_CFG_BASE] == tl && cur[0x8054 - GT_CFG_BASE] == ll && cur[0x8050 - GT_CFG_BASE] == filt &&
        cur[0x8056 - GT_CFG_BASE] == rate && cur[0x8055 - GT_CFG_BASE] == lp) { blog("touch: sensitivity already %s (touch_level %d leave_level %d)", hi >= 2 ? "max" : hi ? "high" : "normal", tl, ll); return 0; }
    /* the chip's own flash holds the profile across power cycles: say what differed, so a rewrite on every boot shows up */
    blog("touch: chip has touch %d leave %d filter 0x%02x scan 0x%02x lowpower %d res %dx%d, want %d %d 0x%02x 0x%02x %d",
         cur[0x8053 - GT_CFG_BASE], cur[0x8054 - GT_CFG_BASE], cur[0x8050 - GT_CFG_BASE], cur[0x8056 - GT_CFG_BASE], cur[0x8055 - GT_CFG_BASE],
         cur[1] | (cur[2] << 8), cur[3] | (cur[4] << 8), tl, ll, filt, rate, lp);
    c[0x8053 - GT_CFG_BASE] = (uint8_t)tl; c[0x8054 - GT_CFG_BASE] = (uint8_t)ll;
    c[0x8050 - GT_CFG_BASE] = (uint8_t)filt; c[0x8056 - GT_CFG_BASE] = (uint8_t)rate; c[0x8055 - GT_CFG_BASE] = (uint8_t)lp;
    int r = gt_cfg_write(c);
    if (r == -3) {                                      /* chip kept the old config: bump the version byte and retry */
        c[0] = (uint8_t)(c[0] + 1); r = gt_cfg_write(c);
    }
    if (r == 0) { memcpy(g_gtcfg, c, sizeof c); blog("touch: sensitivity %s (touch_level %d leave_level %d filter 0x%02x scan %d ms lowpower %d s ver 0x%02x)", hi >= 2 ? "MAX" : hi ? "HIGH" : "normal", tl, ll, filt, 5 + (rate & 0xf), lp, c[0]); }
    else blog("touch: sensitivity write failed (%d)", r);
    return r;
}
int touch_sensitivity_levels(int *touch_level, int *leave_level)
{
    if (!g_gtcfg_ok) return -1;
    *touch_level = g_gtcfg[0x8053 - GT_CFG_BASE]; *leave_level = g_gtcfg[0x8054 - GT_CFG_BASE]; return 0;
}

static void *touch_thread(void *a);
static void gt911_init(void)
{
    int f = open("/sys/bus/i2c/drivers/gt9xxnew_ts/unbind", O_WRONLY);
    if (f >= 0) { write(f, "3-0014", 6); close(f); }
    g_i2cfd = open("/dev/i2c-3", O_RDWR | O_CLOEXEC);
    if (g_i2cfd < 0) { blog("touch: no /dev/i2c-3"); return; }
    uint8_t id[4] = {0};
    if (gt_rd(0x8140, id, 4) < 0) { g_gtaddr = 0x5d; (void)gt_rd(0x8140, id, 4); }
    blog("touch: GT9xx id %c%c%c%c @0x%02x", id[0], id[1], id[2], id[3], g_gtaddr);
    {   /* what one poll costs on this bus (the poll rate while a finger is down is chosen from it) */
        struct timespec a, z; uint8_t t[18]; clock_gettime(CLOCK_MONOTONIC, &a);
        for (int i = 0; i < 8; i++) gt_rd(0x814E, t, 1);
        clock_gettime(CLOCK_MONOTONIC, &z); long us1 = ((z.tv_sec - a.tv_sec) * 1000000L + (z.tv_nsec - a.tv_nsec) / 1000) / 8;
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (int i = 0; i < 8; i++) gt_rd(0x814F, t, 16);
        clock_gettime(CLOCK_MONOTONIC, &z); long us16 = ((z.tv_sec - a.tv_sec) * 1000000L + (z.tv_nsec - a.tv_nsec) / 1000) / 8;
        blog("touch: i2c read of 1 byte %ld us, of 16 bytes %ld us", us1, us16);
    }
    gt_cfg_init();
    if (g_cfg.touch_hi_sens) touch_set_sensitivity(g_cfg.touch_hi_sens);
    pthread_t th; pthread_create(&th, NULL, touch_thread, NULL); pthread_detach(th);
}
/* synthetic tap (hub {"t":"tap","x":..,"y":..}) for remote control / latency tests */
static volatile int g_inj_x = -1, g_inj_y = -1; static volatile uint32_t g_inj_until = 0;
void touch_inject(int x, int y, int ms)
{
    /* x,y are UI coordinates: convert to raw through the inverse calibration */
    if (g_cfg.tcal_valid) {
        const float *t = g_cfg.tcal; float det = t[0] * t[4] - t[1] * t[3];
        if (det > 1e-6f || det < -1e-6f) {
            float ux = x - t[2], uy = y - t[5];
            x = (int)(( t[4] * ux - t[1] * uy) / det + 0.5f);
            y = (int)((-t[3] * ux + t[0] * uy) / det + 0.5f);
        }
    } else y = y * 715 / LH;
    g_inj_x = x; g_inj_y = y; g_inj_until = tick_ms() + (ms > 0 ? ms : 90);
    blog("touch: inject raw %d,%d for %d ms", x, y, ms);
}
/* GT911 poll thread: 100 Hz while the panel is in use (and for 2 s after the last report), 40 Hz otherwise,
 * independent of the UI loop so a slow I2C transaction (the bus is shared with the camera decoder) never stalls LVGL.
 * A touch that starts between two idle polls is not lost: the controller holds its report until it is read, and
 * the press edge is latched here.
 * g_touch_evt + ui_wake() tell the UI loop to start reading the pointer again (it stops while nothing touches).
 *
 * When a touch ends (1.4.2, from the display's own logs: 13 of 100 touches were cut in two):
 *  - this chip goes quiet for ~110-130 ms shortly after a touch-down in about one touch in eight, then carries on at
 *    the same coordinates. The old rule "no report for 90 ms = released" ended the touch there and the next report
 *    started a second one: a letter typed twice, SHIFT / 1# toggled on and straight back off ("it did not register"),
 *    a second tap landing on whatever the new view put under the finger. The quiet time allowed is now REL_GAP_MS.
 *  - a "no fingers" report is not believed for REL_BOUNCE_MS: a light finger hovers around the chip's threshold and
 *    drops out for a scan or two. If the touch is back near the same spot within that time it is the same touch.
 *  - half of the "no fingers" reports never reach us (the report register is polled, and clearing it after a read
 *    can wipe a report that arrived in between): those touches end by REL_GAP_MS, the others ~REL_BOUNCE_MS after
 *    the finger lifts.
 *  - two points are read, not one: a second finger coming down while the first is still on the glass (two thumbs on
 *    the keyboard) is a new press at once; before, it was ignored until the first finger lifted. */
#define REL_GAP_MS     170
#define REL_BOUNCE_MS   45
#define SAME_SPOT       70      /* raw units (~70 px): nearer than this is the same finger */
#define TOUCH_LOG_MAX  400      /* per boot: one line per touch in the log, so "it did not take my press" can be looked up */
static void raw_to_ui(int rx, int ry, int *lx, int *ly);
static volatile int g_touch_evt = 0;
/* scripted chip reports (hub {"t":"tsim","s":"ms,fingers,id,x,y;..."}): played through the same code as the chip's own
 * reports, so the rules for when a touch ends can be checked in the emulator and on the display without a finger.
 * One entry = one report at that many ms after the script starts; fingers 0 = the "no fingers" report; raw coordinates. */
#define TSIM_MAX 96
static struct { uint16_t t, x, y; uint8_t np, id; } g_sim[TSIM_MAX];
static volatile int g_sim_n = 0; static int g_sim_i = 0; static uint32_t g_sim_t0 = 0;
void touch_sim(const char *s)
{
    int n = 0; g_sim_n = 0;
    while (s && *s && n < TSIM_MAX) {
        int t, np, id, x, y, used = 0;
        if (sscanf(s, "%d,%d,%d,%d,%d%n", &t, &np, &id, &x, &y, &used) < 5) break;
        g_sim[n].t = (uint16_t)t; g_sim[n].np = (uint8_t)np; g_sim[n].id = (uint8_t)id; g_sim[n].x = (uint16_t)x; g_sim[n].y = (uint16_t)y; n++;
        s += used; if (*s == ';') s++;
    }
    g_sim_i = 0; g_sim_t0 = tick_ms(); g_sim_n = n;
    blog("touch: script of %d reports", n);
}
static volatile int g_i2c_slow = 0;
static volatile uint32_t g_press_seq = 0; static volatile int g_press_x = 0, g_press_y = 0;
uint32_t touch_press_seq(int *rx, int *ry) { if (rx) *rx = g_press_x; if (ry) *ry = g_press_y; return g_press_seq; }
#include <sys/syscall.h>
static void *touch_thread(void *a)
{
    (void)a;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -12);  /* touch sampling beats everything */
    uint32_t last_report = 0;
    unsigned known = 0; int cur_id = -1;                /* track ids on the glass at the last report; the one being followed */
    uint32_t rel_at = 0;                                 /* a "no fingers" report came at this time and is not believed yet */
    uint32_t t_down = 0, max_gap = 0, last_end = 0; int n_rep = 0, sz_min = 0, sz_max = 0, bridged = 0, bounced = 0, n_touch = 0, x0 = 0, y0 = 0;
    #define TOUCH_BEGIN(X, Y, S) do { g_press_x = (X); g_press_y = (Y); g_press_seq++; g_touch_evt = 1; ui_wake(); \
        t_down = now; max_gap = 0; n_rep = 0; sz_min = sz_max = (S); bridged = bounced = 0; x0 = (X); y0 = (Y); } while (0)
    #define TOUCH_END(WHY) do { g_tpress = 0; g_touch_evt = 1; ui_wake(); rel_at = 0; known = 0; cur_id = -1; \
        if (++n_touch <= TOUCH_LOG_MAX) { int ux, uy; raw_to_ui(x0, y0, &ux, &uy); \
            blog("touch: #%d %u ms at %d,%d (raw %d,%d -> %d,%d) %d reports, longest gap %u ms, size %d..%d, %s%s%s, %u ms after the last", \
                 n_touch, last_report - t_down, ux, uy, x0, y0, g_tx, g_ty, n_rep, max_gap, sz_min, sz_max, WHY, \
                 bridged ? ", quiet spell bridged" : "", bounced ? ", dropout bridged" : "", last_end ? t_down - last_end : 0); } \
        last_end = last_report; } while (0)
    for (;;) {
        if (g_inj_x >= 0) {                      /* synthetic tap: behaves exactly like chip reports */
            if (tick_ms() < g_inj_until) {
                g_tx = g_inj_x; g_ty = g_inj_y;
                if (!g_tpress) { g_press_x = g_tx; g_press_y = g_ty; g_press_seq++; g_touch_evt = 1; ui_wake(); }
                g_tpress = 1; last_report = tick_ms();
            } else { g_inj_x = -1; g_tpress = 0; g_touch_evt = 1; ui_wake(); }
            usleep(10000); continue;
        }
        uint8_t b[18] = {0};                     /* status + two points of 8 bytes (id, x, y, size, reserved) */
        uint32_t t0 = tick_ms();
        int rc, sim = g_sim_n > 0;
        if (sim) {                               /* a scripted report in place of the chip's */
            uint32_t el = tick_ms() - g_sim_t0; rc = 0;
            if (g_sim_i < g_sim_n && el >= g_sim[g_sim_i].t) {
                int np = g_sim[g_sim_i].np; b[0] = (uint8_t)(0x80 | np);
                for (int i = 0; i < np && i < 2 && g_sim_i < g_sim_n; i++, g_sim_i++) {      /* fingers > 1: the next entry is the second point */
                    uint8_t *p = &b[1 + i * 8]; p[0] = g_sim[g_sim_i].id; p[1] = g_sim[g_sim_i].x & 0xff; p[2] = g_sim[g_sim_i].x >> 8;
                    p[3] = g_sim[g_sim_i].y & 0xff; p[4] = g_sim[g_sim_i].y >> 8; p[5] = 20;
                }
                if (!np) g_sim_i++;
            } else if (g_sim_i >= g_sim_n && !g_tpress) g_sim_n = 0;
        } else {
        rc = gt_rd_l(0x814E, b, 1);              /* the status byte alone: cheap enough to ask every 3 ms while a finger is down */
        if (rc >= 0 && (b[0] & 0x80) && (b[0] & 0x0f)) rc = gt_rd_l(0x814F, b + 1, (b[0] & 0x0f) > 1 ? 16 : 8);
        }
        uint32_t dt = tick_ms() - t0;
        if (dt > 40 && ++g_i2c_slow <= 10) blog("touch: slow i2c read %u ms (#%d)", dt, g_i2c_slow);
        if (rc >= 0) {
            uint8_t st = b[0]; uint32_t now = tick_ms();
            if (st & 0x80) {
                int np = st & 0x0f; if (np > 2) np = 2;
                if (!sim) { uint8_t z = 0; gt_wr_l(0x814E, &z, 1); }
                if (np > 0) {
                    int id[2], px[2], py[2], ps[2]; unsigned here = 0; int fresh = -1, same = -1;
                    for (int i = 0; i < np; i++) {
                        uint8_t *p = &b[1 + i * 8];
                        id[i] = p[0] & 0x0f; px[i] = p[1] | (p[2] << 8); py[i] = p[3] | (p[4] << 8); ps[i] = p[5] | (p[6] << 8);
                        here |= 1u << id[i];
                        if (!(known & (1u << id[i]))) fresh = i;      /* a finger that was not on the glass at the last report */
                        if (id[i] == cur_id) same = i;
                    }
                    known = here;
                    int k = fresh >= 0 ? fresh : same;                /* follow the newest finger; else the one already followed */
                    if (k >= 0) {
                        int dx = px[k] - g_tx, dy = py[k] - g_ty, near = dx * dx + dy * dy <= SAME_SPOT * SAME_SPOT;
                        uint32_t gap = now - last_report;
                        if (!g_tpress) { g_tx = px[k]; g_ty = py[k]; TOUCH_BEGIN(px[k], py[k], ps[k]); }
                        else if (near && (fresh < 0 || rel_at)) {     /* the same touch going on: after a quiet spell, or back after a dropout */
                            if (rel_at) bounced = 1; else if (gap > 90) bridged = 1;
                        }
                        else if (fresh >= 0 || rel_at || gap > 60) {  /* another finger, or the same one somewhere else after a break: a new press */
                            TOUCH_END(fresh >= 0 && !rel_at ? "another finger came down" : "lifted and came down elsewhere");
                            known = here; g_tx = px[k]; g_ty = py[k]; TOUCH_BEGIN(px[k], py[k], ps[k]);
                        }
                        if (n_rep > 0 && gap > max_gap) max_gap = gap;
                        cur_id = id[k]; g_tx = px[k]; g_ty = py[k]; g_tpress = 1; rel_at = 0; last_report = now; n_rep++;
                        if (ps[k] < sz_min) sz_min = ps[k]; if (ps[k] > sz_max) sz_max = ps[k];
                    } else if (g_tpress && !rel_at) rel_at = now;     /* the followed finger lifted; the ones still down had their press */
                }
                else { known = 0; if (g_tpress && !rel_at) rel_at = now; }
            }
            if (g_tpress) {
                if (rel_at && now - rel_at >= REL_BOUNCE_MS) TOUCH_END("lift reported");
                else if (!rel_at && now - last_report > REL_GAP_MS) TOUCH_END("no reports");
            }
        } else if (++g_i2c_err == 1 || g_i2c_err % 500 == 0) blog("touch: i2c read error %d (count %d)", errno, g_i2c_err);
        /* a finger on the glass (or just off it): every 3 ms, so each 10 ms scan finds its last report read and the lift
         * report is not dropped; 100 Hz for 2 s after; 40 Hz when nothing touches */
        { uint32_t q = tick_ms() - last_report; usleep(g_tpress || q < 300 || sim ? 3000 : q < 2000 ? 10000 : 25000); }
    }
    return NULL;
}
static void raw_to_ui(int rx, int ry, int *lxp, int *lyp)
{
    int lx, ly;
    if (g_cfg.tcal_valid) {
        const float *t = g_cfg.tcal;
        lx = (int)(t[0] * rx + t[1] * ry + t[2] + 0.5f);
        ly = (int)(t[3] * rx + t[4] * ry + t[5] + 0.5f);
    } else { lx = rx; ly = (ry * LH) / 715; }
    if (lx < 0) lx = 0; if (lx >= LW) lx = LW - 1;
    if (ly < 0) ly = 0; if (ly >= LH) ly = LH - 1;
    *lxp = lx; *lyp = ly;
}
static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    /* every press edge latched by the touch thread is delivered as at least one
     * PRESSED sample followed by RELEASED, so a tap shorter than one LVGL loop
     * (which can be 50-90 ms while camera panes redraw) can no longer be missed.
     * A new touch that begins while LVGL still holds the last one (two thumbs, or a quick second tap) is given as
     * RELEASED and then PRESSED in the same read, so both count as taps of their own. */
    static uint32_t seen_seq = 0; static int pending_release = 0, synth_x = 0, synth_y = 0, lv_down = 0;
    int rx, ry, down;
    if (g_press_seq != seen_seq && lv_down) { rx = synth_x; ry = synth_y; down = 0; pending_release = 0; data->continue_reading = true; }
    else if (g_press_seq != seen_seq) { seen_seq = g_press_seq; rx = g_press_x; ry = g_press_y; down = 1; synth_x = rx; synth_y = ry; pending_release = 1; }
    else if (pending_release) { pending_release = 0; rx = synth_x; ry = synth_y; down = g_tpress; }
    else { rx = g_tx; ry = g_ty; down = g_tpress; if (down) { synth_x = rx; synth_y = ry; } }
    lv_down = down;
    int lx, ly; raw_to_ui(rx, ry, &lx, &ly);
    if (g_cal_mode) { data->point.x = lx; data->point.y = ly; data->state = LV_INDEV_STATE_RELEASED; return; }
    static int was_down = 0;
    if (down && !was_down) {
        g_presses++; g_last_x = lx; g_last_y = ly;
    }
    if (down) { g_last_x = lx; g_last_y = ly; }
    was_down = down;
    data->point.x = lx; data->point.y = ly;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void dump_ui(void)
{
    if (g_rbuf && g_ionfd >= 0) ion_flush(g_rbuf, (unsigned long)LW * LH * 4);
    FILE *f = fopen("/tmp/ui.bgra", "wb");
    if (f) {
        static uint32_t line[LW / 2];
        for (int y = 0; y < LH; y += 2) {
            const uint32_t *s = g_rbuf + (size_t)y * LW;
            for (int x = 0; x < LW / 2; x++) line[x] = s[x * 2];
            fwrite(line, 4, LW / 2, f);
        }
        fclose(f);
    }
    FILE *g = fopen("/tmp/ui_full.bgra", "wb");
    if (g) { fwrite(g_rbuf, 4, (size_t)LW * LH, g); fclose(g); }
    if (g_rbuf && g_ionfd >= 0) ion_flush(g_rbuf, (unsigned long)LW * LH * 4);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    init_as_pid1();
    signal(SIGUSR1, on_sigusr1);
    signal(SIGUSR2, on_sigusr2);
    signal(SIGPIPE, SIG_IGN);
    install_crash_handler();
    wake_init();
    setpriority(PRIO_PROCESS, 0, -5);
    blog("BIMO Command OS %s starting (pid %d)", BIMO_VERSION, getpid());
    {   /* for the log: what the kernel does with the clock when the display idles */
        char gov[32], avail[96], khz[16];
        sys_read_str("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", gov, sizeof gov);
        sys_read_str("/sys/devices/system/cpu/cpu0/cpufreq/scaling_available_governors", avail, sizeof avail);
        sys_read_str("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", khz, sizeof khz);
        blog("cpu: governor %s (available: %s) at %s kHz, wake fd %d", gov[0] ? gov : "?", avail[0] ? avail : "?", khz[0] ? khz : "?", g_wake_r);
    }
    cfg_load();
    sd_init();
    audio_init();
    audio_set_volume(g_cfg.volume);
    audio_stream_start();
    set_brightness(g_cfg.brightness);

    int rc = ion_disp_init();
    blog("disp: ion_disp_init=%d iommu0=0x%llx g2d=%d", rc, g_iommu[0], g_g2dfd);

    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = lv_display_create(LW, LH);
    size_t rbsz = (size_t)LW * LH * 4;
    if (!g_rbuf) g_rbuf = malloc(rbsz);
    lv_display_set_buffers(disp, g_rbuf, NULL, rbsz, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);

    gt911_init();
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_read);
    lv_indev_set_scroll_limit(in, 24);      /* was 10 px: a tap that slid a few pixels on a list was taken for a scroll and its click dropped */

    /* both cameras start in standby; ui.c (ui_set_cam_pause_for_view) turns them on for the CAMS view, a snapshot,
     * or the rear signal watch */
    g_front = cam_open("/dev/video0", FRONT_W, FRONT_H);
    g_rear  = cam_open("/dev/video1", REAR_W,  REAR_H);
    cam_set_params(g_front, &g_cfg.cam[0]); cam_set_params(g_rear, &g_cfg.cam[1]);
    blog("cams: front=%p rear=%p (standby)", (void *)g_front, (void *)g_rear);

    mirror_init(UI_W, UI_H);
    { int cw, ch; view_gps_canvas(&cw, &ch); mirror_set_output(cw, ch); }   /* the renderer's first frames already match the map */
    vdec_start();
    hub_init();
    update_init();
    net_init();

    ui_build();
    if (g_dispfd >= 0) disp_commit(g_iommu[g_cur]);
    blog("ui: up");
    watchdog_start(30);

    /* The pointer is read by LVGL's own 16 ms timer only while the panel is in use: the touch thread raises
     * g_touch_evt on a press or release edge, and the timer is paused again once nothing has touched for 400 ms
     * and no list is still coasting (LVGL runs scroll momentum from the pointer read). */
    lv_timer_t *touch_tmr = lv_indev_get_read_timer(in);
    uint32_t touch_busy = tick_ms(); int touch_reading = 1;

    /* loop profiler: worst LVGL handler time and worst flip time per 30 s window, and how often the loop woke */
    uint32_t prof_t0 = tick_ms(), prof_lv_max = 0, prof_flip_max = 0, prof_frames = 0, prof_lv_sum = 0, prof_loops = 0;
    for (;;) {
        uint32_t t0 = tick_ms();
        if (g_touch_evt || g_tpress || g_cal_mode) {
            g_touch_evt = 0; touch_busy = t0;
            if (!touch_reading && touch_tmr) { lv_timer_resume(touch_tmr); lv_timer_ready(touch_tmr); touch_reading = 1; }
        } else if (touch_reading && touch_tmr && t0 - touch_busy > 400 && lv_indev_get_state(in) == LV_INDEV_STATE_RELEASED &&
                   lv_indev_get_scroll_obj(in) == NULL) {
            lv_timer_pause(touch_tmr); touch_reading = 0;
        }
        ui_frame_poll();                 /* a decoded mirror / map frame or a camera frame goes on screen now */
        uint32_t idle = lv_timer_handler();
        uint32_t t1 = tick_ms();
        if (t1 - t0 > prof_lv_max) prof_lv_max = t1 - t0;
        prof_lv_sum += t1 - t0; prof_loops++;
        if (g_dump) { dump_ui(); g_dump = 0; }
        if (g_cal_req) { g_cal_req = 0; ui_calibrate_start(); idle = 0; }
        if (g_dirty) {
            int back = g_cur ^ 1, done = 0;
            if (g_g2dfd >= 0) {
                flush_dirty_rows();
                done = (g2d_rotate((unsigned int)g_rbuf_iommu, (unsigned int)g_iommu[back]) == 0);
            }
            if (!done && g_ion[back]) rotate_full(g_rbuf, g_ion[back]);
            if (g_dispfd >= 0) disp_commit(g_iommu[back]);
            g_cur = back; g_dirty = 0;
            uint32_t t2 = tick_ms();
            if (t2 - t1 > prof_flip_max) prof_flip_max = t2 - t1;
            prof_frames++;
        }
        if (t1 - prof_t0 >= 30000) {
            blog("prof: lvgl max %u ms avg %u ms over %u loops (%u wakes/s), %u frames (flip max %u ms)",
                 prof_lv_max, prof_loops ? prof_lv_sum / prof_loops : 0, prof_loops, prof_loops * 1000 / (t1 - prof_t0), prof_frames, prof_flip_max);
            prof_t0 = t1; prof_lv_max = prof_flip_max = prof_frames = prof_lv_sum = prof_loops = 0;
        }
        /* sleep until the next LVGL timer is due (the 33 ms view tick when nothing else runs) or until ui_wake() */
        if (idle == LV_NO_TIMER_READY || idle > 500) idle = 500;
        if (idle) wake_wait(idle);
    }
    return 0;
}
