/*
 * player.h - the player's hand on the heroes (ours: the original's is
 * the mouse, read in 0x004B27E8 and on, not yet).
 *
 * When the control mode is IC_USER (control.h), the first selected hero
 * (0x0068D688) is the player's (docs/controls.md):
 *  - the walk action (left stick, d-pad, arrows) walks it the way the
 *    stick points on screen, along the floor, sliding along the walk
 *    zones' edges;
 *  - the pointer's action (a click, a tap) walks it to the floor under
 *    the pointer, by the scene's paths, as the original's click does.
 *  - a tap on a door, or walking into one, uses it (door.h); ours: the
 *    original's click on a door (0x004B447C).
 * The camera keeps the hero in the middle of the view.
 */

#ifndef SLV_PLAYER_H
#define SLV_PLAYER_H

#include "camera.h"
#include "scenemap.h"

/* The scene the player is in: its camera and walk map, and where the
 * picture's top left is in the frame. NULL camera: none. */
void player_set_scene(const struct camera *camera, const struct scenemap *map, int origin_x, int origin_y);

/* Once a frame: the pointer. */
void player_frame(void);

/* Once a logic tick: the walk action. */
void player_tick(void);

/* The door the player used this tick or frame, once: NULL when none. */
const struct scenemap_door *player_take_door(void);

/* For route.h: the hero walks to a point, uses door `letter`, and the
 * scene, control mode and hero are logged. 0 when it cannot. */
int player_walk_to(const float point[3]);
int player_use_door(int letter);
void player_log_where(int tick);

/* The hero's place in the picture, to follow: 0 when there is none. */
int player_focus(float *x, float *y);

#endif
