/*
 * scroll.h - the scripts' hold on the view of a wide scene: the camera
 * scroll (silver.exe 0x005D6FF4, its tick 0x0044B1A4).
 *
 * Engine functions 255 and 287 scroll the view to a point, 256 and 288
 * to a position the script gives (a character's, which moves); 287 and
 * 288 give the speed, 16.16, the others 4 pixels a tick. The view
 * speeds up by 0.1 a tick toward the point while it is more than 120
 * pixels (0x00562DA0 / 2) from the view's middle, and slows by 0.05
 * inside that, stopping under 0.5. When it has stopped (or is at an
 * edge) on both axes, the scripts' hold ends (+0x74 back to 0) and the
 * view follows the player again. Function 94 answers whether there is
 * no hold.
 *
 * Not done: the pie menu's own calls at the start (0x0044DF18,
 * 0x0044DED4).
 */

#ifndef SLV_SCROLL_H
#define SLV_SCROLL_H

#include "silver.h"

struct camera;

/* The view shakes up and down (the effect scripts' operations 22 and
 * 21): by so many pixels at first, each step keeping a share. Once a
 * logic tick; then how many pixels down the view is drawn. */
void scroll_shake(float pixels);
void scroll_shake_keeps(float share);
void scroll_shake_tick(u32 tick);
float scroll_shaken(void);

/* A scene starts: no hold. */
void scroll_reset(void);

/* Once a logic tick, while the scripts hold the view: moves the view's
 * corner (*x, *y, in the background's pixels, 0 .. max) toward the
 * point. 0 when they do not hold it, and nothing moves. */
int scroll_tick(const struct camera *cam, int view_width, int view_height, float *x, float *y,
                float max_x, float max_y);

/* Engine function 275 set the view's corner: *x, *y from it (for a
 * view of that size, keeping the original's middle) and 1, once. */
int scroll_take_corner(int view_width, int view_height, float *x, float *y);

/* Whether the scripts hold the view. */
int scroll_held(void);

/* Gives the scripts engine functions 94, 255, 256, 275, 287 and 288. */
void scroll_init_natives(void);

#endif
