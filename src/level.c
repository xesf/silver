/*
 * level.c - the levels and their scenes (level.h).
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "banks.h"
#include "level.h"
#include "script.h"
#include "util.h"

#define SPRITES_SCRIPT "sprites/sprites.SCT"
#define LEVELS_SCRIPT "levels/levels.SCT"
#define LEVELS_MAX 64       /* a guard while walking the tables */
#define SCENES_MAX 256

static struct script s_sprites, s_levels;
static int s_loaded;

static u32 word_at(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static u32 level_entry(int level)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_LEVELS);

    return level >= 0 && level < level_count() ? table + LEVEL_ENTRY_SIZE * (u32)level : 0;
}

int level_count(void)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_LEVELS);
    int n = 0;

    if (!s_loaded) {
        return 0;
    }
    while (n < LEVELS_MAX && script_memory(table + LEVEL_ENTRY_SIZE * (u32)n, 4) != NULL
           && word_at(table + LEVEL_ENTRY_SIZE * (u32)n) != 0) {
        n++;
    }
    return n;
}

const char *level_name(int level)
{
    u32 entry = level_entry(level);

    return entry != 0 ? script_string(word_at(entry)) : NULL;
}

int level_scene_count(int level)
{
    u32 entry = level_entry(level), scenes;
    int n = 0;

    if (entry == 0) {
        return 0;
    }
    scenes = word_at(entry + 4);
    while (n < SCENES_MAX && script_memory(scenes + SCENE_ENTRY_SIZE * (u32)n, 4) != NULL
           && word_at(scenes + SCENE_ENTRY_SIZE * (u32)n) != 0) {
        n++;
    }
    return n;
}

u32 level_scene_entry(int level, int scene)
{
    u32 entry = level_entry(level);

    if (entry == 0 || scene < 0 || scene >= level_scene_count(level)) {
        return 0;
    }
    return word_at(entry + 4) + SCENE_ENTRY_SIZE * (u32)scene;
}

const char *level_scene_name(int level, int scene)
{
    u32 entry = level_scene_entry(level, scene);

    return entry != 0 ? script_string(word_at(entry)) : NULL;
}

#define NATIVE_SET_SCENE_ACT 278
#define NATIVE_SET_SCENE_OVERRIDE_ACT 279 /* 0x004BB360 */
#define NATIVE_SCENE_ACT 130            /* 0x004BAF60 */
#define NATIVE_SET_SCENE_DOOR_STATE 113 /* 0x004BB150 */
#define NATIVE_SET_SCENE_VERSION 280    /* 0x004BB6A4 */

static int level_name_is(int level, const char *name)
{
    const char *n = level_name(level);

    return n != NULL && strcasecmp(n, name) == 0;
}

/* A scene's entry by the level and scene names at script addresses,
 * with the original's messages for `what`; 0 when there is none. The
 * original writes past the last scene when the scene is not found; here
 * nothing is written. */
static u32 named_scene_entry(s32 level_name, s32 scene_name, const char *what)
{
    const char *l = script_string((u32)level_name), *s = script_string((u32)scene_name);
    int level, scene, i, n = level_count();
    u32 entry;

    for (level = 0; l != NULL && level < n; level++) {
        if (level_name_is(level, l)) {
            break;
        }
    }
    if (l == NULL || level == n) {
        slv_log("Illegal Level Name Passed To '%s'\n", what);
        return 0;
    }
    for (scene = -1, i = 0; s != NULL && i < level_scene_count(level); i++) {
        const char *name = level_scene_name(level, i);

        if (name != NULL && strcasecmp(name, s) == 0) {
            scene = i;
            break;
        }
    }
    if (scene < 0 || (entry = level_scene_entry(level, scene)) == 0) {
        slv_log("Illegal Scene Name Passed To '%s'\n", what);
        return 0;
    }
    return entry;
}

/* silver.exe 0x004BB058 set_scene_act: f278(level, scene, act). */
static s32 native_set_scene_act(s32 level_name, s32 scene_name, s32 act, s32 d)
{
    u32 entry = named_scene_entry(level_name, scene_name, "set_scene_act");

    (void)d;
    if (entry != 0) {
        wr_u32(script_memory(entry + SCENE_ENTRY_ACT, 4), (u32)act);
    }
    return 0;
}

/* silver.exe 0x004BB360 set_scene_override_act: f279(level, scene,
 * act). A loaded game's scene enter (0x004BBDB7) plays the scene's acts
 * up to it; ours keeps it only. */
static s32 native_set_scene_override_act(s32 level_name, s32 scene_name, s32 act, s32 d)
{
    u32 entry = named_scene_entry(level_name, scene_name, "set_scene_override_act");

    (void)d;
    if (entry != 0) {
        wr_u32(script_memory(entry + SCENE_ENTRY_OVERRIDE_ACT, 4), (u32)act);
    }
    return 0;
}

/* silver.exe 0x004BAF60 get_scene_act: f130(level, scene), the
 * scene's act. */
static s32 native_scene_act(s32 level_name, s32 scene_name, s32 c, s32 d)
{
    u32 entry = named_scene_entry(level_name, scene_name, "get_scene_act");

    (void)c;
    (void)d;
    return entry != 0 ? word_at(entry + SCENE_ENTRY_ACT) : 0;
}

/* silver.exe 0x004BB6A4 set_scene_version: f280(level, scene,
 * version), the background the scene loads (repX.PAK, X the version;
 * 0 its own). Its messages name 'set_scene_act'. */
static s32 native_set_scene_version(s32 level_name, s32 scene_name, s32 version, s32 d)
{
    u32 entry = named_scene_entry(level_name, scene_name, "set_scene_act");

    (void)d;
    if (entry != 0) {
        wr_u32(script_memory(entry + SCENE_ENTRY_VERSION, 4), (u32)version);
    }
    return 0;
}

/* silver.exe 0x004BB150 set_scene_door_state: f113(level, scene, door,
 * flags), a door's flags in that scene's entry (door.h). The original
 * stops the game for a door past 8. */
static s32 native_set_scene_door_state(s32 level_name, s32 scene_name, s32 door, s32 flags)
{
    u32 entry = named_scene_entry(level_name, scene_name, "set_scene_door_state");

    if (door < 0 || door > SCENE_ENTRY_DOOR_LAST) {
        slv_log("Illegal Door Passed To 'set_scene_door_state'\n");
        return 0;
    }
    if (entry != 0) {
        wr_u32(script_memory(entry + SCENE_ENTRY_DOORS + 4 * (u32)door, 4), (u32)flags);
    }
    return 0;
}

/* silver.exe 0x00446668 sprites_sct_load, 0x00446630 levels_sct_load */
int level_load_tables(void)
{
    level_free_tables();
    banks_init_natives();
    script_set_native(NATIVE_SET_SCENE_ACT, native_set_scene_act);
    script_set_native(NATIVE_SET_SCENE_OVERRIDE_ACT, native_set_scene_override_act);
    script_set_native(NATIVE_SCENE_ACT, native_scene_act);
    script_set_native(NATIVE_SET_SCENE_DOOR_STATE, native_set_scene_door_state);
    script_set_native(NATIVE_SET_SCENE_VERSION, native_set_scene_version);
    if (!script_load(&s_sprites, SPRITES_SCRIPT) || !script_run(&s_sprites, 0)) {
        slv_log("%s did not run\n", SPRITES_SCRIPT);
        return 0;
    }
    if (!script_load(&s_levels, LEVELS_SCRIPT) || !script_run(&s_levels, 0)) {
        slv_log("%s did not run\n", LEVELS_SCRIPT);
        return 0;
    }
    s_loaded = 1;
    if (level_count() == 0) {
        slv_log("%s made no level table\n", LEVELS_SCRIPT);
        s_loaded = 0;
        return 0;
    }
    return 1;
}

void level_free_tables(void)
{
    if (s_sprites.bytes != NULL) {
        script_free(&s_sprites);
    }
    if (s_levels.bytes != NULL) {
        script_free(&s_levels);
    }
    s_loaded = 0;
    script_set_native(NATIVE_SET_SCENE_ACT, NULL);
    script_set_native(NATIVE_SET_SCENE_OVERRIDE_ACT, NULL);
    script_set_native(NATIVE_SCENE_ACT, NULL);
    script_set_native(NATIVE_SET_SCENE_DOOR_STATE, NULL);
}

/* The names compare without regard to case: the program asks for
 * "DOCKSIDE", the table has "Dockside".
 * silver.exe 0x004466F4 game_start_place */
int level_find_start(int *level, int *scene)
{
    return level_find(LEVEL_START, SCENE_START, level, scene);
}

int level_find(const char *level_wanted, const char *scene_wanted, int *level, int *scene)
{
    int l, s, n = level_count();

    for (l = 0; l < n; l++) {
        const char *name = level_name(l);

        if (name != NULL && strcasecmp(name, level_wanted) == 0) {
            break;
        }
    }
    if (l == n) {
        slv_log("Invalid level specified\n");
        return 0;
    }
    for (s = 0; s < level_scene_count(l); s++) {
        const char *name = level_scene_name(l, s);

        if (name != NULL && strcasecmp(name, scene_wanted) == 0) {
            *level = l;
            *scene = s;
            return 1;
        }
    }
    slv_log("Invalid scene specified\n");
    return 0;
}

/* silver.exe 0x004B7CC8 scene_background_load (its file name) */
void level_scene_file(int level, int scene, char *out, size_t size)
{
    u32 entry = level_scene_entry(level, scene);
    const char *lname = level_name(level), *sname = level_scene_name(level, scene);
    u32 version = entry != 0 ? word_at(entry + SCENE_ENTRY_VERSION) : 0;

    if (lname == NULL || sname == NULL) {
        snprintf(out, size, "?");
    } else if (version == 0) {
        snprintf(out, size, "levels/%s/%s/%s.PAK", lname, sname, sname);
    } else {
        /* "repX", X the character '0' + version */
        snprintf(out, size, "levels/%s/%s/rep%c.PAK", lname, sname, (char)('0' + version));
    }
}
