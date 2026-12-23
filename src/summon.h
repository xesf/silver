/*
 * summon.h - two items that are used as they are readied (weapon.c):
 * Summon Golem, which makes a golem that fights for the party a while,
 * and Lycanthrope, which makes its wearer a werewolf.
 */
#ifndef SLV_SUMMON_H
#define SLV_SUMMON_H

#include "silver.h"

/* A golem a hero called has both of these object flags (+0x22 0x240,
 * 0x004F9D26): it is on the party's side. */
#define SUMMON_GOLEM_FLAGS 0x02400000u

/* A hero uses the scroll (silver.exe 0x004F9C48); 0 when it has not
 * the power yet. */
int summon_golem(u32 character, u32 item);

/* The amulet was put on (0x00506860). */
void summon_wolf(u32 character);

/* Once a logic tick: the golems' time and the wolves' (0x004F9DC4,
 * 0x00507448). */
void summon_tick(void);

void summon_leave_scene(void);

#endif
