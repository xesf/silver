/*
 * ground.c - item objects lying on the ground (ground.h).
 */

#include <math.h>
#include <string.h>

#include "ground.h"
#include "object.h"
#include "pie.h"
#include "psys.h"
#include "script.h"

#define PUT_HEIGHT 8.0f             /* 0x005859E8: above the owner's place */
#define FLOOR_RAY_ABOVE 40.0f       /* 0x004FF79A: the floor ray starts this far above */
#define FLOOR_RAY_BELOW 10000.0f    /* 0x00585A7C: and goes this far below */
#define LANDED_BELOW 1.0f           /* 0x00585A2C: a landed item's height under the floor */
#define GRAVITY 0.55f               /* 0x00585A3C */
#define FALL_MAX 30.0f              /* 0x00585A44 */

struct lying {
    u32 item;                       /* 0: the slot is empty */
    float position[3];              /* the item's +0x5C */
    float velocity[3];              /* +0x78 */
    int resting;
    int sliding;                    /* +0x134: ticks left of engine function 155's slide */
    float slide_to[3];              /* +0x138 */
    u32 effect;                     /* +0x150: an orb's particles (psys.h) */
    int effect_seen;                /* ours: it was started */
};

static struct lying s_lying[GROUND_MAX];
static const struct scenemap *s_map;

void ground_set_scene_map(const struct scenemap *map)
{
    s_map = map;
}

/* silver.exe 0x005000B0: the floor under a point, by a ray from 40
 * above it down. 0 when the ray meets none. */
int ground_floor_under(const float p[3], float *y)
{
    int zone;
    float f;

    if (s_map == NULL || (zone = scenemap_zone_near(s_map, p[0], p[1], p[2])) < 0) {
        return 0;
    }
    f = scenemap_floor(s_map, zone, p[0], p[2]);
    if (f > p[1] + FLOOR_RAY_ABOVE || f < p[1] - FLOOR_RAY_BELOW) {
        return 0;
    }
    *y = f;
    return 1;
}

/* silver.exe 0x004FE970 item_drop and 0x004FEC54 item_put. */
int ground_drop(u32 owner, u32 item, const float from[3], const float velocity[3])
{
    int i;

    for (i = 0; i < GROUND_MAX && s_lying[i].item != 0; i++) {
    }
    if (i == GROUND_MAX) {
        slv_log("No Free Item Memory Slots\n");
        return 0;
    }
    pie_remove_item(owner, item);
    s_lying[i].item = item;
    s_lying[i].position[0] = from[0];
    s_lying[i].position[1] = from[1] + PUT_HEIGHT;
    s_lying[i].position[2] = from[2];
    memcpy(s_lying[i].velocity, velocity, sizeof(s_lying[i].velocity));
    s_lying[i].resting = 0;
    s_lying[i].sliding = -1;
    return 1;
}

int ground_place(u32 item, const float at[3])
{
    int i;

    for (i = 0; i < GROUND_MAX && s_lying[i].item != 0; i++) {
    }
    if (i == GROUND_MAX) {
        slv_log("No Free Item Memory Slots\n");
        return 0;
    }
    s_lying[i].item = item;
    memcpy(s_lying[i].position, at, sizeof(s_lying[i].position));
    memset(s_lying[i].velocity, 0, sizeof(s_lying[i].velocity));
    s_lying[i].resting = 1;
    s_lying[i].sliding = -1;
    return 1;
}

/* silver.exe 0x004FF4FC item_fly. */
static void fly(struct lying *l)
{
    float next[3], y;
    int i;

    for (i = 0; i < 3; i++) {
        next[i] = l->position[i] + l->velocity[i];
    }
    if (!ground_floor_under(next, &y)) {
        l->velocity[0] = l->velocity[2] = 0;
        l->position[1] = next[1];
    } else {
        memcpy(l->position, next, sizeof(next));
    }
    if (l->velocity[1] < 0 && ground_floor_under(l->position, &y) && l->position[1] <= y) {
        l->position[1] = y - LANDED_BELOW;
        l->velocity[0] = l->velocity[1] = l->velocity[2] = 0;
        l->resting = 1;                 /* 0x004FF968: the resting event 0x004FFDC8 */
        return;
    }
    l->velocity[1] -= GRAVITY;
    if (l->velocity[1] < -FALL_MAX) {
        l->velocity[1] = -FALL_MAX;
    }
}

/* silver.exe 0x004F718C: one tick of a slide; at its end the item is
 * at the point and rests (0x004FFDC8). Not done: its shadow's height
 * (0x005000B0 with 40 above, item +0xAC), its sound (0x004585A4) and
 * 0x004F4954, 0x004F49BC. */
static void slide(struct lying *l)
{
    u8 *o;
    int i;

    if (l->sliding > 0) {
        for (i = 0; i < 3; i++) {
            l->position[i] += l->velocity[i];
        }
        l->sliding--;
        return;
    }
    memcpy(l->position, l->slide_to, sizeof(l->position));
    memset(l->velocity, 0, sizeof(l->velocity));
    l->resting = 1;
    l->sliding = -1;
    if ((o = script_memory(l->item, OBJECT_SIZE)) != NULL) {
        wr_u32(o + OBJECT_STATE, 0);
    }
}

/* silver.exe 0x00417A98: what each orb gives off as it lies, by its item
 * index. Light's rays (0x0041F808) are actors.c's. */
static const u32 ORB_EFFECTS[] = {
    0x004180ECu, 0x00417C7Cu, 0x00418D94u, 0x00418B68u, 0x00418334u, 0x00417EB4u, 0x00418874u
};

u32 ground_orb_effect(int index, const float at[3])
{
    return index >= 0 && index < (int)(sizeof(ORB_EFFECTS) / sizeof(ORB_EFFECTS[0]))
           ? psys_start(ORB_EFFECTS[index], at, NULL, 0, 0) : 0;
}

static void orb_effect(struct lying *l)
{
    int index = l->item != 0 ? pie_item_index(l->item) : -1;

    if (index < 0 || index >= (int)(sizeof(ORB_EFFECTS) / sizeof(ORB_EFFECTS[0]))) {
        psys_stop(l->effect);
        l->effect = 0;
        l->effect_seen = 0;
        return;
    }
    if (!l->effect_seen) {
        l->effect = ground_orb_effect(index, l->position);
        l->effect_seen = 1;
    }
    psys_move(l->effect, l->position);
}

void ground_tick(void)
{
    int i;

    for (i = 0; i < GROUND_MAX; i++) {
        orb_effect(&s_lying[i]);
    }
    for (i = 0; i < GROUND_MAX; i++) {
        if (s_lying[i].item == 0 || s_lying[i].resting) {
            continue;
        }
        if (s_lying[i].sliding >= 0) {
            slide(&s_lying[i]);
        } else {
            fly(&s_lying[i]);
        }
    }
}

int ground_slide(u32 item, const float to[3], float speed)
{
    struct lying *l = NULL;
    float d[3], length;
    int i;

    for (i = 0; i < GROUND_MAX && l == NULL; i++) {
        if (s_lying[i].item == item) {
            l = &s_lying[i];
        }
    }
    if (l == NULL || speed <= 0) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        d[i] = to[i] - l->position[i];
    }
    length = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);    /* 0x00475F28 */
    for (i = 0; i < 3; i++) {
        l->velocity[i] = length > 0 ? d[i] / length * speed : 0.0f;
    }
    memcpy(l->slide_to, to, sizeof(l->slide_to));
    l->sliding = (int)(length / speed);
    l->resting = 0;
    return 1;
}

int ground_throw(u32 item, const float velocity[3])
{
    int i;

    for (i = 0; i < GROUND_MAX; i++) {
        if (s_lying[i].item == item) {
            memcpy(s_lying[i].velocity, velocity, sizeof(s_lying[i].velocity));
            s_lying[i].sliding = -1;
            s_lying[i].resting = 0;
            return 1;
        }
    }
    return 0;
}

int ground_view(int slot, struct ground_view *out)
{
    if (slot < 0 || slot >= GROUND_MAX || s_lying[slot].item == 0) {
        return 0;
    }
    out->model = pie_item_model(s_lying[slot].item);
    memcpy(out->position, s_lying[slot].position, sizeof(out->position));
    out->resting = s_lying[slot].resting;
    return out->model != NULL;
}

u32 ground_item(int slot)
{
    return slot >= 0 && slot < GROUND_MAX ? s_lying[slot].item : 0;
}

void ground_take(int slot)
{
    if (slot >= 0 && slot < GROUND_MAX) {
        psys_stop(s_lying[slot].effect);
        memset(&s_lying[slot], 0, sizeof(s_lying[slot]));
    }
}

void ground_leave_scene(void)
{
    int i;

    for (i = 0; i < GROUND_MAX; i++) {
        if (s_lying[i].item != 0) {
            pie_item_free(s_lying[i].item);
        }
    }
    memset(s_lying, 0, sizeof(s_lying));
    s_map = NULL;
}
