/*
 * ai.h - what the characters do on their own (silver.exe's ai.c and
 * ai_scrpt.c).
 *
 * A character's part +0xD8 is its AI block (0xA44 bytes). After 0x44
 * bytes of its own it holds 14 records of 0xB0 bytes, one per
 * behaviour, each a routine (0x005637A4, the template ai_init copies)
 * and its state: running (+4), its state (+8), a word the scripts set
 * (+0xC, 2 at first, engine function 260), 20 parameters (+0x10) and
 * the 20 they will take at the next start (+0x60, engine function
 * 262). The scripts start behaviours (engine functions 79 and 80) and
 * stop them (70, 71, 72; 1 and 2 pause and resume). Every logic tick
 * the AI runner (0x0048D920) runs each running behaviour in turn.
 *
 * Behaviour 13 plays a list of actions the script hands it (engine
 * function 263): each a kind word and its arguments (0x00565884: a
 * start and a tick routine and the argument count, for 39 kinds),
 * kind 8 ending the list.
 */

#ifndef SLV_AI_H
#define SLV_AI_H

#include "silver.h"

/* silver.exe 0x0048BF5C ai_init: a new character's AI block. */
void ai_init(u32 object);

/* silver.exe 0x004C4D55: a hero (not an NPC) made runs behaviour 2's
 * variant 17, a hero's. */
void ai_hero_start(u32 object);

/* silver.exe 0x0048CF24: starts behaviour `fn` if it is not running. */
void ai_start(u32 object, int fn);

/* The character at this address was freed. */
void ai_forget(u32 object);

/* The characters of the scene left. */
void ai_forget_all(void);

/* `object` forgets `gone`, a character that fell (silver.exe
 * 0x004DA6B0, its AI part). */
void ai_forget_character(u32 object, u32 gone);

/* One logic tick: every character's AI, in the order they were made. */
void ai_tick(void);

/* Prints the behaviours and actions the characters asked for that are
 * not done, and how often. */
void ai_print_missing(void);

/* Gives the scripts the AI's engine functions. */
void ai_init_natives(void);

/* Takes them back. */
void ai_free_natives(void);

/* The foe the character's behaviour 0 chose (its AI's +0x9E4), 0 for
 * none. */
u32 ai_target(u32 object);
void ai_set_target(u32 object, u32 target);

/* Engine functions 1 and 2 (silver.exe 0x00491810, 0x004919F0): the
 * running behaviours of a mask paused, and every paused one resumed. */
void ai_pause(u32 object, u32 mask);
void ai_resume(u32 object);
u32 ai_paused(u32 object);

/* The behaviours running or paused, a bit each. */
u32 ai_running_mask(u32 object);

/* Whether a character's AI answers the hits it takes itself (the
 * demon, behaviour 2's variant 2): it neither fights back nor reels. */
int ai_fights_alone(u32 object);

/* A character with no hit points left whose behaviour has a death
 * routine of its own (part +0x70's +0x154): 1 when it took the death,
 * and the character goes on. */
int ai_death(u32 object);

/* Whether an enemy that raises the broken is about (silver.exe
 * 0x004B1FA8; behaviour 2's variant 13). */
int ai_raiser(void);

#define AI_BEHAVIOUR_SHOOT 9        /* shoots from its perches (0x004AFD50) */

/* A generator's character with a behaviour value (its token 6):
 * behaviour 1 set to `value`. */
void ai_generated(u32 object, s32 value);

/* A character template's AI (silver.exe 0x0048DB70), from the word at
 * `at` (script memory): behaviour 2's variant, then the behaviours to
 * start, or to hold paused when `held`. The address after them. */
u32 ai_template(u32 object, u32 at, int held);

/* silver.exe 0x0048DD47 .. 0x0048DD8B: a template's sleeper (the
 * character's AI off) plays general animation `anim` and wakes when it
 * ends (0x0048DF2C), its held behaviours then started. */
void ai_sleep(u32 object, int anim);

/* Saved games (save.h): the objects with an AI, the waypoints, the bosses' globals. */
struct save_out;
struct save_in;
void ai_save(struct save_out *out);
int ai_load_saved(struct save_in *in);

#endif
