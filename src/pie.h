/*
 * pie.h - what the characters carry: the pie, the original's name for
 * the inventory and the ring the player picks items from (pie.c).
 *
 * A pie is 12 nodes (silver.exe 0x0044DFE4 pie_new, 0x1740 bytes). A
 * node has 8 octants; an octant either leads to another node or holds up
 * to 9 item objects. The root's octants lead to the item kinds, and the
 * backpack's first three to the inventory, the potions and the keys:
 *
 *   MAIN      0 FOOD, 1 INV_ORBS, 2 RANGED, 3 MAGICAL, 4 BACKPACK,
 *             5 SHIELDS, 6 SWORDS, 7 SPECIALS
 *   BACKPACK  0 INVENT, 1 POTIONS, 2 KEYS, 3 to 7 items
 *
 * An item's entry says its node and octant (items.h). The heroes share
 * one pie, the global inventory (0x005D764C); every other character has
 * its own (the object's +0xD4).
 *
 * An item object is an engine object (flags 0x80, items.h) in script
 * memory: the scripts get it from engine function 6 and pass it back.
 */

#ifndef SLV_PIE_H
#define SLV_PIE_H

#include "silver.h"

enum {
    PIE_MAIN, PIE_INVENT, PIE_INV_ORBS, PIE_RANGED, PIE_MAGICAL, PIE_BACKPACK,
    PIE_SHIELDS, PIE_SWORDS, PIE_SPECIALS, PIE_POTIONS, PIE_FOOD, PIE_KEYS,
    PIE_NODES
};
#define PIE_OCTANTS 8
#define PIE_OCTANT_ITEMS 9

/* A new game (silver.exe 0x004504C0): the global pie, with the items
 * the party starts with (0x004E39C0), and the engine functions. */
void pie_new_game(void);

/* A new character's own items (silver.exe 0x004E37CC), after its
 * script has run. */
void pie_character_items(u32 owner);

/* silver.exe 0x004E3CA8 char_add_item: a new item object of item `index`
 * in the owner's pie (0: the party's), equipped when asked; 0 when it
 * fails. */
u32 pie_add(u32 owner, int index, u32 state, int equip);

/* Once a logic tick: who eats or drinks ends it. */
void pie_tick(void);

/* Frees every pie and item object. */
void pie_free_all(void);

/* A character is freed: its pie and the items in it go too. */
void pie_forget(u32 owner);

/* The item objects in a pie's octant: up to PIE_OCTANT_ITEMS, 0 for an
 * empty place. `owner` 0 is the global pie. 0 when there is none. */
int pie_octant(u32 owner, int node, int octant, u32 items[PIE_OCTANT_ITEMS]);

/* The ring (piemenu.h): an octant's node it leads to (-1 none), its icon
 * and its item count; the node an octant leads to `node` from (-1 for
 * MAIN). */
int pie_octant_view(u32 owner, int node, int octant, int *child, u32 *icon, int *count);
int pie_node_parent(int node);

/* silver.exe 0x004507B8, 0x00452488: the item an octant offers a
 * character, and what an octant that leads on shows. */
u32 pie_octant_choice(u32 owner, u32 character, int node, int octant);
u32 pie_child_equipped(u32 owner, u32 character, int node, int octant);

/* An item object's icon (its entry's +0x34) and kind. */
u32 pie_item_icon(u32 item);
int pie_item_kind(u32 item);
int pie_item_shade(u32 item);          /* a spell's colour on the page */

/* silver.exe 0x0044F304, 0x0050278C: whether the character may ready an
 * item, and readying it (equipped at once, see pie.c). */
int pie_can_ready(u32 character, u32 item);
int pie_ready(u32 character, u32 item);

/* Takes an equipped item off (silver.exe 0x005058C8). */
void pie_take_off(u32 character, u32 item);

/* The item objects there are, by slot: 0 an empty one. */
#define PIE_ITEM_OBJECTS 1024
u32 pie_item_object(int i);

/* A node's name in the global text (conversation MENU): "MAIN" ... */
const char *pie_node_token(int node);

/* silver.exe 0x0050358C item_in_global_inventory: the party's item
 * object of item `index`, or 0. */
u32 pie_item_in_global(int index);

/* silver.exe 0x004F3954: the item an object name ("i" and the item's
 * name) makes, lying at the point; 0. */
u32 pie_item_by_name(const char *name, const float at[3], u32 state);

/* The first item object in a character's pie (nodes, octants and places
 * in order, as the chest takes them, 0x00542135), or 0. */
u32 pie_first_item(u32 owner);

/* silver.exe 0x004517EC: the first item of a node of a character's pie,
 * 0 none. */
u32 pie_first_in_node(u32 owner, int node);

/* Whether an item object is in a character's pie. */
int pie_holds(u32 owner, u32 item);

/* Ours, for routes: the owner's pie's item of that model (items_name),
 * or 0. */
u32 pie_item_named(u32 owner, const char *model);

/* silver.exe 0x0044E8E4 pie_remove_item: takes an item object out of
 * its owner's pie, the item kept. */
void pie_remove_item(u32 owner, u32 item);

/* silver.exe 0x0044E34C pie_add_item: puts an item object in its
 * owner's pie (a hero's goes to the global pie). The item it ends as,
 * or 0 when there is no room. */
u32 pie_give(u32 item, u32 owner);

/* silver.exe 0x005050CC, 0x00505878, 0x0050525C: an NPC made a hero
 * (it is one already): its own pie and items are freed, and new items
 * of those it had equipped go into the party's pie, equipped. */
void pie_join_party(u32 character);
u32 pie_take(u32 hero, u32 item);
void pie_drop_all(u32 character);

/* silver.exe 0x00503294 char_free_item: an item object of index
 * `index` in the owner's pie that no one has equipped, or 0. */
u32 pie_free_item_of(u32 owner, int index);

/* silver.exe 0x004F4F98 item_free: an item object and its second. */
void pie_item_free(u32 item);

/* An item object's index in the item table, or -1. */
int pie_item_index(u32 item);

/* An item object's state (+0x16C: engine function 6's third argument). */
u32 pie_item_state(u32 item);

/* The model an item object lies on the ground as: its script name
 * without a leading digit (0x004F41D2), chars/ITEMS/<name>.CHR through
 * the model cache (0x004F4E0C). NULL when it has none. */
const char *pie_item_model(u32 item);

/* `--items`: adds the start items and prints the global pie. */
void pie_check(void);

/* Saved games (save.h): the pies, the items made. */
struct save_out;
struct save_in;
void pie_save(struct save_out *out);
int pie_load_saved(struct save_in *in);

#endif /* SLV_PIE_H */
