/*
 * sceneanim.c - a scene's animations (sceneanim.h).
 *
 * The original decodes each frame with SmackToBuffer straight into the
 * background picture at the video's place. Here the decoder's own frame
 * starts as a copy of that part of the picture (so blocks a frame leaves
 * alone keep the picture, as they would) and is copied back after each
 * frame.
 */

#include <stdio.h>
#include <string.h>

#include "background.h"
#include "sceneanim.h"
#include "script.h"
#include "smacker.h"

#define END_HOLD_TICKS 2    /* the last frame stays until the count passes 2 */

/* What the scripts see of an animation: the object f160 returns, whose
 * +0x64 is the Smacker record with the flags at +8 (the Oracle's script
 * starts and stops its loops there, field kind 11). Ours keeps the
 * record right after the object. */
#define ANIM_OBJECT_RECORD 0x64
#define ANIM_RECORD_FLAGS 0x08
#define ANIM_OBJECT_SIZE 0x68       /* ours: the object up to its record */
#define ANIM_RECORD_SIZE 0x0C       /* ours: as far as the flags */

struct anim {
    int used;
    struct smacker smk;
    int x, y;
    u32 object;             /* the script address f160 returned */
    u32 control;            /* script address of the control block, or 0 */
    int current;            /* the frame shown */
    int last;               /* the last frame */
    int shown;              /* +0x20: a frame was drawn */
    int end_ticks;          /* +0x1C */
    int clock;              /* ms since the frame was shown */
};

static struct anim s_anims[SCENEANIM_MAX];
static char s_level[64], s_scene[64];
static struct background *s_bg;

/* Copies between the picture and the decoder's frame. */
static void copy_rect(struct anim *a, int to_picture)
{
    int row;

    for (row = 0; row < a->smk.height; row++) {
        int y = a->y + row, x0 = a->x, x1 = a->x + a->smk.width;
        u8 *picture, *frame;

        if (y < 0 || y >= s_bg->height) {
            continue;
        }
        x0 = x0 < 0 ? 0 : x0;
        x1 = x1 > s_bg->width ? s_bg->width : x1;
        if (x0 >= x1) {
            continue;
        }
        picture = s_bg->pixels + (size_t)y * (size_t)s_bg->width + x0;
        frame = a->smk.pixels + (size_t)row * (size_t)a->smk.width + (x0 - a->x);
        if (to_picture) {
            memcpy(picture, frame, (size_t)(x1 - x0));
        } else {
            memcpy(frame, picture, (size_t)(x1 - x0));
        }
    }
}

/* Decodes the next frame; 0 when the data is bad. */
static int advance(struct anim *a)
{
    int f = a->smk.frame;

    if (!smacker_next(&a->smk)) {
        return 0;
    }
    a->current = f == a->smk.frame_count ? 0 : f;
    return 1;
}

static u8 *control(const struct anim *a)
{
    return a->control != 0 ? script_memory(a->control, 8) : NULL;
}

static u32 flags_of(const struct anim *a)
{
    const u8 *p = script_memory(a->object + ANIM_OBJECT_SIZE + ANIM_RECORD_FLAGS, 4);

    return p != NULL ? rd_u32(p) : 0;
}

/* The object's end (silver.exe 0x005125C8): the control block reads -1. */
static void destroy(struct anim *a)
{
    u8 *c = control(a);

    if (c != NULL) {
        wr_u32(c, 0xFFFFFFFFu);
    }
    script_heap_free(a->object);
    smacker_close(&a->smk);
    memset(a, 0, sizeof(*a));
}

/* Shows the frame, and moves on when its time is up. */
static void play(struct anim *a, int ms)
{
    copy_rect(a, 1);
    a->shown = 1;
    a->clock += ms;
    if (a->clock >= a->smk.frame_ms) {
        a->clock = 0;
        if (!advance(a)) {
            destroy(a);
        }
    }
}

/* silver.exe 0x00512670 */
static void tick_one(struct anim *a, int ms)
{
    u8 *c = control(a);
    u32 flags = flags_of(a);

    if (flags & SCENEANIM_HIDDEN) {
        return;
    }
    if (c != NULL) {
        wr_u32(c + 4, (u32)a->smk.frame);   /* the Smacker record's +0x374: the next frame */
        if (rd_u32(c) == 0) {
            if (!a->shown && !(flags & SCENEANIM_NO_FIRST)) {
                copy_rect(a, 1);
                a->shown = 1;
            }
            return;
        }
    }
    if ((flags & SCENEANIM_LOOP) || a->current != a->last) {
        play(a, ms);
        return;
    }
    copy_rect(a, 1);
    a->shown = 1;
    if (++a->end_ticks > END_HOLD_TICKS) {
        destroy(a);
    }
}

void sceneanim_tick(int ms)
{
    int i;

    for (i = 0; i < SCENEANIM_MAX; i++) {
        if (s_anims[i].used) {
            tick_one(&s_anims[i], ms);
        }
    }
}

void sceneanim_end(void)
{
    int i;

    for (i = 0; i < SCENEANIM_MAX; i++) {
        if (s_anims[i].used) {
            smacker_close(&s_anims[i].smk);
            script_heap_free(s_anims[i].object);
            memset(&s_anims[i], 0, sizeof(s_anims[i]));
        }
    }
    s_bg = NULL;
}

/* SCRIPT_NATIVE_SCENE_ANIM. Returns the animation's object.
 * silver.exe 0x00512240, 0x0051233C */
static s32 native_scene_anim(s32 name_address, s32 flags, s32 preload, s32 control_address)
{
    const char *name = script_string((u32)name_address);
    char path[256];
    struct anim *a = NULL;
    int i;

    (void)preload;  /* how the original opens the file: no effect here */
    if (name == NULL || s_bg == NULL) {
        return 0;
    }
    for (i = 0; i < SCENEANIM_MAX && a == NULL; i++) {
        if (!s_anims[i].used) {
            a = &s_anims[i];
        }
    }
    if (a == NULL) {
        slv_log("scene animation %s: too many\n", name);
        return 0;
    }
    snprintf(path, sizeof(path), "levels/%s/%s/%s.smk", s_level, s_scene, name);
    if (!smacker_open(&a->smk, path)) {
        /* The original stops here ("Unable To Load Smacker"). */
        slv_log("scene animation %s: cannot open\n", path);
        memset(a, 0, sizeof(*a));
        return 0;
    }
    a->object = script_heap_new(ANIM_OBJECT_SIZE + ANIM_RECORD_SIZE);
    if (a->object == 0) {
        slv_log("scene animation %s: no memory\n", name);
        smacker_close(&a->smk);
        memset(a, 0, sizeof(*a));
        return 0;
    }
    wr_u32(script_memory(a->object + ANIM_OBJECT_RECORD, 4), a->object + ANIM_OBJECT_SIZE);
    wr_u32(script_memory(a->object + ANIM_OBJECT_SIZE + ANIM_RECORD_FLAGS, 4), (u32)flags);
    a->used = 1;
    a->x = script_variable(SCRIPT_VAR_PLACE_X);
    a->y = script_variable(SCRIPT_VAR_PLACE_Y);
    a->control = (u32)control_address;
    a->last = a->smk.frame_count - 1;
    copy_rect(a, 0);
    if (!advance(a)) {
        slv_log("scene animation %s: damaged\n", path);
        smacker_close(&a->smk);
        script_heap_free(a->object);
        memset(a, 0, sizeof(*a));
        return 0;
    }
    copy_rect(a, 1);    /* SmackToBuffer at the start shows frame 0 */
    return (s32)a->object;
}

void sceneanim_begin(const char *level, const char *scene, struct background *bg)
{
    sceneanim_end();
    snprintf(s_level, sizeof(s_level), "%s", level);
    snprintf(s_scene, sizeof(s_scene), "%s", scene);
    s_bg = bg;
    script_set_native(SCRIPT_NATIVE_SCENE_ANIM, native_scene_anim);
}
