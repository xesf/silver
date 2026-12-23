/*
 * shadow.h - the soft disc on the floor under each character and item
 * lying about (silver.exe 0x00421D7C, a square of the SHADOW bank).
 */
#ifndef SLV_SHADOW_H
#define SLV_SHADOW_H

#include "camera.h"
#include "render3d.h"

/* Draws it round a point of the floor, `half` world units each way.
 * `faint`: 0 whole, to 7 hardly seen, as its caster fades.
 * What it drew in is the target's drawn box; 0 when nothing. */
int shadow_draw(const float at[3], float half, int faint, const struct camera *cam, struct render3d_target *target);

#endif
