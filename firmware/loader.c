/*
 * loader.c - tiny PID1 init for the boot-image initramfs (nostdlib).
 * Boots from U-Boot's initrd, then stages the real bimo app from the raw
 * 'extend' flash partition (/dev/mtdblock4) into tmpfs and execs it. This
 * sidesteps the encrypted rootfs entirely.
 *
 * Build:  arm-none-linux-gnueabihf-gcc -nostdlib -static -Os -o loader loader.c
 * Layout on flash (extend partition @0x640000, mtdblock4):
 *   offset 0           : bimo ELF (raw)
 *   offset 0x400000(4M): loader diag marker (BIMO-LOADER:...)
 */
#include <asm/unistd.h>

#define O_RDONLY  0
#define O_WRONLY  1
#define O_CREAT   0x40
#define O_TRUNC   0x200
#define SEEK_SET  0

static long sc(long n, long a, long b, long c, long d, long e)
{
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    __asm__ __volatile__("svc 0" : "+r"(r0)
                         : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4) : "memory");
    return r0;
}

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

/* self-made mtdblock4 node in tmpfs, so markers don't depend on devtmpfs */
#define S_IFBLK 0x6000
static void marker(const char *msg)
{
    sc(__NR_mknod, (long)"/tmp/m4", S_IFBLK | 0600, 0x1F04 /* dev(31,4) */, 0, 0);
    int fd = sc(__NR_open, (long)"/tmp/m4", O_WRONLY, 0, 0, 0);
    if (fd < 0) fd = sc(__NR_open, (long)"/dev/mtdblock4", O_WRONLY, 0, 0, 0);
    if (fd < 0) return;
    sc(__NR_lseek, fd, 0x400000, SEEK_SET, 0, 0);      /* 4MB into extend, past bimo */
    sc(__NR_write, fd, (long)msg, slen(msg) + 1, 0, 0);
    sc(__NR_fsync, fd, 0, 0, 0, 0);
    sc(__NR_close, fd, 0, 0, 0, 0);
}

static char buf[65536];

void _start(void)
{
    sc(__NR_mkdir, (long)"/proc", 0555, 0, 0, 0);
    sc(__NR_mkdir, (long)"/sys",  0555, 0, 0, 0);
    sc(__NR_mkdir, (long)"/dev",  0755, 0, 0, 0);
    sc(__NR_mkdir, (long)"/tmp",  0777, 0, 0, 0);
    sc(__NR_mount, (long)"proc",     (long)"/proc", (long)"proc",     0, 0);
    sc(__NR_mount, (long)"sysfs",    (long)"/sys",  (long)"sysfs",    0, 0);
    sc(__NR_mount, (long)"devtmpfs", (long)"/dev",  (long)"devtmpfs", 0, 0);
    sc(__NR_mount, (long)"tmpfs",    (long)"/tmp",  (long)"tmpfs",    0, 0);

    marker("BIMO-LOADER: 1-mounted");

    int in = sc(__NR_open, (long)"/dev/mtdblock4", O_RDONLY, 0, 0, 0);
    if (in < 0) { marker("BIMO-LOADER: 2-FAIL open mtdblock4"); goto hang; }
    int out = sc(__NR_open, (long)"/tmp/bimo", O_WRONLY | O_CREAT | O_TRUNC, 0755, 0, 0);
    if (out < 0) { marker("BIMO-LOADER: 2-FAIL open /tmp/bimo"); goto hang; }

    long total = 0;
    /* copy ~1.5MB (bimo is ~845KB; trailing bytes are ignored by exec) */
    while (total < 1572864) {
        long r = sc(__NR_read, in, (long)buf, sizeof(buf), 0, 0);
        if (r <= 0) break;
        sc(__NR_write, out, (long)buf, r, 0, 0);
        total += r;
    }
    sc(__NR_close, in, 0, 0, 0, 0);
    sc(__NR_close, out, 0, 0, 0, 0);

    marker("BIMO-LOADER: 3-staged, exec /tmp/bimo");

    char *argv[] = { (char *)"/tmp/bimo", 0 };
    char *envp[] = { 0 };
    sc(__NR_execve, (long)"/tmp/bimo", (long)argv, (long)envp, 0, 0);

    marker("BIMO-LOADER: 4-FAIL execve (bad binary?)");
hang:
    for (;;) sc(__NR_pause, 0, 0, 0, 0, 0);
}
