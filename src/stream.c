/*
 * stream.c - music and speech (silver.exe 0x0046A114 .. 0x0046B114).
 *
 * The original holds four Miles streams: the one before (0x005631EC),
 * the music (0x005631F0), the next (0x005631F4) and the speech
 * (0x005631F8). A track opens as the next, then moves down: the next
 * becomes the music, the music the one before, which closes when the
 * next track opens. Here a stream is a file in memory that the mixer
 * decodes a block at a time, on its own voice after the effects'.
 *
 * The music's volume is a level, 0 .. 240 (the options' music volume,
 * 0x00569DC8), held at 0x005D8154; the stream plays at level / 2 times
 * the track's volume. Fades move the level towards a target
 * (0x005D8158), a step at each tick of a 60 Hz Miles timer (0x005D8150).
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mixer.h"
#include "options.h"
#include "script.h"
#include "sfx.h"
#include "stream.h"
#include "util.h"
#include "wave.h"

#define MUSIC_PATH "sound/%s.wav"       /* 0x0057D8F4 "%sSOUND\%s.wav" */
#define MUSIC_NAME_MAX 16               /* the table's names, from +1 to +0x10 */
#define MUSIC_NAME_COMPARE 6            /* 0x0046A14F: strnicmp of the names' first 6 */
#define MUSIC_PART_TWO_KEEPS_NAME "GNO" /* 0x0057D8C4 */

/* The options' volumes (g_options, 0 .. 255; the menu sets them). */
#define VOLUME_SFX g_options.sfx_volume         /* 0x00569DC4 */
#define VOLUME_MUSIC g_options.music_volume     /* 0x00569DC8 */
#define VOLUME_SPEECH g_options.speech_volume   /* 0x00569DCC */
#define VOLUME_MUSIC_HALF (VOLUME_MUSIC / 2)

/* The fade timer (0x00469FE3: AIL_set_timer_frequency 60). */
#define FADE_HZ 60
#define FADE_SLOW_STEP 50               /* 0x0046A964: a step of +-50 moves 1 every 5 ticks */
#define FADE_SLOW_TICKS 5               /* 0x00563638 */
#define FADE_DUCK_STEP 3                /* 0x0046AD72: speech turns the music down */
#define FADE_LEVEL_SCALE 2.0f           /* 0x0057D970 */

/* A stream's mixer voice: after the effects'. */
enum {
    VOICE_OLD = SFX_CHANNELS,
    VOICE_MUSIC_A,
    VOICE_MUSIC_B,
    VOICE_SPEECH
};
SLV_STATIC_ASSERT(VOICE_SPEECH < MIXER_VOICES, stream_voices_fit);

/* The table's +0: what a track is. */
enum music_kind {
    MUSIC_TRACK = 1,                    /* stops the music and starts */
    MUSIC_PART_TWO = 2                  /* waits for the music to end */
};

/* The table's +0x0D: how it plays. */
enum music_play {
    MUSIC_PLAY_ONCE = 3,
    MUSIC_PLAY_LOOP = 4,
    MUSIC_PLAY_THEN_NEXT = 5,           /* once, then the table's next entry */
    MUSIC_PLAY_6 = 6                    /* the stings; played as 3 */
};

/* silver.exe 0x00563244: 0x18 bytes an entry. */
struct music {
    u8 kind;                            /* +0x00 */
    const char *name;                   /* +0x01 */
    u8 play;                            /* +0x0D */
    float volume;                       /* +0x10 -> 0x00563230 */
    int sfx_volume;                     /* +0x14 -> 0x00563240: follows the
                                         * effects' volume and starts silent */
};

static const struct music s_music[] = {
    {MUSIC_TRACK, "DFIGHT", MUSIC_PLAY_ONCE, 1.0f, 0},
    {MUSIC_TRACK, "STING2", MUSIC_PLAY_6, 0.7f, 0},
    {MUSIC_TRACK, "STING3", MUSIC_PLAY_6, 0.7f, 0},
    {MUSIC_TRACK, "GNBATPT1", MUSIC_PLAY_THEN_NEXT, 0.6f, 0},
    {MUSIC_PART_TWO, "GNBATPT2", MUSIC_PLAY_LOOP, 0.6f, 0},
    {MUSIC_TRACK, "BOATGON", MUSIC_PLAY_ONCE, 0.7f, 0},
    {MUSIC_TRACK, "CHAINS", MUSIC_PLAY_LOOP, 0.4f, 0},
    {MUSIC_TRACK, "GNO", MUSIC_PLAY_LOOP, 0.4f, 0},
    {MUSIC_TRACK, "GNOCVP1", MUSIC_PLAY_THEN_NEXT, 0.7f, 0},
    {MUSIC_PART_TWO, "GNOCVP2", MUSIC_PLAY_LOOP, 0.7f, 0},
    {MUSIC_TRACK, "IEVLBAT1", MUSIC_PLAY_THEN_NEXT, 0.5f, 0},
    {MUSIC_PART_TWO, "IEVLBAT2", MUSIC_PLAY_LOOP, 0.5f, 0},
    {MUSIC_TRACK, "RAINPT1", MUSIC_PLAY_THEN_NEXT, 0.5f, 0},
    {MUSIC_PART_TWO, "RAINPT2", MUSIC_PLAY_LOOP, 0.5f, 0},
    {MUSIC_TRACK, "ICETOMB", MUSIC_PLAY_ONCE, 0.5f, 0},
    {MUSIC_TRACK, "FUGEAPT1", MUSIC_PLAY_THEN_NEXT, 0.6f, 0},
    {MUSIC_PART_TWO, "FUGEAPT2", MUSIC_PLAY_LOOP, 0.6f, 0},
    {MUSIC_TRACK, "FUGEBPT1", MUSIC_PLAY_THEN_NEXT, 0.6f, 0},
    {MUSIC_PART_TWO, "FUGEBPT2", MUSIC_PLAY_LOOP, 0.6f, 0},
    {MUSIC_TRACK, "GRANDAD", MUSIC_PLAY_THEN_NEXT, 0.8f, 0},
    {MUSIC_PART_TWO, "FUGEBPT2", MUSIC_PLAY_LOOP, 0.6f, 0},
    {MUSIC_TRACK, "DSTING", MUSIC_PLAY_6, 0.7f, 0},
    {MUSIC_TRACK, "METALON", MUSIC_PLAY_LOOP, 0.7f, 0},
    {MUSIC_TRACK, "VERDANTE", MUSIC_PLAY_LOOP, 0.42f, 0},
    {MUSIC_TRACK, "APOCPT1", MUSIC_PLAY_THEN_NEXT, 0.7f, 0},
    {MUSIC_PART_TWO, "APOCPT2", MUSIC_PLAY_LOOP, 0.7f, 0},
    {MUSIC_TRACK, "GUDEVLP1", MUSIC_PLAY_THEN_NEXT, 0.8f, 0},
    {MUSIC_PART_TWO, "gudevlp2", MUSIC_PLAY_LOOP, 0.8f, 0},
    {MUSIC_TRACK, "MUSHPT1", MUSIC_PLAY_ONCE, 0.32f, 0},
    {MUSIC_TRACK, "SEWERPT1", MUSIC_PLAY_LOOP, 0.2f, 1},
    {MUSIC_TRACK, "DEADIN1", MUSIC_PLAY_LOOP, 0.2f, 1},
    {MUSIC_TRACK, "WPALPT1", MUSIC_PLAY_THEN_NEXT, 0.6f, 0},
    {MUSIC_PART_TWO, "WPALPT2", MUSIC_PLAY_LOOP, 0.6f, 0},
    {MUSIC_TRACK, "HAVNBPT1", MUSIC_PLAY_THEN_NEXT, 0.5f, 0},
    {MUSIC_PART_TWO, "HAVNBPT2", MUSIC_PLAY_LOOP, 0.5f, 0},
    {MUSIC_TRACK, "INTERPT1", MUSIC_PLAY_THEN_NEXT, 0.7f, 0},
    {MUSIC_PART_TWO, "INTERPT2", MUSIC_PLAY_LOOP, 0.7f, 0},
    {MUSIC_TRACK, "DEADPT1", MUSIC_PLAY_LOOP, 0.17f, 1},
    {MUSIC_TRACK, "DVDSADP1", MUSIC_PLAY_THEN_NEXT, 0.6f, 0},
    {MUSIC_PART_TWO, "GNO", MUSIC_PLAY_LOOP, 0.4f, 0},
    {MUSIC_TRACK, "CREDITS", MUSIC_PLAY_ONCE, 1.0f, 0},
};
#define MUSIC_COUNT ((int)(sizeof(s_music) / sizeof(s_music[0])))

/* The script functions. */
enum {
    NATIVE_MUSIC_GO_ON = 61,            /* 0x0046B0AC */
    NATIVE_MUSIC_DONE = 76,             /* 0x0046AFF8 */
    NATIVE_MUSIC_FADE_OUT = 88,         /* 0x0046A8A4 */
    NATIVE_MUSIC_FADE_UP = 90,          /* 0x0046AB00 */
    NATIVE_SPEECH_LOG_STATUS = 195,     /* 0x0046A6F8 */
    NATIVE_PLAY_MUSIC = 200,            /* 0x0046A114 */
    NATIVE_MUSIC_PAUSE = 270,           /* 0x0046B050 */
    NATIVE_MUSIC_SET_VOLUME = 276,      /* 0x0046AC58 */
    NATIVE_STREAMS_STOP = 292           /* 0x0046A7E8 */
};

/* A Miles stream (HSTREAM). */
struct stream {
    struct wave_stream wave;
    int voice;
    int ends_to_next;                   /* AIL_register_stream_callback 0x0046ABE8 */
};

static struct {
    struct stream pool[4];
    struct stream *old, *music, *next, *speech;
    char name[MUSIC_NAME_MAX];          /* 0x005631FC: the track playing, "None" */
    const struct music *entry;          /* 0x00563224 */
    const struct music *previous;       /* 0x00563220 */
    const struct music *queued;         /* 0x0056321C: the second part */
    float volume;                       /* 0x00563230 */
    int sfx_volume;                     /* 0x00563240 */
    int in_part_two;                    /* 0x00563234 */
    int fading;                         /* 0x00563238: down to a target */
    int paused;                         /* 0x0056323C: function 270 */
    int level, target;                  /* 0x005D8154, 0x005D8158 */
    int timer, step;                    /* 0x005D8150 running, and its user value */
    int slow;                           /* 0x00563638 */
    int fade_ms;
    int speech_status;                  /* 0x00563634 */
    int was_playing[SFX_CHANNELS];      /* 0x005D8168 */
} s;

/* ---- streams ---------------------------------------------------------- */

/* AIL_open_stream: the whole file, in memory. */
static struct stream *open_stream(const char *path)
{
    struct stream *st = NULL;
    u8 *file;
    size_t size;
    int i;

    for (i = 0; i < 4; i++) {
        if (!wave_stream_is_open(&s.pool[i].wave)) {
            st = &s.pool[i];
            break;
        }
    }
    if (st == NULL) {
        return NULL;
    }
    file = slv_load_sound(path, &size);
    if (file == NULL || !wave_stream_open(&st->wave, file, size)) {
        return NULL;
    }
    st->voice = VOICE_OLD + i;
    st->ends_to_next = 0;
    return st;
}

/* AIL_close_stream */
static void close_stream(struct stream *st)
{
    if (st != NULL && wave_stream_is_open(&st->wave)) {
        mixer_end(st->voice);
        wave_stream_close(&st->wave);
    }
}

/* AIL_stream_status: -1 without a stream. */
static int stream_status(const struct stream *st)
{
    return st != NULL ? (int)mixer_status(st->voice) : -1;
}

/* silver.exe 0x0046AFAC stream_set_volume: the level / 2 times the
 * track's volume, when it plays. */
static void set_volume(const struct stream *st, int level)
{
    if (stream_status(st) == MIXER_PLAYING) {
        mixer_set_volume(st->voice, (int)((float)level * s.volume));
    }
}

/* silver.exe 0x00532C90 and 0x00532D80 (their music): the options'
 * volume to the music playing, at once. `sfx` 1 is the effects' slider,
 * which moves the music only while it stands for an effect; 0 the
 * music's, which moves it only while it does not. */
void stream_options_music_volume(int sfx)
{
    if (s.music != NULL && !s.sfx_volume == !sfx) {
        set_volume(s.music, (sfx ? VOLUME_SFX : VOLUME_MUSIC) / 2);
    }
}

/* silver.exe 0x00532DE0: the options' volume to the line playing. */
void stream_options_speech_volume(void)
{
    if (s.speech != NULL && stream_status(s.speech) == MIXER_PLAYING) {
        mixer_set_volume(s.speech->voice, VOLUME_SPEECH / 2);
    }
}

/* The level the music's volume stands for. */
static int music_level(void)
{
    return (int)((float)(mixer_volume(s.music->voice) * 2) * (1.0f / s.volume));
}

static void timer_start(int step)
{
    s.step = step;
    s.timer = 1;
}

/* ---- music ------------------------------------------------------------ */

/* silver.exe 0x0046A51C music_find: also takes its volumes. */
static const struct music *find_music(const char *name)
{
    int i;

    for (i = 0; i < MUSIC_COUNT; i++) {
        if (strcasecmp(s_music[i].name, name) == 0) {
            s.volume = s_music[i].volume;
            s.sfx_volume = s_music[i].sfx_volume;
            return &s_music[i];
        }
    }
    return NULL;
}

/* silver.exe 0x0046A3B8 music_start: the next stream starts as the music. */
static void start_music(const struct music *entry)
{
    if (s.next == NULL) {
        return;
    }
    mixer_start_stream(s.next->voice, &s.next->wave, 1);
    set_volume(s.next, s.sfx_volume ? 0 : s.level / 2);
    switch (entry->play) {
    case MUSIC_PLAY_LOOP:
        mixer_set_loops(s.next->voice, 0);
        break;
    case MUSIC_PLAY_THEN_NEXT:
        mixer_set_loops(s.next->voice, 1);
        s.next->ends_to_next = 1;
        break;
    default:
        break;
    }
    s.previous = s.entry;
    s.entry = entry;
    snprintf(s.name, sizeof(s.name), "%s", entry->name);
    s.old = s.music;
    s.music = s.next;
    s.next = NULL;
    if (entry->play == MUSIC_PLAY_THEN_NEXT) {
        s.queued = entry + 1;
        s.in_part_two = 1;
        stream_play_music(s.queued->name);
        s.in_part_two = 0;
    } else if (entry->play == MUSIC_PLAY_LOOP) {
        s.queued = NULL;
    }
}

/* silver.exe 0x0046A114 music_play */
int stream_play_music(const char *name)
{
    const struct music *entry;
    char upper[MUSIC_NAME_MAX], path[64];
    size_t i;

    for (i = 0; i + 1 < sizeof(upper) && name[i] != '\0'; i++) {
        upper[i] = (char)toupper((unsigned char)name[i]);
    }
    upper[i] = '\0';
    if (strncasecmp(s.name, upper, MUSIC_NAME_COMPARE) == 0 && !s.in_part_two) {
        return 0;
    }
    if (s.old != NULL) {
        close_stream(s.old);
        s.old = NULL;
    }
    if (s.in_part_two) {
        /* The first part's entry gives the volume; the second keeps its
         * name, so that asking for the first again does nothing. */
        entry = find_music(s.name) + 1;
        if (strcasecmp(upper, MUSIC_PART_TWO_KEEPS_NAME) == 0) {
            snprintf(s.name, sizeof(s.name), "%s", upper);
        }
    } else {
        entry = find_music(upper);
        if (entry == NULL) {
            slv_log("Having trouble finding %s in music table.\n", upper);
            return 0;
        }
    }
    snprintf(path, sizeof(path), MUSIC_PATH, upper);
    if (s.next != NULL) {
        close_stream(s.next);
    }
    s.next = open_stream(path);
    if (s.next == NULL) {
        slv_log("Having trouble opening %s.\n", path);
        return 0;
    }
    if (entry->kind == MUSIC_TRACK) {
        if (s.music != NULL && (stream_status(s.music) == MIXER_PLAYING || s.paused)) {
            s.timer = 0;
            close_stream(s.music);
            s.music = NULL;
            s.paused = 0;
        }
        s.level = s.sfx_volume ? VOLUME_SFX : VOLUME_MUSIC;
        start_music(entry);
    } else if (entry->kind == MUSIC_PART_TWO) {
        if (stream_status(s.music) != MIXER_PLAYING) {
            start_music(entry);
        }
    }
    return 1;
}

/* silver.exe 0x0046ABE8 music_ended (the stream's end callback): the
 * second part starts. */
static void music_ended(void)
{
    if (s.next != NULL && s.queued != NULL) {
        start_music(s.queued);
    }
}

/* silver.exe 0x0046A950 music_fade_tick, the timer's callback. Its
 * 0x00547E2B is taken for abs(), in a part of the program that is not
 * read here. */
static void fade_tick(int step)
{
    if (abs(step) == FADE_SLOW_STEP) {
        if (--s.slow == 0) {
            s.slow = FADE_SLOW_TICKS;
            s.level += step < 0 ? 1 : -1;
        }
    } else {
        s.level -= step;
    }
    if (s.level > 0) {
        if (s.music == NULL) {
            s.timer = 0;
        } else if (stream_status(s.music) == MIXER_PLAYING) {
            if (step > 0 && s.level <= s.target) {
                s.level = s.target;
                s.timer = 0;
                s.fading = 0;
            } else if (step <= 0 && s.level >= s.target) {
                s.level = s.target;
                s.timer = 0;
            }
            set_volume(s.music, s.level / 2);
        } else {
            mixer_pause(s.music->voice, 1);
            if (!s.paused) {
                close_stream(s.music);
                s.music = NULL;
                s.fading = 0;
                s.timer = 0;
            }
        }
        return;
    }
    if (s.music != NULL) {
        mixer_pause(s.music->voice, 1);
        if (!s.paused) {
            close_stream(s.music);
            s.fading = 0;
            s.music = NULL;
        }
    }
    s.timer = 0;
}

/* silver.exe 0x0046A8A4 music_fade_out: down to silence, `step` a tick. */
static void fade_out(int step)
{
    if (stream_status(s.music) != MIXER_PLAYING) {
        return;
    }
    s.fading = 1;
    s.level = (int)((float)mixer_volume(s.music->voice) * (1.0f / s.volume) * FADE_LEVEL_SCALE);
    s.target = 0;
    timer_start(step);
    s.name[0] = '\0';
}

/* silver.exe 0x0046AB00 music_fade_up: back to the options' volume. */
static void fade_up(int step)
{
    if (s.fading || s.music == NULL || s.paused || stream_status(s.music) != MIXER_PLAYING) {
        return;
    }
    s.timer = 0;
    s.level = music_level();
    s.target = s.sfx_volume ? VOLUME_SFX : VOLUME_MUSIC;
    if (s.level != s.target) {
        timer_start(step);
    }
}

/* silver.exe 0x0046ACAC music_duck: down while speech plays. The target
 * is a volume, not a level, so the music goes lower than half; kept. */
static void duck(void)
{
    if (s.fading || s.music == NULL || s.paused || stream_status(s.music) != MIXER_PLAYING) {
        return;
    }
    s.timer = 0;
    s.level = music_level();
    s.target = (int)((float)VOLUME_MUSIC_HALF * s.volume);
    if (s.level != s.target) {
        timer_start(FADE_DUCK_STEP);
    }
}

/* silver.exe 0x0046AC58 music_set_volume: at once. */
static void set_music_volume(int level)
{
    if (s.sfx_volume) {
        return;
    }
    s.timer = 0;
    s.fading = 0;
    if (s.music != NULL) {
        set_volume(s.music, level);
    }
}

void stream_update(int ms)
{
    if (s.music != NULL && s.music->ends_to_next && stream_status(s.music) == MIXER_DONE) {
        s.music->ends_to_next = 0;
        music_ended();
    }
    if (!s.timer) {
        s.fade_ms = 0;
        return;
    }
    s.fade_ms += ms * FADE_HZ;
    while (s.timer && s.fade_ms >= 1000) {
        s.fade_ms -= 1000;
        fade_tick(s.step);
    }
}

/* ---- speech ----------------------------------------------------------- */

/* silver.exe 0x0046A588 speech_play */
int stream_play_speech(const char *path)
{
    close_stream(s.speech);     /* 0x0046AD98 */
    s.speech = open_stream(path);
    if (s.speech == NULL) {
        return 0;
    }
    mixer_start_stream(s.speech->voice, &s.speech->wave, 1);
    mixer_set_volume(s.speech->voice, VOLUME_SPEECH / 2);
    if (s.music != NULL && !s.fading && !s.sfx_volume && stream_status(s.music) == MIXER_PLAYING) {
        s.timer = 0;
        duck();
    }
    return 1;
}

void stream_stop_speech(void)
{
    close_stream(s.speech);
    s.speech = NULL;
}

int stream_speech_ms(void)
{
    const struct wave_stream *w = s.speech != NULL ? &s.speech->wave : NULL;

    return w != NULL && w->rate > 0 ? (int)((u64)w->frames * 1000u / (u32)w->rate) : 0;
}

/* silver.exe 0x0046A6A0 speech_done */
int stream_speech_done(void)
{
    int status = stream_status(s.speech);

    return status == MIXER_DONE || status == MIXER_STOPPED || status == -1;
}

/* silver.exe 0x0046ADDC sound_pause_all */
void stream_pause_all(int pause)
{
    int ch;

    if (s.music != NULL) {
        mixer_pause(s.music->voice, pause);
    }
    if (s.speech != NULL) {
        mixer_pause(s.speech->voice, pause);
    }
    for (ch = 0; ch < SFX_CHANNELS; ch++) {
        if (pause && mixer_status(ch) != MIXER_DONE) {
            mixer_pause(ch, 1);
            s.was_playing[ch] = 1;
        } else if (!pause && s.was_playing[ch]) {
            mixer_pause(ch, 0);
            s.was_playing[ch] = 0;
        }
    }
}

/* ---- the script functions --------------------------------------------- */

static s32 native_play_music(s32 name, s32 b, s32 c, s32 d)
{
    const char *n = script_string((u32)name);

    (void)b, (void)c, (void)d;
    return n != NULL ? stream_play_music(n) : 0;
}

/* silver.exe 0x0046AFF8 music_done */
static s32 native_music_done(s32 a, s32 b, s32 c, s32 d)
{
    int status = stream_status(s.music);

    (void)a, (void)b, (void)c, (void)d;
    return status == MIXER_DONE || status == MIXER_STOPPED || status == -1;
}

static s32 native_fade_out(s32 step, s32 b, s32 c, s32 d)
{
    (void)b, (void)c, (void)d;
    fade_out(step);
    return 0;
}

static s32 native_fade_up(s32 step, s32 b, s32 c, s32 d)
{
    (void)b, (void)c, (void)d;
    fade_up(step);
    return 0;
}

static s32 native_set_volume(s32 level, s32 b, s32 c, s32 d)
{
    (void)b, (void)c, (void)d;
    set_music_volume(level);
    return 0;
}

/* silver.exe 0x0046B050 music_pause: fades out, and keeps the stream. */
static s32 native_pause(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    if (!s.paused && stream_status(s.music) == MIXER_PLAYING) {
        fade_out(1);
        s.paused = 1;
    }
    return 0;
}

/* silver.exe 0x0046B0AC music_go_on */
static s32 native_go_on(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    if (s.paused && s.music != NULL) {
        mixer_pause(s.music->voice, 0);
        s.paused = 0;
        s.fading = 0;
        set_music_volume(1);
        fade_up(-1);
    }
    return 0;
}

/* silver.exe 0x0046A6F8 speech_log_status */
static s32 native_speech_log_status(s32 a, s32 b, s32 c, s32 d)
{
    int status = stream_status(s.speech);

    (void)a, (void)b, (void)c, (void)d;
    if (status != s.speech_status) {
        s.speech_status = status;
        slv_log("%s\n", status == MIXER_DONE      ? "SMP_DONE"
                        : status == MIXER_PLAYING ? "SMP_PLAYING"
                        : status == MIXER_STOPPED ? "SMP_STOPPED"
                                                  : "?");
    }
    return 0;
}

/* silver.exe 0x0046A7E8 streams_stop: the timer and the flags stay. */
void stream_stop_all(void)
{
    s.name[0] = '\0';
    close_stream(s.music);
    close_stream(s.next);
    close_stream(s.old);
    close_stream(s.speech);
    s.music = s.next = s.old = s.speech = NULL;
}

static s32 native_stop_all(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    stream_stop_all();
    return 0;
}

void stream_init(void)
{
    stream_shutdown();
    snprintf(s.name, sizeof(s.name), "None");
    s.slow = FADE_SLOW_TICKS;
    s.volume = 1.0f;
    script_set_native(NATIVE_MUSIC_GO_ON, native_go_on);
    script_set_native(NATIVE_MUSIC_DONE, native_music_done);
    script_set_native(NATIVE_MUSIC_FADE_OUT, native_fade_out);
    script_set_native(NATIVE_MUSIC_FADE_UP, native_fade_up);
    script_set_native(NATIVE_SPEECH_LOG_STATUS, native_speech_log_status);
    script_set_native(NATIVE_PLAY_MUSIC, native_play_music);
    script_set_native(NATIVE_MUSIC_PAUSE, native_pause);
    script_set_native(NATIVE_MUSIC_SET_VOLUME, native_set_volume);
    script_set_native(NATIVE_STREAMS_STOP, native_stop_all);
}

void stream_shutdown(void)
{
    int i;

    for (i = 0; i < 4; i++) {
        close_stream(&s.pool[i]);
    }
    memset(&s, 0, sizeof(s));
}

int stream_check(void)
{
    int i, missing = 0, bad = 0, ogg = 0;

    for (i = 0; i < MUSIC_COUNT; i++) {
        struct wave_stream ws;
        char path[64];
        u8 *file;
        size_t size;

        snprintf(path, sizeof(path), MUSIC_PATH, s_music[i].name);
        file = slv_load_file(path, &size);
        if (file == NULL) {
            file = slv_load_sound(path, &size);
            ogg += file != NULL;
        }
        if (file == NULL) {
            printf("%s: missing\n", s_music[i].name);
            missing++;
            continue;
        }
        if (!wave_stream_open(&ws, file, size) || ws.frames == 0) {
            printf("%s: damaged\n", s_music[i].name);
            bad++;
            continue;
        }
        wave_stream_close(&ws);
    }
    printf("%d music tracks, %d missing, %d damaged, %d of them in Ogg Vorbis\n", MUSIC_COUNT, missing,
           bad, ogg);
    return missing == 0 && bad == 0;
}
