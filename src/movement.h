/*
 * movement.h - characters walking across their scene, as the scripts
 * order (silver.exe's dialog.c engine functions and the movement part,
 * object +0x7C).
 *
 * Engine function 24 (0x0042E5BC) walks a character to a point:
 * 0x0047B768 looks for the target's zone (0x004DDC38) and starts a
 * findpath (0x00483458, 0x0047B454 initialise_new_findpath), and sets the
 * walking flag (part +0xD8's +0x1C). Engine function 37 (0x0042FFCC)
 * answers 1 when the flag is clear and the findpath is not in state 4:
 * the character has arrived. Engine function 54 (0x0042EDCC) turns a
 * character to face a point (0x004CCF34, the angle between the two
 * directions, 0x004DBA2C).
 *
 * A walk moves as far as the walk animation's root bone goes forward:
 * chars/anims/WALK.ANM takes 221 units in its 30 frames, one frame a
 * clock unit (charanim.h), so 3.8 units a tick.
 *
 * Fliers (engine functions 197, 198, 0x004883DC) steer toward each
 * point in turn: each step the velocity turns 0.45 of the way toward it
 * and is held to the speed (the movement part's +0xF4, by half a step).
 *
 * Ours: the path (findpath.h); the walk is WALK.ANM for every character,
 * at its average speed; a turn is at once, where the original plays its
 * turning animations (gen_anim.sct: Stan90a, Stan180a ...); at the end
 * the character takes back the animation it had.
 */

#ifndef SLV_MOVEMENT_H
#define SLV_MOVEMENT_H

#include "scenemap.h"

/* The scene's map, NULL when there is none. */
void movement_set_scene_map(const struct scenemap *map);

/* Whether its walks run (the movement part's +0xA0, engine functions 32
 * and 34), and that set. */
int movement_runs(int object);
void movement_set_run(int object, int on);

/* An object (its pool index) walks to a point, or runs (movement_runs):
 * 0 when there is no way. */
int movement_walk_to(int object, const float target[3]);

/* Whether an object is walking. */
int movement_walking(int object);

/* An object flies on to a point after the ones it has (engine function
 * 198). */
void movement_fly_to(int object, const float point[3]);

/* Whether an object is flying (engine function 198's points). */
int movement_flying(int object);

/* Ours: an object pushed dx dz along the floor, on its walk zones: 0
 * when they end there. It keeps its animation. */
int movement_push(int object, float dx, float dz);

/* An object turns to face a point. */
void movement_face(int object, const float point[3]);

/* One logic tick: every walking object moves on. */
void movement_tick(void);

/* Then, once the animations' frame of this tick is known: each goes
 * where its animation carries it. movement_root_off: not this one, this
 * tick (it is moved by hand). */
void movement_root_tick(void);
void movement_root_off(int object);

/* Ours, for the player's direct control: walks the object one tick's
 * way along the floor direction dx dz (any length), sliding along the
 * walk zones' edges; dx = dz = 0 stops it. */
void movement_steer(int object, float dx, float dz);

/* The same, running when `run` (the stick pushed fully). */
void movement_steer_run(int object, float dx, float dz, int run);

/* Whether an object's walk holds its root bone over its place. */
int movement_holds_root(int object);

/* Whether it is drawn with its root bone over its place: every character,
 * as the place goes with the root (movement_root_tick). */
int movement_draws_held(int object);

/* The turn an animation that ended gave it, while its last frame, turned
 * already, is still drawn. */
float movement_turned(int object);

/* The object at a pool index was freed. */
void movement_forget(int object);

/* Gives the scripts engine functions 24, 37 and 54. */
void movement_init_natives(void);

/* Engine function 44 (silver.exe 0x0042EAF0): f44(character, door),
 * the character goes through the door. */
s32 movement_go_through_door(s32 object, s32 letter, s32 c, s32 d);

/* silver.exe 0x0047B644 and 0x0047ED4C: 1 when a path leads from one
 * object to the other. */
int movement_can_reach(int from, int to);

/* Engine function 41's drop: the character jumps from its perch to the
 * floor below or ahead. 1 when it found one. */
int movement_drop(int object);

#endif
