/*
 * fxwave.h - the shock waves (silver.exe 0x004239BC: rings that grow) and
 * the lightnings (lightnin.c, 0x0050AB00) the effect scripts draw. They
 * hurt nobody: fxscript.c does.
 */
#ifndef SLV_FXWAVE_H
#define SLV_FXWAVE_H

#include "camera.h"
#include "render3d.h"
#include "silver.h"

/* A shock wave of row `row` of 0x0055D930 at a point. */
void fxwave_start(int row, const float at[3]);

/* A dome of row `row` of 0x0055EB00 at a point (operation 0). */
void fxwave_dome(int row, const float at[3]);

/* The dark hole the demon opens in the floor for an imp. */
void fxwave_pit(const float at[3]);

/* A lightning between two points, `width` pixels each side of its line,
 * for `ticks`. `low`: its thin kind (operation 9), else the thick (19). */
void fxwave_lightning(const float from[3], const float to[3], int width, int ticks, int low);

/* Once a logic tick: they go on. */
void fxwave_tick(void);

/* The scene ends: they go. */
void fxwave_leave_scene(void);

/* Drawn see-through over the frame, its palette `palette`: the waves
 * and the pits
 * (before the characters), or the lightnings and the domes (after). */
void fxwave_draw(const struct camera *cam, struct render3d_target *target, const u8 *palette);
void fxwave_draw_lightnings(const struct camera *cam, struct render3d_target *target, const u8 *palette);

#endif
