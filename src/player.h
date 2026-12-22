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
 *  - a click or tap on a thing, or the use action (CONFIRM) on the
 *    nearest thing in reach, uses it (use.h): a chest, an item on the
 *    ground.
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

/* Ours: an object the use action (CONFIRM: A, Enter) offers. */
int player_usable(int object);

/* The mouse's pointer in play: MOUSE.SPR's frame for what is under it,
 * `plain` over nothing; and the item's icon to blink beside it, or 0. */
int player_pointer(int plain, u32 *icon);

/* Ours, for a pad or the keys: where to mark the thing A would use, on
 * screen, the original's pointer frame for it (MOUSE.SPR) and the icon
 * of the item it wants (piemenu_draw_icon), else 0. 0: none. */
int player_focus_marker(int *x, int *y, int *frame, u32 *icon);

/* For route.h: the hero walks to a point, uses door `letter`, uses the
 * object of a character name, picks up an item on the ground, opens the
 * item ring around it (piemenu_choose acts in it), and the
 * scene, control mode and hero are logged. 0 when it cannot. */
int player_walk_to(const float point[3]);

/* Gives the scripts engine functions 116 and 220. */
void player_init_natives(void);

/* The route uses the nth object (from 1) named `name`. */
int player_use_named(const char *name, int nth);

/* The route uses hotspot `id` of the scene (as the use action would);
 * 1 when variable 39 took it. */
int player_use_spot(int id);

/* The route picks up the item lying nearest the hero (walking there if
 * need be), of model `model` unless NULL; 0 when none lies there. */
int player_pick_up(const char *model);

/* Whether the player has a scene to act in (its map and view, which
 * the frame's camera gives it). */
int player_in_scene(void);

/* The selected hero wields (pie_ready) its pie's item of that model. */
int player_ready_named(const char *model);

/* The use action (A): the focused thing used, as the player does. 0 when
 * nothing is in focus. */
int player_use_focus(void);
int player_ring(void);
/* The hero's move of that kind (combat.h), or PLAYER_DODGE. */
#define PLAYER_DODGE (-1)
int player_attack(int kind);

/* The hero fights its nearest foe (combat_engage). */
int player_fight(void);
int player_use_door(int letter);

/* For route.h: the scene's door to scene `name` (any case), an open
 * one first: its place in the scene map, or -1 when there is none. */
int player_door_to(const char *name);

/* Uses the scene map's door N (its place in the map: two doors may
 * share a letter). */
int player_use_door_at(int n);

/* A script sends a character out by a door (engine function 44): the
 * first selected hero takes the party through it, whatever its flags.
 * Ours: at once, without the walk out (0x0053AD70). 1 when it did. */
int player_door_walk(int object, int letter);

/* Engine function 95 stops a character: a hero walking out by a door
 * stays. */
void player_stop_door(int object);
void player_log_where(int tick);

/* The hero's place in the picture, to follow: 0 when there is none. */
int player_focus(float *x, float *y);

#endif
