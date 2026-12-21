/*
 * history.h - the game history (silver.exe history.c, "Game History"):
 * what the scripts note about the scenes, kept for the whole game.
 */

#ifndef SLV_HISTORY_H
#define SLV_HISTORY_H

#include "silver.h"

/* A new game: the history emptied (silver.exe 0x0051D990), and the
 * scripts given its engine functions. */
void history_new_game(void);

/* A scene is left (silver.exe 0x0051DA64, from scene_leave): what its
 * objects are is kept; and entered (0x0051DC20, before its script
 * starts): what was kept is made again. */
void history_leave_scene(int level, int scene);
void history_enter_scene(int level, int scene);

/* silver.exe 0x0051E5B4 history_keep_object, as party_send_to_camp
 * (0x00520310) uses it: the character kept for a scene, at a place
 * (x, y, z, angle). */
void history_keep_at(int index, int level, int scene, const s32 place[4]);

/* Its engine functions taken from the scripts. */
void history_free(void);

/* Saved games (save.h): the misc and kept records. */
struct save_out;
struct save_in;
void history_save(struct save_out *out);
int history_load_saved(struct save_in *in);

#endif /* SLV_HISTORY_H */
