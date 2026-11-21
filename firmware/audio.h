/* audio.h - sun8iw19 codec bring-up (speaker amp + mic route) and a small
 * asynchronous tone generator for alerts (raw ALSA ioctls, no libasound). */
#ifndef BIMO_AUDIO_H
#define BIMO_AUDIO_H
#include <stdint.h>
void audio_init(void);                        /* set codec controls on card 0; safe no-op on failure */
void audio_apply_route(void);                 /* immediately apply spk_en / codec switch for g_cfg.audio_out */
void audio_set_volume(int pct);               /* 0..100 -> 'digital volume' */
/* Queue a tone (Hz, ms, 0..100 gain). Non-blocking; played by a worker thread.
 * freq 0 = silence gap. Up to 16 queued segments (e.g. radar alert pattern). */
void audio_tone(int freq_hz, int ms, int gain);
void audio_pattern(const char *name);         /* "radar_k", "radar_ka", "laser", "notify", "ok", "err" */
int  audio_busy(void);
void audio_stream_start(void);               /* TCP PORT_AUDIO: raw S16LE mono 16 kHz in -> speaker (audio.c) */
int  audio_stream_active(void);
void audio_set_route_hint(int in_car);        /* AUTO without jack detection: 1 while the deck is on the hub */
int  audio_jack(void);                        /* 3.5 mm jack: 1 plugged, 0 out, -1 unknown (no detection on this board) */
void audio_jack_info(char *out, int n);
int  audio_codec_controls(char *out, int n);  /* "name=value|..." of the codec's mixer controls (diagnostics) */
int  audio_mic_open(int rate, int *ch_out);   /* the codec microphone (hw:0,0) at rate; mono, or stereo when the codec insists (*ch_out) */
int  audio_mic_read(int fd, int16_t *buf, int frames);   /* frames read (interleaved by *ch_out), 0 at end, -1 error */
void audio_mic_close(int fd);
#endif
