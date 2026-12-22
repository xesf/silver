/*
 * charfx.h - what is unseen: the haze a hidden chest or a character with
 * the Ring of Invisibility is drawn as, and what a worn ring or amulet
 * does (silver.exe charfx.c, weapon.c's "equip_ring").
 */
#ifndef SLV_CHARFX_H
#define SLV_CHARFX_H

#include "silver.h"

/* Once a logic tick: the worn rings and amulets, the chests they show. */
void charfx_tick(void);

/* How far off the object of a pool index shows what is behind it, in
 * pixels: `low` and `high` at its polygons' corners in turn. 0 when it
 * is drawn as it is. */
int charfx_haze(int index, float *low, float *high);

/* Whether magic does nothing to it: the Ring of Resist Magic. */
int charfx_resists_magic(u32 character);

void charfx_leave_scene(void);

#endif
