#define _GNU_SOURCE
/* mirror.c - see mirror.h */
#include "mirror.h"
#include "vdec.h"
#include "bimo.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include "tjpgd.h"

#define MAX_SRC     6
#define RXBUF_MAX   (3u * 1024u * 1024u)   /* per-connection stream buffer */
#define POOL_SZ     (80 * 1024)            /* tjpgd work pool (FASTDECODE 2 tables) */

typedef struct src {
    mirror_src_t pub;
    int fd;
    int closing;              /* END pressed: BYE sent, socket shut; ignore repeat presses */
    pthread_t th;
    volatile int run;
    uint8_t *rx; size_t rxlen, rxcap;
    uint32_t bytes_win, frames_win; uint32_t win_ms;
    pthread_mutex_t tx_mx;
    int used;
    uint8_t *held; size_t held_n, held_cap;   /* the newest JPEG frame that came in while this source was not on screen (see show_held) */
    int h264_need_key, h264_nopic, hello_w, hello_h;   /* h264_nopic: decodes in a row that gave no picture */        /* H.264 source: frames are skipped until a key frame (asked for with a "keyframe" message) */
    uint32_t h264_ask_ms, h264_pic_ms;
} src_t;

static src_t srcs[MAX_SRC];
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static int next_id = 1;
static volatile int active_id = -1;
static volatile int enabled = 0;
static volatile int fill_mode = 0;
volatile int g_bilinear = 1;        /* A/B switch: hub view names "blit_nn" / "blit_bl" */
static volatile uint32_t list_gen = 0;

/* output: triple buffer, canvas sized */
static int OW, OH;
static uint32_t *obuf[3]; static unsigned long long obuf_iommu[3];
static int o_cur = -1, o_writing = -1, o_ui = -1;   /* o_ui: buffer the canvas currently shows */
static uint32_t o_seq = 0;
static int o_x0, o_y0, o_iw, o_ih;
static pthread_mutex_t omx = PTHREAD_MUTEX_INITIALIZER;

/* decode staging (decoded image at tjpgd scale) */
static uint8_t *stage; static size_t stage_cap;   /* RGB888 */
static int st_w, st_h;

/* ---------- tjpgd glue ---------- */
typedef struct { const uint8_t *p; size_t n, pos; } jin_t;
static size_t jd_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jin_t *in = (jin_t *)jd->device;
    size_t left = in->n - in->pos; if (n > left) n = left;
    if (buf) memcpy(buf, in->p + in->pos, n);
    in->pos += n;
    return n;
}
static int jd_out(JDEC *jd, void *bitmap, JRECT *r)
{
    (void)jd;
    int w = r->right - r->left + 1, h = r->bottom - r->top + 1;
    const uint8_t *s = (const uint8_t *)bitmap;
    for (int y = 0; y < h; y++) {
        int oy = r->top + y; if (oy >= st_h) break;
        uint8_t *d = stage + ((size_t)oy * st_w + r->left) * 3;
        int cw = w; if (r->left + cw > st_w) cw = st_w - r->left;
        memcpy(d, s + (size_t)y * w * 3, (size_t)cw * 3);
    }
    return 1;
}

/* nearest-neighbour blit of stage (st_w x st_h RGB888) into dst (OW x OH),
 * letterboxed (fit) or cropped (fill); returns placed rect. */
/* FILL only when the source has the canvas's orientation: a portrait phone screen on the landscape display is always fitted
 * (pillarboxed) - filled, it would be a blown-up strip of the middle of the phone's screen */
static int fill_for(int sw, int sh) { return fill_mode && sw > 0 && sh > 0 && ((sh > sw) == (OH > OW)); }
static void blit_fit(uint32_t *dst, int *x0, int *y0, int *iw, int *ih)
{
    int sw = st_w, sh = st_h;
    int dw, dh;
    if (fill_for(sw, sh)) {   /* scale so the image covers the canvas, crop the excess */
        if ((long)sw * OH > (long)sh * OW) { dh = OH; dw = (int)((long)sw * OH / sh); }
        else { dw = OW; dh = (int)((long)sh * OW / sw); }
    } else {
        if ((long)sw * OH > (long)sh * OW) { dw = OW; dh = (int)((long)sh * OW / sw); }
        else { dh = OH; dw = (int)((long)sw * OH / sh); }
    }
    if (dw < 1) dw = 1; if (dh < 1) dh = 1;
    int ox = (OW - dw) / 2, oy = (OH - dh) / 2;        /* may be negative in fill mode */
    static int *xmap; static int xmap_n;
    if (xmap_n < OW) { free(xmap); xmap = malloc(sizeof(int) * OW); xmap_n = OW; }
    for (int x = 0; x < OW; x++) {
        int sx = (int)((long)(x - ox) * sw / dw);
        xmap[x] = (x < ox || x >= ox + dw) ? -1 : (sx < 0 ? 0 : sx >= sw ? sw - 1 : sx);
    }
    /* upscaling (small source such as an 800x480 deck screen): bilinear, so text does
     * not turn into tiles; downscaling / 1:1: nearest (cheap). 16.16 fixed point. */
    int bilinear = g_bilinear && (dw > sw || dh > sh) && sw > 1 && sh > 1;
    static int *xfrac; static int xfrac_n;
    if (bilinear) {
        if (xfrac_n < OW) { free(xfrac); xfrac = malloc(sizeof(int) * OW); xfrac_n = OW; }
        for (int x = 0; x < OW; x++) {
            long long fx = ((long long)(x - ox) * 65536LL * (sw - 1)) / (dw > 1 ? dw - 1 : 1);   /* 64-bit: ARM long is 32-bit */
            if (fx < 0) fx = 0; if (fx > (long long)(sw - 1) * 65536LL) fx = (long long)(sw - 1) * 65536LL;
            xmap[x] = (x < ox || x >= ox + dw) ? -1 : (int)(fx >> 16);
            xfrac[x] = (int)(fx & 0xffff) >> 8;                     /* 0..255 */
        }
    }
    for (int y = 0; y < OH; y++) {
        uint32_t *drow = dst + (size_t)y * OW;
        if (y < oy || y >= oy + dh) { memset(drow, 0, (size_t)OW * 4); continue; }
        if (!bilinear) {
            int sy = (int)((long)(y - oy) * sh / dh); if (sy < 0) sy = 0; if (sy >= sh) sy = sh - 1;
            const uint8_t *srow = stage + (size_t)sy * sw * 3;
            for (int x = 0; x < OW; x++) {
                int sx = xmap[x];
                if (sx < 0) { drow[x] = 0xff000000u; continue; }
                const uint8_t *p = srow + sx * 3;
                drow[x] = 0xff000000u | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];   /* tjpgd (LVGL build) emits B,G,R */
            }
            continue;
        }
        long long fy = ((long long)(y - oy) * 65536LL * (sh - 1)) / (dh > 1 ? dh - 1 : 1);
        if (fy < 0) fy = 0; if (fy > (long long)(sh - 1) * 65536LL) fy = (long long)(sh - 1) * 65536LL;
        int sy = (int)(fy >> 16), wy = (int)(fy & 0xffff) >> 8; if (sy >= sh - 1) { sy = sh - 2; wy = 255; }
        const uint8_t *r0 = stage + (size_t)sy * sw * 3, *r1 = r0 + (size_t)sw * 3;
        for (int x = 0; x < OW; x++) {
            int sx = xmap[x];
            if (sx < 0) { drow[x] = 0xff000000u; continue; }
            int wx = xfrac[x]; if (sx >= sw - 1) { sx = sw - 2; wx = 255; }
            const uint8_t *a = r0 + sx * 3, *b = a + 3, *c = r1 + sx * 3, *d = c + 3;
            int w00 = (256 - wx) * (256 - wy), w10 = wx * (256 - wy), w01 = (256 - wx) * wy, w11 = wx * wy;
            int B = (a[0]*w00 + b[0]*w10 + c[0]*w01 + d[0]*w11) >> 16;   /* tjpgd (LVGL build) emits B,G,R */
            int G = (a[1]*w00 + b[1]*w10 + c[1]*w01 + d[1]*w11) >> 16;
            int R = (a[2]*w00 + b[2]*w10 + c[2]*w01 + d[2]*w11) >> 16;
            drow[x] = 0xff000000u | ((uint32_t)R << 16) | ((uint32_t)G << 8) | (uint32_t)B;
        }
    }
    *x0 = ox < 0 ? 0 : ox; *y0 = oy < 0 ? 0 : oy;
    *iw = ox < 0 ? OW : dw; *ih = oy < 0 ? OH : dh;
}

#define HELD_MAX (512u * 1024u)
static pthread_mutex_t dec_mx = PTHREAD_MUTEX_INITIALIZER;   /* one JPEG decode at a time: a source's thread, or the UI thread showing a kept frame */
static int decode_frame(src_t *s, const uint8_t *jpg, size_t n)
{
    static uint8_t *pool; if (!pool) pool = malloc(POOL_SZ);
    JDEC jd; jin_t in = { jpg, n, 0 };
    uint32_t t0 = tick_ms();
    /* hardware path: the video engine decodes, G2D converts straight into a free output buffer */
    if (vdec_ready()) {
        pthread_mutex_lock(&omx); int hcur = o_cur, hui = o_ui; pthread_mutex_unlock(&omx);
        int hw = 0; while (hw == hcur || hw == hui) hw++;
        int x0, y0, iw, ih, sw, sh;
        if (obuf_iommu[hw] && vdec_decode_to(jpg, n, obuf[hw], obuf_iommu[hw], OW, OH, fill_for(s->pub.src_w, s->pub.src_h), &x0, &y0, &iw, &ih, &sw, &sh) == 0) {
            if (s->pub.src_w != sw || s->pub.src_h != sh) blog("mirror: %s frames %dx%d -> canvas %dx%d (hardware)", s->pub.name, sw, sh, OW, OH);
            s->pub.src_w = sw; s->pub.src_h = sh;
            o_writing = hw;
            pthread_mutex_lock(&omx);
            o_cur = hw; o_seq++; o_x0 = x0; o_y0 = y0; o_iw = iw; o_ih = ih;
            pthread_mutex_unlock(&omx);
            ui_wake();                         /* the UI loop sleeps until a frame is ready */
            s->pub.dec_ms = (int)(tick_ms() - t0);
            return 0;
        }
    }
    JRESULT r = jd_prepare(&jd, jd_in, pool, POOL_SZ, &in);
    if (r != JDR_OK) { blog("mirror: jd_prepare=%d (len %u)", r, (unsigned)n); return -1; }
    if (s->pub.src_w != (int)jd.width || s->pub.src_h != (int)jd.height) blog("mirror: %s frames %ux%u -> canvas %dx%d", s->pub.name, jd.width, jd.height, OW, OH);
    s->pub.src_w = jd.width; s->pub.src_h = jd.height;
    /* pick the largest scale whose output still fits the canvas (<= 1/1..1/8) */
    int scale = 0;
    while (scale < 3 && ((jd.width >> scale) > OW || (jd.height >> scale) > OH)) scale++;
    st_w = jd.width >> scale; st_h = jd.height >> scale;
    if (st_w < 1 || st_h < 1) return -1;
    size_t need = (size_t)st_w * st_h * 3;
    if (need > stage_cap) { free(stage); stage = malloc(need); stage_cap = need; }
    r = jd_decomp(&jd, jd_out, (uint8_t)scale);
    if (r != JDR_OK) { blog("mirror: jd_decomp=%d", r); return -1; }

    /* pick a write buffer that is neither displayed nor the last published */
    pthread_mutex_lock(&omx);
    int cur = o_cur, ui = o_ui;
    pthread_mutex_unlock(&omx);
    int w = 0; while (w == cur || w == ui) w++;       /* never touch the published or displayed buffer */
    o_writing = w;
    int x0, y0, iw, ih;
    blit_fit(obuf[w], &x0, &y0, &iw, &ih);
    if (obuf_iommu[w]) disp_ion_flush(obuf[w], (unsigned long)OW * OH * 4);
    pthread_mutex_lock(&omx);
    o_cur = w; o_seq++; o_x0 = x0; o_y0 = y0; o_iw = iw; o_ih = ih;
    pthread_mutex_unlock(&omx);
    ui_wake();
    s->pub.dec_ms = (int)(tick_ms() - t0);
    return 0;
}

/* ---------- per-source stream handling ---------- */
static void src_tx(src_t *s, uint8_t type, const char *json)
{
    if (!s->pub.framed || s->fd < 0) return;
    size_t n = strlen(json);
    uint8_t h[12] = { 'B','M','R','1', type, 0, 0, 0,
                      (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
    pthread_mutex_lock(&s->tx_mx);
    if (send(s->fd, h, 12, MSG_NOSIGNAL) == 12) send(s->fd, json, n, MSG_NOSIGNAL);
    pthread_mutex_unlock(&s->tx_mx);
}

/* type 9: one H.264 access unit from a source (flag byte + Annex B): the phone's second screen, decoded by the video engine.
 * Only the hardware path can show it. A source that is not on screen is not decoded; when it comes on screen its next
 * key frame is asked for (message 9 {"t":"keyframe"}), and frames are skipped until it arrives. */
static void on_h264(src_t *s, const uint8_t *p, size_t n)
{
    if (n < 2) return;
    int flags = p[0];
    s->pub.frames++; s->frames_win++; s->bytes_win += (uint32_t)n;
    s->pub.last_ms = tick_ms();
    if (s->pub.last_ms - s->win_ms >= 1000) {
        uint32_t dt = s->pub.last_ms - s->win_ms;
        s->pub.fps_x10 = (int)(s->frames_win * 10000u / dt);
        s->pub.kbps = (int)((uint64_t)s->bytes_win * 8u / dt);
        s->frames_win = 0; s->bytes_win = 0; s->win_ms = s->pub.last_ms;
    }
    if (active_id < 0 && strcmp(s->pub.role, "map")) { active_id = s->pub.id; list_gen++; }
    if (!(enabled && active_id == s->pub.id) || !vdec_ready()) { s->h264_need_key = 1; return; }
    if (s->h264_need_key && !(flags & 3)) {
        if (tick_ms() - s->h264_ask_ms > 2000) { s->h264_ask_ms = tick_ms(); src_tx(s, 9, "{\"t\":\"keyframe\"}"); }
        return;
    }
    if (flags & 2) s->h264_need_key = 0;
    uint32_t t0 = tick_ms();
    pthread_mutex_lock(&dec_mx);                 /* the UI thread may be decoding a kept JPEG frame into an output buffer (show_held) */
    pthread_mutex_lock(&omx); int hcur = o_cur, hui = o_ui; pthread_mutex_unlock(&omx);
    int hw = 0; while (hw == hcur || hw == hui) hw++;
    int x0, y0, iw, ih, sw, sh;
    if (!obuf_iommu[hw]) { pthread_mutex_unlock(&dec_mx); return; }
    vdec_set_h264_size(s->hello_w, s->hello_h);
    if (vdec_decode_h264_to(flags, p + 1, n - 1, obuf[hw], obuf_iommu[hw], OW, OH, fill_for(s->pub.src_w, s->pub.src_h), &x0, &y0, &iw, &ih, &sw, &sh) == 0) {
        if (s->pub.src_w != sw || s->pub.src_h != sh) blog("mirror: %s H.264 %dx%d -> canvas %dx%d", s->pub.name, sw, sh, OW, OH);
        s->pub.src_w = sw; s->pub.src_h = sh;
        o_writing = hw;
        pthread_mutex_lock(&omx);
        o_cur = hw; o_seq++; o_x0 = x0; o_y0 = y0; o_iw = iw; o_ih = ih;
        pthread_mutex_unlock(&omx);
        ui_wake();
        s->pub.dec_ms = (int)(tick_ms() - t0); s->h264_pic_ms = tick_ms(); s->h264_nopic = 0;
    } else if (++s->h264_nopic >= 5 && tick_ms() - s->h264_pic_ms > 1000 && tick_ms() - s->h264_ask_ms > 3000) {
        /* only after several frames IN A ROW gave nothing: a still phone screen sends no frames, so "no picture for a
         * second" alone fired after every pause, and each request restarts the phone's encoder (a stall, then blocky
         * frames while its rate control ramps back up) */
        /* no picture for a second (the stream config or a key frame went by before this source was on screen, or the
         * decoder lost its place): ask for config + key frame again and skip ahead to it */
        s->h264_ask_ms = tick_ms(); s->h264_need_key = 1; src_tx(s, 9, "{\"t\":\"keyframe\"}");
    }
    pthread_mutex_unlock(&dec_mx);
}

static void on_frame(src_t *s, const uint8_t *jpg, size_t n)
{
    s->pub.frames++; s->frames_win++; s->bytes_win += (uint32_t)n;
    s->pub.last_ms = tick_ms();
    if (s->pub.last_ms - s->win_ms >= 1000) {
        uint32_t dt = s->pub.last_ms - s->win_ms;
        s->pub.fps_x10 = (int)(s->frames_win * 10000u / dt);
        s->pub.kbps = (int)((uint64_t)s->bytes_win * 8u / dt);
        s->frames_win = 0; s->bytes_win = 0; s->win_ms = s->pub.last_ms;
    }
    if (active_id < 0 && strcmp(s->pub.role, "map")) { active_id = s->pub.id; list_gen++; }
    pthread_mutex_lock(&dec_mx);
    if (enabled && active_id == s->pub.id) { s->held_n = 0; decode_frame(s, jpg, n); }
    else if (n <= HELD_MAX) {
        /* not on screen: nothing is decoded (the idle display stays idle), but the frame is kept. A still map sends one frame
         * and then nothing for seconds, so a MAP view opened later showed the picture it had decoded the time before. */
        if (n > s->held_cap) { uint8_t *nb = realloc(s->held, n + n / 4); if (nb) { s->held = nb; s->held_cap = n + n / 4; } }
        if (n <= s->held_cap) { memcpy(s->held, jpg, n); s->held_n = n; }
    }
    pthread_mutex_unlock(&dec_mx);
}

/* a source comes on screen: its kept frame is decoded at once (called from the UI thread; ~15 ms on the video engine) */
static void show_held(void)
{
    if (!enabled) return;
    pthread_mutex_lock(&dec_mx);
    for (int i = 0; i < MAX_SRC; i++) {
        src_t *s = &srcs[i];
        if (s->used && s->pub.id == active_id && s->held_n) { size_t n = s->held_n; s->held_n = 0; decode_frame(s, s->held, n); }
    }
    pthread_mutex_unlock(&dec_mx);
}

static void on_hello(src_t *s, const char *json, size_t n)
{
    jtok_t tok[48]; jdoc_t d;
    if (json_parse(&d, json, (int)n, tok, 48) < 0) return;
    char b[40];
    json_str(&d, json_get(&d, 0, "name"), b, sizeof b); if (b[0]) strncpy(s->pub.name, b, 31);
    json_str(&d, json_get(&d, 0, "role"), b, sizeof b); if (b[0]) strncpy(s->pub.role, b, 15);
    s->pub.src_w = json_int(&d, json_get(&d, 0, "w"), 0);
    s->pub.src_h = json_int(&d, json_get(&d, 0, "h"), 0);
    s->hello_w = s->pub.src_w; s->hello_h = s->pub.src_h;
    s->pub.touch = json_bool(&d, json_get(&d, 0, "touch"), 0);
    char ack[160];
    snprintf(ack, sizeof ack, "{\"t\":\"ack\",\"w\":%d,\"h\":%d,\"name\":\"%s\",\"ver\":\"%s\"}", OW, OH, g_cfg.hostname, BIMO_VERSION);
    src_tx(s, 6, ack);
    list_gen++;
    blog("mirror: hello %s (%s) %dx%d touch=%d", s->pub.name, s->pub.role, s->pub.src_w, s->pub.src_h, s->pub.touch);
}

/* Drain any bytes already sitting in the kernel socket buffer without blocking */
static void drain_nonblock(src_t *s)
{
    while (s->fd >= 0) {
        if (s->rxlen == s->rxcap) {
            if (s->rxcap >= RXBUF_MAX) break;
            size_t nc = s->rxcap * 2; if (nc > RXBUF_MAX) nc = RXBUF_MAX;
            uint8_t *nb = realloc(s->rx, nc); if (!nb) break;
            s->rx = nb; s->rxcap = nc;
        }
        ssize_t r = recv(s->fd, s->rx + s->rxlen, s->rxcap - s->rxlen, MSG_DONTWAIT);
        if (r <= 0) break;
        s->rxlen += (size_t)r;
    }
}

/* consume as many complete messages as the buffer holds; returns bytes consumed */
static size_t parse_framed(src_t *s)
{
    size_t off = 0;
    while (s->rxlen - off >= 12) {
        uint8_t *h = s->rx + off;
        if (memcmp(h, "BMR1", 4) != 0) { blog("mirror: bad magic, dropping"); return s->rxlen; }
        uint32_t len = h[8] | (h[9] << 8) | (h[10] << 16) | ((uint32_t)h[11] << 24);
        if (len > RXBUF_MAX - 12) return s->rxlen;
        if (s->rxlen - off < 12 + len) break;
        uint8_t type = h[4]; uint8_t *p = h + 12;
        switch (type) {
        case 1: {
            drain_nonblock(s);
            h = s->rx + off;
            p = h + 12;
            size_t scan = off + 12 + len;
            int skip = 0;
            while (s->rxlen - scan >= 12 && memcmp(s->rx + scan, "BMR1", 4) == 0) {
                uint8_t nt = s->rx[scan + 4];
                uint32_t nlen = s->rx[scan + 8] | (s->rx[scan + 9] << 8) | (s->rx[scan + 10] << 16) | ((uint32_t)s->rx[scan + 11] << 24);
                if (nlen > RXBUF_MAX - 12 || s->rxlen - scan < 12 + nlen) break;
                if (nt == 1) { skip = 1; break; }
                scan += 12 + nlen;
            }
            if (!skip) on_frame(s, p, len);
            break;
        }
        case 9: on_h264(s, p, len); break;
        case 2: on_hello(s, (const char *)p, len); break;
        case 3: src_tx(s, 7, "{\"t\":\"pong\"}"); break;
        default: break;
        }
        off += 12 + len;
    }
    return off;
}
static size_t parse_raw(src_t *s)
{
    size_t off = 0;
    for (;;) {
        /* find SOI */
        size_t i = off;
        while (i + 1 < s->rxlen && !(s->rx[i] == 0xFF && s->rx[i+1] == 0xD8)) i++;
        if (i + 1 >= s->rxlen) return i;            /* keep possible trailing FF */
        /* find EOI after SOI (skip stuffed FF00 and markers; EOI cannot occur inside scan data) */
        size_t j = i + 2;
        while (j + 1 < s->rxlen && !(s->rx[j] == 0xFF && s->rx[j+1] == 0xD9)) j++;
        if (j + 1 >= s->rxlen) return i;            /* incomplete frame: wait */
        drain_nonblock(s);
        /* check if another complete raw JPEG follows in rx */
        size_t ni = j + 2;
        while (ni + 1 < s->rxlen && !(s->rx[ni] == 0xFF && s->rx[ni+1] == 0xD8)) ni++;
        size_t nj = ni + 2;
        int has_newer = 0;
        if (ni + 1 < s->rxlen) {
            while (nj + 1 < s->rxlen && !(s->rx[nj] == 0xFF && s->rx[nj+1] == 0xD9)) nj++;
            if (nj + 1 < s->rxlen) has_newer = 1;
        }
        if (!has_newer) on_frame(s, s->rx + i, j + 2 - i);
        off = j + 2;
    }
}

#include <sys/resource.h>
#include <sys/syscall.h>
static void *src_thread(void *arg)
{
    src_t *s = arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 5);   /* decoding yields to the UI thread */
    int mode = 0;     /* 0 unknown, 1 framed, 2 raw */
    int one = 1; setsockopt(s->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    setsockopt(s->fd, IPPROTO_TCP, TCP_QUICKACK, &one, sizeof one);
    struct timeval tv = { 15, 0 }; setsockopt(s->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    s->win_ms = tick_ms();
    while (s->run) {
        if (s->rxlen == s->rxcap) {
            if (s->rxcap >= RXBUF_MAX) { blog("mirror: %s overflow", s->pub.name); break; }
            size_t nc = s->rxcap * 2; if (nc > RXBUF_MAX) nc = RXBUF_MAX;
            uint8_t *nb = realloc(s->rx, nc); if (!nb) break;
            s->rx = nb; s->rxcap = nc;
        }
        int r = (int)recv(s->fd, s->rx + s->rxlen, s->rxcap - s->rxlen, 0);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        s->rxlen += (size_t)r;
        setsockopt(s->fd, IPPROTO_TCP, TCP_QUICKACK, &one, sizeof one);
        drain_nonblock(s);
        if (!mode && s->rxlen >= 4) {
            if (!memcmp(s->rx, "BMR1", 4)) { mode = 1; s->pub.framed = 1; }
            else { mode = 2; s->pub.framed = 0; strncpy(s->pub.role, "stream", 15); }
            list_gen++;
        }
        size_t used = mode == 1 ? parse_framed(s) : mode == 2 ? parse_raw(s) : 0;
        if (used) { memmove(s->rx, s->rx + used, s->rxlen - used); s->rxlen -= used; }
    }
    blog("mirror: %s disconnected (%u frames)", s->pub.name, s->pub.frames);
    close(s->fd); s->fd = -1;
    free(s->rx); s->rx = NULL; s->rxlen = s->rxcap = 0;
    pthread_mutex_lock(&dec_mx); free(s->held); s->held = NULL; s->held_n = s->held_cap = 0; pthread_mutex_unlock(&dec_mx);
    pthread_mutex_lock(&mx);
    int was_active = (active_id == s->pub.id);
    s->used = 0;
    if (was_active) {
        active_id = -1;
        for (int i = 0; i < MAX_SRC; i++) if (srcs[i].used && strcmp(srcs[i].pub.role, "map")) { active_id = srcs[i].pub.id; break; }
    }
    list_gen++;
    pthread_mutex_unlock(&mx);
    return NULL;
}

static void *listen_thread(void *a)
{
    (void)a;
    int ls = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);   /* CLOEXEC: hostapd/udhcpd are spawned via system() and must not inherit our sockets */
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_port = htons(PORT_MIRROR); sa.sin_addr.s_addr = INADDR_ANY;
    int tries = 0;
    while (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0) {          /* previous instance may still be dying */
        if (++tries > 30) { blog("mirror: bind failed (%d)", errno); return NULL; }
        usleep(500000);
    }
    if (listen(ls, 4) < 0) { blog("mirror: listen failed"); return NULL; }
    blog("mirror: listening on %d", PORT_MIRROR);
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca;
        int fd = accept4(ls, (struct sockaddr *)&ca, &cl, SOCK_CLOEXEC);
        if (fd < 0) { usleep(100000); continue; }
        pthread_mutex_lock(&mx);
        src_t *s = NULL;
        for (int i = 0; i < MAX_SRC; i++) if (!srcs[i].used) { s = &srcs[i]; break; }
        if (!s) { pthread_mutex_unlock(&mx); close(fd); continue; }
        memset(&s->pub, 0, sizeof s->pub);
        s->used = 1; s->fd = fd; s->run = 1; s->closing = 0;
        s->pub.id = next_id++;
        snprintf(s->pub.name, sizeof s->pub.name, "source %d", s->pub.id);
        strncpy(s->pub.ip, inet_ntoa(ca.sin_addr), 19);
        s->rxcap = 256 * 1024; s->rx = malloc(s->rxcap); s->rxlen = 0;
        pthread_mutex_init(&s->tx_mx, NULL);
        pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 * 1024);
        pthread_create(&s->th, &at, src_thread, s);
        pthread_detach(s->th);
        list_gen++;
        pthread_mutex_unlock(&mx);
        blog("mirror: connection from %s -> id %d", s->pub.ip, s->pub.id);
    }
    return NULL;
}

/* ---------- public ---------- */
static int MAXW, MAXH;
void mirror_init(int max_w, int max_h)
{
    MAXW = max_w; MAXH = max_h; OW = max_w; OH = max_h;
    for (int i = 0; i < 3; i++) {
        /* ION-backed so the G2D engine can write them (hardware JPEG path, vdec.c); plain memory if ION is not there */
        if (disp_ion_alloc((unsigned long)MAXW * MAXH * 4, &obuf[i], &obuf_iommu[i], NULL) != 0) { obuf[i] = calloc((size_t)MAXW * MAXH, 4); obuf_iommu[i] = 0; }
    }
    pthread_t th; pthread_create(&th, NULL, listen_thread, NULL); pthread_detach(th);
}
static src_t *active_src(void);
void mirror_set_output(int w, int h)
{
    if (w > MAXW) w = MAXW; if (h > MAXH) h = MAXH;
    int changed = 0;
    pthread_mutex_lock(&omx);
    if (w != OW || h != OH) { OW = w; OH = h; o_cur = -1; o_seq++; changed = 1; }
    pthread_mutex_unlock(&omx);
    if (changed) mirror_announce_output();
}
/* the active framed source learns the current output size (the deck's map renderer re-sizes its page to it) */
void mirror_announce_output(void)
{
    src_t *s = active_src(); if (!s || !s->pub.framed) return;
    /* the deck's map renderer follows the MAP view's canvas only. Switching MAP -> MIRROR set the mirror canvas while the map was
     * still the active source: its page was re-moded to 1424x544 and back (two reloads, and a frame of the wrong shape) */
    if (!strcmp(s->pub.role, "map")) { extern void view_gps_canvas(int *w, int *h); int cw, ch; view_gps_canvas(&cw, &ch); if (cw != OW || ch != OH) return; }
    char ack[160];
    snprintf(ack, sizeof ack, "{\"t\":\"ack\",\"w\":%d,\"h\":%d,\"name\":\"%s\",\"ver\":\"%s\"}", OW, OH, g_cfg.hostname, BIMO_VERSION);
    src_tx(s, 6, ack);
}
void mirror_set_enabled(int on) { enabled = on; if (on) show_held(); }
void mirror_set_fill(int fill) { fill_mode = fill; }
int mirror_sources(mirror_src_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < MAX_SRC && n < max; i++) if (srcs[i].used) {
        out[n] = srcs[i].pub; out[n].active = (srcs[i].pub.id == active_id); n++;
    }
    pthread_mutex_unlock(&mx);
    return n;
}
int mirror_active(void) { return active_id; }
int mirror_dump_output(const char *path, int *w, int *h)
{
    pthread_mutex_lock(&omx); int cur = o_cur; int ow = OW, oh = OH; pthread_mutex_unlock(&omx);
    if (cur < 0 || !obuf[cur]) return -1;
    FILE *f = fopen(path, "wb"); if (!f) return -2;
    fprintf(f, "%d %d\n", ow, oh);
    if (obuf_iommu[cur]) disp_ion_flush(obuf[cur], (unsigned long)ow * oh * 4);
    for (int y = 0; y < oh; y++) fwrite(obuf[cur] + (size_t)y * ow, 4, (size_t)ow, f);
    fclose(f); *w = ow; *h = oh; return 0;
}
int mirror_map_source(void)
{
    int id = -1;
    pthread_mutex_lock(&mx);
    /* the newest map connection wins: the renderer reconnects at each canvas size and the old socket can linger */
    for (int i = 0; i < MAX_SRC; i++) if (srcs[i].used && !strcmp(srcs[i].pub.role, "map") && srcs[i].pub.id > id) id = srcs[i].pub.id;
    pthread_mutex_unlock(&mx);
    return id;
}
void mirror_set_active(int id) { active_id = id; list_gen++; mirror_announce_output(); show_held(); }
uint32_t mirror_gen(void) { return list_gen; }
uint32_t *mirror_frame(uint32_t *seq, int *x0, int *y0, int *iw, int *ih)
{
    pthread_mutex_lock(&omx);
    uint32_t *b = o_cur < 0 ? NULL : obuf[o_cur];
    o_ui = o_cur;
    if (seq) *seq = o_seq;
    if (x0) *x0 = o_x0; if (y0) *y0 = o_y0; if (iw) *iw = o_iw; if (ih) *ih = o_ih;
    pthread_mutex_unlock(&omx);
    return b;
}
unsigned long long mirror_frame_iommu(void)
{
    pthread_mutex_lock(&omx);
    unsigned long long a = (o_ui >= 0) ? obuf_iommu[o_ui] : 0;
    pthread_mutex_unlock(&omx);
    return a;
}
static src_t *active_src(void)
{
    for (int i = 0; i < MAX_SRC; i++) if (srcs[i].used && srcs[i].pub.id == active_id) return &srcs[i];
    return NULL;
}
void mirror_touch(float nx, float ny, int state)
{
    src_t *s = active_src(); if (!s || !s->pub.framed) return;
    char j[96]; snprintf(j, sizeof j, "{\"t\":\"touch\",\"x\":%.4f,\"y\":%.4f,\"s\":%d}", nx, ny, state);
    src_tx(s, 4, j);
}
void mirror_close_active(void)
{
    src_t *s = active_src(); if (!s || s->closing) return;
    s->closing = 1;
    if (s->pub.framed) src_tx(s, 8, "{\"t\":\"bye\",\"reason\":\"closed on display\"}");
    blog("mirror: closing session %s (%s)", s->pub.name, s->pub.ip);
    usleep(50000);
    shutdown(s->fd, SHUT_RDWR);          /* recv() in the source thread returns 0 -> normal cleanup */
}
void mirror_key(const char *key)
{
    src_t *s = active_src(); if (!s || !s->pub.framed) return;
    char j[64]; snprintf(j, sizeof j, "{\"t\":\"key\",\"k\":\"%s\"}", key);
    src_tx(s, 5, j);
}
