/*
 * glow.c - the glow round a character (glow.h).
 */

#include <math.h>
#include <string.h>

#include "actors.h"
#include "banks.h"
#include "blend.h"
#include "clock.h"
#include "control.h"
#include "glow.h"
#include "object.h"
#include "psys.h"
#include "script.h"
#include "sprite.h"

#define GLOWS_MAX 16                    /* ours: at once */
#define SPRITES 11                      /* 0x004E8F48 */
#define KINDS 6
#define FULL_TURN 92160
#define ANGLE (6.2831853f / FULL_TURN)
#define SWELL_STEP 1280                 /* 0x004E9628 */
#define SWELL 15.0f                     /* 0x005845A0 */
#define SHRINK (-2)                     /* 0x004E9607 */
#define NEAR_DEPTH 1.0f
#define SOUND_GLOW 0xF4                 /* 0x004E8F5C */
#define SOUND_GLOW_ENDS 0xF5            /* 0x004E95FA */
#define NATIVE_SFX_PLAY 162             /* 0x00410E74 sfx_play */

/* 0x004E8F87: the sprite, how large it gets and by how much a tick, and
 * its table. */
static const struct {
    int bank, anim, size, grows, table, moved;
    int at_random;                      /* each from a frame of its own */
} KIND[KINDS] = {
    { 48, 8, 100, 2, 0, 0, 0 }, { 48, 3, 120, 5, 0, 0, 0 }, { 18, 7, 100, 5, BLEND_ALPHA, 64, 1 },
    { 48, 13, 100, 5, 3, 0, 0 }, { 48, 11, 100, 5, 0, 0, 0 }, { 32, 1, 100, 25, BLEND_ALPHA, 64, 0 }
};
#define FRAMES_AT_RANDOM 8              /* 0x004E92A0 */

/* The bones they are on, and where each is in its swelling at first. */
static const int BONES[SPRITES] = { 31, 34, 30, 33, 16, 20, 17, 21, 19, 23, 4 };
static const int PHASES[SPRITES] = { 30720, 30720, 23040, 23040, 15360, 15360, 7680, 7680, 0, 0, 84480 };

static struct glow {
    u32 address;                        /* 0: free */
    int index, kind;
    int left;                           /* +0x68 */
    int size, step;                     /* +0x70, +0x78 */
    int phase[SPRITES];                 /* +0xA8 */
    int first[SPRITES];
    u32 started;
} s_glows[GLOWS_MAX];

static void sound(int index, int number)
{
    const u8 *model = script_memory(object_address(index) + OBJECT_MODEL, 4);

    if (model != NULL && rd_u32(model) != 0) {
        script_call(NATIVE_SFX_PLAY, number, 0, 0, (s32)(rd_u32(model) + MODEL_POSITION));
    }
}

/* silver.exe 0x004E8D30 */
void glow_start(int index, int ticks, int kind)
{
    struct glow *g;
    int i;

    if (kind < 0 || kind >= KINDS || object_address(index) == 0) {
        return;
    }
    for (i = 0; i < GLOWS_MAX && s_glows[i].address != 0; i++) {
    }
    if (i == GLOWS_MAX) {
        return;
    }
    g = &s_glows[i];
    memset(g, 0, sizeof(*g));
    g->address = object_address(index);
    g->index = index;
    g->kind = kind;
    g->left = ticks;
    g->step = KIND[kind].grows;
    g->started = g_tick_count;
    memcpy(g->phase, PHASES, sizeof(g->phase));
    for (i = 0; i < SPRITES && KIND[kind].at_random; i++) {
        g->first[i] = clock_random_range(0, FRAMES_AT_RANDOM);
    }
    sound(index, SOUND_GLOW);
}

void glow_end(int index)
{
    int i;

    for (i = 0; i < GLOWS_MAX; i++) {
        if (s_glows[i].address != 0 && s_glows[i].address == object_address(index) && s_glows[i].left > 0) {
            s_glows[i].left = 1;
        }
    }
}

/* silver.exe 0x004E95A4 */
void glow_tick(void)
{
    int runs = control_mode() != CONTROL_2 && control_mode() != CONTROL_DIALOG, i, k;

    for (i = 0; i < GLOWS_MAX; i++) {
        struct glow *g = &s_glows[i];

        if (g->address == 0) {
            continue;
        }
        if (object_address(g->index) != g->address) {
            g->address = 0;
            continue;
        }
        if (runs && --g->left == 0) {
            sound(g->index, SOUND_GLOW_ENDS);
            g->step = SHRINK;
        }
        for (k = 0; k < SPRITES; k++) {
            g->phase[k] = (g->phase[k] + SWELL_STEP) % FULL_TURN;
        }
        if (g->step < 0 ? g->size > 0 : g->size < KIND[g->kind].size) {
            g->size += g->step;
        }
        if (g->left < 0 && g->size <= 0) {
            g->address = 0;
        }
    }
}

void glow_leave_scene(void)
{
    memset(s_glows, 0, sizeof(s_glows));
}

int glow_draw(int index, const struct camera *cam, struct render3d_target *target)
{
    int i, k, drawn = 0;

    for (i = 0; i < GLOWS_MAX; i++) {
        const struct glow *g = &s_glows[i];
        const struct sprite_bank *b;

        if (g->address == 0 || g->index != index || g->address != object_address(index)
            || (b = banks_get(KIND[g->kind].bank)) == NULL || KIND[g->kind].anim >= b->anim_count) {
            continue;
        }
        for (k = 0; k < SPRITES; k++) {
            float at[3], x, y, depth, size = (float)g->size + sinf((float)g->phase[k] * ANGLE) * SWELL;
            int box[4], step = SLV_MAX((int)b->anims[KIND[g->kind].anim].field4, 1);

            if (size < 1.0f || !actors_bone(index, BONES[k], at) || !camera_project(cam, at, &x, &y, &depth)
                || depth <= NEAR_DEPTH) {
                continue;
            }
            psys_draw_scaled(target, b, KIND[g->kind].anim, 0, g_tick_count - g->started + (u32)(g->first[k] * step),
                             x + (float)target->origin_x, y + (float)target->origin_y, size * cam->focal / depth,
                             blend_table(KIND[g->kind].table), KIND[g->kind].moved, box);
            if (box[0] >= box[2]) {
                continue;
            }
            box[0] = SLV_MAX(box[0], target->clip_x0);
            box[1] = SLV_MAX(box[1], target->clip_y0);
            box[2] = SLV_MIN(box[2], target->clip_x1);
            box[3] = SLV_MIN(box[3], target->clip_y1);
            target->drawn_x0 = drawn ? SLV_MIN(target->drawn_x0, box[0]) : box[0];
            target->drawn_y0 = drawn ? SLV_MIN(target->drawn_y0, box[1]) : box[1];
            target->drawn_x1 = drawn ? SLV_MAX(target->drawn_x1, box[2]) : box[2];
            target->drawn_y1 = drawn ? SLV_MAX(target->drawn_y1, box[3]) : box[3];
            drawn = 1;
        }
    }
    return drawn;
}
