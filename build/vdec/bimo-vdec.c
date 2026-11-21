/* bimo-vdec - hardware video decoding for the BIMO / Nav display, as a separate musl-linked helper process
 * (the firmware is a static glibc binary; Allwinner's codec cores for this chip are musl shared objects).
 *
 *   bimo-vdec --test <file.jpg> [count]   decode a JPEG with the video engine `count` times: timing + picture details,
 *                                         the last picture's NV12 written to /tmp/vdec_out.nv12
 *   bimo-vdec --serve <socket path>       decode MJPEG frames the firmware sends on a unix socket, hand back each
 *                                         decoded picture as an ION buffer (fd passed with SCM_RIGHTS) + its
 *                                         IOMMU addresses; the firmware blits it with G2D and sends a release
 *
 * Socket protocol (both directions: 12-byte header then payload):
 *   u32 magic 'VDC1' (0x31434456 LE), u32 type, u32 len
 *   firmware -> helper   1 FRAME   <jpeg bytes>          2 RELEASE {u32 bufId}          3 RESET
 *   helper -> firmware  10 PICTURE {u32 w,h,stride,fmt,bufId,phyY,phyC,left,top,right,bottom} + the buffer fd (SCM_RIGHTS)
 *                       11 ERROR   <text>                12 DROPPED (frame decoded, nothing to show)
 * Built by build/vdec/build.sh (zig cc -target arm-linux-musleabihf) against the V833 middleware libcedarc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/time.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <stdarg.h>
#include "vdecoder.h"
#include "memoryAdapter.h"
extern int ion_alloc_vir2fd(void *vir);     /* added to the SDK allocator: dma-buf fd of a decoder buffer */

#define MAGIC 0x31434456u
enum { T_FRAME = 1, T_RELEASE = 2, T_RESET = 3, T_H264 = 4, T_PICTURE = 10, T_ERROR = 11, T_DROPPED = 12 };
/* T_H264 payload: 1 flag byte (bit0 = stream config: SPS/PPS, bit1 = key frame) + one H.264 access unit, Annex B */
typedef struct { uint32_t magic, type, len; } hdr_t;
typedef struct { uint32_t w, h, stride, fmt, bufId, phyY, phyC, left, top, right, bottom; } pic_msg_t;
#define INFLIGHT 4

static long long now_us(void) { struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000000 + tv.tv_usec; }
static void logline(const char *fmt, ...) { va_list ap; va_start(ap, fmt); fprintf(stderr, "vdec: "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); va_end(ap); }

/* the frame size from a JPEG's SOF marker (0 if not found): the MJPEG core keeps the first stream's size and never
 * reports a resolution change, so the helper must notice it and reopen the decoder itself */
static int jpeg_size(const uint8_t *d, int n, int *w, int *h)
{
    int i = 2; *w = *h = 0;
    if (n < 4 || d[0] != 0xff || d[1] != 0xd8) return -1;
    while (i + 9 < n) {
        if (d[i] != 0xff) { i++; continue; }
        int m = d[i + 1]; if (m == 0xff) { i++; continue; }
        if (m == 0xd8 || (m >= 0xd0 && m <= 0xd7) || m == 0x01) { i += 2; continue; }
        int len = (d[i + 2] << 8) | d[i + 3];
        if (m == 0xc0 || m == 0xc1 || m == 0xc2) { *h = (d[i + 5] << 8) | d[i + 6]; *w = (d[i + 7] << 8) | d[i + 8]; return (*w && *h) ? 0 : -1; }
        if (m == 0xda) return -1;
        i += 2 + len;
    }
    return -1;
}

/* ---------------- decoder wrapper ---------------- */
typedef struct {
    struct ScMemOpsS *memops;
    VideoDecoder *dec;
    int inited, frames, errors;
    VideoPicture *held[INFLIGHT]; int nheld;
    int sw, sh;                 /* the JPEG size the decoder was opened for */
    int codec;                  /* 1 = MJPEG, 2 = H.264 (the phone's second screen, decoded here instead of on the Pi) */
    uint8_t csd[512]; int csd_len; int waiting_key;
    int64_t seq;                /* access units submitted (their pts): how far behind the picture that comes out is */
    int64_t open_seq; int first_logged; int aud;   /* first picture after a (re)open: 1 access unit = no delay, 2 = one held back; aud: delimiter packets (file /mnt/sd/bimo/vdec/aud) */
} vd_t;

static int vd_open_codec(vd_t *v, int codec)
{
    if (!v->memops) {
        v->memops = MemAdapterGetOpsS();
        if (!v->memops || CdcMemOpen(v->memops) != 0) { logline("MemAdapter / ION open failed"); v->memops = NULL; return -1; }
        AddVDPlugin();
    }
    v->dec = CreateVideoDecoder();
    if (!v->dec) { logline("CreateVideoDecoder failed"); return -1; }
    VideoStreamInfo si; memset(&si, 0, sizeof si);
    VConfig cfg; memset(&cfg, 0, sizeof cfg);
    if (codec == 2) {
        si.eCodecFormat = VIDEO_CODEC_FORMAT_H264; si.bIsFramePackage = 1;
        si.pCodecSpecificData = (char *)v->csd; si.nCodecSpecificDataLen = v->csd_len;
        cfg.bNoBFrames = 1;     /* a screen-capture encoder sends no reordered frames. NOTE (2026-10-24): the prebuilt H.264 core
                                 * still hands each picture out one frame late (first picture after 2 access units) - with this,
                                 * Baseline profile, a delimiter after each frame (in-packet or as its own packet), the parameter
                                 * sets after each frame; thumbnail mode broke decoding. The phone encoder repeats a frame ~100 ms
                                 * after the last change, which pushes the final frame of a change out. */
    } else si.eCodecFormat = VIDEO_CODEC_FORMAT_MJPEG;
    cfg.eOutputPixelFormat = PIXEL_FORMAT_NV12;
    cfg.nVbvBufferSize = codec == 2 ? 2 * 1024 * 1024 : 1024 * 1024;
    cfg.nDisplayHoldingFrameBufferNum = INFLIGHT;      /* pictures the firmware may hold while it blits */
    cfg.memops = v->memops;
    if (InitializeVideoDecoder(v->dec, &si, &cfg) != 0) { logline("InitializeVideoDecoder failed"); DestroyVideoDecoder(v->dec); v->dec = NULL; return -1; }
    v->inited = 1; v->nheld = 0; v->codec = codec ? codec : 1;
    return 0;
}
static int vd_open(vd_t *v) { return vd_open_codec(v, 1); }
static void vd_close(vd_t *v)
{
    if (v->dec) { for (int i = 0; i < v->nheld; i++) ReturnPicture(v->dec, v->held[i]); v->nheld = 0; DestroyVideoDecoder(v->dec); v->dec = NULL; }
    v->inited = 0;
}
static int vd_submit(vd_t *v, const uint8_t *data, int len)
{
    char *buf, *ring; int blen, rlen;
    if (RequestVideoStreamBuffer(v->dec, len, &buf, &blen, &ring, &rlen, 0)) return -1;
    if (blen + rlen < len) return -1;
    if (blen >= len) memcpy(buf, data, len); else { memcpy(buf, data, blen); memcpy(ring, data + blen, len - blen); }
    VideoStreamDataInfo di; memset(&di, 0, sizeof di);
    di.pData = buf; di.nLength = len; di.bIsFirstPart = 1; di.bIsLastPart = 1;
    di.nPts = ++v->seq; di.bValid = 1;
    if (SubmitVideoStreamData(v->dec, &di, 0)) return -1;
    /* this core starts decoding a submitted frame only once ANOTHER frame has been submitted (measured: the first picture
     * after a decoder open came out after 2 access units, and every picture after that one frame late - with an access unit
     * delimiter or the parameter sets appended inside the frame, too). So each H.264 frame is followed by a separate
     * packet holding only an access unit delimiter: the real frame has its successor at once, and a delimiter has no
     * picture in it to decode. */
    if (v->codec == 2 && v->aud) {
        static const uint8_t d[6] = { 0, 0, 0, 1, 0x09, 0xF0 };
        if (RequestVideoStreamBuffer(v->dec, sizeof d, &buf, &blen, &ring, &rlen, 0) == 0 && blen + rlen >= (int)sizeof d) {
            for (int i = 0; i < (int)sizeof d; i++) { if (i < blen) buf[i] = (char)d[i]; else ring[i - blen] = (char)d[i]; }
            VideoStreamDataInfo dd; memset(&dd, 0, sizeof dd);
            dd.pData = buf; dd.nLength = sizeof d; dd.bIsFirstPart = 1; dd.bIsLastPart = 1; dd.nPts = v->seq; dd.bValid = 1;
            SubmitVideoStreamData(v->dec, &dd, 0);
        }
    }
    return 0;
}
/* decode one JPEG; returns the picture (held until vd_release) or NULL; *err set on a decoder error */
static VideoPicture *vd_decode(vd_t *v, const uint8_t *data, int len, int *err)
{
    *err = 0;
    int jw = 0, jh = 0; jpeg_size(data, len, &jw, &jh);
    if (v->inited && v->codec != 1) vd_close(v);
    if (v->inited && jw && (jw != v->sw || jh != v->sh)) { logline("frame size %dx%d -> %dx%d: reopening the decoder", v->sw, v->sh, jw, jh); vd_close(v); }
    if (!v->inited) { if (vd_open(v) != 0) { *err = 1; return NULL; } v->sw = jw; v->sh = jh; }
    if (v->nheld >= INFLIGHT) { ReturnPicture(v->dec, v->held[0]); memmove(v->held, v->held + 1, sizeof v->held[0] * (INFLIGHT - 1)); v->nheld--; }
    if (vd_submit(v, data, len) != 0) { *err = 2; return NULL; }
    int ret = DecodeVideoStream(v->dec, 0, 0, 0, 0);
    if (ret == VDECODE_RESULT_RESOLUTION_CHANGE) { logline("resolution change: reopening"); vd_close(v); if (vd_open(v) != 0 || vd_submit(v, data, len) != 0) { *err = 3; return NULL; } ret = DecodeVideoStream(v->dec, 0, 0, 0, 0); }
    if (ret != VDECODE_RESULT_KEYFRAME_DECODED && ret != VDECODE_RESULT_FRAME_DECODED && ret != VDECODE_RESULT_NO_FRAME_BUFFER) { *err = 100 + ret; return NULL; }
    VideoPicture *pic = RequestPicture(v->dec, 0);
    if (!pic) return NULL;
    v->held[v->nheld++] = pic;
    return pic;
}
/* one H.264 access unit (flags: bit0 config, bit1 key frame). The config packet (SPS/PPS) opens a fresh decoder; until a key
 * frame has arrived nothing is decoded. Returns a picture or NULL (none ready yet); *err set on a decoder error */
static VideoPicture *vd_decode_h264(vd_t *v, int flags, const uint8_t *data, int len, int *err)
{
    *err = 0;
    if (flags & 1) {
        if (len > (int)sizeof v->csd) { *err = 4; return NULL; }
        int same = v->inited && v->codec == 2 && v->csd_len == len && !memcmp(v->csd, data, len);
        memcpy(v->csd, data, len); v->csd_len = len;
        if (!same) { if (v->inited) vd_close(v); if (vd_open_codec(v, 2) != 0) { *err = 1; return NULL; } v->waiting_key = 1; v->open_seq = v->seq; v->first_logged = 0; v->aud = access("/mnt/sd/bimo/vdec/no_aud", F_OK) != 0; logline("h264: delimiter packets %s", v->aud ? "on" : "off"); logline("h264: stream config %d bytes, decoder open", len); }
        return NULL;
    }
    if (!v->inited || v->codec != 2) return NULL;              /* no config yet: nothing to decode with */
    if (v->waiting_key) { if (!(flags & 2)) return NULL; v->waiting_key = 0; }
    if (v->nheld >= INFLIGHT) { ReturnPicture(v->dec, v->held[0]); memmove(v->held, v->held + 1, sizeof v->held[0] * (INFLIGHT - 1)); v->nheld--; }
    if (vd_submit(v, data, len) != 0) { *err = 2; return NULL; }
    /* the stream buffer's frame detector runs on its own thread: decode until a frame comes out or ~100 ms pass. The limit
     * was 20 ms, but a 1448x720 frame takes 22-30 ms here, so the picture often came out one call late: a frame behind, and
     * when the phone's screen went still its last frame stayed in the decoder (and a pause then looked like a lost stream,
     * which asked the phone for a key frame and restarted its encoder: the blocky moments). */
    static unsigned st_n, st_late, st_nopic, st_wsum, st_wmax, st_lag, st_lagmax;
    struct timespec ta, tb; clock_gettime(CLOCK_MONOTONIC, &ta);
    int ret = VDECODE_RESULT_NO_BITSTREAM;
    for (int i = 0; i < 200; i++) {
        ret = DecodeVideoStream(v->dec, 0, 0, 0, 0);
        if (ret == VDECODE_RESULT_FRAME_DECODED || ret == VDECODE_RESULT_KEYFRAME_DECODED) break;
        if (ret < 0) break;
        if (ret != VDECODE_RESULT_CONTINUE) usleep(500);
    }
    clock_gettime(CLOCK_MONOTONIC, &tb);
    unsigned wms = (unsigned)((tb.tv_sec - ta.tv_sec) * 1000 + (tb.tv_nsec - ta.tv_nsec) / 1000000);
    if (ret < 0) { *err = 100 - ret; v->waiting_key = 1; return NULL; }
    /* the newest finished picture; older ones go straight back (they would only add lag) */
    VideoPicture *pic = NULL, *p;
    while ((p = RequestPicture(v->dec, 0)) != NULL) { if (pic) ReturnPicture(v->dec, pic); pic = p; }
    st_n++; st_wsum += wms; if (wms > st_wmax) st_wmax = wms;
    if (pic && !v->first_logged) { v->first_logged = 1; logline("h264: first picture after %d access unit(s) since the decoder opened", (int)(v->seq - v->open_seq)); }
    if (pic) { unsigned lag = (unsigned)(v->seq - pic->nPts); st_lag += lag; if (lag > st_lagmax) st_lagmax = lag; }   /* 0 = the frame just sent */
    if (ret != VDECODE_RESULT_FRAME_DECODED && ret != VDECODE_RESULT_KEYFRAME_DECODED) st_late++;   /* not decoded within the limit */
    else if (!pic) st_nopic++;                                                                       /* decoded, but held back */
    if (st_n >= 30) { logline("h264: %u frames, %u not decoded in time, %u decoded but no picture yet, wait avg %u ms max %u ms, picture behind by %u.%u frames avg (max %u)",
                              st_n, st_late, st_nopic, st_wsum / st_n, st_wmax, st_lag / st_n, (st_lag * 10 / st_n) % 10, st_lagmax);
                      st_n = st_late = st_nopic = st_wsum = st_wmax = st_lag = st_lagmax = 0; }
    if (!pic) return NULL;
    v->held[v->nheld++] = pic;
    return pic;
}
static void vd_release(vd_t *v, uint32_t bufId)
{
    for (int i = 0; i < v->nheld; i++) if ((uint32_t)v->held[i]->nBufId == bufId) {
        ReturnPicture(v->dec, v->held[i]); memmove(v->held + i, v->held + i + 1, sizeof v->held[0] * (v->nheld - i - 1)); v->nheld--; return;
    }
}

/* ---------------- socket helpers ---------------- */
static int read_all(int fd, void *b, size_t n) { size_t o = 0; while (o < n) { ssize_t r = read(fd, (char *)b + o, n - o); if (r <= 0) { if (r < 0 && errno == EINTR) continue; return -1; } o += r; } return 0; }
static int send_msg(int fd, uint32_t type, const void *payload, uint32_t len, int pass_fd)
{
    hdr_t h = { MAGIC, type, len };
    struct iovec iov[2] = { { &h, sizeof h }, { (void *)payload, len } };
    struct msghdr m; memset(&m, 0, sizeof m); m.msg_iov = iov; m.msg_iovlen = len ? 2 : 1;
    char cbuf[CMSG_SPACE(sizeof(int))];
    if (pass_fd >= 0) {
        memset(cbuf, 0, sizeof cbuf); m.msg_control = cbuf; m.msg_controllen = sizeof cbuf;
        struct cmsghdr *c = CMSG_FIRSTHDR(&m); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &pass_fd, sizeof(int));
    }
    return sendmsg(fd, &m, MSG_NOSIGNAL) < 0 ? -1 : 0;
}
static int send_err(int fd, const char *text) { return send_msg(fd, T_ERROR, text, (uint32_t)strlen(text), -1); }

/* the H.264 core writes YUV_MB32_420 (32x32-byte tiles, row-major across the 32-aligned width), its luma and chroma in
 * separate buffers the firmware cannot map; G2D reads only linear NV12. The helper untiles into one of three shared-memory
 * buffers (memfd: luma, then chroma at ws*h), returns the decoder's picture at once and sends that buffer as fmt 6. */
#include <sys/mman.h>
#include <sys/syscall.h>
typedef struct { int fd; uint8_t *p; size_t len; } linbuf_t;
static linbuf_t lin[3]; static int lin_next;
static void detile_mb32(uint8_t *dst, const uint8_t *src, int ws, int rows)
{
    int tiles = ws / 32;
    for (int y = 0; y < rows; y++) {
        const uint8_t *t = src + (size_t)(y >> 5) * tiles * 1024 + (size_t)(y & 31) * 32;
        uint8_t *d = dst + (size_t)y * ws;
        for (int k = 0; k < tiles; k++) memcpy(d + k * 32, t + (size_t)k * 1024, 32);
    }
}
static linbuf_t *lin_get(size_t need)
{
    linbuf_t *b = &lin[lin_next]; lin_next = (lin_next + 1) % 3;
    if (b->len < need) {
        if (b->p) munmap(b->p, b->len); if (b->fd > 0) close(b->fd);
        b->fd = (int)syscall(385 /* memfd_create, arm */, "bimo-vdec-lin", 0);
        if (b->fd < 0 || ftruncate(b->fd, (off_t)need) != 0) { b->fd = -1; b->len = 0; b->p = NULL; return NULL; }
        b->p = mmap(0, need, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
        if (b->p == MAP_FAILED) { close(b->fd); b->fd = -1; b->p = NULL; b->len = 0; return NULL; }
        b->len = need;
    }
    return b;
}

static void session(int fd)
{
    vd_t v; memset(&v, 0, sizeof v);
    uint8_t *frame = malloc(2 * 1024 * 1024); size_t cap = 2 * 1024 * 1024;
    long long t_report = now_us(); int n_rep = 0; long long us_rep = 0;
    logline("client connected");
    for (;;) {
        hdr_t h;
        if (read_all(fd, &h, sizeof h) != 0) break;
        if (h.magic != MAGIC || h.len > 16 * 1024 * 1024) { logline("bad header, closing"); break; }
        if (h.len > cap) { free(frame); cap = h.len + 65536; frame = malloc(cap); }
        if (h.len && read_all(fd, frame, h.len) != 0) break;
        if (h.type == T_FRAME || h.type == T_H264) {
            long long t0 = now_us(); int err = 0;
            VideoPicture *pic = h.type == T_FRAME ? vd_decode(&v, frame, (int)h.len, &err)
                                                  : (h.len >= 1 ? vd_decode_h264(&v, frame[0], frame + 1, (int)h.len - 1, &err) : NULL);
            long long dt = now_us() - t0;
            if (!pic) {
                if (err) { char b[64]; snprintf(b, sizeof b, "decode error %d", err); send_err(fd, b); v.errors++; if (v.errors % 10 == 1) logline("%s", b); if (err >= 100) { vd_close(&v); } }
                else send_msg(fd, T_DROPPED, NULL, 0, -1);
                continue;
            }
            if (pic->ePixelFormat == PIXEL_FORMAT_YUV_MB32_420 && pic->pData0 && pic->pData1) {
                int ws = ((pic->nLineStride > pic->nWidth ? pic->nLineStride : pic->nWidth) + 31) & ~31, hh = pic->nHeight;
                size_t ylen = (size_t)ws * hh; linbuf_t *lb = lin_get(ylen + ylen / 2);
                if (lb) {
                    long long td = now_us();
                    v.memops->flush_cache(pic->pData0, ws * ((hh + 31) & ~31));
                    v.memops->flush_cache(pic->pData1, ws * ((hh / 2 + 31) & ~31));
                    detile_mb32(lb->p, (const uint8_t *)pic->pData0, ws, hh);
                    detile_mb32(lb->p + ylen, (const uint8_t *)pic->pData1, ws, hh / 2);
                    pic_msg_t lm = { (uint32_t)pic->nWidth, (uint32_t)hh, (uint32_t)ws, (uint32_t)PIXEL_FORMAT_NV12, 0xFFFF0000u | (uint32_t)(lb - lin),
                                     0, (uint32_t)ylen, (uint32_t)pic->nLeftOffset, (uint32_t)pic->nTopOffset, (uint32_t)pic->nRightOffset, (uint32_t)pic->nBottomOffset };
                    vd_release(&v, (uint32_t)pic->nBufId);           /* the decoder gets its picture back at once */
                    if (send_msg(fd, T_PICTURE, &lm, sizeof lm, lb->fd) != 0) break;
                    v.frames++; n_rep++; us_rep += dt + (now_us() - td);
                    if (now_us() - t_report > 30000000) { logline("%d frames in 30 s, avg decode+untile %lld us, %d errors", n_rep, n_rep ? us_rep / n_rep : 0, v.errors); t_report = now_us(); n_rep = 0; us_rep = 0; }
                    continue;
                }
            }
            pic_msg_t pm = { (uint32_t)pic->nWidth, (uint32_t)pic->nHeight, (uint32_t)pic->nLineStride, (uint32_t)pic->ePixelFormat, (uint32_t)pic->nBufId,
                             (uint32_t)pic->phyYBufAddr, (uint32_t)pic->phyCBufAddr, (uint32_t)pic->nLeftOffset, (uint32_t)pic->nTopOffset, (uint32_t)pic->nRightOffset, (uint32_t)pic->nBottomOffset };
            int bfd = pic->nBufFd > 0 ? pic->nBufFd : ion_alloc_vir2fd(pic->pData0);
            if (send_msg(fd, T_PICTURE, &pm, sizeof pm, bfd) != 0) break;   /* nBufFd is 0 for the decoder's own buffers: the IOMMU addresses are what the firmware uses */
            v.frames++; n_rep++; us_rep += dt;
            if (now_us() - t_report > 30000000) { logline("%d frames in 30 s, avg decode %lld us, %d errors, held %d", n_rep, n_rep ? us_rep / n_rep : 0, v.errors, v.nheld); t_report = now_us(); n_rep = 0; us_rep = 0; }
        } else if (h.type == T_RELEASE && h.len >= 4) {
            uint32_t id; memcpy(&id, frame, 4); if (v.dec) vd_release(&v, id);
        } else if (h.type == T_RESET) {
            vd_close(&v);
        }
    }
    vd_close(&v);
    if (v.memops) { CdcMemClose(v.memops); v.memops = NULL; }
    free(frame);
    logline("client gone after %d frames", v.frames);
}

static int serve(const char *path)
{
    signal(SIGPIPE, SIG_IGN);
    int ls = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un sa; memset(&sa, 0, sizeof sa); sa.sun_family = AF_UNIX; strncpy(sa.sun_path, path, sizeof sa.sun_path - 1);
    unlink(path);
    if (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(ls, 1) < 0) { logline("bind %s: %s", path, strerror(errno)); return 2; }
    chmod(path, 0666);
    logline("serving on %s", path);
    for (;;) {
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) { if (errno == EINTR) continue; break; }
        session(fd); close(fd);
    }
    return 0;
}

/* ---------------- self test ---------------- */
static char *read_file(const char *path, int *len)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n); if (b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f); *len = (int)n; return b;
}
static int test(const char *path, int count)
{
    int len = 0; char *jpg = read_file(path, &len);
    if (!jpg) { fprintf(stderr, "cannot read %s\n", path); return 2; }
    printf("input %s: %d bytes\n", path, len);
    vd_t v; memset(&v, 0, sizeof v);
    long long t0 = now_us();
    if (vd_open(&v) != 0) return 3;
    printf("decoder open in %lld us\n", now_us() - t0);
    long long total = 0, best = 1LL << 60; int decoded = 0;
    for (int i = 0; i < count; i++) {
        int err = 0; long long t1 = now_us();
        VideoPicture *pic = vd_decode(&v, (const uint8_t *)jpg, len, &err);
        long long dt = now_us() - t1;
        if (!pic) { printf("decode %d: no picture (err %d)\n", i, err); continue; }
        decoded++; total += dt; if (dt < best) best = dt;
        if (i == 0 || i == count - 1)
            printf("picture: fmt=%d %dx%d stride=%d crop=[%d,%d,%d,%d] data0=%p phyY=0x%lx phyC=0x%lx fd=%d (vir2fd %d) bufId=%d size=%d  decode %lld us\n",
                   pic->ePixelFormat, pic->nWidth, pic->nHeight, pic->nLineStride, pic->nLeftOffset, pic->nTopOffset, pic->nRightOffset, pic->nBottomOffset,
                   (void *)pic->pData0, (unsigned long)pic->phyYBufAddr, (unsigned long)pic->phyCBufAddr, pic->nBufFd, ion_alloc_vir2fd(pic->pData0), pic->nBufId, pic->nBufSize, dt);
        if (i == count - 1 && pic->pData0) {
            FILE *o = fopen("/tmp/vdec_out.nv12", "wb");
            if (o) {
                v.memops->flush_cache(pic->pData0, pic->nLineStride * pic->nHeight);
                fwrite(pic->pData0, 1, pic->nLineStride * pic->nHeight, o);
                if (pic->pData1) { v.memops->flush_cache(pic->pData1, pic->nLineStride * pic->nHeight / 2); fwrite(pic->pData1, 1, pic->nLineStride * pic->nHeight / 2, o); }
                fclose(o); printf("wrote /tmp/vdec_out.nv12 (%dx%d stride %d)\n", pic->nWidth, pic->nHeight, pic->nLineStride);
            }
        }
        vd_release(&v, (uint32_t)pic->nBufId);
    }
    if (decoded) printf("RESULT %d/%d decoded, avg %lld us, best %lld us\n", decoded, count, total / decoded, best);
    else printf("RESULT nothing decoded\n");
    vd_close(&v); if (v.memops) CdcMemClose(v.memops);
    free(jpg);
    return decoded ? 0 : 6;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0); setvbuf(stderr, NULL, _IONBF, 0);
    if (argc >= 3 && !strcmp(argv[1], "--test")) return test(argv[2], argc >= 4 ? atoi(argv[3]) : 1);
    if (argc >= 3 && !strcmp(argv[1], "--serve")) return serve(argv[2]);
    fprintf(stderr, "usage: bimo-vdec --test <file.jpg> [count] | --serve <socket path>\n");
    return 1;
}
