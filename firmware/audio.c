#define _GNU_SOURCE
/* audio.c - see audio.h. Controls discovered on the sun8iw19 codec:
 *   digital volume [0..63] (0 = mute), External Speaker Switch (PA enable),
 *   LINEOUT volume [0..31], Left LINEOUT Mux (0 = DACL_SINGLE),
 *   Left Input Mixer MIC1 Boost Switch, MIC1 gain volume [0..31].
 * Speaker: on this hardware version (hardver=3) the speaker hangs off the I2S
 * port (card 1, hw:1,0) through an external amplifier enabled by the gpio-led
 * "spk_en"; the stock asound.conf routes playback_stereo there at 16 kHz.
 * Line-out: card 0 (hw:0,0), opened natively at 48 kHz stereo (S16_LE, 2ch) fo
 * full-fidelity car AUX output.
 * TCP PORT_AUDIO (5835) accepts up to 4 concurrent stream clients (e.g. cyberdeck
 * + phone), auto-detecting either an 8-byte "BMA1" header (48 kHz / 16 kHz, 1-2 ch)
 * or legacy raw 16 kHz mono S16_LE PCM, mixing all active clients + alert tones. */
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
#include <sys/mman.h>
#include <sound/asound.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static volatile int g_gain_pct = 85;      /* master volume 0..100 */

/* On Allwinner V833 (sun8iw19p1), board.dts hardcodes daudio1 mclk_div = <6>
 * (4.096 MHz = 256 * 16 kHz). When opening /dev/snd/pcmC1D0p at 48 kHz stereo,
 * we update SUNXI_DAUDIO_CLKD (0x05091024) MCLKDIV bits [3:0] from 4 (/6) to
 * 2 (/2 -> 12.288 MHz = 256 * 48 kHz) so MCLK, BCLK (3.072 MHz), and LRCK (48 kHz)
 * are all exact 256fs / 64fs / 1fs high-resolution stereo I2S clocks. */
static void daudio1_set_mclk(int rate)
{
    int mfd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (mfd < 0) return;
    void *map = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0x05091000);
    if (map != MAP_FAILED) {
        volatile uint32_t *clkd = (volatile uint32_t *)((uint8_t *)map + 0x24);
        uint32_t v = *clkd;
        uint32_t mdiv = (rate == 48000) ? 2u : 4u;   /* 2 = /2 (12.288 MHz), 4 = /6 (4.096 MHz) */
        *clkd = (v & ~0x0fu) | mdiv | (1u << 8);     /* keep MCLKO_EN=1 and kernel's BCLKDIV */
        munmap(map, 4096);
    }
    close(mfd);
}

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
    set_ctl(fd, "digital volume", 58);
    /* Left LINEOUT Mux = 1 (DACL_R stereo mux, matching stock sdvcam DeviceModelInit for hardver=3) */
    set_ctl(fd, "Left LINEOUT Mux", 1);
    set_ctl(fd, "LINEOUT volume", 30);
    set_ctl(fd, "Left Input Mixer LINEINL", 1);
    set_ctl(fd, "Left Input Mixer LINEINL Switch", 1);
    set_ctl(fd, "Left Input Mixer MIC1 Boost", 1);
    set_ctl(fd, "Left Input Mixer MIC1 Boost Switch", 1);
    set_ctl(fd, "codec trigger substream mode", 0);
    set_ctl(fd, "MIC1 gain volume", 28);
    close(fd);
    audio_apply_route();
}

void audio_set_volume(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_gain_pct = pct;
    int fd = open("/dev/snd/controlC0", O_RDWR);
    if (fd >= 0) {
        long dv = pct == 0 ? 0 : (36 + (pct * 24) / 100);   /* 36..60 out of 63 */
        set_ctl(fd, "digital volume", dv);
        close(fd);
    }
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

#define RATE16    16000
#define RATE48    48000
#define CH        2
#define PERIOD16  512
#define PERIOD48  1536

static int pcm_open_dev(const char *dev, int rate, int mult)
{
    int fd = open(dev, O_RDWR | O_CLOEXEC); if (fd < 0) return -1;
    unsigned per = (unsigned)(PERIOD16 * mult);
    unsigned nper = 8; /* 8 periods = 256 ms hardware DMA ring buffer */
    struct snd_pcm_hw_params hw; p_init(&hw);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, CH);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, (unsigned)rate);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, per);
    p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, nper);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
        nper = 4;
        p_init(&hw);
        p_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
        p_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
        p_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
        p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, CH);
        p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, (unsigned)rate);
        p_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, per);
        p_int(&hw, SNDRV_PCM_HW_PARAM_PERIODS, nper);
        if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { close(fd); return -1; }
    }
    struct snd_pcm_sw_params sw; memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE; sw.period_step = 1; sw.avail_min = per;
    sw.start_threshold = per * 2; sw.stop_threshold = per * nper; sw.boundary = per * nper;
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
    p_int(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, (unsigned)ch);
    p_int(&hw, SNDRV_PCM_HW_PARAM_RATE, (unsigned)rate);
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
    int c = open("/dev/snd/controlC0", O_RDWR);
    if (c >= 0) { set_ctl(c, "Left Input Mixer MIC1 Boost Switch", 1); set_ctl(c, "MIC1 gain volume", 28); set_ctl(c, "ADC gain volume", 3); close(c); }
    int fd = mic_open_ch(rate, 1), ch = 1;
    if (fd < 0) { fd = mic_open_ch(rate, 2); ch = 2; }
    if (fd >= 0 && ch_out) *ch_out = ch;
    return fd;
}
int audio_mic_read(int fd, int16_t *buf, int frames)
{
    struct snd_xferi x; x.buf = buf; x.frames = (unsigned long)frames; x.result = 0;
    for (int tries = 0; tries < 3; tries++) {
        if (ioctl(fd, SNDRV_PCM_IOCTL_READI_FRAMES, &x) >= 0) return (int)x.result;
        if (errno == EPIPE) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE); continue; }
        if (errno == EINTR) continue;
        return -1;
    }
    return -1;
}
void audio_mic_close(int fd) { if (fd >= 0) { ioctl(fd, SNDRV_PCM_IOCTL_DROP); close(fd); } }

/* ---------------- the 3.5 mm jack & route hint ---------------- */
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
/* Default to 1 (in-car lineout) since this board has no hardware 3.5mm jack sense switch
 * and is wired to the car stereo AUX input. */
static volatile int audio_route_hint = 1;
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
        struct input_event e; while (read(jack_fd, &e, sizeof e) == (int)sizeof e) {}
    } else if (jack_sys) {
        FILE *f = fopen(jack_sys, "r"); if (f) { int v = 0; if (fscanf(f, "%d", &v) == 1) { st = v != 0; known = 1; } fclose(f); }
    }
    if (known && (!jack_known || st != jack_state)) blog("audio: 3.5 mm jack %s", st ? "plugged -> line-out only" : "out -> speaker");
    jack_state = st; jack_known = known;
}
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
static void screen_watch(void)
{
    static char last[64] = ""; char cur[64] = "";
    FILE *f = fopen("/sys/class/disp/disp/attr/sys", "r"); if (!f) return;
    char line[200];
    while (fgets(line, sizeof line, f)) { char *p = strstr(line, "lcd output"); if (p) { strncpy(cur, p, 63); cur[63] = 0; cur[strcspn(cur, "\n")] = 0; break; } }
    fclose(f);
    if (!cur[0]) strcpy(cur, "no lcd output line");
    char *fps = strstr(cur, "fps:"); if (fps) *fps = 0;
    if (last[0] && strcmp(cur, last)) blog("screen: %s", cur);
    strncpy(last, cur, 63);
}
static void *jack_thread(void *a)
{
    (void)a; jack_probe();
    int efd[4]; static char last[1400] = ""; jack_hunt_init(efd);
    int n = 0;
    for (;;) { jack_poll(); if (!jack_known && g_cfg.jack_hunt) jack_hunt_poll(efd, last, sizeof last); if ((++n % 4) == 0) screen_watch(); usleep(500000); }
    return NULL;
}
int audio_jack(void) { return jack_known ? jack_state : -1; }

static volatile int active_clients = 0;
static volatile int active_sink_rate = RATE48;
static volatile int last_cli_rate = RATE48;
static volatile int last_cli_ch = CH;
static volatile int g_spk_en_state = 0;

static int want_speaker_amp(void)
{
    int in_car = jack_known ? jack_state : audio_route_hint;
    int want_line = (g_cfg.audio_out == 2) || (g_cfg.audio_out == 0 && in_car);
    return !want_line;
}

static void spk_amp(int on)
{
    g_spk_en_state = on ? 1 : 0;
    int l = open("/sys/class/leds/spk_en/brightness", O_WRONLY);
    if (l >= 0) { write(l, on ? "1" : "0", 1); close(l); }
    int fd = open("/dev/snd/controlC0", O_RDWR);
    if (fd >= 0) {
        set_ctl(fd, "External Speaker Switch", on ? 1 : 0);
        close(fd);
    }
}

void audio_apply_route(void)
{
    spk_amp(want_speaker_amp());
}

void audio_jack_info(char *out, int n)
{
    snprintf(out, n, "jack=%s%s%s state=%d route=%s cfg=%d spk_en=%d vol=%d clients=%d rate=%d ch=%d stream=%dHz/%dch",
             jack_fd >= 0 ? jack_dev : jack_sys ? jack_sys : "none",
             jack_fd >= 0 ? ":" : "", jack_fd >= 0 ? jack_name : "",
             audio_jack(),
             g_cfg.audio_out == 1 ? "speaker" : g_cfg.audio_out == 2 ? "lineout" : (jack_known ? jack_state : audio_route_hint) ? "auto:lineout" : "auto:speaker",
             g_cfg.audio_out, g_spk_en_state, g_gain_pct, active_clients, active_sink_rate, CH, last_cli_rate, last_cli_ch);
}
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

/* ---------------- outputs ----------------
 * On T86_V213_ABD3 (hardver=3), the external I2S DAC on card 1 (/dev/snd/pcmC1D0p,
 * opened at 48 kHz 16-bit 2ch stereo with MCLK=12.288MHz / BCLK=3.072MHz) feeds BOTH
 * the 3.5mm AUX/headphone jack AND the internal speaker amplifier, while
 * /sys/class/leds/spk_en/brightness enables (1) or mutes (0) the internal speaker PA.
 * Therefore:
 *  - CAR 3.5 mm (lineout): opens pcmC1D0p at 48 kHz stereo + sets spk_en=0 (internal
 *    speaker muted, true stereo audio plays cleanly out of the 3.5mm jack ONLY).
 *  - SPEAKER: opens pcmC1D0p at 48 kHz stereo + sets spk_en=1 (internal speaker enabled).
 *  - Card 0 (/dev/snd/pcmC0D0p) is also opened at 48 kHz stereo as a secondary sink. */
typedef struct { int fd; int mult; const char *name; } sink_t;
#define NSINK 2
static int sinks_open(sink_t *sk)
{
    int n = 0;
    for (int i = 0; i < NSINK; i++) sk[i].fd = -1;
    int want_spk = want_speaker_amp();
    spk_amp(want_spk);

    /* Primary DAC on hardver=3: I2S card 1 (/dev/snd/pcmC1D0p) at 48 kHz true stereo.
     * Note: Do NOT open card 0 concurrently when card 1 opens; driving two independent
     * hardware DMA clocks in lockstep from one thread causes periodic EPIPE XRUNs. */
    int fd1 = pcm_open_dev("/dev/snd/pcmC1D0p", RATE48, 3), mult1 = 3;
    if (fd1 >= 0) {
        daudio1_set_mclk(RATE48);
    } else {
        fd1 = pcm_open_dev("/dev/snd/pcmC1D0p", RATE16, 1);
        mult1 = 1;
        if (fd1 >= 0) daudio1_set_mclk(RATE16);
    }
    if (fd1 >= 0) {
        sk[n].fd = fd1;
        sk[n].mult = mult1;
        sk[n].name = want_spk ? "speaker" : "lineout";
        active_sink_rate = (mult1 == 3 ? RATE48 : RATE16);
        n++;
        return n;
    }
    /* Fallback DAC if Card 1 is unavailable: internal codec card 0 (/dev/snd/pcmC0D0p) */
    int fd0 = pcm_open_dev("/dev/snd/pcmC0D0p", RATE48, 3), mult0 = 3;
    if (fd0 < 0) { fd0 = pcm_open_dev("/dev/snd/pcmC0D0p", RATE16, 1); mult0 = 1; }
    if (fd0 >= 0) {
        sk[n].fd = fd0;
        sk[n].mult = mult0;
        sk[n].name = want_spk ? "speaker" : "lineout";
        active_sink_rate = (mult0 == 3 ? RATE48 : RATE16);
        n++;
    }
    return n;
}
static void sinks_close(sink_t *sk)
{
    for (int i = 0; i < NSINK; i++) if (sk[i].fd >= 0) { ioctl(sk[i].fd, SNDRV_PCM_IOCTL_DRAIN); close(sk[i].fd); sk[i].fd = -1; }
}
static int pcm_write(int fd, int16_t *buf, int frames)
{
    for (int tries = 0; tries < 3; tries++) {
        struct snd_xferi x; x.buf = buf; x.frames = (unsigned long)frames; x.result = 0;
        if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) >= 0) return 0;
        if (errno == EINTR) continue;
        if (errno == EPIPE || errno == ESTRPIPE) {
            ioctl(fd, SNDRV_PCM_IOCTL_PREPARE);
            continue;
        }
        return -1;
    }
    return 0;
}
/* Write one PERIOD48 (1536 stereo frames at 48 kHz) to all open sinks */
static int sinks_write48(sink_t *sk, int16_t *buf48)
{
    static int16_t down16[PERIOD16 * CH];
    int ok = 0, any = 0;
    for (int i = 0; i < NSINK; i++) {
        if (sk[i].fd < 0) continue;
        any = 1;
        if (sk[i].mult == 3) {
            if (pcm_write(sk[i].fd, buf48, PERIOD48) == 0) ok++;
        } else {
            for (int f = 0; f < PERIOD16; f++) {
                int b = f * 3 * CH;
                down16[f * CH]     = (int16_t)(((int)buf48[b]     + buf48[b + 2] + buf48[b + 4]) / 3);
                down16[f * CH + 1] = (int16_t)(((int)buf48[b + 1] + buf48[b + 3] + buf48[b + 5]) / 3);
            }
            if (pcm_write(sk[i].fd, down16, PERIOD16) == 0) ok++;
        }
    }
    return any && !ok ? -1 : 0;
}

/* ---------------- tone generator (48 kHz stereo) ---------------- */
typedef struct { int freq, ms, gain; } seg_t;
static seg_t q[16]; static int qr = 0, qw = 0;
static pthread_mutex_t qmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  qcv = PTHREAD_COND_INITIALIZER;
static volatile int playing = 0;
static volatile int stream_on = 0;
static int cur_on = 0; static seg_t cur; static long cur_total, cur_done; static double cur_ph;

static inline int16_t clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v; }

/* Mix queued tones into n 48 kHz stereo frames of buf; caller holds qmx */
static int tone_mix48(int16_t *buf, int n)
{
    int any = 0;
    for (int i = 0; i < n; i++) {
        if (!cur_on) {
            if (qr == qw) break;
            cur = q[qr]; qr = (qr + 1) % 16;
            cur_total = (long)cur.ms * RATE48 / 1000; cur_done = 0; cur_ph = 0;
            if (cur_total <= 0) continue;
            cur_on = 1;
        }
        any = 1;
        double amp = 14000.0 * cur.gain / 100.0 * g_gain_pct / 100.0;
        double step = 2 * M_PI * cur.freq / RATE48;
        long k = cur_done;
        double env = 1.0;
        if (k < 192) env = k / 192.0; else if (cur_total - k < 192) env = (cur_total - k) / 192.0;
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

void audio_tone(int freq_hz, int ms, int gain)
{
    pthread_mutex_lock(&qmx);
    if (((qw + 1) % 16) != qr) { q[qw].freq = freq_hz; q[qw].ms = ms; q[qw].gain = gain; qw = (qw + 1) % 16; }
    pthread_cond_signal(&qcv);
    pthread_mutex_unlock(&qmx);
}
int audio_busy(void) { return playing || stream_on; }

/* ---------------- Multi-client 48 kHz Stereo + Legacy 16 kHz Mono Stream Mixer ---------------- */
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define MAX_ACLI  4
#define SRING48   96000     /* 2000 ms stereo ring at 48 kHz per client */
#define PREBUF48  6144      /* 128 ms (4 periods) initial prebuffer transferred into ALSA DMA */
#define TARGET48  14400     /* 300 ms target when compacting silence pauses */
#define MAXBUF48  72000     /* 1500 ms emergency ceiling (never reached under normal jitter) */

typedef struct {
    int fd;
    char ip[20];
    int hdr_done;           /* 0 = waiting for first 8 bytes, 1 = format known */
    int rate;               /* 48000 or 16000 */
    int ch;                 /* 2 or 1 */
    uint8_t stash[8];
    int stash_n;
    int16_t *ring;          /* SRING48 * 2 interleaved L,R at 48 kHz */
    unsigned rr, rw, filled;
    int pre;
    int16_t prev_l, prev_r;
    uint32_t last_rx, t_conn, bytes;
} acli_t;

static acli_t acli[MAX_ACLI];
static pthread_mutex_t smx = PTHREAD_MUTEX_INITIALIZER;

static inline void ring_push48(acli_t *c, int16_t l, int16_t r)
{
    if (c->filled >= SRING48) {
        /* Drop oldest frame if full so new audio is never discarded */
        c->rr = (c->rr + 1) % SRING48;
        c->filled--;
    }
    c->ring[c->rw * 2]     = l;
    c->ring[c->rw * 2 + 1] = r;
    c->rw = (c->rw + 1) % SRING48;
    c->filled++;
}

static inline void feed_sample_frame(acli_t *c, int16_t l, int16_t r)
{
    /* Ignore pure-zero keepalive frames while idle in prebuffer */
    if (c->pre && c->filled == 0 && l == 0 && r == 0) return;
    /* Silence-compacting jitter recovery: if buffer exceeds TARGET48 (250 ms) and the
     * incoming frame is near-silent (< 48 amplitude, i.e. pause between words), skip it
     * so any network burst latency catches up silently during pauses without EVER
     * altering speech/music pitch or speed! */
    if (c->filled > TARGET48 && l > -48 && l < 48 && r > -48 && r < 48) return;
    if (c->rate == 48000) {
        ring_push48(c, l, r);
        c->prev_l = l;
        c->prev_r = r;
    } else {
        /* 3x linear interpolation from 16 kHz to 48 kHz stereo */
        int16_t l1 = (int16_t)((2 * (int)c->prev_l + (int)l) / 3);
        int16_t r1 = (int16_t)((2 * (int)c->prev_r + (int)r) / 3);
        int16_t l2 = (int16_t)(((int)c->prev_l + 2 * (int)l) / 3);
        int16_t r2 = (int16_t)(((int)c->prev_r + 2 * (int)r) / 3);
        ring_push48(c, l1, r1);
        ring_push48(c, l2, r2);
        ring_push48(c, l, r);
        c->prev_l = l;
        c->prev_r = r;
    }
}

static void client_feed_bytes(int idx, acli_t *c, const uint8_t *data, int len)
{
    int pos = 0;
    if (!c->hdr_done) {
        while (c->stash_n < 8 && pos < len) c->stash[c->stash_n++] = data[pos++];
        if (c->stash_n < 8) return;
        c->hdr_done = 1;
        if (memcmp(c->stash, "BMA1", 4) == 0) {
            int r_hz = c->stash[4] | (c->stash[5] << 8);
            int ch = c->stash[6];
            c->rate = (r_hz == 48000) ? 48000 : 16000;
            c->ch = (ch == 2) ? 2 : 1;
            last_cli_rate = c->rate;
            last_cli_ch = c->ch;
            c->stash_n = 0;
            blog("audio: client[%d] %s BMA1 %d Hz %d ch", idx, c->ip, c->rate, c->ch);
        } else {
            /* Legacy raw 16 kHz mono S16_LE stream */
            c->rate = 16000;
            c->ch = 1;
            last_cli_rate = 16000;
            last_cli_ch = 1;
            for (int k = 0; k < 8; k += 2) {
                int16_t s = (int16_t)(c->stash[k] | (c->stash[k + 1] << 8));
                feed_sample_frame(c, s, s);
            }
            c->stash_n = 0;
            blog("audio: client[%d] %s raw 16000 Hz 1 ch", idx, c->ip);
        }
    }
    int fbytes = c->ch * 2;
    if (c->stash_n > 0 && c->stash_n < fbytes) {
        while (c->stash_n < fbytes && pos < len) c->stash[c->stash_n++] = data[pos++];
        if (c->stash_n == fbytes) {
            int16_t l = (int16_t)(c->stash[0] | (c->stash[1] << 8));
            int16_t r = (c->ch == 2) ? (int16_t)(c->stash[2] | (c->stash[3] << 8)) : l;
            feed_sample_frame(c, l, r);
            c->stash_n = 0;
        } else {
            return;
        }
    }
    while (pos + fbytes <= len) {
        int16_t l = (int16_t)(data[pos] | (data[pos + 1] << 8));
        int16_t r = (c->ch == 2) ? (int16_t)(data[pos + 2] | (data[pos + 3] << 8)) : l;
        feed_sample_frame(c, l, r);
        pos += fbytes;
    }
    while (pos < len) c->stash[c->stash_n++] = data[pos++];
}

static void close_client_slot(int idx, acli_t *c, const char *why)
{
    if (c->fd < 0) return;
    blog("audio: client[%d] %s closed (%s) after %u s, %u KB",
         idx, c->ip, why, (tick_ms() - c->t_conn) / 1000, c->bytes / 1024);
    close(c->fd);
    c->fd = -1;
    c->filled = c->rr = c->rw = 0;
    c->pre = 1;
}

static void *mixer_thread(void *a)
{
    (void)a;
    static int16_t out[PERIOD48 * CH];
    static uint8_t tmp[8192];
    sink_t sk[NSINK];
    int nsk = 0, last_route = -99;
    for (int i = 0; i < NSINK; i++) sk[i].fd = -1;
    uint32_t last_active_ms = tick_ms();

    for (;;) {
        struct pollfd pfds[MAX_ACLI];
        int pmap[MAX_ACLI];
        int np = 0, nconn = 0, any_write = 0, buffered = 0;
        uint32_t now = tick_ms();

        pthread_mutex_lock(&smx);
        for (int i = 0; i < MAX_ACLI; i++) {
            acli_t *c = &acli[i];
            if (c->fd < 0) continue;
            if (now - c->last_rx > 120000) {
                close_client_slot(i, c, "idle timeout");
                continue;
            }
            nconn++;
            int ww = c->pre ? (c->filled >= PREBUF48) : (c->filled >= PERIOD48);
            if (!ww && c->filled > 0 && now - c->last_rx > 100) ww = 1;
            if (ww) any_write = 1;
            if (c->filled > 0) buffered = 1;
            pfds[np].fd = c->fd;
            pfds[np].events = POLLIN;
            pfds[np].revents = 0;
            pmap[np] = i;
            np++;
        }
        active_clients = nconn;
        stream_on = (nconn > 0);
        pthread_mutex_unlock(&smx);

        pthread_mutex_lock(&qmx);
        int tp = tone_pending();
        pthread_mutex_unlock(&qmx);

        /* 6 ms only while audio is buffered or the output is open; a connected but silent client (the phone with
         * nothing playing) waits in poll() for data, with the same 60 ms tone latency as when nobody is connected */
        int wait_ms = (any_write || tp) ? 0 : (buffered || nsk > 0) ? 6 : 60;
        if (np > 0) {
            int pr = poll(pfds, (nfds_t)np, wait_ms);
            if (pr > 0) {
                pthread_mutex_lock(&smx);
                for (int k = 0; k < np; k++) {
                    int idx = pmap[k];
                    acli_t *c = &acli[idx];
                    if (c->fd < 0) continue;
                    if (pfds[k].revents & POLLIN) {
                        for (int burst = 0; burst < 16; burst++) {
                            int r = (int)recv(c->fd, tmp, sizeof tmp, MSG_DONTWAIT);
                            if (r == 0) { close_client_slot(idx, c, "eof"); break; }
                            if (r < 0) {
                                if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) close_client_slot(idx, c, "recv err");
                                break;
                            }
                            c->last_rx = tick_ms();
                            c->bytes += (uint32_t)r;
                            client_feed_bytes(idx, c, tmp, r);
                        }
                    } else if (pfds[k].revents & (POLLHUP | POLLERR)) {
                        close_client_slot(idx, c, "hup");
                    }
                }
                pthread_mutex_unlock(&smx);
            }
        } else if (wait_ms > 0) {
            usleep((useconds_t)(wait_ms * 1000));
        }

        /* Re-evaluate if any client or tone is ready to play.
         * IMPORTANT: Once c->pre transitions 1 -> 0, the initial PREBUF48 frames are immediately
         * transferred into ALSA's 8-period (256 ms) hardware DMA buffer without blocking, which
         * naturally drops c->filled below PERIOD48 while ALSA plays that 128 ms cushion.
         * Therefore, NEVER re-enter c->pre=1 or stuff silence into ALSA while packets are
         * actively arriving (now - c->last_rx <= 350 ms); simply wait in poll() until the next
         * 20 ms TCP packet brings c->filled >= PERIOD48! */
        any_write = 0;
        pthread_mutex_lock(&smx);
        now = tick_ms();
        for (int i = 0; i < MAX_ACLI; i++) {
            acli_t *c = &acli[i];
            if (c->fd < 0) continue;
            /* Emergency ceiling: only trim if backlog exceeds 1.5 seconds (72000 frames) */
            if (c->filled > MAXBUF48) {
                unsigned drop = ((c->filled - TARGET48) / 3) * 3;
                c->rr = (c->rr + drop) % SRING48;
                c->filled -= drop;
            }
            if (c->pre) {
                if (c->filled >= PREBUF48 || (c->filled > 0 && now - c->last_rx > 180)) {
                    c->pre = 0;
                    any_write = 1;
                }
            } else {
                if (c->filled >= PERIOD48) {
                    any_write = 1;
                } else if (c->filled > 0 && now - c->last_rx > 200) {
                    /* End of phrase/stream: flush remaining partial period */
                    any_write = 1;
                } else if (c->filled == 0 && now - c->last_rx > 400) {
                    /* Stream has been silent for >400 ms (ALSA 256 ms DMA buffer has drained):
                     * reset prebuffer flag for the next phrase */
                    c->pre = 1;
                }
            }
        }
        pthread_mutex_unlock(&smx);

        pthread_mutex_lock(&qmx);
        tp = tone_pending();
        pthread_mutex_unlock(&qmx);

        int want_route = g_cfg.audio_out == 0 ? (jack_known ? jack_state : audio_route_hint) : (-10 - g_cfg.audio_out);
        if (nsk > 0 && want_route != last_route) {
            sinks_close(sk);
            nsk = sinks_open(sk);
            last_route = want_route;
            blog("audio: route switched -> %s (%d Hz, spk_en=%d)", nsk ? sk[0].name : "none", active_sink_rate, g_spk_en_state);
        }

        if (!any_write && !tp) {
            if (nsk > 0 && tick_ms() - last_active_ms > 3000) {
                sinks_close(sk);
                nsk = 0;
                playing = 0;
            }
            continue;
        }

        if (nsk == 0) {
            nsk = sinks_open(sk);
            last_route = want_route;
            if (nsk == 0) { usleep(50000); continue; }
            blog("audio: mixer opened %s (%d Hz, spk_en=%d)", sk[0].name, active_sink_rate, g_spk_en_state);
        }
        playing = 1;
        last_active_ms = tick_ms();

        memset(out, 0, sizeof out);
        int gain = g_gain_pct;

        pthread_mutex_lock(&smx);
        for (int i = 0; i < MAX_ACLI; i++) {
            acli_t *c = &acli[i];
            if (c->fd < 0 || c->pre || c->filled == 0) continue;
            for (int f = 0; f < PERIOD48 && c->filled > 0; f++) {
                int l = (c->ring[c->rr * 2]     * gain) / 100;
                int r = (c->ring[c->rr * 2 + 1] * gain) / 100;
                c->rr = (c->rr + 1) % SRING48;
                c->filled--;
                out[f * CH]     = clip16(out[f * CH]     + l);
                out[f * CH + 1] = clip16(out[f * CH + 1] + r);
            }
            if (c->filled == 0 && now - c->last_rx > 200) c->pre = 1;
        }
        pthread_mutex_unlock(&smx);

        pthread_mutex_lock(&qmx);
        tone_mix48(out, PERIOD48);
        pthread_mutex_unlock(&qmx);

        if (sinks_write48(sk, out) < 0) {
            blog("audio: pcm write error, reopening sink");
            sinks_close(sk);
            nsk = 0;
        }
    }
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
    if (listen(ls, 4) < 0) return NULL;
    blog("audio: stream listening on %d (48k stereo BMA1 + 16k mono multi-client)", PORT_AUDIO);
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca;
        int fd = accept4(ls, (struct sockaddr *)&ca, &cl, SOCK_CLOEXEC);
        if (fd < 0) { usleep(100000); continue; }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        char ip[20]; strncpy(ip, inet_ntoa(ca.sin_addr), 19); ip[19] = 0;

        pthread_mutex_lock(&smx);
        int slot = -1;
        /* If same IP reconnects while its previous socket had 0 bytes or is idle, reuse that slot */
        for (int i = 0; i < MAX_ACLI; i++) {
            if (acli[i].fd >= 0 && !strcmp(acli[i].ip, ip) && (acli[i].bytes == 0 || tick_ms() - acli[i].last_rx > 3000)) {
                close_client_slot(i, &acli[i], "reconnect");
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < MAX_ACLI; i++) if (acli[i].fd < 0) { slot = i; break; }
        }
        if (slot < 0) {
            /* All 4 slots busy: replace the most idle slot */
            int oldest = 0;
            for (int i = 1; i < MAX_ACLI; i++) if (acli[i].last_rx < acli[oldest].last_rx) oldest = i;
            close_client_slot(oldest, &acli[oldest], "evicted");
            slot = oldest;
        }
        acli_t *c = &acli[slot];
        if (!c->ring) c->ring = calloc(SRING48 * 2, sizeof(int16_t));
        if (!c->ring) { close(fd); pthread_mutex_unlock(&smx); continue; }
        c->fd = fd;
        strncpy(c->ip, ip, 19); c->ip[19] = 0;
        c->hdr_done = 0;
        c->rate = 16000;
        c->ch = 1;
        c->stash_n = 0;
        c->rr = c->rw = c->filled = 0;
        c->pre = 1;
        c->prev_l = c->prev_r = 0;
        c->last_rx = c->t_conn = tick_ms();
        c->bytes = 0;
        audio_route_hint = 1;
        pthread_mutex_unlock(&smx);
        blog("audio: stream client[%d] connected from %s", slot, ip);
    }
    return NULL;
}

static pthread_once_t mixer_once = PTHREAD_ONCE_INIT;
static void start_mixer(void)
{
    for (int i = 0; i < MAX_ACLI; i++) acli[i].fd = -1;
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 192 * 1024);
    pthread_t th; pthread_create(&th, &at, mixer_thread, NULL); pthread_detach(th);
}

void audio_stream_start(void)
{
    pthread_once(&mixer_once, start_mixer);
    { pthread_t jt; pthread_create(&jt, NULL, jack_thread, NULL); pthread_detach(jt); }
    pthread_t th; pthread_create(&th, NULL, stream_listen, NULL); pthread_detach(th);
}
int audio_stream_active(void) { return stream_on; }

void audio_pattern(const char *name)
{
    pthread_once(&mixer_once, start_mixer);
    if (!strcmp(name, "radar_k"))       { for (int i = 0; i < 3; i++) { audio_tone(1800, 90, 80); audio_tone(0, 70, 0); } }
    else if (!strcmp(name, "radar_ka")) { for (int i = 0; i < 4; i++) { audio_tone(2400, 70, 90); audio_tone(0, 50, 0); } }
    else if (!strcmp(name, "laser"))    { for (int i = 0; i < 6; i++) { audio_tone(3000, 40, 100); audio_tone(0, 30, 0); } }
    else if (!strcmp(name, "notify"))   { audio_tone(1200, 60, 50); audio_tone(1600, 80, 50); }
    else if (!strcmp(name, "ok"))       { audio_tone(900, 50, 40); audio_tone(1350, 90, 40); }
    else if (!strcmp(name, "err"))      { audio_tone(500, 120, 60); audio_tone(0, 40, 0); audio_tone(400, 160, 60); }
    else                                { audio_tone(1000, 80, 50); }
}
