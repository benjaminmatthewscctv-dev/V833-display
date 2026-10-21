/* sysmon.h - system metrics (/proc, sysfs), log ring, persisted config. */
#ifndef BIMO_SYSMON_H
#define BIMO_SYSMON_H
#include <stdint.h>

typedef struct {
    int cpu_pct, mem_pct, mem_used_mb, mem_total_mb;
    int net_kbps;            /* total rx+tx across non-lo interfaces */
    int temp_c;
    uint32_t uptime_s;
    int load_x100;           /* 1-min loadavg * 100 */
    int procs;
} sysinfo_t;

void sysmon_sample(sysinfo_t *out);         /* call ~1 Hz */
int  sys_read_int(const char *path, int def);
int  sys_write_str(const char *path, const char *s);
int  sys_read_str(const char *path, char *buf, int n);
int  run_cmd(const char *fmt, ...) __attribute__((format(printf, 1, 2)));  /* sh -c, logged */
int  run_cmd_out(char *out, int n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int  file_exists(const char *p);
void set_brightness(int v);                 /* 10..255 */
void sys_safe_reboot(void);                 /* wifi down, sync, reboot -f */
void watchdog_start(int timeout_s);         /* arm /dev/watchdog0 and feed it from a thread */

#endif
