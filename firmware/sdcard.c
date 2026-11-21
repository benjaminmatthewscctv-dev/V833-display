/* sdcard.c - see sdcard.h */
#include "sdcard.h"
#include "bimo.h"
#include "sysmon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/ioctl.h>
#include <time.h>
#include <dirent.h>

static sd_status_t st;
/* st is owned by the card thread (and by sd_format under mx). The UI reads this published copy instead, so a view never
 * waits on the card: mounting, flushing the log and the config backup can take a long time on a slow or worn card. */
static sd_status_t st_pub; static pthread_mutex_t pub_mx = PTHREAD_MUTEX_INITIALIZER;
static void publish(void) { pthread_mutex_lock(&pub_mx); st_pub = st; pthread_mutex_unlock(&pub_mx); }
static pthread_cond_t ap_cv;             /* wakes the card thread; initialised in sd_init on the monotonic clock (no RTC here: the wall clock can jump) */
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static FILE *logf = NULL;
static volatile int log_lines = 0;
/* logf has its own small lock, so a log line is never dropped because the card thread is busy under mx. The card thread
 * pushes the lines to the card itself (fflush + fsync), every 200 ms for the first 30 s after start and once a second
 * after that: a line survives a reset or a hang that comes a moment later. */
static pthread_mutex_t logf_mx = PTHREAD_MUTEX_INITIALIZER;
static void log_close(void) { pthread_mutex_lock(&logf_mx); if (logf) { fclose(logf); logf = NULL; } pthread_mutex_unlock(&logf_mx); }
static void log_sync(void)
{
    if (!log_lines) return;
    pthread_mutex_lock(&logf_mx);
    int fd = -1; if (logf) { fflush(logf); fd = dup(fileno(logf)); } log_lines = 0;
    pthread_mutex_unlock(&logf_mx);
    if (fd >= 0) { fsync(fd); close(fd); }
}
static unsigned boot_id = 0;
static volatile int backup_dirty = 0;

static void copy_file_quiet(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY | O_CLOEXEC);
    if (in < 0) return;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (out >= 0) {
        char buf[4096];
        ssize_t r;
        while ((r = read(in, buf, sizeof buf)) > 0) {
            if (write(out, buf, (size_t)r) != r) break;
        }
        close(out);
    }
    close(in);
}

static void do_backup_files(void)
{
    if (!st.mounted) return;
    copy_file_quiet("/etc/bimo.conf", SD_DIR "/backup/bimo.conf");
    copy_file_quiet("/etc/gt911_config.bin", SD_DIR "/backup/gt911_config.bin");
    backup_dirty = 0;
}

static int dev_present(void) { return file_exists("/dev/mmcblk0"); }

static void refresh_space(void)
{
    struct statfs f;
    if (statfs(SD_MNT, &f) == 0 && f.f_blocks) {
        st.total_mb = (unsigned)((unsigned long long)f.f_blocks * f.f_bsize / (1024 * 1024));
        st.free_mb  = (unsigned)((unsigned long long)f.f_bavail * f.f_bsize / (1024 * 1024));
    }
}

static int try_mount(void)
{
    mkdir(SD_MNT, 0755);
    const char *devs[] = { "/dev/mmcblk0p1", "/dev/mmcblk0" };
    const char *types[] = { "vfat", "exfat" };
    for (int d = 0; d < 2; d++) {
        if (!file_exists(devs[d])) continue;
        for (int t = 0; t < 2; t++) {
            const char *opts = t == 0 ? "fmask=0000,dmask=0000,errors=remount-ro" : "";
            if (mount(devs[d], SD_MNT, types[t], MS_NOATIME, opts) == 0) {
                strncpy(st.fstype, types[t], 7);
                blog("sd: mounted %s (%s) at %s", devs[d], types[t], SD_MNT);
                return 0;
            }
        }
    }
    if (errno == EBUSY) {                           /* the stock init already mounted it at /mnt/sd: use that mount */
        struct statfs f;
        if (statfs(SD_MNT, &f) == 0 && f.f_blocks) { strncpy(st.fstype, "vfat", 7); blog("sd: using the existing mount at %s", SD_MNT); return 0; }
    }
    snprintf(st.last_error, sizeof st.last_error, "mount failed (%d)", errno);
    static int said = 0; if (said++ % 60 == 0) blog("sd: %s", st.last_error);
    return -1;
}

static void open_log(void)
{
    mkdir(SD_DIR, 0755); mkdir(SD_DIR "/logs", 0755); mkdir(SD_DIR "/snapshots", 0755); mkdir(SD_DIR "/backup", 0755);
    /* boot counter kept on the card so log files sort */
    FILE *c = fopen(SD_DIR "/logs/boot_count", "r+");
    if (!c) c = fopen(SD_DIR "/logs/boot_count", "w+");
    if (c) { if (fscanf(c, "%u", &boot_id) != 1) boot_id = 0; boot_id++; rewind(c); fprintf(c, "%u\n", boot_id); fclose(c); }
    char p[96]; snprintf(p, sizeof p, SD_DIR "/logs/bimo_%04u.log", boot_id);
    FILE *nf = fopen(p, "a");
    if (nf) {
        time_t now = time(NULL); char ts[40]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&now));
        fprintf(nf, "==== BIMO Command OS %s boot %u  %s ====\n", BIMO_VERSION, boot_id, ts);
        /* replay what is already in the ring so the file has the boot sequence */
        for (int i = blog_count() - 1; i >= 0; i--) fprintf(nf, "%s\n", blog_line(i));
        fflush(nf); fsync(fileno(nf));
        pthread_mutex_lock(&logf_mx); logf = nf; pthread_mutex_unlock(&logf_mx);
        blog("sd: logging to %s", p);
    }
    /* prune: keep the newest 30 log files (names sort by boot number) */
    DIR *d = opendir(SD_DIR "/logs");
    if (d) {
        char names[200][32]; int n = 0; struct dirent *e;
        while ((e = readdir(d)) && n < 200) if (!strncmp(e->d_name, "bimo_", 5) && strstr(e->d_name, ".log")) { strncpy(names[n], e->d_name, 31); names[n][31] = 0; n++; }
        closedir(d);
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (strcmp(names[i], names[j]) > 0) { char t[32]; memcpy(t, names[i], 32); memcpy(names[i], names[j], 32); memcpy(names[j], t, 32); }
        for (int i = 0; i + 30 < n; i++) { char pth[96]; snprintf(pth, sizeof pth, SD_DIR "/logs/%s", names[i]); unlink(pth); }
    }
}

static void *sd_thread(void *a);
void sd_init(void)
{
    memset(&st, 0, sizeof st);
    st.present = dev_present();
    if (!st.present) blog("sd: no card");
    else if (try_mount() == 0) { st.mounted = 1; refresh_space(); open_log(); do_backup_files(); }
    publish();
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); pthread_cond_init(&ap_cv, &ca);
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 * 1024);
    pthread_create(&th, &at, sd_thread, NULL); pthread_detach(th);
}

/* Erase the card and give it one FAT32 volume over the whole device (the stock dashcam's "superfloppy" layout), then mount
 * it and recreate /mnt/sd/bimo. Several seconds; call from a worker thread. Returns 0 and a message. */
#include <linux/fs.h>
int sd_format(char *msg, int n)
{
    pthread_mutex_lock(&mx);
    if (!dev_present()) { pthread_mutex_unlock(&mx); snprintf(msg, n, "no card"); return -1; }
    log_close();
    umount2(SD_MNT, MNT_DETACH); umount2(SD_MNT, 0);
    st.mounted = 0; st.total_mb = st.free_mb = 0;
    blog("sd: formatting /dev/mmcblk0 (FAT32, label BIMO)");
    int rc = system("/usr/bin/newfs_msdos -F 32 -L BIMO /dev/mmcblk0 >/tmp/newfs.log 2>&1");
    if (rc != 0) rc = system("/usr/bin/newfs_msdos -F 32 /dev/mmcblk0 >/tmp/newfs.log 2>&1");
    if (rc != 0) rc = system("/usr/bin/newfs_msdos /dev/mmcblk0 >/tmp/newfs.log 2>&1");
    /* the kernel must forget the old partition table (the new volume starts at sector 0, the old p1 at 4 MB): every mount of the
     * card has to be gone first, or BLKRRPART fails with EBUSY and p1 would be mounted again */
    sync(); usleep(300000);
    for (int i = 0; i < 10; i++) { if (umount2(SD_MNT, 0) < 0 && errno == EINVAL) break; usleep(200000); }
    int rr = -1;
    for (int i = 0; i < 10 && rr < 0; i++) { int fd = open("/dev/mmcblk0", O_RDONLY); if (fd >= 0) { rr = ioctl(fd, BLKRRPART); close(fd); } if (rr < 0) usleep(300000); }
    blog("sd: partition re-read %s", rr == 0 ? "ok" : "refused (a reboot picks the new volume up)");
    sync(); usleep(500000);
    if (file_exists("/dev/mmcblk0p1")) { usleep(1500000); }
    if (rc != 0) { snprintf(msg, n, "newfs_msdos failed (%d)", rc); blog("sd: %s", msg); pthread_mutex_unlock(&mx); return -1; }
    if (try_mount() == 0) { st.mounted = 1; refresh_space(); open_log(); do_backup_files(); snprintf(msg, n, "card formatted: %u MB free", st.free_mb); blog("sd: %s", msg); }
    else snprintf(msg, n, "formatted, but the new volume did not mount: re-insert the card");
    publish();
    pthread_mutex_unlock(&mx);
    return st.mounted ? 0 : -1;
}

/* once a second, on the card thread: insert / remove, log flush, config backup, free space */
static void sd_poll(void)
{
    pthread_mutex_lock(&mx);
    int present = dev_present();
    if (st.mounted && !present) {
        blog("sd: card removed");
        log_close();
        umount2(SD_MNT, MNT_DETACH);
        st.mounted = 0; st.total_mb = st.free_mb = 0;
    } else if (!st.mounted && present) {
        if (try_mount() == 0) { st.mounted = 1; refresh_space(); open_log(); do_backup_files(); }
    } else if (st.mounted) {
        if (backup_dirty) do_backup_files();
        static int tick = 0; if (++tick % 10 == 0) refresh_space();
    }
    st.present = present;
    publish();
    pthread_mutex_unlock(&mx);
}

void sd_status(sd_status_t *out) { pthread_mutex_lock(&pub_mx); *out = st_pub; pthread_mutex_unlock(&pub_mx); }

/* ---- queued appends (the GPS track log): the caller formats a line, the card thread writes it ---- */
#define APQ 16
static struct { char path[80], header[80], line[200]; } apq[APQ];
static int ap_head = 0, ap_n = 0;
static pthread_mutex_t ap_mx = PTHREAD_MUTEX_INITIALIZER;
int sd_append(const char *path, const char *header, const char *line)
{
    pthread_mutex_lock(&pub_mx); int mounted = st_pub.mounted; pthread_mutex_unlock(&pub_mx);
    if (!mounted) return -1;
    pthread_mutex_lock(&ap_mx);
    if (ap_n == APQ) { pthread_mutex_unlock(&ap_mx); return -1; }            /* the card is not keeping up: drop, never block */
    int i = (ap_head + ap_n) % APQ;
    snprintf(apq[i].path, sizeof apq[i].path, "%s", path);
    snprintf(apq[i].header, sizeof apq[i].header, "%s", header ? header : "");
    snprintf(apq[i].line, sizeof apq[i].line, "%s", line);
    ap_n++;
    pthread_cond_signal(&ap_cv);
    pthread_mutex_unlock(&ap_mx);
    return 0;
}
static void append_one(const char *path, const char *header, const char *line)
{
    char dir[80]; snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/'); if (slash) { *slash = 0; mkdir(SD_DIR, 0777); mkdir(dir, 0777); }
    int fresh = !file_exists(path);
    FILE *f = fopen(path, "a"); if (!f) return;
    if (fresh && header[0]) { fputs(header, f); fputc('\n', f); }
    fputs(line, f); fputc('\n', f);
    fclose(f);
}
static void *sd_thread(void *a)
{
    (void)a;
    uint32_t last_poll = tick_ms(), t_start = last_poll;
    for (;;) {
        char path[80], header[80], line[200]; int have = 0;
        pthread_mutex_lock(&ap_mx);
        if (!ap_n) {
            long ms = tick_ms() - t_start < 30000 ? 200 : 1000;         /* start-up is when a log line is most worth keeping */
            struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
            ts.tv_nsec += ms * 1000000L; if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&ap_cv, &ap_mx, &ts);
        }
        if (ap_n) {
            memcpy(path, apq[ap_head].path, sizeof path); memcpy(header, apq[ap_head].header, sizeof header); memcpy(line, apq[ap_head].line, sizeof line);
            ap_head = (ap_head + 1) % APQ; ap_n--; have = 1;
        }
        pthread_mutex_unlock(&ap_mx);
        if (have) append_one(path, header, line);
        log_sync();
        if (tick_ms() - last_poll >= 1000) { last_poll = tick_ms(); sd_poll(); }
    }
    return NULL;
}

void sd_log_line(const char *line)
{
    if (!logf) return;
    pthread_mutex_lock(&logf_mx);                    /* held for a buffered write only: the card thread does the syncing */
    if (logf) { fputs(line, logf); fputc('\n', logf); log_lines++; }
    pthread_mutex_unlock(&logf_mx);
}

const char *sd_snapshot(const uint32_t *xrgb, int w, int h, const char *tag, char *out, int n)
{
    if (!st.mounted || !xrgb) return NULL;
    time_t now = time(NULL); char ts[32]; strftime(ts, sizeof ts, "%Y%m%d_%H%M%S", localtime(&now));
    snprintf(out, (size_t)n, SD_DIR "/snapshots/%s_%s_%u.bmp", tag, ts, ++st.snapshots);
    FILE *f = fopen(out, "wb");
    if (!f) { snprintf(st.last_error, sizeof st.last_error, "snapshot write failed"); return NULL; }
    /* 24-bit BMP, bottom-up rows, 4-byte aligned */
    int stride = (w * 3 + 3) & ~3; unsigned size = 54 + (unsigned)stride * h;
    unsigned char hdr[54] = { 'B','M', size, size >> 8, size >> 16, size >> 24, 0,0,0,0, 54,0,0,0, 40,0,0,0,
        w, w >> 8, w >> 16, w >> 24, h, h >> 8, h >> 16, h >> 24, 1,0, 24,0, 0,0,0,0 };
    unsigned isz = (unsigned)stride * h; hdr[34] = isz; hdr[35] = isz >> 8; hdr[36] = isz >> 16; hdr[37] = isz >> 24;
    fwrite(hdr, 1, 54, f);
    unsigned char *row = malloc((size_t)stride); memset(row, 0, (size_t)stride);
    for (int y = h - 1; y >= 0; y--) {
        const uint32_t *s = xrgb + (size_t)y * w;
        for (int x = 0; x < w; x++) { row[x*3] = s[x] & 0xff; row[x*3+1] = (s[x] >> 8) & 0xff; row[x*3+2] = (s[x] >> 16) & 0xff; }
        fwrite(row, 1, (size_t)stride, f);
    }
    free(row); fclose(f);
    publish();
    blog("sd: snapshot %s (%dx%d)", out, w, h);
    return out;
}

void sd_backup_config(void)
{
    if (!st.mounted) return;
    backup_dirty = 1;
}
