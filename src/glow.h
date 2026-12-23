/*
 * glow.h - the glow round a character (silver.exe "char sprite",
 * 0x004E8D30): eleven sprites on its bones, that grow, swell and shrink.
 * The potions that last, a raised hero and the elements' area spells
 * have it.
 */
#ifndef SLV_GLOW_H
#define SLV_GLOW_H

#include "camera.h"
#include "render3d.h"

/* What it looks like, the original's numbers. */
#define GLOW_STRENGTH 0
#define GLOW_RAISED 1
#define GLOW_PROTECTION 2
#define GLOW_ARMOUR 3

/* A character (its pool index) glows for so many ticks, then it goes
 * out; the time stands still in a cutscene or a conversation. */
void glow_start(int index, int ticks, int kind);

/* It goes out now (0x005252E8). */
void glow_end(int index);

/* Once a logic tick. */
void glow_tick(void);
void glow_leave_scene(void);

/* Draws it over the character, as it has just been drawn; 0 when it has
 * none. What it drew in is the target's drawn box. */
int glow_draw(int index, const struct camera *cam, struct render3d_target *target);

#endif
