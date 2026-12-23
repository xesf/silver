/*
 * history.c - the game history (history.h).
 *
 * The original keeps 0x6E4 records of 0xC0 bytes (0x0051D990), linked
 * newest first from the list's +0x0C, free ones from +0x08. A record
 * has a kind (+0x00), the level and scene it is about (+0x04, +0x08),
 * flags (+0x0C, ORed with 0x006923B4 when added) and its kind's data
 * from +0x10. Ours keeps the object records (kind 1: what a scene's
 * inanimate objects were when it was left) and the misc records (kind
 * 4: an id and three words a script notes). Not done: kind 2 (the items
 * on the ground, 0x0051F098), kind 3 (a character's PART_80_TAG,
 * 0x0051DB80), kind 5, the records engine functions 51, 52 and 36 make,
 * and the history in a saved game.
 */

#include <string.h>

#include "history.h"
#include "level.h"
#include "object.h"
#include "save.h"
#include "script.h"

#define NATIVE_ADD_MISC 7               /* 0x0051DFFC */
#define NATIVE_MISC_HERE 191            /* 0x0051F2B0 */
#define NATIVE_MISC_IN 192              /* 0x0051F330 */
#define NATIVE_TAKE_MISC 216            /* 0x0051E0F8 */
#define NATIVE_GET_MISC 124             /* 0x0051E200 */
#define NATIVE_PUT_MISC_IN 77           /* 0x00520524 */
#define NATIVE_KEEP_HERE 52             /* 0x0051E2D4 */
#define NATIVE_KEEP_AWAY 51             /* 0x0051E484 */
#define NATIVE_BRING_BACK 36            /* 0x0051E408 */
#define NATIVE_FORGET 68                /* 0x0051DF48 */
#define NATIVE_BRING_ALL_BACK 221       /* 0x0051FA00 */
#define ANYWHERE (-1)                   /* a record for no scene (0x0051E59D) */
#define BRING_BACK_ID_BELOW 0xC70000    /* 0x0051E419 */

#define RECORDS_MAX 0x6E4               /* 0x0051DA11 */
#define MISC_WORDS 3
#define MISC_SIZE 16                    /* the id and its words, as copied out */
#define NAME_NOT_INDEX 1000             /* 0x0051E217: below, an index, not a name */

struct misc {
    int level, scene;
    s32 id;
    s32 words[MISC_WORDS];
};

struct kept {
    int level, scene;
    struct object_record object;
};

/* Newest last: the original searches newest first. Ours keeps the two
 * kinds apart; together they fill the original's records. */
static struct misc s_misc[RECORDS_MAX];
static int s_count;
static struct kept s_kept[RECORDS_MAX];
static int s_kept_count;

static int full(void)
{
    if (s_count + s_kept_count < RECORDS_MAX) {
        return 0;
    }
    slv_log("No Free Links Left In game_history_list_p\n");
    return 1;
}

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

    if (full()) {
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

/* silver.exe 0x0051E078: a misc record of an id at a scene, its words
 * from the second to the fourth of `data`. */
static void add_misc_at(s32 id, const u8 *data, int level, int scene)
{
    struct misc *m;
    int k;

    if (full()) {
        return;
    }
    m = &s_misc[s_count++];
    m->level = level;
    m->scene = scene;
    m->id = id;
    for (k = 0; k < MISC_WORDS; k++) {
        m->words[k] = (s32)rd_u32(data + 4 + 4 * (u32)k);
    }
}

/* Engine function 77 (silver.exe 0x00520524): f77(id, &data, level,
 * scene), by names: the misc record of the id at that scene, the one
 * there before taken out (0x0051E12C). The original stops the game for
 * a level or scene it does not know (0x004BAAB0, 0x004BAB4C). */
static s32 native_put_misc_in(s32 id, s32 data, s32 level_name, s32 scene_name)
{
    const char *l = level_name != 0 ? script_string((u32)level_name) : NULL;
    const char *sc = scene_name != 0 ? script_string((u32)scene_name) : NULL;
    const u8 *p = data != 0 ? script_memory((u32)data, MISC_SIZE) : NULL;
    int level, scene, i;

    if (l == NULL || sc == NULL || p == NULL) {
        slv_log("Ensure Failed. (%s)\n", p == NULL ? "misc_data_p != NULL" : "level_p != NULL");
        return 0;
    }
    if (!level_find(l, sc, &level, &scene)) {
        slv_log("history: no scene %s %s (f%d)\n", l, sc, NATIVE_PUT_MISC_IN);
        return 0;
    }
    if ((i = find(id, level, scene)) >= 0) {
        memmove(&s_misc[i], &s_misc[i + 1], sizeof(s_misc[0]) * (size_t)(s_count - i - 1));
        s_count--;
    }
    add_misc_at(id, p, level, scene);
    return 0;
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

/* silver.exe 0x0051F1F4: whether an object has a record at a scene. */
static int kept_at(u32 id, int level, int scene)
{
    int i;

    for (i = 0; i < s_kept_count; i++) {
        if (s_kept[i].object.id == id && s_kept[i].level == level && s_kept[i].scene == scene) {
            return 1;
        }
    }
    return 0;
}

/* silver.exe 0x0051E5B4 history_keep_object: an object's record, once
 * for a scene (as many as asked for ANYWHERE). Not done: its kind 3
 * record (0x0051DB80). */
static void keep(int index, int level, int scene)
{
    struct object_record r;

    if (!object_record(index, &r) || (kept_at(r.id, level, scene) && (level != ANYWHERE || scene != ANYWHERE))
        || full()) {
        return;
    }
    s_kept[s_kept_count].level = level;
    s_kept[s_kept_count].scene = scene;
    s_kept[s_kept_count].object = r;
    s_kept_count++;
}

void history_keep_at(int index, int level, int scene, const s32 place[4])
{
    int before = s_kept_count, i;

    keep(index, level, scene);
    if (s_kept_count > before) {
        for (i = 0; i < 3; i++) {
            s_kept[before].object.at[i] = place[i];
        }
        s_kept[before].object.angle = place[3];
    }
}

/* silver.exe 0x0051DA64: the scene's inanimate objects kept. */
void history_leave_scene(int level, int scene)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) == 'B') {
            keep(i, level, scene);
        }
    }
}

/* A character from a script, or -1 with the original's message. */
static int character_index(s32 object, int fn)
{
    int index = object != 0 ? object_index((u32)object) : -1;

    if (index < 0 || object_kind(index) == 0) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", fn);
        return -1;
    }
    return index;
}

/* silver.exe 0x0051E2D4: f52(character), kept for the scene it is in. */
static s32 native_keep_here(s32 object, s32 b, s32 c, s32 d)
{
    int index = character_index(object, NATIVE_KEEP_HERE);

    (void)b; (void)c; (void)d;
    if (index >= 0) {
        keep(index, script_variable(SCRIPT_VAR_LEVEL), script_variable(SCRIPT_VAR_SCENE));
    }
    return 0;
}

/* silver.exe 0x0051E484: f51(character), kept for no scene, to come
 * back by engine function 36. */
static s32 native_keep_away(s32 object, s32 b, s32 c, s32 d)
{
    int index = character_index(object, NATIVE_KEEP_AWAY);

    (void)b; (void)c; (void)d;
    if (index >= 0) {
        keep(index, ANYWHERE, ANYWHERE);
    }
    return 0;
}

/* silver.exe 0x0051E408, 0x0051EA5C: f36(id), the character kept for no
 * scene with that id made again here. As in the original, every record
 * for no scene goes from the history, not only its own. */
static s32 native_bring_back(s32 id, s32 b, s32 c, s32 d)
{
    int i, j = 0;

    (void)b; (void)c; (void)d;
    if (id >= BRING_BACK_ID_BELOW) {
        slv_log("f%d: id 0x%x out of range\n", NATIVE_BRING_BACK, (unsigned)id);
        return 0;
    }
    for (i = s_kept_count - 1; i >= 0; i--) {
        if (s_kept[i].level == ANYWHERE && s_kept[i].scene == ANYWHERE && s_kept[i].object.id == (u32)id) {
            object_restore(&s_kept[i].object);
        }
    }
    for (i = 0; i < s_kept_count; i++) {
        if (s_kept[i].level != ANYWHERE || s_kept[i].scene != ANYWHERE) {
            s_kept[j++] = s_kept[i];
        }
    }
    s_kept_count = j;
    return 0;
}

/* silver.exe 0x0051FA00: f221(), every record kept for no scene taken
 * from the history and its character made again here (the outro brings
 * back the heroes Nether set aside). Not done: kind 3's records. */
static s32 native_bring_all_back(s32 a, s32 b, s32 c, s32 d)
{
    int i, j = 0;

    (void)a; (void)b; (void)c; (void)d;
    for (i = s_kept_count - 1; i >= 0; i--) {
        if (s_kept[i].level == ANYWHERE && s_kept[i].scene == ANYWHERE) {
            object_restore(&s_kept[i].object);
        }
    }
    for (i = 0; i < s_kept_count; i++) {
        if (s_kept[i].level != ANYWHERE || s_kept[i].scene != ANYWHERE) {
            s_kept[j++] = s_kept[i];
        }
    }
    s_kept_count = j;
    return 0;
}

/* silver.exe 0x0051DC20: the objects kept for the scene made again, the
 * newest first, and their records taken from the history. */
void history_enter_scene(int level, int scene)
{
    int i, j = 0;

    for (i = s_kept_count - 1; i >= 0; i--) {
        if (s_kept[i].level == level && s_kept[i].scene == scene) {
            object_restore(&s_kept[i].object);
        }
    }
    for (i = 0; i < s_kept_count; i++) {
        if (s_kept[i].level != level || s_kept[i].scene != scene) {
            s_kept[j++] = s_kept[i];
        }
    }
    s_kept_count = j;
}

/* silver.exe 0x0051DF48: f68(), every record is dropped, before the way
 * to Nether. */
static s32 native_forget(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    s_count = 0;
    s_kept_count = 0;
    return 0;
}

void history_new_game(void)
{
    s_count = 0;
    s_kept_count = 0;
    script_set_native(NATIVE_ADD_MISC, native_add_misc);
    script_set_native(NATIVE_MISC_HERE, native_misc_here);
    script_set_native(NATIVE_MISC_IN, native_misc_in);
    script_set_native(NATIVE_PUT_MISC_IN, native_put_misc_in);
    script_set_native(NATIVE_TAKE_MISC, native_take_misc);
    script_set_native(NATIVE_GET_MISC, native_get_misc);
    script_set_native(NATIVE_KEEP_HERE, native_keep_here);
    script_set_native(NATIVE_KEEP_AWAY, native_keep_away);
    script_set_native(NATIVE_BRING_ALL_BACK, native_bring_all_back);
    script_set_native(NATIVE_BRING_BACK, native_bring_back);
    script_set_native(NATIVE_FORGET, native_forget);
}

void history_free(void)
{
    s_count = 0;
    s_kept_count = 0;
    script_set_native(NATIVE_ADD_MISC, NULL);
    script_set_native(NATIVE_MISC_HERE, NULL);
    script_set_native(NATIVE_MISC_IN, NULL);
    script_set_native(NATIVE_PUT_MISC_IN, NULL);
    script_set_native(NATIVE_TAKE_MISC, NULL);
    script_set_native(NATIVE_GET_MISC, NULL);
    script_set_native(NATIVE_KEEP_HERE, NULL);
    script_set_native(NATIVE_KEEP_AWAY, NULL);
    script_set_native(NATIVE_BRING_BACK, NULL);
    script_set_native(NATIVE_FORGET, NULL);
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_HISTORY "HIST"

static void save_record(struct save_out *out, const struct object_record *r)
{
    int i;

    save_u32(out, r->flags);
    save_u32(out, r->start_word);
    save_u32(out, r->flags18);
    save_u32(out, r->flags1c);
    save_u32(out, r->id);
    for (i = 0; i < 3; i++) {
        save_s32(out, r->at[i]);
    }
    save_s32(out, r->angle);
    save_u32(out, r->stats_4);
    save_u32(out, r->hit_points);
    save_u32(out, r->stats_20);
    save_u32(out, r->part80);
    for (i = 0; i < OBJECT_RECORD_EQUIPPED; i++) {
        save_s32(out, r->equipped[i]);
    }
    save_u32(out, r->ai_mask);
    save_s32(out, r->ai_variant);
    for (i = 0; i < OBJECT_RECORD_ITEMS * 2; i++) {
        save_s32(out, r->items[i]);
    }
}

static void load_record(struct save_in *in, struct object_record *r)
{
    int i;

    r->flags = load_u32(in);
    r->start_word = load_u32(in);
    r->flags18 = load_u32(in);
    r->flags1c = load_u32(in);
    r->id = load_u32(in);
    for (i = 0; i < 3; i++) {
        r->at[i] = load_s32(in);
    }
    r->angle = load_s32(in);
    r->stats_4 = load_u32(in);
    r->hit_points = load_u32(in);
    r->stats_20 = load_u32(in);
    r->part80 = load_u32(in);
    for (i = 0; i < OBJECT_RECORD_EQUIPPED; i++) {
        r->equipped[i] = load_s32(in);
    }
    r->ai_mask = load_u32(in);
    r->ai_variant = load_s32(in);
    for (i = 0; i < OBJECT_RECORD_ITEMS * 2; i++) {
        r->items[i] = load_s32(in);
    }
}

void history_save(struct save_out *out)
{
    int i, j;

    save_chunk_begin(out, SAVE_HISTORY);
    save_u32(out, (u32)s_count);
    for (i = 0; i < s_count; i++) {
        save_s32(out, s_misc[i].level);
        save_s32(out, s_misc[i].scene);
        save_s32(out, s_misc[i].id);
        for (j = 0; j < MISC_WORDS; j++) {
            save_s32(out, s_misc[i].words[j]);
        }
    }
    save_u32(out, (u32)s_kept_count);
    for (i = 0; i < s_kept_count; i++) {
        save_s32(out, s_kept[i].level);
        save_s32(out, s_kept[i].scene);
        save_record(out, &s_kept[i].object);
    }
    save_chunk_end(out);
}

int history_load_saved(struct save_in *in)
{
    int i, j;

    if (!save_chunk(in, SAVE_HISTORY)) {
        return 0;
    }
    s_count = (int)load_count(in, RECORDS_MAX);
    for (i = 0; i < s_count; i++) {
        s_misc[i].level = load_s32(in);
        s_misc[i].scene = load_s32(in);
        s_misc[i].id = load_s32(in);
        for (j = 0; j < MISC_WORDS; j++) {
            s_misc[i].words[j] = load_s32(in);
        }
    }
    s_kept_count = (int)load_count(in, RECORDS_MAX - (u32)s_count);
    for (i = 0; i < s_kept_count; i++) {
        s_kept[i].level = load_s32(in);
        s_kept[i].scene = load_s32(in);
        load_record(in, &s_kept[i].object);
    }
    return !in->failed;
}
