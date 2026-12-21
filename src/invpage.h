/*
 * invpage.h - the inventory page (game state 10, silver.exe 0x00451200,
 * drawn by 0x00450990): over the stopped scene, a hero's statistics, the
 * party's money and counters, the map's button, and a column for each
 * node of the item ring (INV_ORBS .. KEYS) with its items.
 *
 * The ring's BACKPACK, octant 0, opens it (0x004511DC), and so does
 * engine function 11, the map allowed (mapscreen.h): then the page shows
 * the map's button blinking for 50 ticks and closes. The map's button
 * opens the map (state 11). A click on the statistics shows the next
 * hero's. Escape, a right click or the ring's key close it.
 */

#ifndef SLV_INVPAGE_H
#define SLV_INVPAGE_H

#include "silver.h"

enum invpage_result {
    INVPAGE_OPEN,
    INVPAGE_CLOSED,
    INVPAGE_MAP         /* the map asked for */
};

/* silver.exe 0x004511DC: asks the game for the page, for `hero` (an
 * object address, 0 the first selected); `showing_map`: engine function
 * 11's way (0x0056B7AC). */
void invpage_ask(u32 hero, int showing_map);

/* Whether it was asked; clears it. */
int invpage_asked(void);

/* silver.exe 0x00451200's first call: loads what it draws. */
void invpage_open(void);

/* A call a tick: the input, and the page drawn over the frame as it is. */
enum invpage_result invpage_tick(void);

void invpage_close(void);

#endif /* SLV_INVPAGE_H */
