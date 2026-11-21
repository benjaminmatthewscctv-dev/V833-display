/* sdcard.h - the microSD slot (sdc0 -> /dev/mmcblk0): auto-mount with
 * hot-plug, persistent logs, config backups, camera snapshots.
 * The card keeps whatever filesystem it has (vfat or exfat; the stock dashcam
 * formats it FAT32 as a superfloppy, no partition table). Mounted at /mnt/sd,
 * our files live under /mnt/sd/bimo/. */
#ifndef BIMO_SDCARD_H
#define BIMO_SDCARD_H
#include <stdint.h>

#define SD_MNT  "/mnt/sd"
#define SD_DIR  SD_MNT "/bimo"

typedef struct {
    int  present;          /* /dev/mmcblk0 exists */
    int  mounted;
    char fstype[8];
    unsigned total_mb, free_mb;
    unsigned snapshots;    /* taken since boot */
    char last_error[48];
} sd_status_t;

void sd_init(void);                 /* first mount attempt, log file open */
/* sd_init starts the card thread: it polls insert / remove once a second, flushes the log, backs the config up, and
 * writes the lines queued with sd_append. Nothing here blocks the caller on the card except sd_snapshot and sd_format. */
int  sd_append(const char *path, const char *header, const char *line);   /* queue "line\n" for path (header first if the file is new); 0 = queued */
void sd_status(sd_status_t *out);
void sd_log_line(const char *line); /* appended to the boot's log file when mounted */
/* write an XRGB8888 frame as a .bmp under /mnt/sd/bimo/snapshots; returns the
 * path written into `out` (or NULL if no card). */
const char *sd_snapshot(const uint32_t *xrgb, int w, int h, const char *tag, char *out, int n);
void sd_backup_config(void);        /* copies /etc/bimo.conf + gt911 config */
int  sd_format(char *msg, int n);  /* ERASES the card: one FAT32 volume over the whole device, remounted; seconds, worker thread */

#endif
