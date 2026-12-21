/*
 * mixer.h - the sound output: voices that play decoded waves, mixed to
 * 16 bit stereo. It stands in for the Miles Sound System's digital
 * samples (mss32.dll), which the original opens on DirectSound at
 * 44100 Hz, stereo, 16 bit (silver.exe 0x00469EE4).
 *
 * The calls follow the Miles ones the original makes, told from their
 * arguments: start (AIL_init_sample, AIL_set_sample_file,
 * AIL_set_sample_loop_count, AIL_start_sample), end (AIL_end_sample),
 * status (AIL_sample_status), volume and pan (0 .. 127, pan 64 the
 * middle) and the playback rate in Hz.
 */

#ifndef SLV_MIXER_H
#define SLV_MIXER_H

#include "silver.h"

#define MIXER_RATE 44100        /* 0x00469F19: 0xAC44 */
#define MIXER_VOICES 16
#define MIXER_VOLUME_MAX 127
#define MIXER_PAN_MIDDLE 64

/* AIL_sample_status. */
enum mixer_status {
    MIXER_DONE = 2,             /* SMP_DONE: free */
    MIXER_PLAYING = 4,          /* SMP_PLAYING */
    MIXER_STOPPED = 8           /* SMP_STOPPED: paused */
};

struct wave;
struct wave_stream;

/* Opens the output. 0 when there is none: the game then runs silent,
 * and a voice ends as soon as it starts. */
int mixer_open(void);
void mixer_close(void);

/* 1 when the output is open. */
int mixer_is_open(void);

/* Plays `wave` on `voice`, `loops` times (0 for ever), at full volume,
 * in the middle, at the wave's own rate. The wave must outlive the
 * voice: end the voice before freeing it. */
void mixer_start(int voice, const struct wave *wave, int loops);
/* The same for a stream (AIL_open_stream's), which must outlive the
 * voice too. */
void mixer_start_stream(int voice, struct wave_stream *stream, int loops);
/* Ours: a voice the caller keeps writing (a movie's sound): a ring of
 * `size` frames of `channels` samples, which the caller allocates. */
struct mixer_feed {
    s16 *ring;
    u32 size;                   /* frames */
    int channels;
    u64 written, played;        /* frames, since the start */
    int ended;                  /* set: the voice ends once it runs dry */
};
void mixer_start_feed(int voice, struct mixer_feed *feed, int rate);
/* Writes what fits; returns the frames written. */
int mixer_feed_write(struct mixer_feed *feed, const s16 *samples, int frames);
u64 mixer_feed_played(const struct mixer_feed *feed);

void mixer_end(int voice);
void mixer_pause(int voice, int paused);
void mixer_set_loops(int voice, int loops);
int mixer_volume(int voice);
enum mixer_status mixer_status(int voice);
void mixer_set_volume(int voice, int volume);
void mixer_set_pan(int voice, int pan);
void mixer_set_rate(int voice, int rate);

#endif /* SLV_MIXER_H */
