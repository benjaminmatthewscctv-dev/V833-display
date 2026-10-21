/* audio.h - sun8iw19 codec bring-up (speaker amp + mic route) and a small
 * asynchronous tone generator for alerts (raw ALSA ioctls, no libasound). */
#ifndef BIMO_AUDIO_H
#define BIMO_AUDIO_H
void audio_init(void);                        /* set codec controls on card 0; safe no-op on failure */
void audio_set_volume(int pct);               /* 0..100 -> 'digital volume' */
/* Queue a tone (Hz, ms, 0..100 gain). Non-blocking; played by a worker thread.
 * freq 0 = silence gap. Up to 16 queued segments (e.g. radar alert pattern). */
void audio_tone(int freq_hz, int ms, int gain);
void audio_pattern(const char *name);         /* "radar_k", "radar_ka", "laser", "notify", "ok", "err" */
int  audio_busy(void);
void audio_stream_start(void);               /* TCP PORT_AUDIO: raw S16LE mono 16 kHz in -> speaker (audio.c) */
int  audio_stream_active(void);
#endif
