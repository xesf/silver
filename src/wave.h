/*
 * wave.h - RIFF WAVE sounds: the game's effects (sound/NAME.wav) and its
 * speech (levels/LEVEL/SCENE/NAME.wav). The original hands the whole
 * file to the Miles Sound System (AIL_set_sample_file); here it is
 * decoded to 16 bit samples once, when it is loaded.
 *
 * Two codings, checked over all 3200 files of the CD release
 * (`--sounds`): IMA ADPCM (format 0x11, 4 bits a sample, blocks that
 * start with each channel's sample and step index) and PCM (format 1,
 * 16 bits). Mono or stereo; 11025, 22050 or 44100 Hz.
 */

#ifndef SLV_WAVE_H
#define SLV_WAVE_H

#include <stddef.h>

#include "silver.h"

#define WAVE_FORMAT_PCM 1
#define WAVE_FORMAT_IMA_ADPCM 0x11

struct wave {
    s16 *samples;       /* frames * channels, interleaved */
    u32 frames;
    int channels;       /* 1 or 2 */
    int rate;           /* Hz */
};

/* Decodes a whole file: a WAVE file in one of the codings above, or Ogg
 * Vorbis (vorbis.h, 1 or 2 channels). 0 (and nothing to free) when it
 * is neither, or is cut short. */
int wave_decode(const u8 *data, size_t size, struct wave *wave);

void wave_free(struct wave *wave);

/* A long sound (music, speech) decoded a block at a time as it plays,
 * as the Miles streams the original opens play from the disk. */
#define WAVE_STREAM_CACHE 2

struct wave_stream {
    u8 *file;
    u32 body_offset, body_size;
    int format, channels, rate;
    u32 block, per_block;   /* bytes and frames a block */
    u32 frames;
    s16 *decoded;           /* an Ogg Vorbis file: all of it, else NULL */
    s16 *cache[WAVE_STREAM_CACHE];
    u32 cached[WAVE_STREAM_CACHE];  /* the block each holds, -1 none */
    int next_slot;
};

/* Takes the whole file (freed on close, or now when it is not a WAVE
 * file in a coding above). An Ogg Vorbis file (vorbis.h) is decoded
 * whole at once, and its file freed. */
int wave_stream_open(struct wave_stream *ws, u8 *file, size_t size);
void wave_stream_close(struct wave_stream *ws);

/* 1 while `ws` holds a sound: its file (a WAV), or its samples (an Ogg
 * Vorbis file, decoded whole and its file freed). */
int wave_stream_is_open(const struct wave_stream *ws);

/* Frame `frame` (< frames): `channels` samples. */
const s16 *wave_stream_frame(struct wave_stream *ws, u32 frame);

#endif /* SLV_WAVE_H */
