/*
 * projectile.h - the shots of wands, spells and missiles (PROJECT_L,
 * silver.exe 0x005D3D04): made by 0x004E9EC8, they fly on and hit the
 * characters in their way (0x004ED818).
 */
#ifndef SLV_PROJECTILE_H
#define SLV_PROJECTILE_H

#include "silver.h"

#define PROJECTILE_KINDS 50             /* the kind table 0x00566680 */

/* The kinds the engine's routines fire (the first argument of
 * 0x004E9EC8). */
#define PROJECTILE_DEMON_FIRE 6         /* the demon's (0x004A1373) */
#define PROJECTILE_ICE 7                /* the ice staff's, item +0x34 0x30 (0x004D1D3A) */
#define PROJECTILE_FIRE_SWORD 8         /* the fire sword's, 0x32 */
#define PROJECTILE_LIGHTNING 9          /* the lightning staff's, 0x34 */
#define PROJECTILE_DEMON_HANDS 10       /* the demon's (0x004A1199, 0x004A1243) */

#define PROJECTILE_ERUPTION 47          /* a flaring fire's (effect 18 of FXSCRIPT_TABLE_7) */
#define PROJECTILE_SPREAD 25            /* acid's level 3: goes in threes (projectile_spread) */
#define PROJECTILE_APOCALYPSE 48        /* Apocalypse's bolts (0x0053F98F, 0x0053FA45) */

/* Character `caster` (a pool index) fires a projectile of `kind` from
 * `from` at character `target`, or at point `to` when target is -1.
 * 0 when there is no room. */
int projectile_fire(int kind, int caster, const float from[3], int target, const float to[3]);

/* silver.exe 0x004F24AC: two more beside one fired at `target` (or the
 * point `to`), each at another foe, or 22.5 degrees to a side. */
void projectile_spread(int kind, int caster, const float from[3], int target, const float to[3]);

/* Whether the arc of a lobbed kind can carry from one point to another;
 * 1 for the kinds that fly straight. */
int projectile_carries(int kind, const float from[3], const float to[3]);

/* Whether a projectile of `kind` flies within `reach` of `point`. */
int projectile_near(int kind, const float point[3], float reach);

/* A shot that is a model or an arrow as it flies, by its place in the
 * list: where, the way it goes, and the model's name in chars/ITEMS, or
 * NULL for an arrow. 0 when there is none there. */
#define PROJECTILE_VIEWS 128
struct projectile_view {
    float position[3], was[3];
    float angle;
    const char *model;
    int light;                      /* the light of blend.h its model is drawn through, or -1 */
};
int projectile_view(int slot, struct projectile_view *out);

/* How many projectiles fly. */
int projectile_count(void);

/* Once a logic tick: they fly and hit. */
void projectile_tick(void);

/* The scene ends: they go. */
void projectile_leave_scene(void);

/* The scene's map, for the hotspots a shot strikes; NULL when it goes. */
struct scenemap;
void projectile_set_scene_map(const struct scenemap *map);

#endif
