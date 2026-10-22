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
static int pcm_open_dev(const char *dev, int rate, int mult)
{
    int fd = open(dev, O_RDWR | O_CLOEXEC); if (fd < 0) return -1;
    struct snd_pcm_hw_params hw; p_init(&hw);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, CH);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, rate);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PERIOD * mult);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 4);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { close(fd); return -1; }
    struct snd_pcm_sw_params sw; memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE; sw.period_step = 1; sw.avail_min = PERIOD;
    sw.start_threshold = PERIOD; sw.stop_threshold = PERIOD * 4; sw.boundary = PERIOD * 4;
    ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw);
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) { close(fd); return -1; }
    return fd;
}

/* ---------------- microphone (capture) ---------------- */
static int mic_open_ch(int rate, int ch)
{
    int fd = open("/dev/snd/pcmC0D0c", O_RDWR | O_CLOEXEC); if (fd < 0) return -1;
    struct snd_pcm_hw_params hw; p_init(&hw);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, ch);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, rate);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 320);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 8);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { close(fd); return -1; }
    struct snd_pcm_sw_params sw; memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE; sw.period_step = 1; sw.avail_min = 320; sw.start_threshold = 1; sw.stop_threshold = 320 * 8;
    ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw);
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) { close(fd); return -1; }
    return fd;
}
int audio_mic_open(int rate, int *ch_out)
{
    /* the codec's capture route: MIC1 boost + gain were set in audio_init; make sure the ADC is on the mic */
    int c = open("/dev/snd/controlC0", O_RDWR);
    if (c >= 0) { set_ctl(c, "Left Input Mixer MIC1 Boost Switch", 1); set_ctl(c, "MIC1 gain volume", 28); set_ctl(c, "ADC gain volume", 3); close(c); }
    int fd = mic_open_ch(rate, 1), ch = 1;
    if (fd < 0) { fd = mic_open_ch(rate, 2); ch = 2; }
    if (fd >= 0 && ch_out) *ch_out = ch;
    return fd;
}
int audio_mic_read(int fd, int16_t *buf, int frames)
{
    struct snd_xferi x; x.buf = buf; x.frames = frames; x.result = 0;
    for (int tries = 0; tries < 3; tries++) {
        if (ioctl(fd, SNDRV_PCM_IOCTL_READI_FRAMES, &x) >= 0) return (int)x.result;
        if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); continue; }   /* overrun: recover */
        if (errno == EINTR) continue;
        return -1;
    }
    return -1;
}
void audio_mic_close(int fd) { if (fd >= 0) { ioctl(fd, SNDRV_PCM_IOCTL_DROP); close(fd); } }

/* ---------------- the 3.5 mm jack ----------------
 * The car's AUX lead plugs into the display. The codec reports the plug as an input switch (SW_HEADPHONE_INSERT /
 * SW_LINEOUT_INSERT / SW_JACK_PHYSICAL_INSERT on an event device) on most sunxi boards, or as an Android-style
 * /sys/class/switch/h2w/state. Polled every 500 ms; audio_jack() is what the outputs follow in auto mode. */
#include <linux/input.h>
#include <sys/mount.h>
#ifndef SW_HEADSET_INSERT
#define SW_HEADSET_INSERT 0x02
#endif
#ifndef SW_LINEOUT_INSERT
#define SW_LINEOUT_INSERT 0x06
#endif
#ifndef SW_JACK_PHYSICAL_INSERT
#define SW_JACK_PHYSICAL_INSERT 0x07
#endif
#include <dirent.h>
#include <poll.h>
static int jack_fd = -1, jack_bit = -1, jack_state = 0, jack_known = 0;
static volatile int audio_route_hint = 0;      /* AUTO without a jack switch: 1 = assume the car (the deck is on the hub) */
void audio_set_route_hint(int in_car) { audio_route_hint = in_car ? 1 : 0; }
static char jack_dev[64] = "", jack_name[64] = "";
static const char *jack_sys = NULL;
static void jack_probe(void)
{
    unsigned long ev[(EV_MAX + 1) / (8 * sizeof(unsigned long)) + 1], sw[(SW_MAX + 1) / (8 * sizeof(unsigned long)) + 1];
    for (int i = 0; i < 16 && jack_fd < 0; i++) {
        char dev[32]; snprintf(dev, sizeof dev, "/dev/input/event%d", i);
        int fd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (fd < 0) continue;
        memset(ev, 0, sizeof ev);
        if (ioctl(fd, EVIOCGBIT(0, sizeof ev), ev) >= 0 && (ev[EV_SW / (8 * sizeof(unsigned long))] >> (EV_SW % (8 * sizeof(unsigned long)))) & 1) {
            memset(sw, 0, sizeof sw); ioctl(fd, EVIOCGBIT(EV_SW, sizeof sw), sw);
            const int want[] = { SW_LINEOUT_INSERT, SW_HEADPHONE_INSERT, SW_JACK_PHYSICAL_INSERT, SW_HEADSET_INSERT };
            for (int k = 0; k < 4 && jack_bit < 0; k++) if ((sw[want[k] / (8 * sizeof(unsigned long))] >> (want[k] % (8 * sizeof(unsigned long)))) & 1) jack_bit = want[k];
            if (jack_bit >= 0) { jack_fd = fd; strncpy(jack_dev, dev, 63); ioctl(fd, EVIOCGNAME(sizeof jack_name - 1), jack_name); break; }
        }
        close(fd);
    }
    if (jack_fd < 0) {
        static const char *cands[] = { "/sys/class/switch/h2w/state", "/sys/class/switch/headset/state", "/sys/class/switch/lineout/state", NULL };
        for (int i = 0; cands[i]; i++) { if (access(cands[i], R_OK) == 0) { jack_sys = cands[i]; break; } }
    }
    blog("audio: jack detect %s%s%s", jack_fd >= 0 ? jack_dev : jack_sys ? jack_sys : "none found", jack_fd >= 0 ? " " : "", jack_fd >= 0 ? jack_name : "");
}
static void jack_poll(void)
{
    int st = 0, known = 0;
    if (jack_fd >= 0) {
        unsigned long sw[(SW_MAX + 1) / (8 * sizeof(unsigned long)) + 1]; memset(sw, 0, sizeof sw);
        if (ioctl(jack_fd, EVIOCGSW(sizeof sw), sw) >= 0) { st = (sw[jack_bit / (8 * sizeof(unsigned long))] >> (jack_bit % (8 * sizeof(unsigned long)))) & 1; known = 1; }
        struct input_event e; while (read(jack_fd, &e, sizeof e) == (int)sizeof e) {}   /* drain */
    } else if (jack_sys) {
        FILE *f = fopen(jack_sys, "r"); if (f) { int v = 0; if (fscanf(f, "%d", &v) == 1) { st = v != 0; known = 1; } fclose(f); }
    }
    if (known && (!jack_known || st != jack_state)) blog("audio: 3.5 mm jack %s", st ? "plugged -> line-out only" : "out -> speaker");
    jack_state = st; jack_known = known;
}
/* jack hunt: while the board's plug detect is unknown, log every input event on event0..3 and every change in the GPIO
 * debug listing, so a plug / unplug cycle shows which signal moves (read with bimo-update.py --log). */
static void jack_hunt_init(int *efd)
{
    for (int i = 0; i < 4; i++) { char d[32]; snprintf(d, sizeof d, "/dev/input/event%d", i); efd[i] = open(d, O_RDONLY | O_NONBLOCK | O_CLOEXEC); }
    if (access("/sys/kernel/debug/gpio", R_OK) != 0) mount("none", "/sys/kernel/debug", "debugfs", 0, NULL);
}
static void jack_hunt_poll(int *efd, char *last, int lastn)
{
    for (int i = 0; i < 4; i++) {
        if (efd[i] < 0) continue;
        struct input_event e;
        while (read(efd[i], &e, sizeof e) == (int)sizeof e) if (e.type != EV_SYN) blog("jack hunt: event%d type=%u code=%u value=%d", i, e.type, e.code, e.value);
    }
    FILE *f = fopen("/sys/kernel/debug/gpio", "r");
    if (f) {
        char cur[1400]; size_t n = fread(cur, 1, sizeof cur - 1, f); cur[n] = 0; fclose(f);
        if (last[0] && strcmp(cur, last)) {
            /* report the lines that differ */
            char *a = cur, *b = last;
            while (*a && *b) {
                char *ae = strchr(a, '\n'), *be = strchr(b, '\n'); if (!ae || !be) break;
                *ae = 0; *be = 0;
                if (strcmp(a, b) && strstr(a, "gpio-")) blog("jack hunt: GPIO %s", a);
                *ae = '\n'; *be = '\n'; a = ae + 1; b = be + 1;
            }
        }
        strncpy(last, cur, lastn - 1); last[lastn - 1] = 0;
    }
}
/* screen watch: the panel went dark once with the board still up; log the display engine's lcd / backlight state changes */
static void screen_watch(void)
{
    static char last[64] = ""; char cur[64] = "";
    FILE *f = fopen("/sys/class/disp/disp/attr/sys", "r"); if (!f) return;
    char line[200];
    while (fgets(line, sizeof line, f)) { char *p = strstr(line, "lcd output"); if (p) { strncpy(cur, p, 63); cur[63] = 0; cur[strcspn(cur, "\n")] = 0; break; } }
    fclose(f);
    if (!cur[0]) strcpy(cur, "no lcd output line");
    char *fps = strstr(cur, "fps:"); if (fps) *fps = 0;            /* the fps field changes every sample: not a state change */
    if (last[0] && strcmp(cur, last)) blog("screen: %s", cur);
    strncpy(last, cur, 63);
}
static void *jack_thread(void *a)
{
    (void)a; jack_probe();
    int efd[4]; static char last[1400] = ""; jack_hunt_init(efd);
    /* the hunt (2026-10-22): a plug cycle moved nothing - no switch, no GPIO, no ADC event. Left in for a future board revision,
     * off by default: it logs every touch event otherwise (cfg jack_hunt=1 turns it on). */
    int n = 0;
    for (;;) { jack_poll(); if (!jack_known && g_cfg.jack_hunt) jack_hunt_poll(efd, last, sizeof last); if ((++n % 4) == 0) screen_watch(); usleep(500000); }
    return NULL;
}
int audio_jack(void) { return jack_known ? jack_state : -1; }
void audio_jack_info(char *out, int n)
{
    snprintf(out, n, "jack=%s%s%s state=%d route=%s cfg=%d", jack_fd >= 0 ? jack_dev : jack_sys ? jack_sys : "none", jack_fd >= 0 ? ":" : "", jack_fd >= 0 ? jack_name : "",
             audio_jack(), g_cfg.audio_out == 1 ? "speaker" : g_cfg.audio_out == 2 ? "lineout" : (jack_known ? jack_state : audio_route_hint) ? "auto:lineout" : "auto:speaker", g_cfg.audio_out);
}
/* every mixer control of the codec (card 0) with its first value: diagnostics for the routing work */
int audio_codec_controls(char *out, int n)
{
    int fd = open("/dev/snd/controlC0", O_RDONLY); if (fd < 0) return -1;
    struct snd_ctl_elem_list l; memset(&l, 0, sizeof l);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) < 0) { close(fd); return -1; }
    int cnt = l.count; if (cnt > 96) cnt = 96;
    struct snd_ctl_elem_id *ids = calloc(cnt, sizeof *ids); l.pids = ids; l.space = cnt;
    int o = 0;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) >= 0) {
        for (unsigned i = 0; i < l.used && o < n - 80; i++) {
            struct snd_ctl_elem_value v; memset(&v, 0, sizeof v); v.id = ids[i];
            struct snd_ctl_elem_info in; memset(&in, 0, sizeof in); in.id = ids[i]; ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &in);
            long val = -1; if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) >= 0) val = in.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED ? v.value.enumerated.item[0] : v.value.integer.value[0];
            o += snprintf(out + o, n - o, "%s=%ld|", (char *)ids[i].name, val);
        }
    }
    free(ids); close(fd);
    return o;
}

static void spk_amp(int on) { int l = open("/sys/class/leds/spk_en/brightness", O_WRONLY); if (l >= 0) { write(l, on ? "1" : "0", 1); close(l); } }

/* ---------------- outputs ----------------
 * speaker  = I2S card 1 (hw:1,0) through the external amp, 16 kHz only
 * line-out = the codec, card 0 (hw:0,0): the AUX/line output on the car harness.
 *            Opened at 16 kHz, or at 48 kHz with every frame repeated 3x when the
 *            codec refuses 16 kHz. cfg audio_out: 0 both, 1 speaker, 2 line-out. */
typedef struct { int fd; int mult; const char *name; } sink_t;
#define NSINK 2
static int sinks_open(sink_t *sk)
{
    int n = 0;
    for (int i = 0; i < NSINK; i++) sk[i].fd = -1;
    /* auto (0): the car's AUX lead in the 3.5 mm jack -> line-out only; otherwise the speaker. Two outputs at once
     * run on two clocks and drift into underruns (crackle), so it is always one or the other. */
    /* no jack detection exists on this board (no switch device, no GPIO or ADC moves with the plug - checked 2026-10-21),
     * so AUTO means: the car line-out while the cyberdeck is on the hub (the display is in the car with it), the speaker
     * otherwise. SPEAKER / CAR on the SYSTEM page, or the phone app, override it. */
    int in_car = jack_known ? jack_state : audio_route_hint;
    int want_line = g_cfg.audio_out == 2 || (g_cfg.audio_out == 0 && in_car);
    int want_spk = !want_line;
    if (want_spk) {
        int fd = pcm_open_dev("/dev/snd/pcmC1D0p", RATE, 1);
        if (fd >= 0) { sk[n].fd = fd; sk[n].mult = 1; sk[n].name = "speaker"; n++; }
        else want_line = 1;                                      /* speaker busy/broken: fall back to the line-out */
    }
    if (want_line) {
        int fd = pcm_open_dev("/dev/snd/pcmC0D0p", RATE, 1), mult = 1;
        if (fd < 0) { fd = pcm_open_dev("/dev/snd/pcmC0D0p", RATE * 3, 3); mult = 3; }
        if (fd >= 0) { sk[n].fd = fd; sk[n].mult = mult; sk[n].name = "lineout"; n++; }
    }
    spk_amp(n > 0 && !strcmp(sk[0].name, "speaker"));
    return n;
}
static void sinks_close(sink_t *sk)
{
    for (int i = 0; i < NSINK; i++) if (sk[i].fd >= 0) { ioctl(sk[i].fd, SNDRV_PCM_IOCTL_DRAIN); close(sk[i].fd); sk[i].fd = -1; }
}
static int pcm_write(int fd, int16_t *buf, int frames)
{
    struct snd_xferi x; x.buf = buf; x.frames = frames; x.result = 0;
    if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
        if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); return 0; }   /* underrun: recovered, frame dropped */
        return -1;
    }
    return 0;
}
/* one PERIOD of stereo frames to every open sink; -1 when all of them failed */
static int sinks_write(sink_t *sk, int16_t *buf)
{
    static int16_t up[PERIOD * 3 * CH];
    int ok = 0, any = 0;
    for (int i = 0; i < NSINK; i++) {
        if (sk[i].fd < 0) continue;
        any = 1;
        if (sk[i].mult == 1) { if (pcm_write(sk[i].fd, buf, PERIOD) == 0) ok++; continue; }
        for (int f = 0; f < PERIOD; f++)
            for (int r = 0; r < 3; r++) { up[(f * 3 + r) * CH] = buf[f * CH]; up[(f * 3 + r) * CH + 1] = buf[f * CH + 1]; }
        if (pcm_write(sk[i].fd, up, PERIOD * 3) == 0) ok++;
    }
    return any && !ok ? -1 : 0;
}

/* ---------------- tone generator (shared by the tone player and the stream mixer) ---------------- */
typedef struct { int freq, ms, gain; } seg_t;
static seg_t q[16]; static int qr = 0, qw = 0;
static pthread_mutex_t qmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  qcv = PTHREAD_COND_INITIALIZER;
static volatile int playing = 0;
static volatile int stream_on = 0;          /* a PCM stream client owns the device; tones are mixed into it */
static int cur_on = 0; static seg_t cur; static long cur_total, cur_done; static double cur_ph;

static inline int16_t clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v; }

/* add the queued tones into n stereo frames of buf; caller holds qmx; 1 if anything was active */
static int tone_mix(int16_t *buf, int n)
{
    int any = 0;
    for (int i = 0; i < n; i++) {
        if (!cur_on) {
            if (qr == qw) break;
            cur = q[qr]; qr = (qr + 1) % 16;
            cur_total = (long)cur.ms * RATE / 1000; cur_done = 0; cur_ph = 0;
            if (cur_total <= 0) continue;
            cur_on = 1;
        }
        any = 1;
        double amp = 14000.0 * cur.gain / 100.0 * g_gain_pct / 100.0;
        double step = 2 * M_PI * cur.freq / RATE;
        long k = cur_done;
        double env = 1.0;                                  /* 4 ms fade in/out */
        if (k < 64) env = k / 64.0; else if (cur_total - k < 64) env = (cur_total - k) / 64.0;
        if (env < 0) env = 0;
        int v = cur.freq ? (int)(sin(cur_ph) * amp * env) : 0;
        cur_ph += step; if (cur_ph > 2 * M_PI) cur_ph -= 2 * M_PI;
        buf[i * CH]     = clip16(buf[i * CH] + v);
        buf[i * CH + 1] = clip16(buf[i * CH + 1] + v);
        if (++cur_done >= cur_total) cur_on = 0;
    }
    return any;
}
static int tone_pending(void) { return cur_on || qr != qw; }

static void *tone_thread(void *a)
{
    (void)a;
    static int16_t buf[PERIOD * CH];
    for (;;) {
        pthread_mutex_lock(&qmx);
        while (!tone_pending() || stream_on) pthread_cond_wait(&qcv, &qmx);
        pthread_mutex_unlock(&qmx);
        sink_t sk[NSINK];
        if (sinks_open(sk) == 0) { pthread_mutex_lock(&qmx); qr = qw; cur_on = 0; pthread_mutex_unlock(&qmx); sleep(1); continue; }
        playing = 1;
        for (;;) {
            if (stream_on) break;                          /* the stream player takes the queue over */
            memset(buf, 0, sizeof buf);
            pthread_mutex_lock(&qmx); int any = tone_mix(buf, PERIOD); pthread_mutex_unlock(&qmx);
            if (!any) break;
            if (sinks_write(sk, buf) < 0) break;
        }
        sinks_close(sk);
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
int audio_busy(void) { return playing || stream_on; }

/* ---------------- PCM stream in: TCP PORT_AUDIO -> speaker ----------------
 * One client at a time (a new connection replaces the old one). Payload is raw
 * S16LE mono 16 kHz, no header. ~100 ms is buffered before playback starts and
 * again after every gap; the deck's display_audio.py feeds its "bimo_display"
 * sink monitor here, so anything played to that sink (voice, nav prompts)
 * comes out of this speaker. Tones are mixed in while a client is connected. */
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#define SRING   (RATE * 2)                  /* 2 s mono ring */
#define PREBUF  (RATE / 4)                  /* 250 ms: hotspot jitter is well above 100 ms */
static int stream_fd = -1;
static pthread_mutex_t smx = PTHREAD_MUTEX_INITIALIZER;
static volatile uint32_t stream_bytes = 0;

static void *stream_thread(void *a)
{
    int fd = (int)(intptr_t)a;
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    static int16_t ring[SRING]; static int16_t out[PERIOD * CH]; static uint8_t tmp[4096];
    unsigned rr = 0, rw = 0, filled = 0; int pre = 1, odd = -1;
    uint32_t last_rx = tick_ms(), t_conn = last_rx;
    sink_t sk[NSINK]; int nsk = 0, tries = 0;
    stream_on = 1;
    pthread_mutex_lock(&qmx); pthread_cond_signal(&qcv); pthread_mutex_unlock(&qmx);   /* wake the tone thread so it lets go */
    while ((nsk = sinks_open(sk)) == 0 && tries++ < 30) usleep(50000);
    if (nsk == 0) { blog("audio: stream: outputs busy, dropping client"); goto out; }
    blog("audio: stream -> %s%s%s", sk[0].name, nsk > 1 ? " + " : "", nsk > 1 ? sk[1].name : "");
    for (;;) {
        struct pollfd p = { fd, POLLIN, 0 };
        int want_write = (pre ? filled >= PREBUF : filled >= PERIOD);
        pthread_mutex_lock(&qmx); int tp = tone_pending(); pthread_mutex_unlock(&qmx);
        int wait_ms = (want_write || tp) ? 0 : 20;
        int pr = poll(&p, 1, filled >= SRING - 2048 ? 0 : wait_ms);
        if (pr > 0 && (p.revents & POLLIN) && filled < SRING - 2048) {
            int r = (int)recv(fd, tmp, sizeof tmp, 0);
            if (r == 0) break;
            if (r < 0) { if (errno == EINTR || errno == EAGAIN) continue; break; }
            last_rx = tick_ms(); stream_bytes += (uint32_t)r;
            int i = 0;
            if (odd >= 0 && r > 0) { ring[rw] = (int16_t)(odd | (tmp[0] << 8)); rw = (rw + 1) % SRING; filled++; odd = -1; i = 1; }
            for (; i + 1 < r; i += 2) { ring[rw] = (int16_t)(tmp[i] | (tmp[i + 1] << 8)); rw = (rw + 1) % SRING; filled++; }
            if (i < r) odd = tmp[i];
            continue;
        }
        if (pr > 0 && (p.revents & (POLLHUP | POLLERR))) break;
        if (tick_ms() - last_rx > 60000) { blog("audio: stream: idle 60 s, closing"); break; }
        /* gap: a short clip ended mid-buffer -> play what we have padded with silence */
        if (!want_write && filled > 0 && tick_ms() - last_rx > 150) want_write = 1;
        if (!want_write && filled == 0 && !tp) { pre = 1; continue; }
        if (!want_write && !tp) continue;
        pre = 0;
        for (int i = 0; i < PERIOD; i++) {
            int v = 0;
            if (filled) { v = ring[rr] * g_gain_pct / 100; rr = (rr + 1) % SRING; filled--; }
            out[i * CH] = (int16_t)v; out[i * CH + 1] = (int16_t)v;
        }
        pthread_mutex_lock(&qmx); tone_mix(out, PERIOD); pthread_mutex_unlock(&qmx);
        { static int last_jack = -2; int j = g_cfg.audio_out == 0 ? (jack_known ? jack_state : audio_route_hint) : -1 - g_cfg.audio_out;
          if (last_jack != -2 && j != last_jack) { sinks_close(sk); nsk = sinks_open(sk); blog("audio: stream -> %s", nsk ? sk[0].name : "nothing"); if (!nsk) break; }
          last_jack = j; }
        if (sinks_write(sk, out) < 0) { blog("audio: stream: pcm write failed"); break; }
    }
    sinks_close(sk);
out:
    blog("audio: stream client gone after %u s, %u KB", (tick_ms() - t_conn) / 1000, stream_bytes / 1024);
    pthread_mutex_lock(&smx); if (stream_fd == fd) stream_fd = -1; pthread_mutex_unlock(&smx);
    close(fd);
    stream_on = 0;
    pthread_mutex_lock(&qmx); pthread_cond_signal(&qcv); pthread_mutex_unlock(&qmx);
    return NULL;
}

static void *stream_listen(void *a)
{
    (void)a;
    int ls = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_port = htons(PORT_AUDIO); sa.sin_addr.s_addr = INADDR_ANY;
    int tries = 0;
    while (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0) { if (++tries > 30) { blog("audio: bind failed"); return NULL; } usleep(500000); }
    if (listen(ls, 2) < 0) return NULL;
    blog("audio: stream listening on %d", PORT_AUDIO);
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca;
        int fd = accept4(ls, (struct sockaddr *)&ca, &cl, SOCK_CLOEXEC);
        if (fd < 0) { usleep(100000); continue; }
        pthread_mutex_lock(&smx);
        if (stream_fd >= 0) { shutdown(stream_fd, SHUT_RDWR); }    /* the old client's thread exits and frees the speaker */
        stream_fd = fd;
        pthread_mutex_unlock(&smx);
        for (int i = 0; i < 40 && stream_on; i++) usleep(50000);
        blog("audio: stream client %s", inet_ntoa(ca.sin_addr));
        stream_bytes = 0;
        pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024);
        pthread_t th; pthread_create(&th, &at, stream_thread, (void *)(intptr_t)fd); pthread_detach(th);
    }
    return NULL;
}
void audio_stream_start(void)
{
    pthread_once(&once, start_thread);
    { pthread_t jt; pthread_create(&jt, NULL, jack_thread, NULL); pthread_detach(jt); }
    pthread_t th; pthread_create(&th, NULL, stream_listen, NULL); pthread_detach(th);
}
int audio_stream_active(void) { return stream_on; }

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
