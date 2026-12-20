/*
 * history.c - the game history (history.h).
 *
 * The original keeps 0x6E4 records of 0xC0 bytes (0x0051D990), linked
 * newest first from the list's +0x0C, free ones from +0x08. A record
 * has a kind (+0x00), the level and scene it is about (+0x04, +0x08),
 * flags (+0x0C, ORed with 0x006923B4 when added) and its kind's data
 * from +0x10. Ours keeps the misc records (kind 4: an id and three
 * words a script notes), the only ones the engine functions here use.
 * Not done: the other kinds, written as the scenes are left, and the
 * history in a saved game.
 */

#include <string.h>

#include "history.h"
#include "level.h"
#include "script.h"

#define NATIVE_ADD_MISC 7               /* 0x0051DFFC */
#define NATIVE_MISC_HERE 191            /* 0x0051F2B0 */
#define NATIVE_MISC_IN 192              /* 0x0051F330 */
#define NATIVE_TAKE_MISC 216            /* 0x0051E0F8 */
#define NATIVE_GET_MISC 124             /* 0x0051E200 */

#define RECORDS_MAX 0x6E4               /* 0x0051DA11 */
#define MISC_WORDS 3
#define MISC_SIZE 16                    /* the id and its words, as copied out */
#define NAME_NOT_INDEX 1000             /* 0x0051E217: below, an index, not a name */

struct misc {
    int level, scene;
    s32 id;
    s32 words[MISC_WORDS];
};

/* Newest last: the original searches newest first. */
static struct misc s_misc[RECORDS_MAX];
static int s_count;

/* The newest misc record of an id at a scene, or -1. */
static int find(s32 id, int level, int scene)
{
    int i;

    for (i = s_count - 1; i >= 0; i--) {
        if (s_misc[i].id == id && s_misc[i].level == level && s_misc[i].scene == scene) {
            return i;
        }
    }
    return -1;
}

static void copy_out(int i, s32 address)
{
    u8 *p = script_memory((u32)address, MISC_SIZE);
    int k;

    if (p == NULL) {
        return;
    }
    wr_u32(p, (u32)s_misc[i].id);
    for (k = 0; k < MISC_WORDS; k++) {
        wr_u32(p + 4 + 4 * (u32)k, (u32)s_misc[i].words[k]);
    }
}

/* Engine function 7 (silver.exe 0x0051DFFC): f7(id, a, b, c), a misc
 * record of the scene (0x0051EF58 adds it). */
static s32 native_add_misc(s32 id, s32 a, s32 b, s32 c)
{
    struct misc *m;

    if (s_count == RECORDS_MAX) {
        slv_log("No Free Links Left In game_history_list_p\n");
        return 1;
    }
    m = &s_misc[s_count++];
    m->level = script_variable(SCRIPT_VAR_LEVEL);
    m->scene = script_variable(SCRIPT_VAR_SCENE);
    m->id = id;
    m->words[0] = a;
    m->words[1] = b;
    m->words[2] = c;
    return 1;
}

/* Engine function 191 (silver.exe 0x0051F2B0): f191(id, level, scene),
 * whether there is a misc record of the id at a scene, by indexes. */
static s32 native_misc_here(s32 id, s32 level, s32 scene, s32 d)
{
    (void)d;
    return find(id, (int)level, (int)scene) >= 0;
}

/* Engine function 192 (silver.exe 0x0051F330): f192(id, level, scene),
 * the same by names. */
static s32 native_misc_in(s32 id, s32 level_name, s32 scene_name, s32 d)
{
    const char *l = level_name != 0 ? script_string((u32)level_name) : NULL;
    const char *s = scene_name != 0 ? script_string((u32)scene_name) : NULL;
    int level, scene;

    (void)d;
    if (l == NULL || s == NULL) {
        slv_log("Ensure Failed. (%s)\n", l == NULL ? "level_name_p != NULL" : "scene_name_p != NULL");
        return 0;
    }
    return level_find(l, s, &level, &scene) && find(id, level, scene) >= 0;
}

/* Engine function 216 (silver.exe 0x0051E0F8, 0x0051E12C
 * remove_misc_from_history_with_level): f216(id, &out), the scene's
 * misc record of the id copied out (the id, then its words) and taken
 * from the history. */
static s32 native_take_misc(s32 id, s32 out, s32 c, s32 d)
{
    int i = find(id, script_variable(SCRIPT_VAR_LEVEL), script_variable(SCRIPT_VAR_SCENE));

    (void)c;
    (void)d;
    if (i < 0) {
        slv_log("remove_misc_from_history_with_level: Misc not found in history\n");
        return 0;
    }
    copy_out(i, out);
    memmove(&s_misc[i], &s_misc[i + 1], sizeof(s_misc[0]) * (size_t)(s_count - i - 1));
    s_count--;
    return 0;
}

/* Engine function 124 (silver.exe 0x0051E200 get_misc_from_level):
 * f124(id, &out, level, scene), a scene's misc record of the id copied
 * out, by names. */
static s32 native_get_misc(s32 id, s32 out, s32 level_name, s32 scene_name)
{
    const char *l, *s;
    int level, scene, i;

    if ((u32)level_name < NAME_NOT_INDEX || (u32)scene_name < NAME_NOT_INDEX) {
        slv_log("Function 'get_misc_from_level' Takes Level/Scene Name Pointers Not Indices\n");
        return 0;
    }
    l = script_string((u32)level_name);
    s = script_string((u32)scene_name);
    if (l == NULL || s == NULL || !level_find(l, s, &level, &scene) || (i = find(id, level, scene)) < 0) {
        slv_log("get_misc_from_level: Misc not found in history\n");
        return 0;
    }
    copy_out(i, out);
    return 0;
}

void history_new_game(void)
{
    s_count = 0;
    script_set_native(NATIVE_ADD_MISC, native_add_misc);
    script_set_native(NATIVE_MISC_HERE, native_misc_here);
    script_set_native(NATIVE_MISC_IN, native_misc_in);
    script_set_native(NATIVE_TAKE_MISC, native_take_misc);
    script_set_native(NATIVE_GET_MISC, native_get_misc);
}

void history_free(void)
{
    s_count = 0;
    script_set_native(NATIVE_ADD_MISC, NULL);
    script_set_native(NATIVE_MISC_HERE, NULL);
    script_set_native(NATIVE_MISC_IN, NULL);
    script_set_native(NATIVE_TAKE_MISC, NULL);
    script_set_native(NATIVE_GET_MISC, NULL);
}
