/*
 * object.h - the engine's objects as the scripts see them: characters
 * made by engine function 147, with their parts, in script memory.
 *
 * An object is 0x27C bytes (the OBJECT pool, silver.exe 0x00445A5F);
 * its parts hang off pointers in it, and the scripts reach them through
 * field kinds (script.h): +0x64 the model (kind 1), +0x6C the statistics
 * (kind 3, what a character's own script fills), +0x70 (kind 4), +0x7C
 * (kind 5), +0x80 (kind 6), +0xD8 (kind 10).
 *
 * Only what the scripts read and write is kept, and what drawing needs
 * (object_view); the animations are in charanim.h. No behaviour yet.
 */

#ifndef SLV_OBJECT_H
#define SLV_OBJECT_H

#include "silver.h"

/* Loads and runs the character scripts a new game starts with
 * (silver.exe 0x0044631C, 0x00446424) and gives the scripts engine
 * function 147. 0 when one is missing. */
int object_load_globals(void);

struct scenemap;

/* The scene's map, for the doors engine function 150 puts characters
 * at; NULL when there is no scene. */
void object_set_scene_map(const struct scenemap *map);

/* The scene is left: frees every object but the heroes. */
void object_leave_scene(void);

/* Frees every object, the heroes too, and the characters' scripts. */
void object_free_all(void);

/* What drawing an object needs. */
struct object_view {
    const char *name;               /* its character: chars/<name>/<name>.CHR */
    float position[3];              /* in the world */
    float angle;                    /* degrees about y */
    int hero;
};

#define OBJECT_VIEW_MAX 512         /* object_view's indexes: 0 .. this - 1 */

/* The object at a pool index: 0 when the slot is free. */
int object_view(int index, struct object_view *out);

/* Moves an object: its model's position, and its facing (degrees). */
void object_place(int index, const float position[3], float angle);

/* The script address of the object at a pool index, or 0. */
u32 object_address(int index);

/* An object's pool index from its script address, or -1. */
int object_index(u32 address);

/* Frees the objects and the global character scripts. */
/* How many enemies are in the scene (ENEMY_L, 0x005D3C74). */
int object_enemy_count(void);

/* The pool index of the first selected hero (0x0068D688), or -1. */
int object_first_selected(void);

/* Puts every hero at `position`, as a scene change asks (engine
 * function 230). The original places the party around it (0x004BAA98,
 * 0x00486318, not read yet); here they all stand on it. */
void object_place_heroes(const float position[3]);

/* The character a line's speaker names (silver.exe 0x0042B880
 * dialog_find_speaker): its name, a last digit its instance, from the
 * hero, enemy and NPC lists in turn. Its address, or 0. */
u32 object_find_speaker(const char *speaker);

void object_shutdown(void);

#endif /* SLV_OBJECT_H */
