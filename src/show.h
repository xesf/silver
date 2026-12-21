/*
 * show.h - the item panel at the top right (silver.exe's show.c): an
 * item's icon over the ring's lit octant, its name below, for a time.
 * Items picked up and those the scripts give (engine functions 248 and
 * 249) are shown one after another, 16 waiting at most.
 *
 * Not done: show.c's other kinds, the speaker's picture (kind 1,
 * 0x0053D8AC) and kinds 3 to 5.
 */

#ifndef SLV_SHOW_H
#define SLV_SHOW_H

/* Item `index` (items.h) for `ticks`. silver.exe 0x0053D4F8
 * show_item_index */
void show_item(int index, int ticks);

/* Once a game tick: the shown item's time and the next one. */
void show_tick(void);

/* Draws the shown item over the scene. */
void show_draw(void);

/* The shown item goes (silver.exe 0x0053D63C); with `all`, those
 * waiting too (0x0053CBD4, as a scene is left). */
void show_close(int all);

/* Gives the scripts engine functions 248 and 249. */
void show_init_natives(void);

#endif /* SLV_SHOW_H */
