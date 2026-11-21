/* update.c - wireless firmware updates over TCP PORT_UPDATE (5836).
 *
 * Protocol (text header line, then the payload):
 *   BIMOUPD1 key=<update_key> size=<bytes> md5=<hex> mode=run|install|stage [reboot=1]\n
 *   <size bytes of the new bimo binary>
 * Replies are lines: "RECV ok", "MD5 ok", "FLASH ok blocks=N", "DONE <what>" or "ERR <why>".
 *   stage   - leave the verified file at /tmp/bimo_new
 *   run     - replace /tmp/bimo and restart into it (dev test; a reboot goes back to the NOR copy)
 *   install - also write it to the extend partition tail (NOR, /dev/mtdblock4 @ block 2048) exactly
 *             like deploy/install-bimo.ps1: write, drop caches, md5 from /dev/mtd4, rewrite once,
 *             then rewrite /etc/tc_hook's block count. reboot=1 reboots instead of a live restart.
 *   BIMOUPD1 key=<k> cmd=ping\n     -> "PONG name=.. ver=.. size=<running binary size>"
 *   BIMOUPD1 key=<k> cmd=restart\n  -> restarts /tmp/bimo as is
 * The key is cfg update_key in /etc/bimo.conf; while it is empty every request is refused. */
#include "bimo.h"
#include "update.h"
#include "camera.h"
#include "audio.h"
#include "sdcard.h"
#include "vdec.h"
#include "mirror.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <dirent.h>
#include <linux/input.h>
#include <sys/mount.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define STAGE   "/tmp/bimo_new"
#define PART    "/tmp/bimo_new.part"
#define RUNNING "/tmp/bimo"
#define MAX_BIN (256 * 4096)             /* extend tail budget: mtd4 is 9 MB (2304 blocks), skip=2048 -> 256 blocks (1 MB) */
#define TC_HOOK "/etc/tc_hook"

static const char hook_text[] =
"#!/bin/sh\n"
"# /etc/tc_hook - sourced by S12app INSTEAD of sdvcam (S12app also disables the\n"
"# watchdog when this file exists). Loads BIMO Command OS from the extend tail (@8MB)\n"
"# via dd (no decompressor needed) and launches it. Written by update.c / install-bimo.ps1.\n"
"echo \"tc_hook: BIMO mode $(/bin/date 2>/dev/null)\" > /tmp/tc_hook_ran 2>/dev/null\n"
"/bin/dd if=/dev/mtdblock4 bs=4096 skip=2048 count=%d of=/tmp/bimo 2>>/tmp/tc_hook_ran\n"
"/bin/chmod 777 /tmp/bimo\n"
"/tmp/bimo </dev/null >/tmp/bimo.log 2>&1 &\n"
"echo \"tc_hook: launched /tmp/bimo pid $!\" >> /tmp/tc_hook_ran\n";

static void reply(int fd, const char *fmt, ...)
{
    char b[300]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 2, fmt, ap); va_end(ap);
    if (n < 0) return; if (n > (int)sizeof b - 2) n = sizeof b - 2;
    b[n++] = '\n';
    send(fd, b, n, MSG_NOSIGNAL);
}
static int rd_line(int fd, char *b, int n)
{
    int i = 0;
    while (i < n - 1) {
        char c; int r = (int)recv(fd, &c, 1, 0);
        if (r <= 0) return -1;
        if (c == '\n') break;
        if (c != '\r') b[i++] = c;
    }
    b[i] = 0; return i;
}
static void kv(const char *line, const char *key, char *out, int n)
{
    out[0] = 0;
    char pat[32]; snprintf(pat, sizeof pat, " %s=", key);
    const char *p = strstr(line, pat); if (!p) return;
    p += strlen(pat); int i = 0;
    while (*p && *p != ' ' && i < n - 1) out[i++] = *p++;
    out[i] = 0;
}
static int sh_out(const char *cmd, char *out, int n)
{
    FILE *p = popen(cmd, "r"); if (!p) return -1;
    size_t r = fread(out, 1, n - 1, p); out[r] = 0;
    int rc = pclose(p);
    out[strcspn(out, "\r\n")] = 0;
    return rc;
}
/* run a shell command detached from this process (survives our exit; no inherited fds) */
static void detach_sh(const char *cmd)
{
    pid_t p = fork();
    if (p == 0) {
        setsid();
        for (int i = 3; i < 1024; i++) close(i);
        int nul = open("/dev/null", O_RDWR); if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        execl("/bin/sh", "sh", "-c", cmd, (char *)0);
        _exit(127);
    }
}
static long file_size(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }

static void write_hook(int blocks)
{
    char *txt = NULL; size_t n = 0; FILE *f = fopen(TC_HOOK, "r");
    if (f) { txt = malloc(8192); if (txt) { n = fread(txt, 1, 8191, f); txt[n] = 0; } fclose(f); }
    char buf[8192];
    char *c = txt ? strstr(txt, "count=") : NULL;
    if (c) {
        /* keep the existing hook, replace only the digits of count= */
        char *d = c + 6; while (*d >= '0' && *d <= '9') d++;
        snprintf(buf, sizeof buf, "%.*scount=%d%s", (int)(c - txt), txt, blocks, d);
    } else snprintf(buf, sizeof buf, hook_text, blocks);
    free(txt);
    f = fopen(TC_HOOK ".tmp", "w");
    if (f) { fputs(buf, f); fclose(f); chmod(TC_HOOK ".tmp", 0755); rename(TC_HOOK ".tmp", TC_HOOK); sync(); }
}

static int flash_install(int fd, int *blocks_out)
{
    long sz = file_size(STAGE);
    if (sz <= 0 || sz > MAX_BIN) { reply(fd, "ERR size %ld outside the extend tail budget", sz); return -1; }
    int blocks = (int)((sz + 4095) / 4096);
    char want[80], got[80], cmd[200];
    sh_out("dd if=" STAGE " bs=4096 conv=sync 2>/dev/null | md5sum", want, sizeof want);
    if (strlen(want) < 32) { reply(fd, "ERR md5sum unavailable"); return -1; }
    int ok = 0;
    for (int attempt = 0; attempt < 2 && !ok; attempt++) {
        system("dd if=" STAGE " of=/dev/mtdblock4 bs=4096 seek=2048 conv=sync 2>/dev/null; sync; sleep 2; echo 3 > /proc/sys/vm/drop_caches");
        snprintf(cmd, sizeof cmd, "dd if=/dev/mtd4 bs=4096 skip=2048 count=%d 2>/dev/null | md5sum", blocks);
        sh_out(cmd, got, sizeof got);
        ok = !strncmp(want, got, 32);
        if (!ok) reply(fd, "VERIFY mismatch (%.8s != %.8s)%s", got, want, attempt ? "" : ", rewriting once");
    }
    if (!ok) { reply(fd, "ERR flash verify failed; tc_hook untouched, the previous image still boots"); return -1; }
    write_hook(blocks);
    *blocks_out = blocks;
    return 0;
}

static void *client_thread(void *a)
{
    int fd = (int)(intptr_t)a;
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    struct timeval tv = { 20, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char line[400], key[64], v[64], md5[40], mode[16], cmd[16];
    line[0] = ' ';
    if (rd_line(fd, line + 1, sizeof line - 1) < 0) goto done;
    if (strncmp(line + 1, "BIMOUPD1 ", 9)) { reply(fd, "ERR not a BIMOUPD1 request"); goto done; }
    kv(line, "key", key, sizeof key);
    if (!g_cfg.update_key[0]) { reply(fd, "ERR updates disabled: no update_key in /etc/bimo.conf"); blog("update: refused (no key set)"); goto done; }
    if (strcmp(key, g_cfg.update_key)) { reply(fd, "ERR bad key"); blog("update: refused (bad key)"); sleep(2); goto done; }
    kv(line, "cmd", cmd, sizeof cmd);
    if (!strcmp(cmd, "ping")) { reply(fd, "PONG name=%s ver=%s size=%ld", g_cfg.hostname, BIMO_VERSION, file_size(RUNNING)); goto done; }
    if (!strcmp(cmd, "log")) {                 /* the display's internal log ring, newest last */
        kv(line, "n", v, sizeof v); int n = atoi(v); if (n <= 0) n = 40; if (n > blog_count()) n = blog_count();
        for (int i = n - 1; i >= 0; i--) { const char *l = blog_line(i); if (l) reply(fd, "%s", l); }
        reply(fd, "DONE %d lines", n); goto done;
    }
    if (!strcmp(cmd, "gpio") || !strcmp(cmd, "cat") || !strcmp(cmd, "ls")) {   /* read-only looks at the board (jack-detect hunting) */
        char path[200]; kv(line, "path", path, sizeof path);
        if (!strcmp(cmd, "gpio")) { if (access("/sys/kernel/debug/gpio", R_OK) != 0) mount("none", "/sys/kernel/debug", "debugfs", 0, NULL); strcpy(path, "/sys/kernel/debug/gpio"); }
        if (!path[0] || strstr(path, "..")) { reply(fd, "ERR path= required"); goto done; }
        if (!strcmp(cmd, "ls")) {
            DIR *dd = opendir(path); if (!dd) { reply(fd, "ERR cannot open %s (%d)", path, errno); goto done; }
            struct dirent *de; int n = 0; while ((de = readdir(dd)) && n < 300) { reply(fd, "%s", de->d_name); n++; } closedir(dd);
            reply(fd, "DONE %d entries", n); goto done;
        }
        FILE *f = fopen(path, "r"); if (!f) { reply(fd, "ERR cannot read %s (%d)", path, errno); goto done; }
        char ol[300]; int n = 0; while (fgets(ol, sizeof ol, f) && n < 400) { ol[strcspn(ol, "\r\n")] = 0; reply(fd, "%s", ol); n++; } fclose(f);
        reply(fd, "DONE %d lines", n); goto done;
    }
    if (!strcmp(cmd, "ev")) {                  /* read-only: input events from /dev/input/eventN for ms milliseconds (jack-detect hunting) */
        char path[64], v[16]; kv(line, "path", path, sizeof path); kv(line, "ms", v, sizeof v); int ms = atoi(v); if (ms <= 0) ms = 3000; if (ms > 20000) ms = 20000;
        int efd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (efd < 0) { reply(fd, "ERR cannot open %s (%d)", path, errno); goto done; }
        unsigned long sw[(SW_MAX + 1) / (8 * sizeof(unsigned long)) + 1]; memset(sw, 0, sizeof sw);
        if (ioctl(efd, EVIOCGSW(sizeof sw), sw) >= 0) reply(fd, "SW state bits %lx", sw[0]);
        uint32_t t0 = tick_ms(); int n = 0;
        while (tick_ms() - t0 < (uint32_t)ms && n < 200) {
            struct input_event e; int r = (int)read(efd, &e, sizeof e);
            if (r == (int)sizeof e) { reply(fd, "EV t=%u type=%u code=%u value=%d", tick_ms() - t0, e.type, e.code, e.value); n++; }
            else usleep(20000);
        }
        close(efd); reply(fd, "DONE %d events", n); goto done;
    }
    if (!strcmp(cmd, "put")) {                 /* cmd=put path=/mnt/sd/bimo/vdec/x size=N md5=.. : a file for the decoder helper (SD card or /tmp only) */
        char path[200], v[40], md5p[40]; kv(line, "path", path, sizeof path); kv(line, "size", v, sizeof v); kv(line, "md5", md5p, sizeof md5p);
        long size = atol(v);
        if ((strncmp(path, "/mnt/sd/", 8) && strncmp(path, "/tmp/", 5)) || strstr(path, "..") || size <= 0 || size > 64 * 1024 * 1024) { reply(fd, "ERR put: /mnt/sd/... or /tmp/..., size 1..64 MB"); goto done; }
        char *slash = strrchr(path, '/'); if (slash && slash != path) { *slash = 0; char mk[220]; snprintf(mk, sizeof mk, "mkdir -p '%s'", path); system(mk); *slash = '/'; }
        char tmpp[160]; snprintf(tmpp, sizeof tmpp, "%s.tmp", path);
        int out = open(tmpp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
        if (out < 0) { reply(fd, "ERR cannot write %s (%d)", path, errno); goto done; }
        static uint8_t pb[16384]; long got = 0;
        while (got < size) {
            int want = (int)(size - got < (long)sizeof pb ? size - got : (long)sizeof pb);
            int r = (int)recv(fd, pb, want, 0);
            if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
            if (write(out, pb, r) != r) break;
            got += r;
        }
        fsync(out); close(out);
        if (got != size) { unlink(tmpp); reply(fd, "ERR received %ld of %ld", got, size); goto done; }
        if (strlen(md5p) == 32) { char sum[80], c[260]; snprintf(c, sizeof c, "md5sum '%s'", tmpp); sh_out(c, sum, sizeof sum); if (strncmp(sum, md5p, 32)) { reply(fd, "ERR md5 mismatch"); unlink(tmpp); goto done; } }
        if (rename(tmpp, path) != 0) { reply(fd, "ERR rename to %s (%d)", path, errno); unlink(tmpp); goto done; }
        reply(fd, "DONE %s %ld bytes", path, size); goto done;
    }
    if (!strcmp(cmd, "get")) {                 /* cmd=get path=/mnt/sd/... or /tmp/...: "DATA n" then n raw bytes then DONE */
        char path[200]; kv(line, "path", path, sizeof path);
        if ((strncmp(path, "/mnt/sd/", 8) && strncmp(path, "/tmp/", 5)) || strstr(path, "..")) { reply(fd, "ERR get: /mnt/sd/... or /tmp/... only"); goto done; }
        int in = open(path, O_RDONLY | O_CLOEXEC); if (in < 0) { reply(fd, "ERR cannot read %s (%d)", path, errno); goto done; }
        struct stat st; fstat(in, &st); reply(fd, "DATA %ld", (long)st.st_size);
        static uint8_t gb[16384]; long left = st.st_size;
        while (left > 0) { int r = (int)read(in, gb, left < (long)sizeof gb ? (size_t)left : sizeof gb); if (r <= 0) break; if (send(fd, gb, r, MSG_NOSIGNAL) != r) break; left -= r; }
        close(in); reply(fd, "DONE %s", path); goto done;
    }
    if (!strcmp(cmd, "g2dtest")) {             /* cmd=g2dtest sw= sh= dw= dh= : synthetic NV12 through G2D -> /tmp/g2dtest.argb */
        char v[16]; int g[6] = { 1136, 720, 1136, 720, 0, 0 }; const char *k[6] = { "sw", "sh", "dw", "dh", "pat", "realloc" };
        for (int i = 0; i < 6; i++) { kv(line, k[i], v, sizeof v); if (v[0]) g[i] = atoi(v); }
        int r = vdec_g2d_selftest("/tmp/g2dtest.argb", g[0], g[1], g[2], g[3], g[4], g[5]);
        if (r) reply(fd, "ERR g2dtest %d", r); else reply(fd, "DONE /tmp/g2dtest.argb %dx%d from %dx%d", g[2], g[3], g[0], g[1]); goto done;
    }
    if (!strcmp(cmd, "vdecdump")) { vdec_dump_request(); reply(fd, "DONE next hardware frame -> /tmp/src.nv12 + /tmp/dst.argb"); goto done; }
    if (!strcmp(cmd, "mapdump")) {             /* the mirror's current output buffer -> /tmp/map.argb ("W H\n" + raw XRGB8888); fetch with cmd=get */
        int w = 0, h = 0; int r = mirror_dump_output("/tmp/map.argb", &w, &h);
        if (r) reply(fd, "ERR mapdump %d", r); else reply(fd, "DONE /tmp/map.argb %dx%d", w, h);
        goto done;
    }
    if (!strcmp(cmd, "vdecstat")) {            /* the hardware decode path: helper state, frames, timings */
        char b[200]; vdec_status(b, sizeof b); reply(fd, "VDEC %s", b);
        FILE *lf = fopen("/tmp/bimo-vdec.log", "r"); if (lf) { char ol[200]; int k = 0; while (fgets(ol, sizeof ol, lf) && k < 12) { ol[strcspn(ol, "\r\n")] = 0; reply(fd, "LOG %s", ol); k++; } fclose(lf); }
        reply(fd, "DONE vdecstat"); goto done;
    }
    if (!strcmp(cmd, "vdec")) {                /* run the decoder helper's self-test: /mnt/sd/bimo/vdec/bimo-vdec --test <jpeg on the card> [count] */
        char img[120], v[12]; kv(line, "img", img, sizeof img); kv(line, "count", v, sizeof v); int count = atoi(v); if (count <= 0) count = 1; if (count > 500) count = 500;
        if (strncmp(img, "/mnt/sd/", 8) || strstr(img, "..")) { reply(fd, "ERR img= must be on the card"); goto done; }
        char c[300]; snprintf(c, sizeof c, "LD_LIBRARY_PATH=/mnt/sd/bimo/vdec /mnt/sd/bimo/vdec/bimo-vdec --test '%s' %d 2>&1", img, count);
        FILE *pp = popen(c, "r"); if (!pp) { reply(fd, "ERR popen"); goto done; }
        char ol[300]; int n = 0; while (fgets(ol, sizeof ol, pp) && n < 200) { ol[strcspn(ol, "\r\n")] = 0; reply(fd, "%s", ol); n++; }
        int rc = pclose(pp); reply(fd, "DONE rc=%d", WEXITSTATUS(rc)); goto done;
    }
    if (!strcmp(cmd, "ve")) {                  /* video engine probe: /dev/cedar_dev env info, IC version, VE version register */
        int vfd = open("/dev/cedar_dev", O_RDWR | O_CLOEXEC);
        if (vfd < 0) { reply(fd, "ERR /dev/cedar_dev (%d)", errno); goto done; }
        struct { uint32_t phymem_start; int32_t phymem_total_size; uint32_t address_macc; } env; memset(&env, 0, sizeof env);
        int r1 = ioctl(vfd, 0x101, &env);                                         /* IOCTL_GET_ENV_INFO */
        reply(fd, "ENV rc=%d phymem_start=0x%08x phymem_total=%d address_macc=0x%08x", r1, env.phymem_start, env.phymem_total_size, env.address_macc);
        int ic = (int)ioctl(vfd, 0x209, 0); reply(fd, "ICVER rc/val=0x%x (IOCTL_GET_IC_VER)", ic);    /* IOCTL_GET_IC_VER */
        int rq = (int)ioctl(vfd, 0x206, 0); reply(fd, "ENGINE_REQ rc=%d", rq);                        /* IOCTL_ENGINE_REQ */
        int en = (int)ioctl(vfd, 0x105, 0); reply(fd, "ENABLE_VE rc=%d", en);                         /* IOCTL_ENABLE_VE */
        volatile uint32_t *regs = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, vfd, 0);
        if (regs == MAP_FAILED) reply(fd, "MMAP failed (%d)", errno);
        else {
            uint32_t v_f0 = regs[0xf0 / 4], v_e0 = regs[0xe0 / 4], v_e4 = regs[0xe4 / 4], v_00 = regs[0];
            reply(fd, "REGS 0x00=0x%08x 0xe0=0x%08x 0xe4=0x%08x 0xf0=0x%08x  -> VE version 0x%04x (reg f0 >> 16)", v_00, v_e0, v_e4, v_f0, v_f0 >> 16);
            munmap((void *)regs, 4096);
        }
        ioctl(vfd, 0x106, 0); ioctl(vfd, 0x207, 0);                                /* DISABLE_VE, ENGINE_REL */
        close(vfd);
        reply(fd, "DONE ve"); goto done;
    }
    if (!strcmp(cmd, "sdformat")) {            /* ERASES the SD card: one FAT32 volume over the whole device (same as the SYSTEM page button) */
        char v[8]; kv(line, "confirm", v, sizeof v);
        if (strcmp(v, "yes")) { reply(fd, "ERR add confirm=yes to erase the card"); goto done; }
        char m[80]; int r = sd_format(m, sizeof m); reply(fd, "%s %s", r == 0 ? "DONE" : "ERR", m); goto done;
    }
    if (!strcmp(cmd, "set")) {                 /* cmd=set name=hostname value=Nav : a /etc/bimo.conf setting, saved */
        extern cam_t *g_front, *g_rear;
        char key2[32], val[80]; kv(line, "name", key2, sizeof key2); kv(line, "value", val, sizeof val);
        if (!strcmp(key2, "hostname")) { strncpy(g_cfg.hostname, val, 31); g_cfg.hostname[31] = 0; }
        else if (!strcmp(key2, "audio_out")) { g_cfg.audio_out = atoi(val); audio_apply_route(); }
        else if (!strcmp(key2, "volume")) { g_cfg.volume = atoi(val); if (g_cfg.volume < 0) g_cfg.volume = 0; if (g_cfg.volume > 100) g_cfg.volume = 100; audio_set_volume(g_cfg.volume); }
        else if (!strcmp(key2, "gps_full")) g_cfg.gps_full = atoi(val);
        else if (!strcmp(key2, "brightness")) { g_cfg.brightness = atoi(val); set_brightness(g_cfg.brightness); }
        else if (!strcmp(key2, "radar_tone")) g_cfg.radar_tone = atoi(val);
        else if (!strcmp(key2, "ui_click")) g_cfg.ui_click = atoi(val) ? 1 : 0;
        else if (!strcmp(key2, "front_cam")) { g_cfg.front_cam = atoi(val) ? 1 : 0; ui_set_cam_pause_for_view(); }
        else if (!strcmp(key2, "cam_standby")) { g_cfg.cam_standby = atoi(val) ? 1 : 0; ui_set_cam_pause_for_view(); }
        else if (!strcmp(key2, "vdec")) g_cfg.vdec = atoi(val);
        else if (!strcmp(key2, "vdec_copy")) g_cfg.vdec_copy = atoi(val);
        else if (!strcmp(key2, "vdec_settle")) g_cfg.vdec_settle = atoi(val);
        else if (!strcmp(key2, "vdec_import")) { g_cfg.vdec_import = atoi(val); vdec_retry(); }
        else if (!strcmp(key2, "vdec_fmt")) { g_cfg.vdec_fmt = (int)strtol(val, 0, 0); vdec_retry(); }
        else if (!strcmp(key2, "cam_reset")) {
            cam_params_default(&g_cfg.cam[0]); cam_params_default(&g_cfg.cam[1]);
            cam_set_params(g_front, &g_cfg.cam[0]); cam_set_params(g_rear, &g_cfg.cam[1]);
        }
        else { reply(fd, "ERR settable: hostname audio_out volume gps_full brightness radar_tone cam_standby front_cam ui_click vdec vdec_fmt vdec_import vdec_settle vdec_copy cam_reset"); goto done; }
        cfg_save(); blog("update: set %s=%s", key2, val); reply(fd, "DONE %s=%s", key2, val); goto done;
    }
    if (!strcmp(cmd, "shot")) {                /* the screen as it is now: /tmp/ui.bgra (800x360) + /tmp/ui_full.bgra (1600x720), fetched with cmd=get */
        unlink("/tmp/ui.bgra"); unlink("/tmp/ui_full.bgra");
        ui_screenshot_request();
        int ok = 0;
        for (int i = 0; i < 60 && !ok; i++) { usleep(50000); ok = file_size("/tmp/ui_full.bgra") == (long)UI_W * UI_H * 4; }
        if (ok) reply(fd, "DONE shot /tmp/ui.bgra 800x360 BGRA, /tmp/ui_full.bgra %dx%d BGRA", UI_W, UI_H); else reply(fd, "ERR no screenshot");
        goto done;
    }
    if (!strcmp(cmd, "dmesg")) {               /* the kernel log ring (read-only) */
        char *kb = malloc(32768); int n = kb ? klogctl(3, kb, 32767) : -1;
        if (n < 0) { free(kb); reply(fd, "ERR klogctl (%d)", errno); goto done; }
        kb[n] = 0; char *q = kb, *e; int lines = 0;
        while ((e = strchr(q, '\n')) && lines < 400) { *e = 0; reply(fd, "%s", q); q = e + 1; lines++; }
        free(kb); reply(fd, "DONE %d lines", lines); goto done;
    }
    if (!strcmp(cmd, "write")) {               /* cmd=write path=/sys/... text=1 : a sysfs attribute only */
        char path[200], text[80]; kv(line, "path", path, sizeof path); kv(line, "text", text, sizeof text);
        if (strncmp(path, "/sys/", 5) || strstr(path, "..")) { reply(fd, "ERR only /sys/ paths"); goto done; }
        FILE *f = fopen(path, "w"); if (!f) { reply(fd, "ERR cannot open %s (%d)", path, errno); goto done; }
        int r = fputs(text, f); fclose(f); reply(fd, "DONE wrote %d", r >= 0 ? (int)strlen(text) : -1); goto done;
    }
    if (!strcmp(cmd, "map")) {                 /* the mirror / map sources: received fps, bitrate, decode time */
        mirror_src_t ms[6]; int n = mirror_sources(ms, 6);
        for (int i = 0; i < n; i++) reply(fd, "SRC %s role=%s %dx%d fps=%d.%d kbps=%d dec_ms=%d frames=%u", ms[i].name, ms[i].role, ms[i].src_w, ms[i].src_h, ms[i].fps_x10 / 10, ms[i].fps_x10 % 10, ms[i].kbps, ms[i].dec_ms, ms[i].frames);
        reply(fd, "DONE %d sources", n); goto done;
    }
    if (!strcmp(cmd, "audio")) {               /* audio routing diagnostics: jack detection, route, the codec's controls */
        char b[300]; audio_jack_info(b, sizeof b); reply(fd, "AUDIO %s stream=%d", b, audio_stream_active());
        char *ctl = malloc(6000); if (ctl && audio_codec_controls(ctl, 6000) > 0) { char *q = ctl, *e; while ((e = strchr(q, '|'))) { *e = 0; reply(fd, "CTL %s", q); q = e + 1; } } free(ctl);
        reply(fd, "DONE audio"); goto done;
    }
    if (!strcmp(cmd, "cam")) {                 /* camera status: is the software AE steering the sensor? */
        extern cam_t *g_front, *g_rear;
        cam_t *cs[2] = { g_front, g_rear }; const char *nm[2] = { "front", "rear" };
        for (int i = 0; i < 2; i++) {
            int e = 0, g = 0, ae = cam_get_ae(cs[i], &e, &g), r = 0, gg = 0, b = 0; cam_get_auto_gains(cs[i], &r, &gg, &b);
            static const char *mn[3] = { "standby", "watch", "live" }; int md = cam_mode(cs[i]);
            reply(fd, "CAM %s live=%d luma=%d ae=%d exp=%d gain=%d wb=%d/%d/%d mode=%s", nm[i], cam_live(cs[i]), cam_luma(cs[i]), ae, e, g, r, gg, b, mn[md < 0 || md > 2 ? 0 : md]);
        }
        reply(fd, "DONE cam"); goto done;
    }
    if (!strcmp(cmd, "restart")) {
        reply(fd, "DONE restarting"); blog("update: restart requested");
        detach_sh("sleep 1; killall bimo; sleep 1; " RUNNING " </dev/null >/tmp/bimo.log 2>&1 &");
        goto done;
    }
    kv(line, "size", v, sizeof v); long size = atol(v);
    kv(line, "md5", md5, sizeof md5);
    kv(line, "mode", mode, sizeof mode); if (!mode[0]) strcpy(mode, "stage");
    kv(line, "reboot", v, sizeof v); int reboot = atoi(v);
    if (size <= 0 || size > MAX_BIN) { reply(fd, "ERR bad size"); goto done; }
    if (strlen(md5) != 32) { reply(fd, "ERR md5 must be 32 hex chars"); goto done; }
    blog("update: %s %ld bytes from a client", mode, size);
    int out = open(PART, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
    if (out < 0) { reply(fd, "ERR cannot write %s", PART); goto done; }
    static uint8_t buf[16384]; long got = 0;
    while (got < size) {
        int want = (int)(size - got < (long)sizeof buf ? size - got : (long)sizeof buf);
        int r = (int)recv(fd, buf, want, 0);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        if (write(out, buf, r) != r) { close(out); reply(fd, "ERR short write (tmpfs full?)"); goto done; }
        got += r;
    }
    fsync(out); close(out);
    if (got != size) { reply(fd, "ERR received %ld of %ld bytes", got, size); goto done; }
    reply(fd, "RECV ok");
    char sum[80]; sh_out("md5sum " PART, sum, sizeof sum);
    if (strncmp(sum, md5, 32)) { reply(fd, "ERR md5 mismatch (%.8s)", sum); unlink(PART); goto done; }
    rename(PART, STAGE); chmod(STAGE, 0755);
    reply(fd, "MD5 ok");
    if (!strcmp(mode, "stage")) { reply(fd, "DONE staged at " STAGE); goto done; }
    if (!strcmp(mode, "install")) {
        int blocks = 0;
        if (flash_install(fd, &blocks) < 0) goto done;
        reply(fd, "FLASH ok blocks=%d", blocks);
        blog("update: flashed %d blocks to the extend tail", blocks);
        if (reboot) {
            reply(fd, "DONE rebooting");
            detach_sh("sleep 1; killall bimo hostapd udhcpd wpa_supplicant udhcpc 2>/dev/null; ifconfig wlan0 down 2>/dev/null; rmmod bcmdhd 2>/dev/null; sync; sleep 1; reboot -f");
            goto done;
        }
    } else if (strcmp(mode, "run")) { reply(fd, "ERR unknown mode %s", mode); goto done; }
    reply(fd, "DONE restarting into the new build");
    blog("update: restarting into " STAGE);
    detach_sh("sleep 1; mv " STAGE " " RUNNING "; chmod 755 " RUNNING "; killall bimo; sleep 1; " RUNNING " </dev/null >/tmp/bimo.log 2>&1 &");
done:
    usleep(200000);
    close(fd);
    return NULL;
}

static void *listen_thread(void *a)
{
    (void)a;
    int ls = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_port = htons(PORT_UPDATE); sa.sin_addr.s_addr = INADDR_ANY;
    int tries = 0;
    while (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0) { if (++tries > 30) { blog("update: bind failed"); return NULL; } usleep(500000); }
    if (listen(ls, 2) < 0) return NULL;
    blog("update: listening on %d (%s)", PORT_UPDATE, g_cfg.update_key[0] ? "key set" : "no key: disabled");
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca;
        int fd = accept4(ls, (struct sockaddr *)&ca, &cl, SOCK_CLOEXEC);
        if (fd < 0) { usleep(100000); continue; }
        /* (not logged: the diagnostics commands would flood the ring; the update itself logs its own lines) */
        pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024);
        pthread_t th; pthread_create(&th, &at, client_thread, (void *)(intptr_t)fd); pthread_detach(th);
    }
    return NULL;
}
void update_init(void)
{
    pthread_t th; pthread_create(&th, NULL, listen_thread, NULL); pthread_detach(th);
}
