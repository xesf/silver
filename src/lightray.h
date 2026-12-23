/*
 * lightray.h - rays of light round a point (silver.exe "lightgen"
 * 0x0041F808 and "lightray" 0x0042051C): a light orb lying on the
 * ground, the great light spell, the end of Silver's orb and of
 * Apocalypse, and engine function 158's.
 */
#ifndef SLV_LIGHTRAY_H
#define SLV_LIGHTRAY_H

#include "camera.h"
#include "render3d.h"

/* Draws the rays of the orb in a ground slot, at a point. They go on by
 * the logic ticks passed since it was last drawn. */
void lightray_draw(int slot, const float at[3], const struct camera *cam, struct render3d_target *target);

void lightray_leave_scene(void);

/* What makes rays, the original's numbers. */
#define LIGHTGEN_SPELL 0                /* 300 ticks, and the screen brightens */
#define LIGHTGEN_SCRIPT 2               /* seven words: its place, how many, how long, wide and lasting */
#define LIGHTGEN_APOCALYPSE 3
#define LIGHTGEN_ORB 4                  /* Silver's orb as light */
#define LIGHTGEN_BURST 99               /* and as it bursts */

/* Starts one at a point; `follow` a character it goes with (its pool
 * index) or -1; `words` LIGHTGEN_SCRIPT's, a script address. A handle,
 * 0 for none. */
int lightgen_start(int kind, const float at[3], int follow, u32 words);

/* It makes no more (0x004204B0), or goes at once (0x00420450). */
void lightgen_stop(int handle);
void lightgen_free(int handle);

/* Once a logic tick. */
void lightray_tick(void);

/* Draws what they made. */
void lightray_draw_all(const struct camera *cam, struct render3d_target *target);

/* Gives the scripts engine function 158. */
void lightray_init_natives(void);

#endif
