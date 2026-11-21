/* mirror.h - screen-mirror receiver for BIMO.
 *
 * TCP server on PORT_MIRROR. Two wire formats are accepted per connection,
 * auto-detected from the first bytes:
 *
 *  1) RAW MJPEG: a plain stream of JPEG images (FFD8 ... FFD9). Anything that
 *     can emit MJPEG works, e.g. on the cyberdeck / Pi:
 *       ffmpeg -f x11grab -framerate 15 -i :0 -vf scale=1280:-2 -q:v 6 -f mjpeg tcp://<display>:5833
 *
 *  2) FRAMED ("BMR1"): 12-byte header + payload, both directions, which adds a
 *     hello/identity, keepalive and a touch/key back-channel so the display can
 *     control the source (Android app, Linux client).
 *       u8 magic[4]="BMR1"; u8 type; u8 flags; u16 reserved; u32 len (LE); payload
 *       types client->display: 1 JPEG frame, 2 HELLO json, 3 PING
 *       types display->client: 4 TOUCH json, 5 KEY json, 6 HELLO-ACK json, 7 PONG, 8 BYE json (end session; do not reconnect)
 *       HELLO: {"name":"Pixel","role":"phone","w":1080,"h":2400,"touch":true}
 *       TOUCH: {"t":"touch","x":0.42,"y":0.61,"s":1}   (normalized; s 0=up 1=down 2=move)
 *       KEY:   {"t":"key","k":"back"}                   (back/home/recent/volup/voldown/power)
 *       ACK:   {"t":"ack","w":1504,"h":672,"name":"BIMO-DISPLAY"}
 *
 * Frames are decoded (TJpgDec, scaled 1/1..1/8) into a canvas-sized XRGB8888
 * triple buffer; only the active source is decoded, others are just counted.
 */
#ifndef BIMO_MIRROR_H
#define BIMO_MIRROR_H
#include <stdint.h>

typedef struct {
    int  id;
    char name[32];
    char role[16];
    char ip[20];
    int  src_w, src_h;        /* declared source size (framed) or last decoded */
    int  touch;               /* source accepts touch back-channel */
    int  framed;
    int  active;
    uint32_t frames;
    uint32_t last_ms;
    int  fps_x10;
    int  kbps;
    int  dec_ms;              /* last decode+blit time */
} mirror_src_t;

void mirror_init(int max_w, int max_h);          /* allocates buffers for the largest output */
void mirror_set_output(int w, int h);            /* current canvas size (<= max); the active framed source gets an ACK with it */
void mirror_announce_output(void);               /* re-send that ACK (after the active source changed) */
void mirror_set_enabled(int on);                 /* decode only while the view is visible */
int  mirror_sources(mirror_src_t *out, int max); /* connected sources, newest last */
int  mirror_active(void);                        /* active source id, -1 none */
void mirror_set_active(int id);
int  mirror_map_source(void);                   /* id of a connected 'map' role source (the deck's rendered map), -1 none */
void mirror_set_fill(int fill);                  /* 0 letterbox-fit, 1 crop-fill */
/* latest frame: canvas-sized buffer; image placed at (x0,y0) size iw x ih */
uint32_t *mirror_frame(uint32_t *seq, int *x0, int *y0, int *iw, int *ih);
unsigned long long mirror_frame_iommu(void);
int mirror_dump_output(const char *path, int *w, int *h);   /* diagnostics: the current output buffer as "W H
" + raw pixels */
void mirror_touch(float nx, float ny, int state);
void mirror_key(const char *key);
void mirror_close_active(void);                  /* END button: BYE to a framed client, then close the socket */
uint32_t mirror_gen(void);                       /* bumps when the source list changes */

#endif
