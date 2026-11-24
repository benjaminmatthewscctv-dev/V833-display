/* voice.c - see voice.h. The microphone is read with raw ALSA ioctls (audio.c opens it) in 20 ms frames; every frame goes
 * straight to the deck as it is captured so the transcription starts the moment the take ends. Header line first:
 *   BMV1 rate=16000 ch=1 name=<hostname>\n   then raw S16LE PCM until the socket closes. */
#include "bimo.h"
#include "voice.h"
#include "audio.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define RATE 16000
#define FRAME 320                              /* 20 ms */
#define SPEECH_RMS   600                       /* of 32767: above = speech (the car is noisy; raised from 300) */
#define SILENCE_MS   1200                      /* silence after speech that ends the take */
#define NO_SPEECH_MS 6000                      /* nothing said at all: give up */

static volatile int state = 0, level = 0, stop_req = 0;
static volatile uint32_t secs = 0;
static char err[80] = "", deck_ip[20] = "", purpose[12] = "";
static pthread_t th;

static void *voice_thread(void *a)
{
    (void)a;
    int mic = -1, ch = 1, fd = -1;
    state = 1; level = 0; secs = 0; err[0] = 0;
    mic = audio_mic_open(RATE, &ch);
    if (mic < 0) { snprintf(err, sizeof err, "microphone would not open (%d)", errno); state = -1; return NULL; }
    fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_port = htons(PORT_VOICE); inet_aton(deck_ip, &sa.sin_addr);
    struct timeval tv = { 5, 0 }; setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        snprintf(err, sizeof err, "deck voice port %s:%d unreachable", deck_ip, PORT_VOICE); state = -1; close(fd); audio_mic_close(mic); return NULL;
    }
    int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    char hdr[140]; int hn = snprintf(hdr, sizeof hdr, "BMV1 rate=%d ch=1 name=%s%s%s\n", RATE, g_cfg.hostname, purpose[0] ? " for=" : "", purpose);
    uint32_t silence_ms = purpose[0] ? 1800 : SILENCE_MS;
    if (send(fd, hdr, hn, MSG_NOSIGNAL) != hn) { snprintf(err, sizeof err, "deck dropped the voice link"); state = -1; close(fd); audio_mic_close(mic); return NULL; }
    state = 2;
    static int16_t raw[FRAME * 2]; static int16_t mono[FRAME];
    uint32_t t0 = tick_ms(), last_speech = 0, frames = 0; int spoke = 0;
    blog("voice: listening -> %s", deck_ip);
    for (;;) {
        int n = audio_mic_read(mic, raw, FRAME);
        if (n <= 0) { if (n < 0) { snprintf(err, sizeof err, "microphone read failed"); state = -1; } break; }
        if (ch == 2) for (int i = 0; i < n; i++) mono[i] = raw[i * 2]; else memcpy(mono, raw, n * 2);
        double acc = 0; for (int i = 0; i < n; i++) acc += (double)mono[i] * mono[i];
        int rms = (int)sqrt(acc / n);
        int lv = rms * 100 / 4000; level = lv > 100 ? 100 : lv;
        uint32_t now = tick_ms(); frames += n; secs = (now - t0) / 1000;
        if (rms > SPEECH_RMS) { last_speech = now; if (!spoke) { spoke = 1; state = 3; } }
        if (send(fd, mono, n * 2, MSG_NOSIGNAL) != n * 2) { snprintf(err, sizeof err, "deck dropped the voice link"); state = -1; break; }
        if (stop_req) break;
        if (spoke && now - last_speech > silence_ms) break;
        if (!spoke && now - t0 > NO_SPEECH_MS) { snprintf(err, sizeof err, "heard nothing"); break; }
        if (now - t0 > VOICE_MAX_S * 1000) break;
    }
    audio_mic_close(mic);
    shutdown(fd, SHUT_WR);              /* the deck reads to EOF, transcribes, answers over the hub */
    char ack[8]; recv(fd, ack, sizeof ack, 0);
    close(fd);
    blog("voice: take done, %u frames, %s", frames, spoke ? "speech heard" : "no speech");
    if (state != -1) state = spoke ? 4 : 0;
    level = 0;
    return NULL;
}

int voice_start(const char *ip) { return voice_start_for(ip, ""); }
const char *voice_purpose(void) { return purpose; }
int voice_start_for(const char *ip, const char *what)
{
    if (state == 1 || state == 2 || state == 3) return -1;
    snprintf(purpose, sizeof purpose, "%s", what ? what : "");
    if (!ip || !ip[0]) { snprintf(err, sizeof err, "no deck on the hub"); state = -1; return -1; }
    strncpy(deck_ip, ip, sizeof deck_ip - 1); stop_req = 0;
    state = 1; err[0] = 0;            /* before the thread runs: the last take's result must not be read as this one's */
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &at, voice_thread, NULL) != 0) { snprintf(err, sizeof err, "no thread"); state = -1; return -1; }
    return 0;
}
void voice_stop(void) { stop_req = 1; }
int  voice_state(void) { return state; }
int  voice_level(void) { return level; }
const char *voice_error(void) { return err; }
uint32_t voice_seconds(void) { return secs; }
