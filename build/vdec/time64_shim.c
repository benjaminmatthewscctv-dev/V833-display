/* time64_shim.c - the display runs musl 1.1 (32-bit time_t); our objects are built with zig's musl 1.2 headers, whose
 * time calls are redirected to __*_time64 symbols the old libc does not have. These three cover everything the CedarC
 * framework and the helper use; they translate to the 32-bit kernel calls / libc functions underneath. */
#include <time.h>
#include <sys/time.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <errno.h>

struct ts32 { long sec; long nsec; };
struct tv32 { long sec; long usec; };

int __clock_gettime64(clockid_t clk, struct timespec *ts)
{
    struct ts32 t; long r = syscall(263 /* ARM EABI clock_gettime (32-bit timespec) */, clk, &t);
    if (r < 0) return -1;
    ts->tv_sec = t.sec; ts->tv_nsec = t.nsec; return 0;
}

int __gettimeofday_time64(struct timeval *tv, void *tz)
{
    (void)tz; struct tv32 t; long r = syscall(78 /* ARM EABI gettimeofday (32-bit timeval) */, &t, 0);
    if (r < 0) return -1;
    if (tv) { tv->tv_sec = t.sec; tv->tv_usec = t.usec; } return 0;
}

extern int old_sem_timedwait(void *, const struct ts32 *) __asm__("sem_timedwait");   /* the display's 32-bit one, by name */
int __sem_timedwait_time64(void *sem, const struct timespec *ts)
{
    struct ts32 t = { (long)ts->tv_sec, ts->tv_nsec };
    return old_sem_timedwait(sem, &t);
}
