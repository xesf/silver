/*
 * use.h - the hero uses a thing: walks to it with an aim, then acts
 * when it gets there.
 *
 * The original's click on an object (0x004B3B94): a character of the
 * kind B (inanimate) is opened (0x004E0D68), an N one talked to
 * (0x0042D620, not done), an F one attacked (0x004B5234, not done); an
 * item on the ground is picked up (0x004B6BFC).
 *
 * The aim (part +0x7C's +0x104, the target at part +0x70's +4) goes
 * with the walk (0x004B85A0); when the hero arrives, 0x004C8910 acts on
 * it: 5 picks the item up, 7 opens the chest. A walk the player gives
 * drops the aim (0x004B4101).
 */

#ifndef SLV_USE_H
#define SLV_USE_H

/* The hero (its pool index) uses an object (pool index). 1 when it
 * goes to do something. */
int use_object(int hero, int object);
int use_coming_to_talk(int object);

/* The hero picks up the item on the ground in `slot` (ground.h). 1 when
 * it takes it or goes to. */
int use_ground(int hero, int slot);

/* A character goes for `item` on the ground and takes it (engine
 * function 202, action 37). 1 when it takes it or goes to. */
int use_take(int character, u32 item);

/* Whether `item` lies on the ground. */
int use_on_ground(u32 item);

/* silver.exe 0x004BAD90: the hero walks to the lock's point with the
 * key (aim 6); door_unlock when it gets there. 1 when it goes. */
int use_unlock(int hero, const float at[3], int letter, u32 key);

/* The player walks the hero elsewhere: its aim is dropped. */
void use_cancel(int hero);

/* silver.exe 0x00430E74: an object leaves; the heroes aiming at it
 * stand. */
void use_forget_target(int object);

/* Once a logic tick: the heroes that arrived act. */
void use_tick(void);

/* Gives the scripts engine function 202. */
void use_init_natives(void);

/* The scene is left. */
void use_leave_scene(void);

#endif
