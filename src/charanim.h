/*
 * charanim.h - the animations the scripts give the characters
 * (silver.exe's charanim.c and its engine functions).
 *
 * Engine function 183 (0x004BC654 native_anim_load) loads
 * chars/ANIMS/<name>.ANM into the scene's list of at most 64 (0x00691760,
 * the count at 0x00691888, "Max Script Anims Loaded.") and answers the
 * animation. Engine function 300 (0x0043794C) starts one on an object's
 * model part at a frame (0x00473188 anim_start).
 *
 * An animation plays one frame a clock unit times the model's speed
 * (+0x5C, 1 here) and loops: 0x00473304 anim_restart starts it again at
 * (clock - start + 1) modulo its frames.
 *
 * Ours: an animation is a handle (its index + 1), not an address.
 */

#ifndef SLV_CHARANIM_H
#define SLV_CHARANIM_H

#include "anim.h"

#define CHARANIM_SCENE_MAX 64       /* 0x00691760 */

/* Loads chars/anims/<name>.ANM into the scene's list: its handle, 0 when
 * it cannot. */
int charanim_load(const char *name);

/* Loads a character's own animation, chars/<character>/<name>.ANM
 * (silver.exe 0x0046DDE4, object_own_anim gives the names): its handle,
 * 0 when it cannot. */
int charanim_load_own(const char *character, const char *name);

/* A handle's animation, or NULL. */
const struct anim *charanim_get(int handle);

/* An object (its pool index) plays an animation from a frame. */
void charanim_play(int object, int handle, int frame);

/* How fast an object lives, 1 at first (time magic): its animations,
 * and its walk (movement.c). */
float charanim_rate(int object);
void charanim_set_rate(int object, float rate);

/* An object's animation and frame now: 0 when it has none. */
int charanim_playing(int object, const struct anim **anim, float *frame);

/* The animation that ended last on an object and its last frame, the
 * pose its model keeps (the original's model is not posed again once
 * its player has stopped): 0 when there is none, or another plays. */
int charanim_held(int object, const struct anim **anim, float *frame);

/* The handle an object plays, 0 for none. */
/* Whether the animation playing has reached its end once (or none plays). */
int charanim_ended(int object);
int charanim_handle(int object);

/* The object at a pool index plays nothing now (engine function 92
 * still remembers what it asked about). */
void charanim_forget(int object);

/* The object at a pool index was freed: all of it forgotten. */
void charanim_free(int object);

/* The scene is left: frees its animations and what the objects play. */
void charanim_leave_scene(void);

/* One logic tick: animations that do not loop end at their last frame. */
void charanim_tick(void);

/* How many degrees an animation has turned its character at its end
 * (90 or 180 each way, 0 most): it faces there from then on. */
float charanim_turn(int handle);

/* Gives the scripts engine functions 183 and 300. */
void charanim_init_natives(void);

#endif
