/*
 * level.h - the levels and their scenes, as levels.sct lists them.
 *
 * levels.sct's one entry sets engine variables to tables in its data:
 * SCRIPT_VAR_LEVELS is the level table. A level entry is 16 bytes, a
 * scene entry 64; a NULL name ends either table.
 *
 *   level:  0 u32 name   4 u32 the scene table   8, 12 u32 (0 in the file)
 *   scene:  0 u32 name   4 u32 version: 0 the scene's own .PAK, else
 *                              repN.PAK in its folder (silver.exe 0x004B7CC8)
 *           8 u32 its act: the scene's script chooses by it (o9.0x8),
 *                engine function 278 sets it
 *           12 .. 63: +0x0C on the doors' flags (door.h), +0x30 flags
 *
 * Checked on the CD release: 13 levels, 397 scenes.
 */

#ifndef SLV_LEVEL_H
#define SLV_LEVEL_H

#include "silver.h"

#define LEVEL_ENTRY_SIZE 16
#define SCENE_ENTRY_SIZE 64
#define SCENE_ENTRY_VERSION 4         /* the background, repX.PAK (set_scene_version) */
#define SCENE_ENTRY_ACT 8
#define SCENE_ENTRY_OVERRIDE_ACT 0x2C   /* set_scene_override_act */
#define SCENE_ENTRY_DOORS 0x0C          /* a word of door flags a door (door.h) */
#define SCENE_ENTRY_FLAGS 0x30
#define SCENE_FLAG_VISITED 0x1u         /* set as the scene is entered (0x004BBC4A); the map shows it */
#define SCENE_FLAG_DELETED 0x2u         /* "a Deleted Scene" (0x00536548) */
#define SCENE_ENTRY_DOOR_LAST 8         /* 0x004BB237: set_scene_door_state takes 0 .. 8 */

/* Where a new game starts (silver.exe 0x004466F4). */
#define LEVEL_START "VERDANTE"
#define SCENE_START "DOCKSIDE"

/* Loads sprites.sct and levels.sct and runs them, as a new game does.
 * silver.exe 0x00446668 sprites_sct_load, 0x00446630 levels_sct_load */
int level_load_tables(void);

void level_free_tables(void);

int level_count(void);
const char *level_name(int level);
int level_scene_count(int level);
const char *level_scene_name(int level, int scene);

/* A scene's entry, as a script address (SCRIPT_OBJECT_SCENE). */
u32 level_scene_entry(int level, int scene);

/* The level and scene a new game starts in. silver.exe 0x004466F4 */
int level_find_start(int *level, int *scene);

/* A level and scene by name, without regard to case. 0 when there is
 * none (logged). */
int level_find(const char *level_name, const char *scene_name, int *level, int *scene);

/* The scene's background file, e.g. "levels/VERDANTE/Dockside/Dockside.PAK".
 * silver.exe 0x004B7CC8 */
void level_scene_file(int level, int scene, char *out, size_t size);

#endif /* SLV_LEVEL_H */
