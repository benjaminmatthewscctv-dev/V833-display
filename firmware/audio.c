/* audio.c - see audio.h. Controls discovered on the sun8iw19 codec:
 *   digital volume [0..63] (0 = mute), External Speaker Switch (PA enable),
 *   LINEOUT volume [0..31], Left LINEOUT Mux (0 = DACL_SINGLE),
 *   Left Input Mixer MIC1 Boost Switch, MIC1 gain volume [0..31].
 * Speaker: on this hardware version (hardver=3) the speaker hangs off the I2S
 * port (card 1, hw:1,0) through an external amplifier enabled by the gpio-led
 * "spk_en"; the stock asound.conf routes playback_stereo there at 16 kHz.
 * The internal codec's LINEOUT is not wired to the speaker. Mic = hw:0,0
 * (16 kHz or 48 kHz mono). */
#include "audio.h"
#include "bimo.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static volatile int g_gain_pct = 80;      /* software volume: the I2S speaker card has no mixer */

static void set_ctl(int fd, const char *name, long v)
{
    struct snd_ctl_elem_info info;
    memset(&info, 0, sizeof info);
    info.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    strncpy((char *)info.id.name, name, sizeof(info.id.name) - 1);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0) return;
    struct snd_ctl_elem_value val;
    memset(&val, 0, sizeof val);
    val.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    strncpy((char *)val.id.name, name, sizeof(val.id.name) - 1);
    unsigned cnt = info.count ? info.count : 1;
    for (unsigned i = 0; i < cnt; i++) {
        if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) val.value.enumerated.item[i] = (unsigned)v;
        else val.value.integer.value[i] = v;
    }
    ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val);
}

void audio_init(void)
{
    int fd = open("/dev/snd/controlC0", O_RDWR);
    if (fd < 0) return;
    set_ctl(fd, "digital volume", 50);
    set_ctl(fd, "Left LINEOUT Mux", 0);
    set_ctl(fd, "LINEOUT volume", 28);
    set_ctl(fd, "External Speaker Switch", 1);
    set_ctl(fd, "Left Input Mixer MIC1 Boost Switch", 1);
    set_ctl(fd, "MIC1 gain volume", 28);
    close(fd);
    /* speaker power amplifier enable: a separate GPIO the stock app drives via
     * the gpio-led "spk_en" (echo 1 > /sys/class/leds/spk_en/brightness) */
    int l = open("/sys/class/leds/spk_en/brightness", O_WRONLY);
    if (l >= 0) { write(l, "1", 1); close(l); }
}
void audio_set_volume(int pct)
{
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    g_gain_pct = pct;                       /* speaker is on the I2S amp: scale samples in software */
}

/* ---------------- raw PCM playback ---------------- */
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
#define RATE 16000
#define CH 2
#define PERIOD 512
static int pcm_open(void)
{
    int fd = open("/dev/snd/pcmC1D0p", O_RDWR); if (fd < 0) return -1;
    struct snd_pcm_hw_params hw; p_init(&hw);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, CH);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, RATE);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PERIOD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 4);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { close(fd); return -1; }
    struct snd_pcm_sw_params sw; memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE; sw.period_step = 1; sw.avail_min = PERIOD;
    sw.start_threshold = PERIOD; sw.stop_threshold = PERIOD * 4; sw.boundary = PERIOD * 4;
    ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw);
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) { close(fd); return -1; }
    return fd;
}

/* ---------------- tone queue ---------------- */
typedef struct { int freq, ms, gain; } seg_t;
static seg_t q[16]; static int qr = 0, qw = 0;
static pthread_mutex_t qmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  qcv = PTHREAD_COND_INITIALIZER;
static volatile int playing = 0;

static void *tone_thread(void *a)
{
    (void)a;
    static int16_t buf[PERIOD * CH];
    for (;;) {
        pthread_mutex_lock(&qmx);
        while (qr == qw) pthread_cond_wait(&qcv, &qmx);
        pthread_mutex_unlock(&qmx);
        int fd = pcm_open();
        if (fd < 0) { pthread_mutex_lock(&qmx); qr = qw; pthread_mutex_unlock(&qmx); sleep(1); continue; }
        playing = 1;
        double ph = 0;
        for (;;) {
            pthread_mutex_lock(&qmx);
            if (qr == qw) { pthread_mutex_unlock(&qmx); break; }
            seg_t s = q[qr]; qr = (qr + 1) % 16;
            pthread_mutex_unlock(&qmx);
            long total = (long)s.ms * RATE / 1000, done = 0;
            double step = 2 * M_PI * s.freq / RATE; double amp = 14000.0 * s.gain / 100.0 * g_gain_pct / 100.0;
            while (done < total) {
                for (int i = 0; i < PERIOD; i++) {
                    long k = done + i;
                    double env = 1.0;                                  /* 4 ms fade in/out */
                    if (k < 64) env = k / 64.0; else if (total - k < 64) env = (total - k) / 64.0;
                    if (env < 0) env = 0;
                    int16_t v = s.freq ? (int16_t)(sin(ph) * amp * env) : 0;
                    ph += step; if (ph > 2 * M_PI) ph -= 2 * M_PI;
                    buf[i * CH] = v; buf[i * CH + 1] = v;
                }
                struct snd_xferi x; x.buf = buf; x.frames = PERIOD; x.result = 0;
                if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
                    if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); continue; }
                    break;
                }
                done += PERIOD;
            }
        }
        ioctl(fd, SNDRV_PCM_IOCTL_DRAIN);
        close(fd);
        playing = 0;
    }
    return NULL;
}
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void start_thread(void) { pthread_t th; pthread_create(&th, NULL, tone_thread, NULL); pthread_detach(th); }

void audio_tone(int freq_hz, int ms, int gain)
{
    pthread_once(&once, start_thread);
    pthread_mutex_lock(&qmx);
    if (((qw + 1) % 16) != qr) { q[qw].freq = freq_hz; q[qw].ms = ms; q[qw].gain = gain; qw = (qw + 1) % 16; }
    pthread_cond_signal(&qcv);
    pthread_mutex_unlock(&qmx);
}
int audio_busy(void) { return playing; }
void audio_pattern(const char *name)
{
    if (!strcmp(name, "radar_k"))       { for (int i = 0; i < 3; i++) { audio_tone(1800, 90, 80); audio_tone(0, 70, 0); } }
    else if (!strcmp(name, "radar_ka")) { for (int i = 0; i < 4; i++) { audio_tone(2400, 70, 90); audio_tone(0, 50, 0); } }
    else if (!strcmp(name, "laser"))    { for (int i = 0; i < 6; i++) { audio_tone(3000, 40, 100); audio_tone(0, 30, 0); } }
    else if (!strcmp(name, "notify"))   { audio_tone(1200, 60, 50); audio_tone(1600, 80, 50); }
    else if (!strcmp(name, "ok"))       { audio_tone(900, 50, 40); audio_tone(1350, 90, 40); }
    else if (!strcmp(name, "err"))      { audio_tone(500, 120, 60); audio_tone(0, 40, 0); audio_tone(400, 160, 60); }
    else                                { audio_tone(1000, 80, 50); }
}
