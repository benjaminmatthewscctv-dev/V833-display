/* voice.h - talk to BIMO from the display: the codec microphone (hw:0,0, 16 kHz mono S16LE) streamed to the deck's
 * voice port (TCP PORT_VOICE on the cyberdeck Pi, deck_agent.py). The deck transcribes it, BIMO answers, the reply comes
 * back as hub "chat" lines and is spoken by the deck's voice on this display's speaker / the car.
 * Push-to-talk: voice_start() records until voice_stop(), ~1.2 s of silence after speech, or VOICE_MAX_S seconds. */
#ifndef BIMO_VOICE_H
#define BIMO_VOICE_H
#define PORT_VOICE   5837
#define VOICE_MAX_S  15
int  voice_start(const char *deck_ip);     /* 0 ok, -1 busy / cannot start */
int  voice_start_for(const char *deck_ip, const char *purpose);   /* purpose "nav": a spoken destination - the deck transcribes it and
                                            * starts the route (header gains " for=nav"; answer = hub {"t":"heard","for":"nav",..}).
                                            * An address is read with pauses, so the take ends after 1.8 s of silence, not 1.2.
                                            * purpose "dispatch" (view_dispatch.c): a spoken request for the dispatcher - the deck only
                                            * transcribes it, the "heard" text lands in the request box and SEND stays with the driver. */
const char *voice_purpose(void);           /* "" (BIMO) or the purpose of the current / last take */
void voice_stop(void);                     /* finish the take now (the deck answers what it has) */
int  voice_state(void);                    /* 0 idle, 1 connecting, 2 listening (no speech yet), 3 hearing speech, 4 sent, -1 error */
int  voice_level(void);                    /* 0..100 microphone level while listening */
const char *voice_error(void);             /* last error text ("" when none) */
uint32_t voice_seconds(void);              /* seconds recorded in the current / last take */
#endif
