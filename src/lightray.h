/*
 * lightray.h - the rays of a light orb lying on the ground (silver.exe
 * "lightgen" 0x0041F808, its kind 1, and "lightray" 0x0042051C).
 */
#ifndef SLV_LIGHTRAY_H
#define SLV_LIGHTRAY_H

#include "camera.h"
#include "render3d.h"

/* Draws the rays of the orb in a ground slot, at a point. They go on by
 * the logic ticks passed since it was last drawn. */
void lightray_draw(int slot, const float at[3], const struct camera *cam, struct render3d_target *target);

void lightray_leave_scene(void);

#endif
