/*
 * charanim.c - the animations the scripts give the characters
 * (charanim.h).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "charanim.h"
#include "clock.h"
#include "object.h"
#include "script.h"

#define NATIVE_ANIM_LOAD 183        /* 0x004BC654 */
#define NATIVE_ANIM_PLAY 300        /* 0x0043794C */
#define NATIVE_ANIM_CHANGED 92      /* 0x0043112C */
#define ANIM_DIR "chars/ANIMS/"     /* "SILVER\CHARS\" "ANIMS" "\" (0x005830D0) */
#define ANIM_SUFFIX ".ANM"          /* 0x005830EC */
#define NAME_SIZE 40                /* ours: "<character>/<name>" for a character's own */
#define PATH_SIZE 64


struct loaded {
    char name[NAME_SIZE];
    struct anim anim;
};

struct playing {
    int handle;                     /* 0: none */
    float base;                     /* the clock at frame 0 (anim player +0x24) */
    int asked;                      /* the animation function 92 saw first (model +0x80), 0 none */
    int held;                       /* the one that ended last: the model keeps its last pose */
};

static struct loaded s_loaded[CHARANIM_SCENE_MAX];
static int s_loaded_count;
static struct playing s_playing[OBJECT_VIEW_MAX];
static float s_rate[OBJECT_VIEW_MAX];   /* the model's +0x5C; 0 as 1 */

/* Loads a path once, by its key: its handle, 0 when it cannot. */
static int load(const char *key, const char *path)
{
    struct loaded *l;
    int i;

    for (i = 0; i < s_loaded_count; i++) {
        if (strcasecmp(s_loaded[i].name, key) == 0) {
            return i + 1;
        }
    }
    if (s_loaded_count == CHARANIM_SCENE_MAX) {
        slv_log("Max Script Anims Loaded.\n");
        return 0;
    }
    l = &s_loaded[s_loaded_count];
    if (anim_load(&l->anim, path) != ANIM_OK) {
        slv_log("charanim: cannot load %s\n", path);
        return 0;
    }
    snprintf(l->name, sizeof(l->name), "%s", key);
    s_loaded_count++;
    return s_loaded_count;
}

/* silver.exe 0x004BC654 native_anim_load. The original loads the file
 * as a resource each time; here a name already loaded is answered
 * again. */
int charanim_load(const char *name)
{
    char path[PATH_SIZE];

    if (name == NULL) {
        slv_log("charanim: name_p != NULL\n");
        return 0;
    }
    snprintf(path, sizeof(path), ANIM_DIR "%s" ANIM_SUFFIX, name);
    return load(name, path);
}

/* silver.exe 0x0046DDE4's path: "SILVER\CHARS\" (0x00563680), the
 * character, "\" (0x0057DB7C), the name, ".ANM" (0x0057DB74). */
int charanim_load_own(const char *character, const char *name)
{
    char path[PATH_SIZE], key[NAME_SIZE];

    if (character == NULL || name == NULL) {
        return 0;
    }
    snprintf(path, sizeof(path), "chars/%s/%s" ANIM_SUFFIX, character, name);
    snprintf(key, sizeof(key), "%s/%s", character, name);
    return load(key, path);
}

const struct anim *charanim_get(int handle)
{
    return handle > 0 && handle <= s_loaded_count ? &s_loaded[handle - 1].anim : NULL;
}

float charanim_rate(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX && s_rate[object] > 0 ? s_rate[object] : 1.0f;
}

void charanim_set_rate(int object, float rate)
{
    float was = charanim_rate(object);

    if (object >= 0 && object < OBJECT_VIEW_MAX && rate > 0) {
        s_playing[object].base = g_clock - (g_clock - s_playing[object].base) * was / rate;     /* the same frame */
        s_rate[object] = rate;
    }
}

/* silver.exe 0x00473188 anim_start: frame `frame` now. */
void charanim_play(int object, int handle, int frame)
{
    if (object < 0 || object >= OBJECT_VIEW_MAX || charanim_get(handle) == NULL) {
        return;
    }
    s_playing[object].handle = handle;
    s_playing[object].held = 0;
    s_playing[object].base = g_clock - (float)frame / charanim_rate(object);
}

static int loops(const struct anim *a)
{
    return a->flags != 0;
}

/* The frame: clock units since frame 0 times the speed, looped
 * (0x00473304 anim_restart) when the animation loops, else held at its
 * last frame until charanim_tick ends it. */
int charanim_playing(int object, const struct anim **anim, float *frame)
{
    const struct anim *a;
    float f;

    if (object < 0 || object >= OBJECT_VIEW_MAX || (a = charanim_get(s_playing[object].handle)) == NULL
        || a->frames <= 0) {
        return 0;
    }
    f = (g_clock - s_playing[object].base) * charanim_rate(object);
    if (loops(a)) {
        f -= (float)a->frames * (float)(int)(f / (float)a->frames);
    } else if (f > (float)(a->frames - 1)) {
        f = (float)(a->frames - 1);
    }
    *anim = a;
    *frame = f < 0 ? 0 : f;
    return 1;
}

/* silver.exe 0x00472E10 .. 0x00472FB5 (the player's step): an
 * animation that does not loop (flags +0x08 0) ends when its frame
 * reaches its last; the player then has none (+0x18 = 0). */
void charanim_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        const struct anim *a = charanim_get(s_playing[i].handle);

        if (a != NULL && !loops(a)
            && (g_clock - s_playing[i].base) * charanim_rate(i) >= (float)(a->frames - 1)) {
            s_playing[i].held = s_playing[i].handle;
            s_playing[i].handle = 0;
        }
    }
}

int charanim_held(int object, const struct anim **anim, float *frame)
{
    const struct anim *a;

    if (object < 0 || object >= OBJECT_VIEW_MAX || (a = charanim_get(s_playing[object].held)) == NULL
        || a->frames <= 0) {
        return 0;
    }
    *anim = a;
    *frame = (float)(a->frames - 1);
    return 1;
}

/* Whether the animation playing has reached its end at least once (the
 * model's +0x2C, 0x00472FA3 .. 0x00473045; restarting clears it). */
int charanim_ended(int object)
{
    const struct anim *a;

    if (object < 0 || object >= OBJECT_VIEW_MAX || (a = charanim_get(s_playing[object].handle)) == NULL) {
        return 1;
    }
    return (g_clock - s_playing[object].base) * charanim_rate(object) >= (float)(a->frames - 1);
}

int charanim_handle(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX ? s_playing[object].handle : 0;
}

void charanim_forget(int object)
{
    if (object >= 0 && object < OBJECT_VIEW_MAX) {
        s_playing[object].handle = 0;
        s_playing[object].held = 0;
    }
}

void charanim_free(int object)
{
    if (object >= 0 && object < OBJECT_VIEW_MAX) {
        memset(&s_playing[object], 0, sizeof(s_playing[object]));
    }
}

void charanim_leave_scene(void)
{
    int i;

    for (i = 0; i < s_loaded_count; i++) {
        anim_free(&s_loaded[i].anim);
    }
    s_loaded_count = 0;
    memset(s_playing, 0, sizeof(s_playing));
    memset(s_rate, 0, sizeof(s_rate));
}

static s32 native_anim_load(s32 name, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    return charanim_load(script_string((u32)name));
}

/* silver.exe 0x0043794C: f300(object, animation, frame). Not done: the
 * original first ends what the character was doing (0x004E40F8,
 * 0x00448658) and lets a character with flag +0x1B bit 0x10 change only
 * through 0x004DC950. */
static s32 native_anim_play(s32 object, s32 handle, s32 frame, s32 d)
{
    (void)d;
    if (object == 0) {
        slv_log("Accessing NULL Object (f300)\n");
        return 0;
    }
    if (handle == 0) {
        slv_log("f300: no animation\n");
        return 0;
    }
    charanim_play(object_index((u32)object), (int)handle, (int)frame);
    if (object_index((u32)object) >= 0 && object_index((u32)object) < OBJECT_VIEW_MAX) {
        /* 0x00437B3B: the model's +0x80 takes the one now playing. */
        s_playing[object_index((u32)object)].asked = s_playing[object_index((u32)object)].handle;
    }
    return 0;
}

/* Engine function 92 (silver.exe 0x0043112C, in dialog.c): f92(object)
 * remembers the animation playing the first time it is asked (the
 * model's +0x80 from +0x40), and answers whether the one playing now
 * is another: an animation that does not loop has ended. Engine
 * function 300 remembers the one it starts (0x00437B3B). Nothing in the
 * original forgets what it remembered but a new object. */
static s32 native_anim_changed(s32 object, s32 b, s32 c, s32 d)
{
    struct playing *p;
    int index = object_index((u32)object);

    (void)b;
    (void)c;
    (void)d;
    if (object == 0 || index < 0 || index >= OBJECT_VIEW_MAX) {
        slv_log("Accessing NULL Object (f92)\n");
        return 0;
    }
    p = &s_playing[index];
    if (p->asked == 0) {
        p->asked = p->handle;
        return 0;
    }
    return p->asked != p->handle;
}

void charanim_init_natives(void)
{
    script_set_native(NATIVE_ANIM_CHANGED, native_anim_changed);
    script_set_native(NATIVE_ANIM_LOAD, native_anim_load);
    script_set_native(NATIVE_ANIM_PLAY, native_anim_play);
}

/* A turning animation (mgk180a, rchp90c) turns bone 1, not the root,
 * about its own up axis; its end is a quarter or a half turn. */
#define TURN_BONE 1
#define TURN_QUARTER 90.0f
#define TURN_LEAST 60.0f                /* ours: less is a sway */
#define TURN_DEGREES 57.29577951308232f

float charanim_turn(int handle)
{
    const struct anim *a = charanim_get(handle);
    struct anim_bone b[TURN_BONE + 1];
    float yaw;

    if (a == NULL || a->frames < 2 || loops(a)) {
        return 0;
    }
    anim_pose(a, (float)(a->frames - 1), b, TURN_BONE + 1);
    if (!b[TURN_BONE].has_rotation) {
        return 0;
    }
    yaw = 2.0f * atan2f(b[TURN_BONE].rotation[2], b[TURN_BONE].rotation[3]) * TURN_DEGREES;
    yaw -= 360.0f * floorf(yaw / 360.0f + 0.5f);
    if (fabsf(yaw) < TURN_LEAST) {
        return 0;
    }
    return (fabsf(yaw) > 1.5f * TURN_QUARTER ? 2.0f : 1.0f) * (yaw < 0 ? -TURN_QUARTER : TURN_QUARTER);
}
