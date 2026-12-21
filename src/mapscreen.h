/*
 * mapscreen.h - the map of Jarrah (game state 11, silver.exe teleport.c:
 * state 0x00535814, its places 0x005364C0).
 *
 * levels/map.sct's one entry sets engine variable 75 to its place table,
 * 0x24 bytes a place, a level of -1 ending it:
 *
 *   0  u32  the level's name        4  u32  the scene's name
 *   8  u32  the door the party comes in by
 *  12  u32  the place's name, a token of the global text's MENU
 *  16  u32  (its text, filled in: 0x005369C4)
 *  20  s32  x, 24 s32 y: its point on the map picture
 *  28  u32  (the level's index), 32 u32 (the scene's: 0x00536958)
 *
 * The picture is levels/jarrah.raw, 960 x 720, a .RAW (background.h).
 * A place shows once its scene was entered (the scene's flags,
 * SCENE_FLAG_VISITED); the scene the party is in shows another colour
 * and cannot be chosen. Choosing a place fades the map out, shows MENU's
 * LATER for 180 ticks, and the party arrives there through the place's
 * door (a scene change of kind 5, 0x00536372).
 *
 * The map opens with its key once engine function 11 has allowed it
 * (the flag engine variable 76 names, levels.sct's first word): the
 * Oracle's way out calls it, the Metalon beam's scene takes it back
 * (function 144).
 *
 * Checked: map.sct's 29 places name scenes of levels.sct (make check).
 */

#ifndef SLV_MAPSCREEN_H
#define SLV_MAPSCREEN_H

#include "silver.h"

enum mapscreen_result {
    MAPSCREEN_OPEN,     /* it goes on */
    MAPSCREEN_CLOSED,   /* back to the scene */
    MAPSCREEN_TRAVEL    /* to the place mapscreen_destination gives */
};

/* Engine functions 11 and 144. */
void mapscreen_init_natives(void);

/* Whether the map may open (engine function 11's flag). */
int mapscreen_allowed(void);

/* Opens it: `palette` is the scene's (the LATER text is shown in it),
 * `level` and `scene` where the party is. 0 when its files cannot be
 * read. silver.exe 0x005357DC, 0x00535814's first call. */
int mapscreen_open(const u8 palette[768], int level, int scene);

/* A call a logic tick: the input, then the frame and the palette. */
enum mapscreen_result mapscreen_tick(void);

/* Where MAPSCREEN_TRAVEL goes. */
void mapscreen_destination(int *level, int *scene, int *door);

/* Ours, for the test routes: chooses the open map's place by its name or
 * LEVEL/SCENE, as a click on it would; 0 when there is none to go to
 * (the places are then listed in the log). */
int mapscreen_choose_named(const char *name);

/* Frees what it loaded (after MAPSCREEN_CLOSED or MAPSCREEN_TRAVEL). */
void mapscreen_close(void);

/* Loads map.sct and checks each place's scene; prints the places. 0 when
 * one is missing. */
int mapscreen_check(void);

#endif /* SLV_MAPSCREEN_H */
