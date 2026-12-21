/*
 * piemenu.h - the item ring: the pie (pie.h) as the player sees it
 * (silver.exe's "Pie Menu", 0x0044D5D0 makes it).
 *
 * The ring opens around a point on the screen with the hero's pie: its
 * eight octants 60 pixels out (octant 0 above, then clockwise), each an
 * item's icon or the icon of the node it leads to. Choosing an octant
 * that leads on goes there; choosing an item readies it (pie_ready) and
 * closes the ring; going back from the main node closes it.
 *
 *   mouse, touch: the pointer's direction picks an octant; a click acts,
 *                 a right click goes back, a click 90 out closes;
 *   pad, keys:    the left stick or arrows pick, A acts, B goes back,
 *                 Y (Tab) closes. Ours: the original has only the mouse.
 */

#ifndef SLV_PIEMENU_H
#define SLV_PIEMENU_H

#include "silver.h"
#include "sprite.h"

/* Opens the ring for hero object `index` around (x, y), frame pixels.
 * silver.exe 0x0044DAB0 select_char_by_player */
int piemenu_open(int index, int x, int y);

void piemenu_close(void);

/* Engine functions 73 and 82: the ring and the map shut, then open
 * again. Set while the player may not use them. */
void piemenu_init_natives(void);
int piemenu_locked(void);
void piemenu_unlock(void);
int piemenu_is_open(void);

/* Once a frame while open: the input. silver.exe 0x0044EBE4 */
void piemenu_frame(void);

/* For route.h: acts on an octant as if the pointer chose it. */
int piemenu_choose(int octant);

/* Draws it over the scene. silver.exe 0x004526CC */
void piemenu_draw(void);

/* A sprite bank by its id, loaded when first asked (the ring's and the
 * item icons'). NULL when there is none. */
const struct sprite_bank *piemenu_bank(int id);

/* silver.exe 0x00405C7A, 0x0053D6E0: text in the small font at frame
 * x y, or centred on x. */
void piemenu_small_text(const char *text, int x, int y, int centred);

/* An item icon (its entry's +0x34, silver.exe's table 0x00568004) at
 * frame x y. */
void piemenu_draw_icon(u32 icon, int x, int y);

#endif /* SLV_PIEMENU_H */
