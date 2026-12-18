/* eng_rt.h - the I/O state the game, the systems and the host share: the frame image, the audio source and the
 * input. Holds no game data. */
#ifndef ENG_RT_H
#define ENG_RT_H
#include <stddef.h>
#include <stdint.h>

/* ---- frame image (written by the renderer, presented by the host) ----------------------------------------------- */
enum { ENG_FRAME_W = 256, ENG_FRAME_H = 224 };   /* the game's picture; every frame shows it whole, however many pixels it has */
typedef struct {
  int w, h;                                   /* pixels of this frame: 256 x 224, 512 x 224 with a double-density line, K times that while
                                                 something finer is in view. Nobody may assume one of them */
  uint32_t seq;                               /* bumped by eng_frame_done() */
  uint8_t *rgba;                              /* row pitch = w * 4, bytes R, G, B, A; another place after a frame of another size */
} EngFrame;
EngFrame *eng_frame(void);
int eng_frame_room(size_t bytes);             /* rgba holds that many; its contents are lost. 0 ok */
void eng_frame_done(void);
uint32_t eng_frame_fnv(const EngFrame *f);    /* FNV-1a of the visible pixels (tests, comparisons) */
/* how fine a frame gets while something finer than the game's own drawings is in view: k pixels for one of the game's, 0: as
 * the finest drawing in view asks for, up to what the place it is shown in has (eng_detail_room) */
void eng_detail(int k);
int eng_detail_get(void);
void eng_detail_room(int k);                  /* told by whoever shows the frames; 0: nobody does, a screen's worth */
int eng_detail_for(double finest);            /* k for a frame whose finest drawing has that many pixels for one of the game's */

/* ---- audio out: the host pulls float stereo from one source (called on the host's audio thread) ---------------- */
typedef void (*EngAudioSource)(float *lr, int frames, void *ctx);
void eng_audio_set_source(EngAudioSource fn, void *ctx, int rate_hz);
int eng_audio_rate(void);                     /* 0: no source */
void eng_audio_pull(float *lr, int frames);   /* silence without a source */
/* the engine renders its audio per tick on the engine thread and pushes it into a single-producer single-consumer
 * ring; the host's audio thread drains it (eng_audio_ring_source), so engine audio state has one thread only */
int eng_audio_ring_init(int rate_hz, int capacity_frames);   /* 0 ok; also makes the ring the audio source */
int eng_audio_ring_push(const float *lr, int frames);        /* frames taken (the rest dropped when full) */
int eng_audio_ring_fill(void);                               /* frames waiting */
uint32_t eng_audio_ring_underruns(void);                     /* pulls that found too little (zero-filled) */
/* what is heard goes to the ring through here, after everything that is compared or hashed: the limiter, which holds back peaks
 * above full scale (foreign: something else than the game's own sound is on; alone that never goes over), the volume, and
 * the steering. The game and the sound device have clocks of their own: the sound is made up to 0.3 percent shorter or longer,
 * so that the device always finds a little and the delay never stays where a pause of the game has put it. */
void eng_audio_out_set(int limiter, int volume);             /* volume in percent */
void eng_audio_limit(float *lr, int frames, int foreign);
void eng_audio_out(float *lr, int frames, int foreign);
typedef struct { uint32_t empty, empty_frames, lost_frames; int fill; double stretch; } EngAudioOut;   /* since the device began to take */
EngAudioOut eng_audio_out_count(void);
extern uint64_t eng_audio_tick_left;          /* what a tick owes the next one, and the limiter's gain: they belong to a saved state */
extern float eng_audio_gain;
int eng_audio_frames_for_tick(void);          /* frames one tick holds at the ring's rate and 60.0988 Hz (exact sum) */

/* ---- input: live state set by the host; the game takes it when a frame ends ---------------------------- */
enum { ENG_PAD_B = 0x8000, ENG_PAD_Y = 0x4000, ENG_PAD_SELECT = 0x2000, ENG_PAD_START = 0x1000,
       ENG_PAD_UP = 0x0800, ENG_PAD_DOWN = 0x0400, ENG_PAD_LEFT = 0x0200, ENG_PAD_RIGHT = 0x0100,
       ENG_PAD_A = 0x0080, ENG_PAD_X = 0x0040, ENG_PAD_L = 0x0020, ENG_PAD_R = 0x0010 };
typedef struct { uint16_t pad[4]; } EngInput;
extern EngInput eng_input;
#endif
