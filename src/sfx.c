/*
 * sfx.c - sound effects (sfx.h): sfxdefs.SCT's events, the twelve
 * channels, and the events that wait on the clock.
 *
 * An event entry, 0x18 bytes in the script's data:
 *
 *   +0x00 op: 0 play; > 0 wait that many clock units from the event's
 *         start, then play; < 0 one of the SFX_OP below
 *   +0x04 the sample's name (a string in the script); for SFX_OP_CHOICE
 *         the choices that follow; SFX_OP_JUMP and SFX_OP_ANIM_SYNC the
 *         entries to skip; SFX_OP_PITCH the pitch shift
 *   +0x08 the loaded sample, 0 when it is not loaded
 *   +0x0C volume, 0 .. 255; SFX_OP_CHOICE its pitch shift;
 *         SFX_OP_FADE the ticks before the sound fades out
 *   +0x10 a random pitch, +- that many quarter tones; SFX_OP_FADE
 *         how long the fade is (hundredths of a second)
 *   +0x14 not read
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "clock.h"
#include "mixer.h"
#include "object.h"
#include "options.h"
#include "platform.h"
#include "script.h"
#include "sfx.h"
#include "util.h"
#include "wave.h"

#define SFX_DEFS "sound/sfxdefs.SCT"        /* 0x0057491C: \silver\sound\sfxdefs.sct */
#define SFX_SAMPLE_PATH "sound/%s.wav"      /* 0x00574A54: \SILVER\SOUND\%s.wav */
#define SFX_BLANK "sound/BLANK.wav"         /* 0x00574AC8: in place of a missing one */
#define SFX_SAMPLE_PATH_OGG "sound/%s.ogg"  /* the Steam release's: Ogg Vorbis */

#define SFX_RACES 85                        /* MAX_SOUND_INDEX (0x00412D21) */
#define SFX_GENERAL 0                       /* the list loaded with sfxdefs */
#define SFX_LISTS 32                        /* number_of_script_sevents (0x00412D6D) */
#define SFX_EVENT_TRIES 255                 /* init_sound_event's timeout (0x00410F88) */
#define SFX_EVENTS 64                       /* waiting events (objects in the original) */
#define SFX_HANDLE_CHANNEL 0xFu
#define SFX_HANDLE_SHIFT 4

/* Entries. */
#define ENTRY_SIZE 0x18
#define ENTRY_OP 0x00
#define ENTRY_NAME 0x04
#define ENTRY_COUNT 0x04
#define ENTRY_SAMPLE 0x08
#define ENTRY_VOLUME 0x0C
#define ENTRY_PITCH 0x10

enum sfx_op {
    SFX_OP_PLAY = 0,
    SFX_OP_END = -1,
    SFX_OP_PLACE_LOOP = -2,     /* play for ever, at the place given then */
    SFX_OP_CHOICE = -3,         /* play one of the next +0x04 entries at random */
    SFX_OP_4 = -4,              /* two entries long; no player handles it */
    SFX_OP_FADE = -5,           /* fade the last sound out after a while */
    SFX_OP_JUMP = -6,           /* restart the clock and skip +0x04 entries */
    SFX_OP_ANIM_SYNC = -7,      /* SFX_EVENT_ANIM_SYNC: wait on the character's animation */
    SFX_OP_PITCH = -8           /* shift the next sounds' pitch */
};

/* The volume: the entry's (0 .. 255) times the options' (0x00569DC4, out
 * of 255), halved for Miles (0 .. 127). */
#define SFX_VOLUME_MAX 255
#define SFX_VOLUME_SCALE 255.0f             /* 0x005745F8 */

/* The pitch: 49 rates a quarter tone apart, 22050 Hz in the middle
 * (0x00469EE4, into 0x0058C010). */
#define SFX_PITCH_STEPS 49
#define SFX_PITCH_MIDDLE 24
#define SFX_PITCH_RATE 22050                /* 0x0057D8AC */
#define SFX_PITCH_UP 1.0293022              /* 0x0057D8B4, and the first step */
#define SFX_PITCH_DOWN 0.971531976          /* 0x0057D8BC */

/* Pan from the screen: (x - scroll) / 640 * 64 + 64 (0x004117D4). */
#define SFX_PAN_MAX 127
#define SFX_PAN_MIDDLE 64

/* Fades take hundredths of a second, at 60 updates a second
 * (0x004128E4, 0x0041296C). */
#define SFX_FADE_HUNDREDTHS 100.0
#define SFX_FADE_RATE 60.0
#define SFX_STOP_FADE 60                    /* f89 (0x00412B56) */

/* The object fields an event reads. */
#define MODEL_ANIM 0x40                     /* the animation playing; +8 its data */
#define ANIM_DATA 0x08
#define MODEL_ANIM_START 0x4C               /* floats */
#define MODEL_ANIM_NOW 0x50
#define MODEL_ANIM_LENGTH 0x58

/* The engine functions. */
enum {
    NATIVE_STOP = 89,                       /* 0x00412AD4 */
    NATIVE_PLAY_FOLLOWING = 117,            /* 0x00410DD4 */
    NATIVE_FADE_IN = 127,                   /* 0x004128E4 */
    NATIVE_FADE_OUT = 159,                  /* 0x0041296C */
    NATIVE_PLAY = 162,                      /* 0x00410E74 */
    NATIVE_PLAY_AT = 236,                   /* 0x00436B18 */
    NATIVE_PLAY_OVERRIDE = 149,             /* 0x00411AEC sfx_play_override */
    NATIVE_LOAD_LIST = 189,                 /* 0x00412D10 script_load_sound_event_list */
    NATIVE_SET_RATE = 251,                  /* 0x00412A64 */
    NATIVE_SET_PAN = 281,                   /* 0x004119F8 SetSfxPan */
    NATIVE_SET_PAN_2 = 282,                 /* 0x004119D0: calls SetSfxPan */
    NATIVE_283 = 283,                       /* 0x00410B08: does nothing */
    NATIVE_SET_VOLUME = 284,                /* 0x0041188C SetSfxVolume */
    NATIVE_END = 293                        /* 0x00412514 */
};

/* A channel (0x005D7E70, 0x34 bytes each). */
struct channel {
    u32 follow;             /* +0x00: a place (3 floats) the sound follows */
    float at[3];            /* +0x04: where it plays when it follows none */
    s32 volume;             /* +0x10: 0 .. 255 */
    s32 handle;             /* +0x14 */
    float scale;            /* +0x18: the fade's factor, 0 .. 1 */
    float fade;             /* +0x1C: the factor's change a tick */
    s32 race, event;        /* +0x20, +0x24 */
    u32 name;               /* +0x28 */
    s32 fade_wait;          /* +0x2C: ticks before it fades out, -1 none */
    s32 fade_length;        /* +0x30: hundredths */
};

/* A loaded sample (the resource list at 0x0058C188, load_sound_effect
 * 0x004131EC). */
struct sample {
    char name[64];
    struct wave wave;
    int refs;
};

/* An event waiting on the clock ("Sound Event", an object of the
 * original: 0x00410F3C fills it, 0x00411E9C runs it). */
struct event {
    int used;
    u32 first;              /* +0x64: its first entry */
    u32 current;            /* +0x68 */
    s32 start;              /* +0x6C: the clock when it began */
    s32 object;             /* +0x70 */
    u32 place;              /* +0x74 */
    int played;             /* +0x78: the current entry has played */
    s32 owner;              /* +0x7C: the character whose event it is */
    s32 race, number;       /* +0x80, +0x84 */
};

/* A heap block for the place a sound plays at (ours: made once a game,
 * as the heap is new with each game and each load). */
static u32 s_at;

static struct {
    int loaded;
    struct script defs;
    struct channel channel[SFX_CHANNELS];
    struct sample *sample;
    int sample_count, sample_max;
    int list[SFX_LISTS], list_count;    /* 0x0058C0F0, count 0x0058C17C */
    struct event event[SFX_EVENTS];
    int pitch[SFX_PITCH_STEPS];         /* 0x0058C010 */
    int pitch_shift;                    /* 0x0055CA4C */
    int follow;                         /* 0x0055CA38: f117 */
    int place_once;                     /* 0x0055CA3C: SFX_OP_PLACE_LOOP */
    float volume;                       /* 0x0055CA48 */
    u32 updates;                        /* 0x0055CA50 */
} s;

/* ---- script memory ---------------------------------------------------- */

static s32 word_at(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_s32(p) : 0;
}

static void set_word(u32 address, s32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, (u32)value);
    }
}

static float float_at(u32 address)
{
    u32 bits = (u32)word_at(address);
    float f;

    memcpy(&f, &bits, sizeof(f));
    return f;
}

/* An object the scripts gave: neither 0 nor -1. */
static int is_object(s32 object)
{
    return object != 0 && object != -1;
}

static int is_character(s32 object)
{
    return is_object(object) && ((u32)word_at((u32)object + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER);
}

/* ---- samples ---------------------------------------------------------- */

/* The Steam release has the samples in Ogg Vorbis. */
static int sample_is_ogg(const char *name)
{
    char path[128], found[1024];

    snprintf(path, sizeof(path), SFX_SAMPLE_PATH_OGG, name);
    return platform_find_data_file(path, found, sizeof(found));
}

/* silver.exe 0x004131EC sfx_load_sound_effect, through resource_get (0x00442D5C): the
 * sample's number from 1, loaded once and counted. */
static int sample_get(const char *name)
{
    char path[128];
    struct sample *sm;
    u8 *file;
    size_t size;
    int i;

    for (i = 0; i < s.sample_count; i++) {
        if (s.sample[i].refs > 0 && strcasecmp(s.sample[i].name, name) == 0) {
            s.sample[i].refs++;
            return i + 1;
        }
    }
    for (i = 0; i < s.sample_count && s.sample[i].refs > 0; i++) {
    }
    if (i == s.sample_max) {
        int max = s.sample_max ? 2 * s.sample_max : 64;
        struct sample *grown = slv_alloc((size_t)max * sizeof(*grown));

        if (s.sample != NULL) {
            memcpy(grown, s.sample, (size_t)s.sample_max * sizeof(*grown));
        }
        free(s.sample);
        s.sample = grown;
        s.sample_max = max;
    }
    if (i == s.sample_count) {
        s.sample_count++;
    }
    sm = &s.sample[i];
    memset(sm, 0, sizeof(*sm));
    snprintf(sm->name, sizeof(sm->name), "%s", name);
    snprintf(path, sizeof(path), SFX_SAMPLE_PATH, name);
    file = slv_load_sound(path, &size);
    if (file == NULL) {
        slv_log("load_sound_effect: %s not found\n", path);
        file = slv_load_file(SFX_BLANK, &size);
    }
    if (file == NULL || !wave_decode(file, size, &sm->wave)) {
        slv_log("sound %s: not a sound\n", path);
    }
    free(file);
    sm->refs = 1;
    return i + 1;
}

/* resource_release (0x00442EC8): 1 when it was the last one. */
static int sample_release(int number)
{
    struct sample *sm;

    if (number < 1 || number > s.sample_count || s.sample[number - 1].refs <= 0) {
        return 0;
    }
    sm = &s.sample[number - 1];
    if (--sm->refs > 0) {
        return 0;
    }
    wave_free(&sm->wave);
    return 1;
}

static const struct wave *sample_wave(int number)
{
    if (number < 1 || number > s.sample_count || s.sample[number - 1].refs <= 0) {
        return NULL;
    }
    return &s.sample[number - 1].wave;
}

enum sample_walk { SAMPLES_UNLOAD, SAMPLES_LOAD, SAMPLES_CHECK };

/* The entries of an event that name samples, in the loaders' walk:
 * 0x00412F28 (loading) and 0x00413118 (unloading). SAMPLES_CHECK
 * returns the names whose file is missing. */
static int event_samples(u32 entry, enum sample_walk walk)
{
    int load = walk != SAMPLES_UNLOAD, missing = 0;

    int count = 0, k;

    for (;;) {
        s32 op = word_at(entry + ENTRY_OP);

        if (op == SFX_OP_4) {
            count = 1;
            entry += 2 * ENTRY_SIZE;
        } else if (op == SFX_OP_CHOICE) {
            count = word_at(entry + ENTRY_COUNT);
            entry += ENTRY_SIZE;
        } else if (op == SFX_OP_PITCH && load) {
            /* The count stays as it was (uninitialised the first time in
             * the original); sfxdefs.SCT has no pitch entry. */
            entry += ENTRY_SIZE;
        } else if (op >= 0 || op == SFX_OP_PLACE_LOOP) {
            count = 1;
        } else {
            return missing;
        }
        for (k = 0; k < count; k++, entry += ENTRY_SIZE) {
            const char *name = script_string((u32)word_at(entry + ENTRY_NAME));

            if (walk == SAMPLES_CHECK) {
                char path[128], found[1024];

                snprintf(path, sizeof(path), SFX_SAMPLE_PATH, name != NULL ? name : "");
                if (name == NULL
                    || (!platform_find_data_file(path, found, sizeof(found)) && !sample_is_ogg(name))) {
                    printf("  %s is missing\n", path);
                    missing++;
                }
            } else if (load) {
                set_word(entry + ENTRY_SAMPLE, name != NULL ? sample_get(name) : 0);
            } else if (sample_release(word_at(entry + ENTRY_SAMPLE))) {
                set_word(entry + ENTRY_SAMPLE, 0);
            }
        }
    }
}

/* A race's list of events, from 1; 0 when there is none. */
static u32 event_address(int race, int number)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_SOUND_EVENTS);
    u32 list;

    if (race < 0 || race >= SFX_RACES || number < 1) {
        return 0;
    }
    list = (u32)word_at(table + 4 * (u32)race);
    return list != 0 ? (u32)word_at(list + 4 * (u32)(number - 1)) : 0;
}

/* silver.exe 0x00413044 sfx_load_race and 0x004130B0 sfx_free_race */
static void race_samples(int race, int load)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_SOUND_EVENTS), list, event;
    int i;

    if (race < 0 || race >= SFX_RACES) {
        return;
    }
    list = (u32)word_at(table + 4 * (u32)race);
    for (i = 0; list != 0 && (event = (u32)word_at(list + 4 * (u32)i)) != 0; i++) {
        event_samples(event, load ? SAMPLES_LOAD : SAMPLES_UNLOAD);
    }
}

/* ---- channels --------------------------------------------------------- */

/* The channel of a live handle, or NULL. */
static struct channel *channel_of(s32 handle, int *index)
{
    int ch = (int)((u32)handle & SFX_HANDLE_CHANNEL) - 1;

    if (handle == 0 || ch < 0 || ch >= SFX_CHANNELS || s.channel[ch].handle != handle) {
        return NULL;
    }
    if (index != NULL) {
        *index = ch;
    }
    return &s.channel[ch];
}

static int miles_volume(int volume, float scale)
{
    float v = (float)g_options.sfx_volume / SFX_VOLUME_SCALE;

    v = (float)volume * v * scale;
    return (int)v / 2;
}

/* silver.exe 0x00532C90 (its loop): the options' volume to every sound
 * playing. */
void sfx_options_volume(void)
{
    int ch;

    for (ch = 0; ch < SFX_CHANNELS; ch++) {
        if (mixer_status(ch) == MIXER_PLAYING) {
            mixer_set_volume(ch, miles_volume(s.channel[ch].volume, s.channel[ch].scale));
        }
    }
}

/* silver.exe 0x0041188C sfx_set_volume (SetSfxVolume) */
static void set_volume(s32 handle, int volume)
{
    struct channel *c;
    int ch;

    if (volume > SFX_VOLUME_MAX || volume < 0) {
        slv_log("Volume out of range in SetSfxVolume : %d\n", volume);
    }
    if ((c = channel_of(handle, &ch)) == NULL || mixer_status(ch) == MIXER_DONE) {
        return;
    }
    mixer_set_volume(ch, miles_volume(volume, c->scale));
    c->volume = volume;
}

/* silver.exe 0x004119F8 sfx_set_pan (SetSfxPan) */
static void set_pan(s32 handle, int pan)
{
    int ch;

    if (pan > SFX_PAN_MAX || pan < 0) {
        slv_log("Pan out of range in SetSfxPan : %d\n", pan);
    }
    if (channel_of(handle, &ch) != NULL && mixer_status(ch) != MIXER_DONE) {
        mixer_set_pan(ch, pan);
    }
}

/* silver.exe 0x004117D4 sfx_place_sound: pan from where the place is on the screen. The
 * original projects it through the scene's camera (0x00475CA4,
 * 0x0046B120), not read yet: the sound stays in the middle. */
static void place_sound(s32 handle, const float *at, int volume)
{
    (void)at;
    set_pan(handle, SFX_PAN_MIDDLE);
    set_volume(handle, volume);
}

/* silver.exe 0x00410B24 sfx_pitch_rate: a playback rate for a pitch shift and a random
 * range, in quarter tones. */
static int pitch_rate(int shift, int range)
{
    int middle = shift + SFX_PITCH_MIDDLE;
    int hi = SLV_MIN(middle + range, SFX_PITCH_STEPS - 1);
    int lo = SLV_MAX(middle - range, 0);

    return clock_random_range(s.pitch[lo], s.pitch[hi] + 1);
}

/* silver.exe 0x004113C0 sfx_play_entry: plays an entry on a free channel. `object` -1
 * plays it for ever. Returns the handle, 0 when every channel is busy. */
static s32 play_entry(s32 object, u32 entry, u32 place, s32 number, s32 race)
{
    int ch;

    slv_log("%s played at %u\n", script_string((u32)word_at(entry + ENTRY_NAME)) ? script_string((u32)word_at(entry + ENTRY_NAME)) : "?",
            (unsigned)s.updates);
    for (ch = 0; ch < SFX_CHANNELS; ch++) {
        struct channel *c = &s.channel[ch];
        int range;

        if (mixer_status(ch) != MIXER_DONE) {
            continue;
        }
        memset(c, 0, sizeof(*c));
        c->volume = (int)((float)word_at(entry + ENTRY_VOLUME) * s.volume);
        c->scale = 1.0f;
        c->race = race;
        c->event = number;
        c->name = (u32)word_at(entry + ENTRY_NAME);
        c->handle = (s32)((g_tick_count << SFX_HANDLE_SHIFT) + (u32)ch + 1);
        c->fade_wait = -1;
        if (object == -1) {
            mixer_start(ch, sample_wave(word_at(entry + ENTRY_SAMPLE)), 0);
            if (!s.place_once) {
                c->follow = place;
            } else if (place != 0) {
                c->at[0] = float_at(place);
                c->at[1] = float_at(place + 4);
                c->at[2] = float_at(place + 8);
            }
        } else {
            mixer_start(ch, sample_wave(word_at(entry + ENTRY_SAMPLE)), 1);
            c->follow = s.follow ? place : 0;
        }
        if (place != 0) {
            place_sound(c->handle, c->at, c->volume);
        } else {
            mixer_set_volume(ch, miles_volume(c->volume, c->scale));
        }
        range = word_at(entry + ENTRY_PITCH);
        if (range != 0 || s.pitch_shift != 0) {
            mixer_set_rate(ch, pitch_rate(s.pitch_shift, range));
        }
        return c->handle;
    }
    slv_log("Used all 12 Channels\n");
    return 0;
}

/* silver.exe 0x004128E4 sfx_fade_in and 0x0041296C sfx_fade_out */
static void fade(s32 handle, int hundredths, int out)
{
    struct channel *c;
    int ch;
    double ticks = hundredths / SFX_FADE_HUNDREDTHS * SFX_FADE_RATE;

    if ((c = channel_of(handle, &ch)) == NULL || mixer_status(ch) == MIXER_DONE) {
        return;
    }
    c->scale = out ? 1.0f : 0.0f;
    if (ticks == 0.0) {
        c->fade = out ? -2.0f : 2.0f;   /* 1 / 0: done the next update */
    } else {
        c->fade = (float)((out ? -1.0 : 1.0) / ticks);
    }
}

/* silver.exe 0x00412434 sfx_stop_all */
static void stop_all(void)
{
    int ch;

    for (ch = 0; ch < SFX_CHANNELS; ch++) {
        struct channel *c = &s.channel[ch];

        mixer_end(ch);
        memset(c, 0, sizeof(*c));
        c->scale = 1.0f;
        c->race = 1;
        c->event = -1;
        c->fade_wait = -1;
    }
}

/* ---- events ----------------------------------------------------------- */

static void event_delete(struct event *e)
{
    e->used = 0;
}

static struct event *event_of(s32 owner)
{
    int i;

    for (i = 0; i < SFX_EVENTS; i++) {
        if (s.event[i].used && s.event[i].owner == owner) {
            return &s.event[i];
        }
    }
    return NULL;
}

/* The owner's event is done (the original clears the character's
 * +0x80 part's +8, which points at it; here the event keeps its owner). */
static void event_unlink(struct event *e)
{
    e->owner = 0;
}

/* The rest of the event waits on the clock (0x004111D0). */
static void event_wait(u32 entry, s32 number, s32 object, s32 race, u32 place)
{
    struct event *e = NULL;
    int i;

    for (i = 0; i < SFX_EVENTS && e == NULL; i++) {
        if (!s.event[i].used) {
            e = &s.event[i];
        }
    }
    if (e == NULL) {
        slv_log("sound events: more than %d waiting\n", SFX_EVENTS);
        return;
    }
    memset(e, 0, sizeof(*e));
    e->used = 1;
    e->first = e->current = entry;
    e->start = (s32)g_clock;
    e->object = object;
    e->place = place;
    e->race = race;
    e->number = number;
    if (is_character(object)) {
        struct event *old = event_of(object);

        if (old != NULL) {
            event_delete(old);
        }
        e->owner = object;
    }
}

/* silver.exe 0x00410F3C sfx_init_sound_event: plays an event's entries up to
 * the first that waits. Returns the last handle. */
static s32 event_start(s32 number, s32 object, s32 race, u32 entry, u32 place)
{
    s32 handle = 0;
    int tries = 0, pitch = 0, wait = 0;

    for (;;) {
        s32 op = word_at(entry + ENTRY_OP);

        if (op > 0 || wait) {
            event_wait(entry, number, object, race, place);
            return handle;
        }
        if (++tries == SFX_EVENT_TRIES) {
            slv_log("Timeout in init_sound_event\n");
            return handle;
        }
        switch (op) {
        case SFX_OP_PLAY:
            s.pitch_shift = pitch;
            handle = play_entry(object, entry, place, number, race);
            s.pitch_shift = 0;
            entry += ENTRY_SIZE;
            break;
        case SFX_OP_FADE: {
            struct channel *c = channel_of(handle, NULL);

            if (handle == 0) {
                slv_log("Fade loop sound had zero handle\n");
                return 0;
            }
            if (c != NULL) {
                c->fade_wait = word_at(entry + ENTRY_VOLUME);
                c->fade_length = word_at(entry + ENTRY_PITCH);
            }
            entry += ENTRY_SIZE;
            break;
        }
        case SFX_OP_PLACE_LOOP:
            s.place_once = 1;
            handle = play_entry(-1, entry, place, number, race);
            s.place_once = 0;
            entry += ENTRY_SIZE;
            break;
        case SFX_OP_PITCH:
            pitch = word_at(entry + ENTRY_COUNT);
            entry += ENTRY_SIZE;
            break;
        case SFX_OP_CHOICE: {
            int pick;

            if (word_at(entry + ENTRY_SIZE + ENTRY_OP) != 0) {
                wait = 1;
                break;
            }
            pitch = word_at(entry + ENTRY_VOLUME);
            pick = clock_random_range(0, word_at(entry + ENTRY_COUNT));
            s.pitch_shift = pitch;
            handle = play_entry(object, entry + ENTRY_SIZE * (u32)(1 + pick), place, number, race);
            s.pitch_shift = 0;
            if (is_character(object)) {
                struct event *e = event_of(object);

                if (e != NULL) {
                    event_unlink(e);
                }
            }
            return handle;
        }
        case SFX_OP_END:
            return handle;
        default:
            /* SFX_OP_4, SFX_OP_JUMP, SFX_OP_ANIM_SYNC: nothing, until the
             * timeout. */
            break;
        }
    }
}

/* SFX_OP_ANIM_SYNC: goes on once the character's animation runs. */
static void event_anim_sync(struct event *e)
{
    u32 model, anim;
    float elapsed;

    if (e->object == 0 || e->object == -1
        || !((u32)word_at((u32)e->object + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER)) {
        slv_log("Called an SFX_EVENT_ANIM_SYNC without a character reference.\n");
        event_delete(e);
        return;
    }
    model = (u32)word_at((u32)e->object + OBJECT_MODEL);
    anim = (u32)word_at(model + MODEL_ANIM);
    if (anim == 0 || word_at(anim + ANIM_DATA) == 0) {
        return;
    }
    elapsed = float_at(model + MODEL_ANIM_NOW) - float_at(model + MODEL_ANIM_START);
    if ((int)elapsed >= 0 && elapsed - float_at(model + MODEL_ANIM_LENGTH) < 0.0f) {
        e->current += ENTRY_SIZE * (u32)word_at(e->current + ENTRY_COUNT);
        e->start = (s32)g_clock;
        e->played = 0;
    }
}

/* The clock has passed `start + delay` (fild, compared with the clock;
 * the sum wraps as the original's does). */
static int event_due(s32 start, s32 delay)
{
    return (float)(s32)((u32)start + (u32)delay) < g_clock;
}

/* silver.exe 0x00411E9C sevent_tick */
static void event_tick(struct event *e)
{
    s32 op = word_at(e->current + ENTRY_OP);

    if (!event_due(e->start, op)) {
        e->played = 0;
        return;
    }
    if (e->played) {
        if (op == SFX_OP_ANIM_SYNC) {
            event_anim_sync(e);
        }
        return;
    }
    if (op == SFX_OP_CHOICE) {
        if (event_due(e->start, word_at(e->first + ENTRY_SIZE + ENTRY_OP))) {
            int pick = clock_random_range(0, word_at(e->first + ENTRY_COUNT)) + 1;

            play_entry(e->object, e->first + ENTRY_SIZE * (u32)pick, e->place, e->number, e->race);
            event_unlink(e);
            event_delete(e);
        }
        return;
    }
    e->played = 1;
    if (op != SFX_OP_JUMP) {
        play_entry(e->object, e->current, e->place, e->number, e->race);
    }
    e->current += ENTRY_SIZE;
    switch (word_at(e->current + ENTRY_OP)) {
    case SFX_OP_JUMP:
        e->start = (s32)g_clock;
        e->current += ENTRY_SIZE * (u32)word_at(e->current + ENTRY_COUNT);
        break;
    case SFX_OP_FADE:
        e->start = (s32)0x80000000u;    /* never due again */
        break;
    case SFX_OP_END:
        event_unlink(e);
        event_delete(e);
        break;
    case SFX_OP_ANIM_SYNC:
        event_anim_sync(e);
        break;
    default:
        break;
    }
}

void sfx_events_tick(void)
{
    int i;

    for (i = 0; s.loaded && i < SFX_EVENTS; i++) {
        if (s.event[i].used) {
            event_tick(&s.event[i]);
        }
    }
}

/* ---- the engine functions -------------------------------------------- */

/* silver.exe 0x00410E74 sfx_play (NATIVE_PLAY): event `number` of `race`'s list; `object` 0
 * none, -1 for ever; `place` 3 floats or 0. Returns the handle. */
static s32 native_play(s32 number, s32 object, s32 race, s32 place)
{
    u32 entry = event_address(race, number);
    s32 op;

    if (!s.loaded || entry == 0) {
        return 0;
    }
    op = word_at(entry + ENTRY_OP);
    if (op >= 0 && word_at(entry + ENTRY_SAMPLE) == 0) {
        slv_log("EventNdx = %d, RaceType = %d\n", (int)number, (int)race);
        return 0;
    }
    return event_start(number, object, race, entry, (u32)place);
}

/* silver.exe 0x00411AEC sfx_play_override: f149(character, number,
 * not read), event `number` at the character's place
 * (0x00411C30): from the character's own table (+0xDC, an entry a
 * number, its race part +0x80's +0x0C's +0x04) when it has one there,
 * else the engine's list. Ours has no such tables yet. The original
 * stops the game for a number past 251. */
static s32 native_play_override(s32 character, s32 number, s32 c, s32 d)
{
    u32 model;

    (void)c;
    (void)d;
    if (character == 0 || word_at((u32)character) != OBJECT_MAGIC) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", (int)NATIVE_PLAY_OVERRIDE);
        return 0;
    }
    model = (u32)word_at((u32)character + OBJECT_MODEL);
    return native_play(number, character, 0, model != 0 ? (s32)(model + MODEL_POSITION) : 0);
}

/* silver.exe 0x00436B18: f236(number, object, race, &x y z or 0),
 * engine function 162 with the place in whole numbers. The original
 * passes floats on its stack; ours keeps them in one vector of the
 * script heap, as a sound may follow its place. */
static s32 native_play_at(s32 number, s32 object, s32 race, s32 point)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    u8 *at;
    int i;

    if (p == NULL) {
        return native_play(number, object, race, 0);
    }
    if (s_at == 0) {
        s_at = script_heap_new(12);
    }
    if ((at = script_memory(s_at, 12)) == NULL) {
        return native_play(number, object, race, 0);
    }
    for (i = 0; i < 3; i++) {
        wr_f32(at + 4 * i, (float)rd_s32(p + 4 * i));
    }
    return native_play(number, object, race, (s32)s_at);
}

s32 sfx_play(int number)
{
    return native_play(number, 0, 0, 0);
}

s32 sfx_play_race(int number, s32 object, int race)
{
    return native_play(number, object, race, 0);
}

void sfx_race(int race, int load)
{
    race_samples(race, load);
}

void sfx_set_volume(s32 handle, int volume)
{
    set_volume(handle, volume);
}

/* silver.exe 0x00410DD4 sfx_play_following: the same, the sound following `place`. */
static s32 native_play_following(s32 number, s32 object, s32 race, s32 place)
{
    s32 handle;

    s.follow = 1;
    handle = native_play(number, object, race, place);
    s.follow = 0;
    return handle;
}

/* silver.exe 0x00412D10 sfx_load_sound_event_list */
static s32 native_load_list(s32 race, s32 b, s32 c, s32 d)
{
    (void)b, (void)c, (void)d;
    if (race >= SFX_RACES) {
        slv_log("Ensure Failed. (sound_index < MAX_SOUND_INDEX)\n");
    }
    if (s.list_count == SFX_LISTS) {
        slv_log("'number_of_script_sevents' Too Big in 'script_load_sound_event_list'\n");
        return 0;
    }
    race_samples(race, 1);
    s.list[s.list_count++] = race;
    return 0;
}

static s32 native_set_volume(s32 handle, s32 volume, s32 c, s32 d)
{
    (void)c, (void)d;
    set_volume(handle, volume);
    return 0;
}

static s32 native_set_pan(s32 handle, s32 pan, s32 c, s32 d)
{
    (void)c, (void)d;
    set_pan(handle, pan);
    return 0;
}

static s32 native_nothing(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    return 0;
}

static s32 native_fade_in(s32 handle, s32 hundredths, s32 c, s32 d)
{
    (void)c, (void)d;
    fade(handle, hundredths, 0);
    return 0;
}

static s32 native_fade_out(s32 handle, s32 hundredths, s32 c, s32 d)
{
    (void)c, (void)d;
    fade(handle, hundredths, 1);
    return 0;
}

/* silver.exe 0x00412A64 sfx_set_rate */
static s32 native_set_rate(s32 handle, s32 rate, s32 c, s32 d)
{
    int ch;

    (void)c, (void)d;
    if (channel_of(handle, &ch) != NULL && mixer_status(ch) != MIXER_DONE) {
        mixer_set_rate(ch, rate);
    }
    return 0;
}

/* silver.exe 0x00412AD4 sfx_stop: at once when variable 86 is 1, else a short fade. */
static s32 native_stop(s32 handle, s32 b, s32 c, s32 d)
{
    int ch;

    (void)b, (void)c, (void)d;
    if (channel_of(handle, &ch) == NULL) {
        return 0;
    }
    if (mixer_status(ch) == MIXER_PLAYING && script_variable(SCRIPT_VAR_SOUND_STOP_NOW) == 1) {
        mixer_end(ch);
    } else {
        fade(handle, SFX_STOP_FADE, 1);
    }
    return 0;
}

/* silver.exe 0x00412514 sfx_end */
static s32 native_end(s32 handle, s32 b, s32 c, s32 d)
{
    struct channel *ch_state;
    int ch;

    (void)b, (void)c, (void)d;
    if ((ch_state = channel_of(handle, &ch)) != NULL) {
        mixer_end(ch);
        ch_state->follow = 0;
    }
    return 0;
}

/* ---- the game --------------------------------------------------------- */

/* 0x00469EE4: the pitch table. */
static void make_pitch_table(void)
{
    double up = SFX_PITCH_UP, down = SFX_PITCH_DOWN;
    int i;

    s.pitch[SFX_PITCH_MIDDLE] = SFX_PITCH_RATE;
    for (i = 0; i < SFX_PITCH_MIDDLE; i++) {
        s.pitch[SFX_PITCH_MIDDLE + 1 + i] = (int)(up * SFX_PITCH_RATE);
        up *= SFX_PITCH_UP;
        s.pitch[SFX_PITCH_MIDDLE - 1 - i] = (int)(down * SFX_PITCH_RATE);
        down *= SFX_PITCH_DOWN;
    }
}

/* silver.exe 0x00412C90 sfx_load_defs */
int sfx_load_defs(void)
{
    sfx_shutdown();
    s_at = 0;
    make_pitch_table();
    s.volume = 1.0f;
    stop_all();
    if (!script_load(&s.defs, SFX_DEFS) || !script_run(&s.defs, 0)) {
        script_free(&s.defs);
        return 0;
    }
    s.loaded = 1;
    race_samples(SFX_GENERAL, 1);

    script_set_native(NATIVE_STOP, native_stop);
    script_set_native(NATIVE_PLAY_FOLLOWING, native_play_following);
    script_set_native(NATIVE_FADE_IN, native_fade_in);
    script_set_native(NATIVE_FADE_OUT, native_fade_out);
    script_set_native(NATIVE_PLAY, native_play);
    script_set_native(NATIVE_PLAY_AT, native_play_at);
    script_set_native(NATIVE_PLAY_OVERRIDE, native_play_override);
    script_set_native(NATIVE_LOAD_LIST, native_load_list);
    script_set_native(NATIVE_SET_RATE, native_set_rate);
    script_set_native(NATIVE_SET_PAN, native_set_pan);
    script_set_native(NATIVE_SET_PAN_2, native_set_pan);
    script_set_native(NATIVE_283, native_nothing);
    script_set_native(NATIVE_SET_VOLUME, native_set_volume);
    script_set_native(NATIVE_END, native_end);
    return 1;
}

/* silver.exe 0x00412578 sfx_update */
void sfx_update(int ticks)
{
    int ch;

    s.updates++;
    for (ch = 0; s.loaded && ch < SFX_CHANNELS; ch++) {
        struct channel *c = &s.channel[ch];

        if (c->fade_wait > 0) {
            c->fade_wait -= ticks;
            if (c->fade_wait <= 0) {
                c->fade_wait = -1;
                fade(c->handle, c->fade_length, 1);
            }
        }
        if (c->fade != 0.0f) {
            c->scale += (float)ticks * c->fade;
            if (c->scale > 1.0f) {
                c->scale = 1.0f;
                c->fade = 0.0f;
            }
            if (c->scale < 0.0f) {
                mixer_end(ch);
                c->follow = 0;
                c->scale = 0.0f;
                c->fade = 0.0f;
                return;     /* the original leaves the other channels for the next frame */
            }
        }
        if (c->follow != 0) {
            if (mixer_status(ch) != MIXER_DONE) {
                c->at[0] = float_at(c->follow);
                c->at[1] = float_at(c->follow + 4);
                c->at[2] = float_at(c->follow + 8);
                place_sound(c->handle, c->at, c->volume);
            } else {
                c->follow = 0;
            }
        } else if (mixer_status(ch) != MIXER_DONE) {
            if (c->at[0] + c->at[1] + c->at[2] == 0.0f) {
                set_volume(c->handle, c->volume);
            } else {
                place_sound(c->handle, c->at, c->volume);
            }
        }
    }
}

void sfx_leave_scene(void)
{
    int i;

    if (!s.loaded) {
        return;
    }
    stop_all();
    memset(s.event, 0, sizeof(s.event));
    /* 0x00412DB0 */
    for (i = 0; i < s.list_count; i++) {
        race_samples(s.list[i], 0);
    }
    s.list_count = 0;
}

void sfx_shutdown(void)
{
    int i;

    stop_all();
    for (i = 0; i < s.sample_count; i++) {
        if (s.sample[i].refs > 0) {
            wave_free(&s.sample[i].wave);
        }
    }
    free(s.sample);
    if (s.loaded) {
        script_free(&s.defs);
    }
    memset(&s, 0, sizeof(s));
}

/* ---- the check -------------------------------------------------------- */

struct check {
    char folder[512];
    int files, bad, frames_zero, ogg;
};

static void check_file(const char *path, struct check *k)
{
    size_t size;
    u8 *file = slv_load_file(path, &size);
    struct wave w;

    k->files++;
    if (file == NULL || !wave_decode(file, size, &w)) {
        printf("  %s: damaged\n", path);
        k->bad++;
    } else {
        if (w.frames == 0) {
            k->frames_zero++;
        }
        wave_free(&w);
    }
    free(file);
}

static void check_dir_entry(const char *entry, int is_dir, void *user)
{
    struct check *k = user;
    char path[1024];
    size_t n = strlen(entry);

    snprintf(path, sizeof(path), "%s/%s", k->folder, entry);
    if (is_dir) {
        char saved[512];

        snprintf(saved, sizeof(saved), "%s", k->folder);
        snprintf(k->folder, sizeof(k->folder), "%s", path);
        platform_list_data_dir(path, check_dir_entry, k);
        snprintf(k->folder, sizeof(k->folder), "%s", saved);
    } else if (n > 4 && strcasecmp(entry + n - 4, ".wav") == 0) {
        check_file(path, k);
    } else if (n > 4 && strcasecmp(entry + n - 4, ".ogg") == 0) {
        k->ogg++;
        check_file(path, k);
    }
}

int sfx_check(void)
{
    struct check k;
    int race, events = 0, missing = 0, failed;

    memset(&k, 0, sizeof(k));
    snprintf(k.folder, sizeof(k.folder), "sound");
    platform_list_data_dir("sound", check_dir_entry, &k);
    snprintf(k.folder, sizeof(k.folder), "levels");
    platform_list_data_dir("levels", check_dir_entry, &k);

    if (!sfx_load_defs()) {
        printf("%s: does not load\n", SFX_DEFS);
        return 1;
    }
    for (race = 0; race < SFX_RACES; race++) {
        u32 event;
        int n;

        for (n = 1; (event = event_address(race, n)) != 0; n++) {
            events++;
            missing += event_samples(event, SAMPLES_CHECK);
        }
    }
    sfx_shutdown();
    failed = k.bad > 0 || missing > 0;
    printf("%d sounds, %d damaged, %d empty, %d of them in Ogg Vorbis; %d sound events,"
           " %d samples missing\n", k.files, k.bad, k.frames_zero, k.ogg, events, missing);
    return failed;
}
