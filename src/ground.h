/*
 * ground.h - item objects lying on the ground (silver.exe's item code,
 * 0x004FE970 to 0x004FFDC8).
 *
 * Dropping (0x004FE970 item_drop): the item leaves its owner's pie
 * (pie_remove_item) and starts 8 above the owner's place
 * (0x004FEC54 item_put, 0x005859E8) with a velocity, in ITEM_L. Each tick
 * it flies (0x004FF4FC item_fly): the velocity moves it; a step to where
 * no floor is under it (0x005000B0, a ray from 40 above, down) stops its
 * sideways motion. Falling below the floor, it lands 1 under the floor's
 * height and rests (0x004FFDC8); else gravity takes 0.55 a tick from its
 * upward speed, down to -30.
 *
 * Ours: the original's wall test (0x004FFA80) is the floor test here,
 * and its landing sounds (0x00410E74, by item) are not played. Items left
 * on the ground are freed when the scene is left.
 */

#ifndef SLV_GROUND_H
#define SLV_GROUND_H

#include "scenemap.h"

#define GROUND_MAX 44               /* the original's item slots (0x004422DC) */

struct ground_view {
    const char *model;              /* chars/ITEMS/<model>.CHR */
    float position[3];
    int resting;                    /* landed: it can be picked up */
};

/* The scene's walk map: the floor items fall on. NULL when none. */
void ground_set_scene_map(const struct scenemap *map);

/* silver.exe 0x004FE970: `owner` drops `item` from its pie, from
 * `from` with `velocity`. 0 when the ground is full. */
int ground_drop(u32 owner, u32 item, const float from[3], const float velocity[3]);

/* Once a logic tick: the items in flight. */
void ground_tick(void);

/* An item object, in no pie, laid at a point (silver.exe 0x004F3730
 * init_item_at_pos). 0 when there is no room. */
int ground_place(u32 item, const float at[3]);

/* silver.exe 0x004F6F1C: the item lying on the ground slides straight
 * to `to` at `speed` units a tick, then rests there (engine function
 * 155). 0 when it is not on the ground. */
int ground_slide(u32 item, const float to[3], float speed);

/* silver.exe 0x004F6DC4: the item lying on the ground is thrown with
 * `velocity` (units a tick) and falls until it rests (engine function
 * 156). 0 when it is not on the ground. */
int ground_throw(u32 item, const float velocity[3]);

/* An item on the ground by slot, 0 .. GROUND_MAX - 1: 0 when the slot
 * is empty. */
int ground_view(int slot, struct ground_view *out);

/* silver.exe 0x005000B0: the floor under a point, at most 40 over it. 0
 * when there is none. */
int ground_floor_under(const float p[3], float *y);

/* The item object in a slot, or 0. */
u32 ground_item(int slot);

/* Takes the item in a slot off the ground (0x004F4AB4), the item kept. */
void ground_take(int slot);

/* The scene is left: frees the items lying in it. */
void ground_leave_scene(void);

/* silver.exe 0x00417A98 orb_effect_new: what an orb (its item index)
 * gives off at a point, a handle of psys.h; 0 for light, which has rays. */
u32 ground_orb_effect(int index, const float at[3]);

#endif
