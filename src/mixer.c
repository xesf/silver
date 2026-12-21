/*
 * mixer.c - the sound output (mixer.h). The resampling (linear) and the
 * pan law (full volume on both sides in the middle, falling linearly
 * to silence on the far side) are this port's: the Miles code is not
 * part of silver.exe.
 */

#include <string.h>

#include "mixer.h"
#include "platform.h"
#include "wave.h"

#define FRACTION_BITS 16
#define FRACTION_ONE (1u << FRACTION_BITS)
#define PAN_MAX 127

struct voice {
    int playing;                /* 0: done */
    int paused;
    const struct wave *wave;    /* a whole wave, or */
    struct wave_stream *stream; /* one decoded as it plays, or */
    struct mixer_feed *feed;    /* one the caller writes as it plays */
    u32 frames;
    int channels;
    u64 position;               /* frames, FRACTION_BITS fixed point */
    u32 step;                   /* frames a frame out, fixed point */
    int loops;                  /* the plays left; 0 for ever */
    int volume, pan;
};

static struct {
    int open;
    struct voice voice[MIXER_VOICES];
} s_mixer;

static u32 step_for(int rate)
{
    return (u32)(((u64)(rate > 0 ? rate : 1) << FRACTION_BITS) / MIXER_RATE);
}

/* A frame's left and right. */
static void frame_at(struct voice *v, u32 at, s32 *l, s32 *r)
{
    const s16 *p = v->feed != NULL ? v->feed->ring + (size_t)(at % v->feed->size) * (u32)v->channels
                   : v->stream != NULL ? wave_stream_frame(v->stream, at)
                                       : v->wave->samples + (size_t)at * (u32)v->channels;

    *l = p[0];
    *r = v->channels == 2 ? p[1] : p[0];
}

/* The audio thread, with the platform's audio lock held. */
static void mix(s16 *out, int frames, void *user)
{
    static s32 sum[2 * 4096];
    int f, v;

    (void)user;
    while (frames > 0) {
        int n = SLV_MIN(frames, 4096);

        memset(sum, 0, sizeof(s32) * 2 * (size_t)n);
        for (v = 0; v < MIXER_VOICES; v++) {
            struct voice *voice = &s_mixer.voice[v];
            s32 left, right;

            if (!voice->playing || voice->paused) {
                continue;
            }
            /* Gains out of 127 * 64. */
            left = voice->volume * SLV_MIN(64, (PAN_MAX - voice->pan) * 64 / 63);
            right = voice->volume * SLV_MIN(64, voice->pan * 64 / 63);
            for (f = 0; f < n; f++) {
                u32 at = (u32)(voice->position >> FRACTION_BITS), next;
                s32 frac = (s32)(voice->position & (FRACTION_ONE - 1)), l, r, l2, r2;

                if (voice->feed != NULL) {
                    /* Ours: a feed waits for more, silent, when it runs dry. */
                    if ((u64)at + 1 >= voice->feed->written) {
                        if (voice->feed->ended) {
                            voice->playing = 0;
                        }
                        break;
                    }
                    frame_at(voice, at, &l, &r);
                    frame_at(voice, at + 1, &l2, &r2);
                    l += (l2 - l) * frac >> FRACTION_BITS;
                    r += (r2 - r) * frac >> FRACTION_BITS;
                    sum[2 * f] += l * left / (MIXER_VOLUME_MAX * 64);
                    sum[2 * f + 1] += r * right / (MIXER_VOLUME_MAX * 64);
                    voice->position += voice->step;
                    voice->feed->played = voice->position >> FRACTION_BITS;
                    continue;
                }
                while (at >= voice->frames && voice->loops != 1) {
                    if (voice->loops > 1) {
                        voice->loops--;
                    }
                    voice->position -= (u64)voice->frames << FRACTION_BITS;
                    at = (u32)(voice->position >> FRACTION_BITS);
                }
                if (at >= voice->frames) {
                    voice->playing = 0;
                    break;
                }
                next = at + 1;
                if (next >= voice->frames) {
                    next = voice->loops == 1 ? at : 0;
                }
                frame_at(voice, at, &l, &r);
                if (frac != 0) {
                    frame_at(voice, next, &l2, &r2);
                    l += (l2 - l) * frac >> FRACTION_BITS;
                    r += (r2 - r) * frac >> FRACTION_BITS;
                }
                sum[2 * f] += l * left / (MIXER_VOLUME_MAX * 64);
                sum[2 * f + 1] += r * right / (MIXER_VOLUME_MAX * 64);
                voice->position += voice->step;
            }
        }
        for (f = 0; f < 2 * n; f++) {
            out[f] = (s16)SLV_CLAMP(sum[f], -32768, 32767);
        }
        out += 2 * n;
        frames -= n;
    }
}

int mixer_open(void)
{
    if (!s_mixer.open) {
        memset(s_mixer.voice, 0, sizeof(s_mixer.voice));
        s_mixer.open = platform_audio_open(MIXER_RATE, mix, NULL);
    }
    return s_mixer.open;
}

int mixer_is_open(void)
{
    return s_mixer.open;
}

void mixer_close(void)
{
    if (s_mixer.open) {
        platform_audio_close();
        s_mixer.open = 0;
    }
    memset(s_mixer.voice, 0, sizeof(s_mixer.voice));
}

static struct voice *voice_at(int voice)
{
    return voice >= 0 && voice < MIXER_VOICES ? &s_mixer.voice[voice] : NULL;
}

static void start(int voice, const struct wave *wave, struct wave_stream *stream, int loops)
{
    struct voice *v = voice_at(voice);

    if (v == NULL) {
        return;
    }
    if (s_mixer.open) {
        platform_audio_lock();
    }
    memset(v, 0, sizeof(*v));
    v->wave = wave;
    v->stream = stream;
    v->frames = wave != NULL ? wave->frames : stream != NULL ? stream->frames : 0;
    v->channels = wave != NULL ? wave->channels : stream != NULL ? stream->channels : 1;
    v->playing = s_mixer.open && v->frames > 0;
    v->step = step_for(wave != NULL ? wave->rate : stream != NULL ? stream->rate : MIXER_RATE);
    v->loops = loops < 0 ? 1 : loops;
    v->volume = MIXER_VOLUME_MAX;
    v->pan = MIXER_PAN_MIDDLE;
    if (s_mixer.open) {
        platform_audio_unlock();
    }
}

void mixer_start(int voice, const struct wave *wave, int loops)
{
    start(voice, wave, NULL, loops);
}

void mixer_start_stream(int voice, struct wave_stream *stream, int loops)
{
    start(voice, NULL, stream, loops);
}

void mixer_start_feed(int voice, struct mixer_feed *feed, int rate)
{
    struct voice *v = voice_at(voice);

    if (v == NULL) {
        return;
    }
    if (s_mixer.open) {
        platform_audio_lock();
    }
    memset(v, 0, sizeof(*v));
    v->feed = feed;
    v->frames = feed->size;
    v->channels = feed->channels;
    v->playing = s_mixer.open;
    v->step = step_for(rate);
    v->loops = 1;
    v->volume = MIXER_VOLUME_MAX;
    v->pan = MIXER_PAN_MIDDLE;
    if (s_mixer.open) {
        platform_audio_unlock();
    }
}

int mixer_feed_write(struct mixer_feed *feed, const s16 *samples, int frames)
{
    int n = 0;

    if (s_mixer.open) {
        platform_audio_lock();
    }
    while (n < frames && feed->written - feed->played < feed->size - 1) {
        memcpy(feed->ring + (size_t)(feed->written % feed->size) * (u32)feed->channels,
               samples + (size_t)n * (u32)feed->channels, sizeof(s16) * (u32)feed->channels);
        feed->written++;
        n++;
    }
    if (s_mixer.open) {
        platform_audio_unlock();
    }
    return n;
}

u64 mixer_feed_played(const struct mixer_feed *feed)
{
    u64 played;

    if (s_mixer.open) {
        platform_audio_lock();
    }
    played = feed->played;
    if (s_mixer.open) {
        platform_audio_unlock();
    }
    return played;
}

void mixer_end(int voice)
{
    struct voice *v = voice_at(voice);

    if (v == NULL || !v->playing) {
        return;
    }
    platform_audio_lock();
    v->playing = 0;
    v->stream = NULL;
    v->feed = NULL;
    platform_audio_unlock();
}

void mixer_pause(int voice, int paused)
{
    struct voice *v = voice_at(voice);

    if (v != NULL) {
        v->paused = paused != 0;
    }
}

void mixer_set_loops(int voice, int loops)
{
    struct voice *v = voice_at(voice);

    if (v != NULL) {
        v->loops = loops < 0 ? 1 : loops;
    }
}

int mixer_volume(int voice)
{
    struct voice *v = voice_at(voice);

    return v != NULL ? v->volume : 0;
}

enum mixer_status mixer_status(int voice)
{
    struct voice *v = voice_at(voice);

    if (v == NULL || !v->playing) {
        return MIXER_DONE;
    }
    return v->paused ? MIXER_STOPPED : MIXER_PLAYING;
}

void mixer_set_volume(int voice, int volume)
{
    struct voice *v = voice_at(voice);

    if (v != NULL) {
        v->volume = SLV_CLAMP(volume, 0, MIXER_VOLUME_MAX);
    }
}

void mixer_set_pan(int voice, int pan)
{
    struct voice *v = voice_at(voice);

    if (v != NULL) {
        v->pan = SLV_CLAMP(pan, 0, PAN_MAX);
    }
}

void mixer_set_rate(int voice, int rate)
{
    struct voice *v = voice_at(voice);

    if (v != NULL) {
        v->step = step_for(rate);
    }
}
