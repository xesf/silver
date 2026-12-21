/*
 * wave.c - RIFF WAVE sounds (wave.h). IMA ADPCM from the public IMA
 * recommendation and Microsoft's block layout for format 0x11.
 */

#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "vorbis.h"
#include "wave.h"

#define RIFF_HEADER 12
#define CHUNK_HEADER 8
#define FMT_SIZE 16             /* the fmt chunk's common part */
#define FMT_ADPCM_SIZE 20       /* and the samples a block, after cbSize */
#define ADPCM_CHANNEL_HEADER 4  /* s16 first sample, u8 step index, u8 0 */
#define ADPCM_WORD 4            /* a channel's bytes in a row: 8 samples */
#define ADPCM_STEPS 89

static const s16 STEP[ADPCM_STEPS] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};

static const s8 INDEX_STEP[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8
};

struct adpcm {
    int sample;
    int index;
};

static s16 adpcm_nibble(struct adpcm *c, int nibble)
{
    int step = STEP[c->index], diff = step >> 3;

    if (nibble & 4) {
        diff += step;
    }
    if (nibble & 2) {
        diff += step >> 1;
    }
    if (nibble & 1) {
        diff += step >> 2;
    }
    c->sample += (nibble & 8) ? -diff : diff;
    c->sample = SLV_CLAMP(c->sample, -32768, 32767);
    c->index = SLV_CLAMP(c->index + INDEX_STEP[nibble], 0, ADPCM_STEPS - 1);
    return (s16)c->sample;
}

/* One block into out (at most per_block frames); returns the frames. */
static u32 adpcm_block(const u8 *p, u32 size, int channels, u32 per_block, s16 *out)
{
    struct adpcm c[2];
    u32 frames, words, w;
    int ch;

    if (size < (u32)(ADPCM_CHANNEL_HEADER * channels)) {
        return 0;
    }
    for (ch = 0; ch < channels; ch++) {
        c[ch].sample = rd_s16(p);
        c[ch].index = SLV_MIN(p[2], ADPCM_STEPS - 1);
        out[ch] = (s16)c[ch].sample;
        p += ADPCM_CHANNEL_HEADER;
    }
    size -= (u32)(ADPCM_CHANNEL_HEADER * channels);
    /* Then rows of four bytes a channel, eight samples, low nibble first. */
    words = size / (u32)(ADPCM_WORD * channels);
    frames = 1 + words * 8;
    if (frames > per_block) {
        words = (per_block - 1) / 8;
        frames = 1 + words * 8;
    }
    for (w = 0; w < words; w++) {
        for (ch = 0; ch < channels; ch++) {
            s16 *o = out + (1 + w * 8) * (u32)channels + (u32)ch;
            int i;

            for (i = 0; i < ADPCM_WORD; i++) {
                u8 b = p[i];

                o[(2 * i) * channels] = adpcm_nibble(&c[ch], b & 0xF);
                o[(2 * i + 1) * channels] = adpcm_nibble(&c[ch], b >> 4);
            }
            p += ADPCM_WORD;
        }
    }
    return frames;
}

/* The fmt and data chunks: the coding, and the blocks a stream decodes
 * one at a time (PCM in blocks of PCM_BLOCK_FRAMES). */
struct layout {
    const u8 *body;
    u32 body_size;
    int format, channels, rate;
    u32 block, per_block, frames;
};

#define PCM_BLOCK_FRAMES 2048

/* The frames of the block at `offset` (only the last is short). */
static u32 block_frames(const struct layout *l, u32 offset)
{
    u32 size = SLV_MIN(l->block, l->body_size - offset);

    if (l->format == WAVE_FORMAT_PCM) {
        return size / (u32)(2 * l->channels);
    }
    if (size < (u32)(ADPCM_CHANNEL_HEADER * l->channels)) {
        return 0;
    }
    return SLV_MIN(l->per_block,
                   1 + (size - (u32)(ADPCM_CHANNEL_HEADER * l->channels)) / (u32)(ADPCM_WORD * l->channels) * 8);
}

static int parse(const u8 *data, size_t size, struct layout *l)
{
    const u8 *fmt = NULL;
    u32 fmt_size = 0, fact = 0, p = RIFF_HEADER, blocks;
    int have_fact = 0;

    memset(l, 0, sizeof(*l));
    if (size < RIFF_HEADER || memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) {
        return 0;
    }
    while (p + CHUNK_HEADER <= size) {
        u32 n = rd_u32(data + p + 4);
        const u8 *chunk = data + p + CHUNK_HEADER;

        if (n > size - p - CHUNK_HEADER) {
            n = (u32)(size - p - CHUNK_HEADER);
        }
        if (memcmp(data + p, "fmt ", 4) == 0) {
            fmt = chunk;
            fmt_size = n;
        } else if (memcmp(data + p, "data", 4) == 0) {
            l->body = chunk;
            l->body_size = n;
        } else if (memcmp(data + p, "fact", 4) == 0 && n >= 4) {
            fact = rd_u32(chunk);
            have_fact = 1;
        }
        p += CHUNK_HEADER + n + (n & 1);
    }
    if (fmt == NULL || l->body == NULL || fmt_size < FMT_SIZE || l->body_size == 0) {
        return 0;
    }
    l->format = rd_u16(fmt);
    l->channels = rd_u16(fmt + 2);
    l->rate = (int)rd_u32(fmt + 4);
    if (l->channels < 1 || l->channels > 2 || l->rate <= 0) {
        return 0;
    }
    if (l->format == WAVE_FORMAT_PCM && rd_u16(fmt + 14) == 16) {
        l->per_block = PCM_BLOCK_FRAMES;
        l->block = PCM_BLOCK_FRAMES * 2 * (u32)l->channels;
    } else if (l->format == WAVE_FORMAT_IMA_ADPCM && fmt_size >= FMT_ADPCM_SIZE && rd_u16(fmt + 14) == 4) {
        l->block = rd_u16(fmt + 12);
        l->per_block = rd_u16(fmt + 18);
        if (l->block <= (u32)(ADPCM_CHANNEL_HEADER * l->channels) || l->per_block == 0) {
            return 0;
        }
    } else {
        return 0;
    }
    blocks = (l->body_size + l->block - 1) / l->block;
    l->frames = (blocks - 1) * l->per_block + block_frames(l, (blocks - 1) * l->block);
    if (l->format == WAVE_FORMAT_IMA_ADPCM && have_fact) {
        l->frames = SLV_MIN(fact, l->frames);
    }
    return 1;
}

/* Block `b` into out; returns its frames. */
static u32 decode_block(const struct layout *l, u32 b, s16 *out)
{
    u32 offset = b * l->block, size;

    if (offset >= l->body_size) {
        return 0;
    }
    size = SLV_MIN(l->block, l->body_size - offset);
    if (l->format == WAVE_FORMAT_PCM) {
        u32 i, n = size / 2;

        for (i = 0; i < n; i++) {
            out[i] = rd_s16(l->body + offset + 2 * i);
        }
        return n / (u32)l->channels;
    }
    return adpcm_block(l->body + offset, size, l->channels, l->per_block, out);
}

#define OGG_MAGIC "OggS"

/* Ogg Vorbis (the Steam release's): decoded whole. */
static int is_ogg(const u8 *data, size_t size)
{
    return size >= 4 && memcmp(data, OGG_MAGIC, 4) == 0;
}

static int decode_ogg(const u8 *data, size_t size, s16 **samples, int *channels, int *rate, u32 *frames)
{
    int n;

    if (!vorbis_decode(data, size, samples, channels, rate, &n)) {
        return 0;
    }
    if (*channels > 2 || n <= 0) {
        free(*samples);
        *samples = NULL;
        return 0;
    }
    *frames = (u32)n;
    return 1;
}

int wave_decode(const u8 *data, size_t size, struct wave *wave)
{
    struct layout l;
    u32 blocks, b, at = 0;

    memset(wave, 0, sizeof(*wave));
    if (is_ogg(data, size)) {
        return decode_ogg(data, size, &wave->samples, &wave->channels, &wave->rate, &wave->frames);
    }
    if (!parse(data, size, &l)) {
        return 0;
    }
    wave->channels = l.channels;
    wave->rate = l.rate;
    blocks = (l.body_size + l.block - 1) / l.block;
    wave->samples = slv_alloc((size_t)blocks * l.per_block * (u32)l.channels * sizeof(s16) + 1);
    for (b = 0; b < blocks; b++) {
        at += decode_block(&l, b, wave->samples + (size_t)at * (u32)l.channels);
    }
    wave->frames = SLV_MIN(l.frames, at);
    return 1;
}

void wave_free(struct wave *wave)
{
    free(wave->samples);
    memset(wave, 0, sizeof(*wave));
}

/* ---- streams ---------------------------------------------------------- */

int wave_stream_open(struct wave_stream *ws, u8 *file, size_t size)
{
    struct layout l;
    int i;

    memset(ws, 0, sizeof(*ws));
    if (file != NULL && is_ogg(file, size)) {
        int ok = decode_ogg(file, size, &ws->decoded, &ws->channels, &ws->rate, &ws->frames);

        free(file);
        return ok;
    }
    if (file == NULL || !parse(file, size, &l)) {
        free(file);
        return 0;
    }
    ws->file = file;
    ws->body_offset = (u32)(l.body - file);
    ws->body_size = l.body_size;
    ws->format = l.format;
    ws->channels = l.channels;
    ws->rate = l.rate;
    ws->block = l.block;
    ws->per_block = l.per_block;
    ws->frames = l.frames;
    for (i = 0; i < WAVE_STREAM_CACHE; i++) {
        ws->cache[i] = slv_alloc((size_t)l.per_block * (u32)l.channels * sizeof(s16));
        ws->cached[i] = (u32)-1;
    }
    return 1;
}

void wave_stream_close(struct wave_stream *ws)
{
    int i;

    for (i = 0; i < WAVE_STREAM_CACHE; i++) {
        free(ws->cache[i]);
    }
    free(ws->file);
    free(ws->decoded);
    memset(ws, 0, sizeof(*ws));
}

int wave_stream_is_open(const struct wave_stream *ws)
{
    return ws->file != NULL || ws->decoded != NULL;
}

const s16 *wave_stream_frame(struct wave_stream *ws, u32 frame)
{
    u32 b;
    int i;

    if (ws->decoded != NULL) {
        return ws->decoded + (size_t)frame * (u32)ws->channels;
    }
    b = frame / ws->per_block;
    for (i = 0; i < WAVE_STREAM_CACHE; i++) {
        if (ws->cached[i] == b) {
            break;
        }
    }
    if (i == WAVE_STREAM_CACHE) {
        struct layout l;

        memset(&l, 0, sizeof(l));
        l.body = ws->file + ws->body_offset;
        l.body_size = ws->body_size;
        l.format = ws->format;
        l.channels = ws->channels;
        l.block = ws->block;
        l.per_block = ws->per_block;
        i = ws->next_slot;
        ws->next_slot = (ws->next_slot + 1) % WAVE_STREAM_CACHE;
        memset(ws->cache[i], 0, (size_t)ws->per_block * (u32)ws->channels * sizeof(s16));
        decode_block(&l, b, ws->cache[i]);
        ws->cached[i] = b;
    }
    return ws->cache[i] + (frame % ws->per_block) * (u32)ws->channels;
}
