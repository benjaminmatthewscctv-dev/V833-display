/* audiotest - minimal raw-ALSA (no libasound) tone player + recorder for the
 * sun8iw19 codec. Talks directly to /dev/snd/pcmC{card}D{dev}{p,c}.
 *   audiotest play <card> <dev> <freq> <secs> [rate] [ch]
 *   audiotest rec  <card> <dev> <secs> <out.raw> [rate] [ch]
 * Format is always S16_LE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static void p_init(struct snd_pcm_hw_params *p)
{
    memset(p, 0, sizeof *p);
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; n++) {
        struct snd_mask *m = &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
        for (unsigned i = 0; i < sizeof(m->bits)/sizeof(m->bits[0]); i++) m->bits[i] = ~0u;
    }
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; n++) {
        struct snd_interval *iv = &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
        iv->min = 0; iv->max = ~0u;
    }
    p->rmask = ~0u; p->cmask = 0; p->info = ~0u;
}
static void p_mask(struct snd_pcm_hw_params *p, int param, unsigned bit)
{
    struct snd_mask *m = &p->masks[param - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    for (unsigned i = 0; i < sizeof(m->bits)/sizeof(m->bits[0]); i++) m->bits[i] = 0;
    m->bits[bit >> 5] |= (1u << (bit & 31));
}
static void p_int(struct snd_pcm_hw_params *p, int param, unsigned val)
{
    struct snd_interval *iv = &p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    iv->min = iv->max = val; iv->integer = 1; iv->openmin = iv->openmax = 0;
}
static unsigned p_get(struct snd_pcm_hw_params *p, int param)
{
    return p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min;
}

static int pcm_setup(int fd, int rate, int ch, int capture, unsigned *period_out)
{
    struct snd_pcm_hw_params hw;
    p_init(&hw);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, ch);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, rate);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 1024);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 4);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { perror("HW_PARAMS"); return -1; }
    unsigned period = p_get(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE);
    if (period_out) *period_out = period;
    fprintf(stderr, "pcm: rate=%u ch=%u period=%u\n",
            p_get(&hw, SNDRV_PCM_HW_PARAM_RATE), ch, period);

    struct snd_pcm_sw_params sw;
    memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sw.period_step = 1;
    sw.avail_min = period;
    sw.start_threshold = capture ? 1 : period;
    sw.stop_threshold = period * 4;
    sw.silence_threshold = 0;
    sw.silence_size = 0;
    sw.boundary = period * 4;
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0) { perror("SW_PARAMS"); /* non-fatal */ }
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) { perror("PREPARE"); return -1; }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: play c d freq secs [rate ch] | rec c d secs out [rate ch]\n"); return 2; }
    const char *mode = argv[1];
    int card = atoi(argv[2]), dev = atoi(argv[3]);
    char path[64];

    if (!strcmp(mode, "play")) {
        int freq = atoi(argv[4]); double secs = atof(argv[5]);
        int rate = argc > 6 ? atoi(argv[6]) : 48000;
        int ch   = argc > 7 ? atoi(argv[7]) : 2;
        snprintf(path, sizeof path, "/dev/snd/pcmC%dD%dp", card, dev);
        int fd = open(path, O_RDWR); if (fd < 0) { perror(path); return 1; }
        unsigned period;
        if (pcm_setup(fd, rate, ch, 0, &period) < 0) return 1;
        int16_t *buf = malloc(period * ch * sizeof(int16_t));
        long total = (long)(secs * rate), done = 0; double ph = 0, step = 2*M_PI*freq/rate;
        while (done < total) {
            for (unsigned i = 0; i < period; i++) {
                int16_t s = (int16_t)(sin(ph) * 9000); ph += step; if (ph > 2*M_PI) ph -= 2*M_PI;
                for (int c = 0; c < ch; c++) buf[i*ch + c] = s;
            }
            struct snd_xferi x; x.buf = buf; x.frames = period; x.result = 0;
            if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
                if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); continue; }
                perror("WRITEI"); break;
            }
            done += period;
        }
        ioctl(fd, SNDRV_PCM_IOCTL_DRAIN);
        close(fd); free(buf);
        fprintf(stderr, "played %ld frames\n", done);
        return 0;
    }
    else if (!strcmp(mode, "playfile")) {        /* playfile c d file.raw  (s16le 48k stereo) */
        const char *in = argv[4];
        snprintf(path, sizeof path, "/dev/snd/pcmC%dD%dp", card, dev);
        int fd = open(path, O_RDWR); if (fd < 0) { perror(path); return 1; }
        unsigned period; if (pcm_setup(fd, 48000, 2, 0, &period) < 0) return 1;
        FILE *fi = fopen(in, "rb"); if (!fi) { perror(in); return 1; }
        int16_t *buf = malloc(period * 2 * sizeof(int16_t)); long done = 0;
        for (;;) {
            size_t got = fread(buf, sizeof(int16_t), period * 2, fi); if (got == 0) break;
            for (size_t i = got; i < period * 2; i++) buf[i] = 0;
            struct snd_xferi x; x.buf = buf; x.frames = period; x.result = 0;
            if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) { if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); continue; } perror("WRITEI"); break; }
            done += period;
        }
        ioctl(fd, SNDRV_PCM_IOCTL_DRAIN); fclose(fi); close(fd); free(buf);
        fprintf(stderr, "played %ld frames from %s
", done, in);
        return 0;
    }
    else if (!strcmp(mode, "rec")) {
        double secs = atof(argv[4]); const char *out = argv[5];
        int rate = argc > 6 ? atoi(argv[6]) : 48000;
        int ch   = argc > 7 ? atoi(argv[7]) : 2;
        snprintf(path, sizeof path, "/dev/snd/pcmC%dD%dc", card, dev);
        int fd = open(path, O_RDWR); if (fd < 0) { perror(path); return 1; }
        unsigned period;
        if (pcm_setup(fd, rate, ch, 1, &period) < 0) return 1;
        ioctl(fd, SNDRV_PCM_IOCTL_START);
        FILE *fo = fopen(out, "wb"); if (!fo) { perror(out); return 1; }
        int16_t *buf = malloc(period * ch * sizeof(int16_t));
        long total = (long)(secs * rate), done = 0;
        long peak = 0; double sumsq = 0; long nsamp = 0;
        while (done < total) {
            struct snd_xferi x; x.buf = buf; x.frames = period; x.result = 0;
            if (ioctl(fd, SNDRV_PCM_IOCTL_READI_FRAMES, &x) < 0) {
                if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); ioctl(fd, SNDRV_PCM_IOCTL_START); continue; }
                perror("READI"); break;
            }
            fwrite(buf, sizeof(int16_t), period*ch, fo);
            for (unsigned i = 0; i < period*ch; i++) {
                long a = buf[i] < 0 ? -buf[i] : buf[i];
                if (a > peak) peak = a; sumsq += (double)buf[i]*buf[i]; nsamp++;
            }
            done += period;
        }
        fclose(fo); close(fd); free(buf);
        double rms = nsamp ? sqrt(sumsq/nsamp) : 0;
        fprintf(stderr, "recorded %ld frames -> %s  peak=%ld rms=%.1f (of 32767)\n", done, out, peak, rms);
        return 0;
    }
    fprintf(stderr, "unknown mode\n");
    return 2;
}
