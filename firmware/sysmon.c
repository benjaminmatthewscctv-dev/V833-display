/* sysmon.c - see sysmon.h, plus cfg_* and blog_* from bimo.h */
#include "sysmon.h"
#include "bimo.h"
#include "sdcard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <errno.h>

uint32_t tick_ms(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

/* ---------------- file helpers ---------------- */
int file_exists(const char *p) { return access(p, F_OK) == 0; }

int sys_read_str(const char *path, char *buf, int n)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) { if (n) buf[0] = 0; return -1; }
    int r = (int)read(fd, buf, (size_t)(n - 1));
    close(fd);
    if (r < 0) r = 0;
    buf[r] = 0;
    while (r > 0 && (buf[r-1] == '\n' || buf[r-1] == '\r' || buf[r-1] == ' ')) buf[--r] = 0;
    return r;
}
int sys_read_int(const char *path, int def)
{
    char b[32]; if (sys_read_str(path, b, sizeof b) <= 0) return def;
    return atoi(b);
}
int sys_write_str(const char *path, const char *s)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    int r = (int)write(fd, s, strlen(s));
    close(fd);
    return r < 0 ? -1 : 0;
}

int run_cmd(const char *fmt, ...)
{
    char cmd[768];
    va_list ap; va_start(ap, fmt); vsnprintf(cmd, sizeof cmd, fmt, ap); va_end(ap);
    int rc = system(cmd);
    blog("sh: %s -> %d", cmd, rc);
    return rc;
}
int run_cmd_out(char *out, int n, const char *fmt, ...)
{
    char cmd[768];
    va_list ap; va_start(ap, fmt); vsnprintf(cmd, sizeof cmd, fmt, ap); va_end(ap);
    out[0] = 0;
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    int o = 0;
    while (o < n - 1) { int r = (int)fread(out + o, 1, (size_t)(n - 1 - o), p); if (r <= 0) break; o += r; }
    out[o] = 0;
    return pclose(p);
}

/* ---------------- metrics ---------------- */
static long cpu_pi = 0, cpu_pt = 0;
static int read_cpu(int prev)
{
    FILE *f = fopen("/proc/stat", "r"); if (!f) return prev;
    char c[8]; long u,n,s,i,io,irq,sq,st;
    int k = fscanf(f, "%7s %ld %ld %ld %ld %ld %ld %ld %ld", c,&u,&n,&s,&i,&io,&irq,&sq,&st);
    fclose(f);
    if (k < 8) return prev;
    long idle = i + io, total = u+n+s+i+io+irq+sq+st;
    long di = idle - cpu_pi, dt = total - cpu_pt;
    cpu_pi = idle; cpu_pt = total;
    if (dt <= 0) return prev;
    int v = (int)(100 - di*100/dt);
    return v < 0 ? 0 : v > 100 ? 100 : v;
}
static int read_mem(int *usedMB, int *totMB)
{
    FILE *f = fopen("/proc/meminfo", "r"); if (!f) return 0;
    char k[24], u[8]; long v, tot=0, avail=0;
    while (fscanf(f, "%23s %ld %7s", k, &v, u) == 3) {
        if (!strcmp(k,"MemTotal:")) tot = v;
        else if (!strcmp(k,"MemAvailable:")) { avail = v; break; }
    }
    fclose(f);
    if (tot <= 0) return 0;
    if (usedMB) *usedMB = (int)((tot - avail)/1024);
    if (totMB) *totMB = (int)(tot/1024);
    return (int)((tot - avail)*100/tot);
}
static long net_prev = 0; static uint32_t net_prev_ms = 0;
static int read_net(void)
{
    FILE *f = fopen("/proc/net/dev", "r"); if (!f) return 0;
    char line[320]; long total = 0;
    while (fgets(line, sizeof line, f)) {
        char *col = strchr(line, ':'); if (!col) continue;
        if (strstr(line, " lo:")) continue;
        long rb,a,b,c,d,e,g,h,tb;
        if (sscanf(col+1, "%ld %ld %ld %ld %ld %ld %ld %ld %ld",
                   &rb,&a,&b,&c,&d,&e,&g,&h,&tb) >= 9) total += rb + tb;
    }
    fclose(f);
    uint32_t now = tick_ms();
    long dB = total - net_prev; uint32_t dt = now - net_prev_ms;
    net_prev = total; net_prev_ms = now;
    if (dt == 0 || dB < 0) return 0;
    return (int)((dB * 8 / 1000) * 1000 / (long)dt);   /* kbit/s */
}
static int read_temp(void)
{
    const char *paths[] = { "/sys/class/thermal/thermal_zone0/temp",
                            "/sys/class/thermal/thermal_zone1/temp", NULL };
    for (int i=0; paths[i]; i++) {
        int t = sys_read_int(paths[i], -1);
        if (t > 1000) t /= 1000;
        if (t > 0 && t < 150) return t;
    }
    return 0;
}
void sysmon_sample(sysinfo_t *o)
{
    o->cpu_pct = read_cpu(o->cpu_pct);
    o->mem_pct = read_mem(&o->mem_used_mb, &o->mem_total_mb);
    o->net_kbps = read_net();
    o->temp_c = read_temp();
    char b[64];
    if (sys_read_str("/proc/uptime", b, sizeof b) > 0) o->uptime_s = (uint32_t)atof(b);
    if (sys_read_str("/proc/loadavg", b, sizeof b) > 0) {
        double l = atof(b); o->load_x100 = (int)(l * 100);
        char *s = strrchr(b, '/'); o->procs = s ? atoi(s + 1) : 0;
    }
}

void set_brightness(int v)
{
    if (v < 10) v = 10; if (v > 255) v = 255;
    DIR *d = opendir("/sys/class/backlight");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char p[256], s[16];
            snprintf(p, sizeof p, "/sys/class/backlight/%s/brightness", e->d_name);
            snprintf(s, sizeof s, "%d", v);
            sys_write_str(p, s);
        }
        closedir(d);
    }
    /* disp2 brightness as well (0x102 = DISP_LCD_SET_BRIGHTNESS) */
    int fd = open("/dev/disp", O_RDWR);
    if (fd >= 0) { unsigned long a[4] = {0, (unsigned long)v, 0, 0}; ioctl(fd, 0x102, a); close(fd); }
}

void sys_safe_reboot(void)
{
    run_cmd("killall hostapd udhcpd wpa_supplicant udhcpc 2>/dev/null; ifconfig wlan0 down 2>/dev/null; "
            "rmmod bcmdhd 2>/dev/null; sync; sleep 1; reboot -f");
}

/* ---------------- hardware watchdog ----------------
 * The stock S12app turns the watchdog off when tc_hook exists (sdvcam used to
 * feed it). We arm it ourselves once the UI is up: if bimo hangs, the board
 * resets instead of sitting dead. A crash before arming leaves it off, so a
 * broken build cannot reboot-loop the board. */
#include <linux/watchdog.h>
static int wd_fd = -1, wd_period = 2;
static void *wd_thread(void *a)
{
    (void)a;
    for (;;) { ioctl(wd_fd, WDIOC_KEEPALIVE, 0); sleep((unsigned)wd_period); }
    return NULL;
}
void watchdog_start(int timeout_s)
{
    sys_write_str("/sys/class/watchdog/watchdog0/switch", "1");
    wd_fd = open("/dev/watchdog0", O_WRONLY | O_CLOEXEC);
    if (wd_fd < 0) wd_fd = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
    if (wd_fd < 0) { blog("watchdog: not available (%d)", errno); return; }
    int t = timeout_s;
    if (ioctl(wd_fd, WDIOC_SETTIMEOUT, &t) != 0) t = 0;     /* sunxi wdt caps at 16 s; keep whatever it accepts */
    int cur = 0;
    if (ioctl(wd_fd, WDIOC_GETTIMEOUT, &cur) == 0 && cur > 0) t = cur;
    if (t <= 0) t = 16;
    wd_period = t / 4; if (wd_period < 1) wd_period = 1;
    ioctl(wd_fd, WDIOC_KEEPALIVE, 0);
    blog("watchdog: armed, timeout %d s, feeding every %d s", t, wd_period);
    pthread_t th; pthread_create(&th, NULL, wd_thread, NULL); pthread_detach(th);
}

/* ---------------- log ring ---------------- */
#define LOG_N 96
#define LOG_W 160
static char log_ring[LOG_N][LOG_W];
static int log_head = 0, log_cnt = 0;
static uint32_t log_g = 0;
static pthread_mutex_t log_mx = PTHREAD_MUTEX_INITIALIZER;

void blog(const char *fmt, ...)
{
    char b[LOG_W];
    uint32_t t = tick_ms();
    int n = snprintf(b, sizeof b, "%6u.%03u  ", t / 1000, t % 1000);
    va_list ap; va_start(ap, fmt); vsnprintf(b + n, sizeof b - (size_t)n, fmt, ap); va_end(ap);
    pthread_mutex_lock(&log_mx);
    memcpy(log_ring[log_head], b, LOG_W);
    log_head = (log_head + 1) % LOG_N;
    if (log_cnt < LOG_N) log_cnt++;
    log_g++;
    pthread_mutex_unlock(&log_mx);
    fputs(b, stdout); fputc('\n', stdout); fflush(stdout);
    sd_log_line(b);                      /* the per-boot file on the card: what is left to read after a reset */
}
int blog_count(void) { return log_cnt; }
const char *blog_line(int i)
{
    if (i < 0 || i >= log_cnt) return "";
    int idx = (log_head - 1 - i + LOG_N * 2) % LOG_N;
    return log_ring[idx];
}
uint32_t blog_gen(void) { return log_g; }

/* ---------------- config ---------------- */
bimo_cfg_t g_cfg;
#define CFG_PATH "/etc/bimo.conf"      /* overlay (jffs2) -> persistent */

static void cfg_defaults(void)
{
    memset(&g_cfg, 0, sizeof g_cfg);
    strcpy(g_cfg.wifi_mode, "ap");
    strcpy(g_cfg.ap_ssid, "BIMO-DECK");
    strcpy(g_cfg.ap_pass, "bimo-deck-2026");
    g_cfg.usb_tether = 1;
    g_cfg.brightness = 200;
    g_cfg.rear_takeover = 1;
    g_cfg.mirror_touch = 1;
    g_cfg.radar_tone = 1;
    g_cfg.mirror_fit = 0;
    g_cfg.touch_hi_sens = 1;
    g_cfg.gps_map = 1;
    g_cfg.gps_full = 1;
    g_cfg.vdec = 1;
    g_cfg.vdec_copy = 1;
    g_cfg.cam_standby = 1;
    g_cfg.front_cam = 1;
    g_cfg.volume = 85;
    cam_params_default(&g_cfg.cam[0]); cam_params_default(&g_cfg.cam[1]);   /* factory GT911 thresholds (100/70) feel numb; default to 60/42 */
    strcpy(g_cfg.hostname, BIMO_NAME);
}
void cfg_load(void)
{
    cfg_defaults();
    FILE *f = fopen(CFG_PATH, "r");
    if (!f) { blog("cfg: defaults (no %s)", CFG_PATH); return; }
    char line[200];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0; char *k = line, *v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
#define S(key, field) if (!strcmp(k, key)) { strncpy(g_cfg.field, v, sizeof(g_cfg.field) - 1); continue; }
#define I(key, field) if (!strcmp(k, key)) { g_cfg.field = atoi(v); continue; }
        S("wifi_mode", wifi_mode) S("ap_ssid", ap_ssid) S("ap_pass", ap_pass)
        S("sta_ssid", sta_ssid) S("sta_pass", sta_pass) S("sta_bssid", sta_bssid) S("sta_avoid", sta_avoid) S("hostname", hostname) S("update_key", update_key) I("ui_click", ui_click) I("front_cam", front_cam)
        if ((!strncmp(k, "nav_recent", 10) || !strncmp(k, "nav_fav", 7)) ) {
            int rec = k[4] == 'r'; const char *d = k + (rec ? 10 : 7);
            if (d[0] >= '0' && d[0] < '0' + NAV_PLACES && !d[1]) { char *dst = rec ? g_cfg.nav_recent[d[0] - '0'] : g_cfg.nav_fav[d[0] - '0']; strncpy(dst, v, 63); dst[63] = 0; }
            continue;
        }
        I("usb_tether", usb_tether) I("brightness", brightness) I("rear_takeover", rear_takeover)
        I("mirror_touch", mirror_touch) I("radar_tone", radar_tone) I("mirror_fit", mirror_fit)
        I("touch_hi_sens", touch_hi_sens) I("gps_src", gps_src) I("gps_log", gps_log) I("gps_map", gps_map) I("gps_full", gps_full) I("audio_out", audio_out) I("volume", volume) I("jack_hunt", jack_hunt) I("vdec", vdec) I("vdec_fmt", vdec_fmt) I("vdec_import", vdec_import) I("vdec_settle", vdec_settle) I("vdec_copy", vdec_copy) I("cam_standby", cam_standby)
        if (!strncmp(k, "cam", 3) && (k[3] == '0' || k[3] == '1') && k[4] == '_') {
            cam_params_t *cp = &g_cfg.cam[k[3] - '0']; const char *f = k + 5; int iv = atoi(v);
            if (!strcmp(f, "wb_auto")) cp->wb_auto = iv ? 1 : 0;
            else if (!strcmp(f, "gain_r")) cp->gain_r = iv < 50 ? 50 : iv > 200 ? 200 : iv;
            else if (!strcmp(f, "gain_g")) cp->gain_g = iv < 50 ? 50 : iv > 200 ? 200 : iv;
            else if (!strcmp(f, "gain_b")) cp->gain_b = iv < 50 ? 50 : iv > 200 ? 200 : iv;
            else if (!strcmp(f, "bright")) cp->bright = iv < -80 ? -80 : iv > 80 ? 80 : iv;
            else if (!strcmp(f, "contrast")) cp->contrast = iv < 50 ? 50 : iv > 200 ? 200 : iv;
            else if (!strcmp(f, "sat")) cp->sat = iv < 0 ? 0 : iv > 200 ? 200 : iv;
            else if (!strcmp(f, "flip_h")) cp->flip_h = iv ? 1 : 0;
            else if (!strcmp(f, "flip_v")) cp->flip_v = iv ? 1 : 0;
            continue;
        }
        if (!strcmp(k, "tcal")) {
            float t[6];
            if (sscanf(v, "%f,%f,%f,%f,%f,%f", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5]) == 6) {
                memcpy(g_cfg.tcal, t, sizeof t); g_cfg.tcal_valid = 1;
            }
            continue;
        }
#undef S
#undef I
    }
    fclose(f);
    const char *active_ssid = !strcmp(g_cfg.wifi_mode, "sta") ? g_cfg.sta_ssid : g_cfg.ap_ssid;
    blog("cfg: loaded %s (wifi=%s ssid=%s)", CFG_PATH, g_cfg.wifi_mode, active_ssid);
}
void cfg_save(void)
{
    FILE *f = fopen(CFG_PATH, "w");
    if (!f) { blog("cfg: cannot write %s", CFG_PATH); return; }
    fprintf(f, "wifi_mode=%s\nap_ssid=%s\nap_pass=%s\nsta_ssid=%s\nsta_pass=%s\nhostname=%s\n"
               "usb_tether=%d\nbrightness=%d\nrear_takeover=%d\nmirror_touch=%d\nradar_tone=%d\nmirror_fit=%d\n",
            g_cfg.wifi_mode, g_cfg.ap_ssid, g_cfg.ap_pass, g_cfg.sta_ssid, g_cfg.sta_pass, g_cfg.hostname,
            g_cfg.usb_tether, g_cfg.brightness, g_cfg.rear_takeover, g_cfg.mirror_touch, g_cfg.radar_tone,
            g_cfg.mirror_fit);
    fprintf(f, "sta_bssid=%s\n", g_cfg.sta_bssid);
    fprintf(f, "sta_avoid=%s\n", g_cfg.sta_avoid);
    fprintf(f, "update_key=%s\n", g_cfg.update_key);
    fprintf(f, "audio_out=%d\nvolume=%d\n", g_cfg.audio_out, g_cfg.volume);
    fprintf(f, "touch_hi_sens=%d\ncam_standby=%d\nui_click=%d\n", g_cfg.touch_hi_sens, g_cfg.cam_standby, g_cfg.ui_click);
    fprintf(f, "front_cam=%d\n", g_cfg.front_cam);
    for (int i = 0; i < NAV_PLACES; i++) if (g_cfg.nav_recent[i][0]) fprintf(f, "nav_recent%d=%s\n", i, g_cfg.nav_recent[i]);
    for (int i = 0; i < NAV_PLACES; i++) if (g_cfg.nav_fav[i][0]) fprintf(f, "nav_fav%d=%s\n", i, g_cfg.nav_fav[i]);
    fprintf(f, "gps_src=%d\ngps_log=%d\ngps_map=%d\ngps_full=%d\n", g_cfg.gps_src, g_cfg.gps_log, g_cfg.gps_map, g_cfg.gps_full);
    fprintf(f, "vdec=%d\nvdec_fmt=%d\nvdec_import=%d\nvdec_settle=%d\nvdec_copy=%d\n",
            g_cfg.vdec, g_cfg.vdec_fmt, g_cfg.vdec_import, g_cfg.vdec_settle, g_cfg.vdec_copy);
    for (int i = 0; i < 2; i++) {
        const cam_params_t *cp = &g_cfg.cam[i];
        fprintf(f, "cam%d_wb_auto=%d\ncam%d_gain_r=%d\ncam%d_gain_g=%d\ncam%d_gain_b=%d\ncam%d_bright=%d\ncam%d_contrast=%d\ncam%d_sat=%d\ncam%d_flip_h=%d\ncam%d_flip_v=%d\n",
                i, cp->wb_auto, i, cp->gain_r, i, cp->gain_g, i, cp->gain_b, i, cp->bright, i, cp->contrast, i, cp->sat, i, cp->flip_h, i, cp->flip_v);
    }
    if (g_cfg.tcal_valid)
        fprintf(f, "tcal=%.6f,%.6f,%.3f,%.6f,%.6f,%.3f\n", g_cfg.tcal[0], g_cfg.tcal[1], g_cfg.tcal[2],
                g_cfg.tcal[3], g_cfg.tcal[4], g_cfg.tcal[5]);
    fclose(f);
    sync();
    blog("cfg: saved");
    sd_backup_config();
}
