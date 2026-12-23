/*
 * items.h - the item table (chars/items/weapons.SCT).
 *
 * weapons.SCT's entry 0 sets engine variable 34 to the item table:
 * entries of 0x60 bytes, until one whose first word is -1. The engine
 * counts them into variable 35 (silver.exe 0x004464F0 items_load). The
 * fields read so far (the entry stays in script memory, where the
 * scripts can reach it):
 *
 *   +0x00  where it goes in the pie (pie.h): node << 16 | octant, or
 *          ITEM_PLACE_KEYS / ITEM_PLACE_BACKPACK for an octant found
 *          when it is added
 *   +0x04  its kind: 1 a weapon, 3 a ranged weapon, 10 a scroll, ...
 *   +0x08  flags (ITEM_FLAG_)
 *   +0x1C  nonzero: it comes with a second item object (0x004F3C08)
 *   +0x20  its name in the scripts, e.g. "fire"
 *   +0x24  its name's token in the global text (conversation MENU)
 *   +0x28  the engine's: the name shown (0x00506450)
 *   +0x34  its icon in the pie
 *   +0x44  a counter it fills when the party gets it: {most, now, how many}
 *   +0x50  a weapon's statistics
 *   +0x54  how many the party has of a kind that stacks
 *
 * Checked on the CD release: 122 items (`--items` lists them).
 */

#ifndef SLV_ITEMS_H
#define SLV_ITEMS_H

#include "silver.h"

#define ITEM_ENTRY 0x60
#define ITEM_PLACE 0x00
#define ITEM_KIND 0x04
#define ITEM_FLAGS 0x08
#define ITEM_DAMAGE_KINDS 0x10      /* a weapon's and an orb's, a bit each */
#define ITEM_SECOND 0x1C
#define ITEM_NAME 0x20
#define ITEM_TOKEN 0x24
#define ITEM_SHOWN 0x28
#define ITEM_ICON 0x34
#define ITEM_COST 0x40              /* the cost of a use, or 0 (item_use_cost 0x0050374C) */
#define ITEM_COUNTER 0x44
#define ITEM_STATS 0x50
#define ITEM_STACKED 0x54
#define ITEM_STACK_SCALE 0x58
#define ITEM_LOOKS 0x5C             /* the character it makes its wearer look (0x005070C1) */

/* Item kinds (+0x04), as weapons.SCT gives them and char_init_equip_left
 * (0x004F973C) and item_equip (0x004FE4A0) tell them apart. */
#define ITEM_KIND_BOW 2
#define ITEM_KIND_SHIELD 3
#define ITEM_KIND_POTION 4
#define ITEM_KIND_FOOD 8
#define ITEM_KIND_GOLEM 9            /* Summon Golem (0x004F9C48) */
#define ITEM_KIND_SCROLL 10
#define ITEM_KIND_WOLF 16            /* Lycanthrope (0x00506860) */

#define ITEM_FLAG_SPRITE 0x100u     /* a sprite, not a model: bank the flags' low byte (0x004F4578) */
#define ITEM_FLAG_BANK 0xFFu
#define ITEM_SPRITE_ANIM 0x48       /* its animation in the bank */
#define ITEM_FLAG_THREE 0x2000u     /* the party gets three, and has at most three */
#define ITEM_FLAG_NOT_EQUIPPED 0x4000u  /* engine function 6 never equips it */

/* Item places that are not an octant: the octant is found when the item
 * is added (0x005036E4). */
#define ITEM_PLACE_KEYS 0xFFFD0000u     /* the KEYS node, octants 0 to 7 */
#define ITEM_PLACE_BACKPACK 0xFFFE0000u /* the BACKPACK node, octants 3 to 7 */
#define ITEM_PLACE_FIXED_BELOW 0xFF000000u  /* places below this are fixed */

/* Loads and runs weapons.SCT, counts the items and names them from the
 * global text. 0 when it fails. */
int items_load(void);

/* Frees weapons.SCT. */
void items_free(void);

/* How many items the table has. */
int items_count(void);

/* An item's entry, as a script address; 0 when there is no such item. */
u32 items_entry(int index);

/* An item's index from its entry's address, or -1. */
int items_index(u32 entry);

/* An item's name in the scripts, or "". */
const char *items_name(int index);

/* The name the player sees (0x00506450): its token's text, else its
 * name, else "No Name". */
const char *items_shown(int index);

/* `--items`: lists the item table. 0 when it loads. */
int items_check(void);

#endif /* SLV_ITEMS_H */
