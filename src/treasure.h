/*
 * treasure.h - the treasure chests (silver.exe's treasure.c, 0x00541A80
 * to 0x005422EC): TREASURE characters, made with place word 14 (shut)
 * or 11, 12, 15 (open), whose items are the ones their scene's script
 * gives them (variable 18), each with the drop flag.
 *
 * Opening (0x00541E08 treasure_open, when the hero comes to it): the
 * chest plays its own animation 0 (FLIPOPEN) and goes to state 11; its
 * items get a random order. From frame 14 (state 12) it throws them out
 * one at a time, a random 0 to 14 ticks apart, fanned over 135 degrees
 * in front of it (0x0054201A), up at 20 and out at 3 (ground.h). With none
 * left it is state 15, empty. A chest made open plays its animation 2
 * (OPENED, 0x00541DC0); either keeps the last pose (charanim_held).
 */

#ifndef SLV_TREASURE_H
#define SLV_TREASURE_H

#include "silver.h"

#define TREASURE_ID 0x170000u       /* TREASURE: character table index 22 */
#define MIMIC_ID 0x160000u          /* MIMIC: index 21, a chest that fights (0x005426F4, not done) */

/* Object states of a chest. */
#define TREASURE_OPENING 11
#define TREASURE_THROWING 12
#define TREASURE_SHUT 14
#define TREASURE_EMPTY 15

/* A chest is made (its pool index): place word 14 (0x00541A80), or 11,
 * 12 or 15 for one already open (0x00541CA4). */
void treasure_start(int index, int open);

/* silver.exe 0x00541E08 treasure_open. 1 when the chest opens. */
int treasure_open(int index);

/* The mimic (MIMIC_ID), place word 17: a chest that fights. It stands
 * shut in state 17 showing general animation 57 (0x005422EC); a hero
 * opening it (0x005426F4, from char_aim_reached) plays 58, and at its
 * end it becomes an enemy (char_become_enemy 0x00542578): off the
 * inanimate list, onto the enemies', the doors' clearing started again,
 * its AI's behaviours 0 and 7 started. Its items drop as it dies. Not
 * done: the weapons it would ready from octants 7 and 6 (0x004517EC,
 * char_ready_item, then 0x00542678). */
#define MIMIC_SHUT 17
void treasure_mimic_start(int index);
int treasure_mimic_open(int index);

/* Once a logic tick: the chests opening (0x00541F4C). */
void treasure_tick(void);

/* The scene is left. */
void treasure_leave_scene(void);

#endif
