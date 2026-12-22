/*
 * potion.h - the potions that last a while (silver.exe potion.c).
 */
#ifndef SLV_POTION_H
#define SLV_POTION_H

#include "silver.h"

/* What a potion does (its item entry's +0x34). */
#define POTION_STRENGTH 0xB4            /* potred */
#define POTION_ARMOUR 0xB6              /* potpurpl, "Enchanted Armour" */
#define POTION_PROTECTION 0xBE          /* potblack, "Absolute Protection" */
#define POTION_ETHEREAL 0x1AE           /* ethpot: only that it was drunk */

/* silver.exe 0x00524B54: a character (its address) drinks one, by its
 * item's entry, in place of the one it had. 0 when it does not last. */
int potion_drink(u32 character, u32 entry);

/* Whether that is one of them. */
int potion_lasts(u32 which);

/* The one that works on a character, POTION_ or 0. */
u32 potion_on(u32 character);

/* Once a logic tick: they run out, but not in a cutscene or a
 * conversation. */
void potion_tick(void);

#endif
