/*
 * magic.h - the magic orbs (the original's magic.c): which orb a
 * character holds, what its spell costs, and the bolt it casts.
 *
 * An orb (item kind 6, items 0 to 7) is readied like a weapon. Its
 * entry's +0x34 code says the spell, its object's +0x154 the level (1
 * to 3), and its entry's +0x50 statistics the costs by level and a
 * table of level entries (+0x18). An attack with it casts a bolt at
 * the foe (combat.c); life and time cast no bolt.
 */
#ifndef SLV_MAGIC_H
#define SLV_MAGIC_H

#include "silver.h"

/* The orbs' codes (an item entry's +0x34), as 0x004D068C tells them apart. */
#define MAGIC_FIRE 0x10
#define MAGIC_EARTH 0x12
#define MAGIC_LIFE 0x14
#define MAGIC_LIGHTNING 0x16
#define MAGIC_ICE 0x18
#define MAGIC_ACID 0x1A
#define MAGIC_LIGHT 0x1C
#define MAGIC_TIME 0x1E

/* The cost tables of 0x00520AB0 and 0x00521888: 1 the second (+0x0C),
 * the others the first. A cast spends MAGIC_COST_CAST. */
#define MAGIC_COST_SECOND 1
#define MAGIC_COST_CAST 2

/* silver.exe 0x00521F78: the orb a character holds ready, or 0. */
u32 magic_orb(u32 character);

/* The orb's code (MAGIC_FIRE ...), its level (1 to 3, 0 when out of
 * bounds). */
int magic_code(u32 orb);
int magic_level(u32 orb);

/* silver.exe 0x00520AB0: whether the character may cast the orb, by its
 * magic points and the cost in `table`. */
int magic_can_cast(u32 character, u32 orb, int table);

/* silver.exe 0x00521888: the cost taken from its magic points. */
void magic_spend(u32 character, u32 orb, int table);

/* silver.exe 0x004D068C char_fire_magic_bolt: the projectile kind the
 * orb's code casts at `level`, -1 for none (life, time). */
int magic_bolt_kind(int code, int level);

/* silver.exe 0x005213B4: magic was used well: each orb the party has
 * counts it, and goes up a level (to 3) at its count when a hero has
 * the magic points for that. */
void magic_practise(void);

/* silver.exe 0x00523BDC: the hit points a life orb gives back at its
 * level, and those it raises a fallen hero with. */
int magic_life_heals(int level, int raises);

/* The flags of the orb's level entry (+0x08; bit 0 picks the other
 * casts, 0x004CEBB4), 0 when it has none. */
u32 magic_level_flags(u32 orb);

#endif
