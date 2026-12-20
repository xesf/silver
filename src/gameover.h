/*
 * gameover.h - the end of the game when no hero stands (silver.exe
 * gameover.c: 0x00534F60, its object's routine 0x005351CC).
 *
 * The palette fades to its reds, then to black; the scene's objects go,
 * "Game Over" shows in the middle of the screen in the palette again,
 * then all fades out and the game leaves for the main menu. A sound
 * (race 0x1A, event 1) plays for ever, event 2 every 300 ticks.
 */

#ifndef SLV_GAMEOVER_H
#define SLV_GAMEOVER_H

#include "silver.h"

/* silver.exe 0x00534F60: starts it, once. */
void gameover_start(void);

/* Whether it runs. */
int gameover_active(void);

/* One logic tick (0x005351CC). 1 when it is over: the game leaves
 * (state 5). */
int gameover_tick(void);

/* The palette it shows, from the scene's (`scene`), and whether the
 * scene is gone: then the frame holds only the words. */
void gameover_palette(const u8 *scene, u8 out[768]);
int gameover_scene_gone(void);

/* Draws "Game Over" once the scene is gone. */
void gameover_draw(void);

/* Stops it (leaving the game). */
void gameover_reset(void);

#endif /* SLV_GAMEOVER_H */
