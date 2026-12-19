/*
 * banks.h - the loaded sprite banks, by the id in their header
 * (silver.exe's table g_sprite_banks, 0x005D6FA8).
 */

#ifndef SLV_BANKS_H
#define SLV_BANKS_H

#include "sprite.h"

#define BANKS_MAX 64    /* the ids of the game's 50 banks are 0 to 49 */

/* Loads sprites/<name>.SPR unless a bank of that name is loaded.
 * Returns its id, or -1. silver.exe 0x0044AAAC sprbank_load_by_name */
int banks_load(const char *name);

/* A loaded bank, or NULL. */
const struct sprite_bank *banks_get(int id);

void banks_free_all(void);

/* Gives the scripts their engine function that loads banks. */
void banks_init_natives(void);

#endif /* SLV_BANKS_H */
