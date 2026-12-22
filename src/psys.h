/*
 * psys.h - the particle systems (silver.exe particle.c, 0x00456DCC):
 * emitters that launch small sprites, dots and lines, for the shots,
 * the effect scripts and the effects a scene starts by name.
 */
#ifndef SLV_PSYS_H
#define SLV_PSYS_H

#include "camera.h"
#include "render3d.h"
#include "scenedepth.h"
#include "scenemap.h"
#include "silver.h"

/* Starts the emitters the original's routine at `maker` makes, at a
 * point. `other` is the box's far corner (rain), or NULL; `size` that
 * of what has none of its own; `amount` how many a launch, 0 its own.
 * 0 when there is none, else a handle. */
u32 psys_start(u32 maker, const float at[3], const float other[3], float size, int amount);

/* Whether the emitters of a maker are known. */
int psys_known(u32 maker);

/* It follows a point (a shot): what it launches starts there, and its
 * body, a particle that lasts, goes with it. */
void psys_move(u32 handle, const float at[3]);

/* It launches no more; what is out dies off, its body at once. */
void psys_stop(u32 handle);

/* Once a logic tick. */
void psys_tick(void);

void psys_set_scene_map(const struct scenemap *map);
void psys_leave_scene(void);

/* What is drawn is sorted with the characters: psys_draw_begin, then
 * psys_draw_past before each (far first) draws the particles farther
 * than it, and at last with a depth of 0 the rest. */
struct actors_scene;
void psys_draw_begin(const struct actors_scene *scene, struct render3d_target *target, const u8 *palette);
void psys_draw_past(float depth);

/* A sprite's animation `age` ticks on (`step` ticks a frame, 0 its own),
 * its largest side `wide` pixels, through a blend table or NULL, its
 * values `moved`. `box` is where it went, x0 y0 x1 y1. */
struct sprite_bank;
float psys_anim_most(const struct sprite_bank *b, int anim);
void psys_draw_scaled(struct render3d_target *target, const struct sprite_bank *b, int anim, int step, u32 age, float x,
                      float y, float wide, const u8 *table, int moved, int box[4]);

#endif
