/*
 * door.c - the scene's doors (door.h).
 */

#include "ai.h"
#include "door.h"
#include "movement.h"
#include "level.h"
#include "object.h"
#include "pie.h"
#include "script.h"
#include "use.h"

/* A lock (chars/door_key.sct, 0x28 bytes each, to a first word of 0). */
#define LOCK_SIZE 0x28
#define LOCK_LEVEL_NAME 0x00
#define LOCK_SCENE_NAME 0x04
#define LOCK_DOOR 0x08
#define LOCK_KEY 0x0C                   /* the key's item index */
#define LOCK_POINT 0x10                 /* where the hero stands to unlock, whole numbers */
#define LOCK_LEVEL 0x1C                 /* the level's index, set at a new game */
#define LOCK_SCENE 0x20                 /* and the scene's */
#define LOCK_FLAGS 0x24
#define LOCK_USABLE 0x01                /* 0x004BADB7: a key opens it */
#define LOCKS_MAX 64                    /* ours: the data has 20 */
#define SOUND_UNLOCKED 0xE3             /* 0x0053B458 */
#define NATIVE_SFX_PLAY 162             /* 0x00410E74 */

#define DOOR_LETTERS 8              /* 0x0053B6D8: A to H */
#define BEHAVIOUR_9 9                   /* AI +0x678, its record's running word (0x004BA5B7) */
#define FLAGS_FLIES 0x40000u            /* +0x20 (+0x22 bit 4): it flies */
#define PART_7C_F8 0xF8                 /* set with flying (0x004A48E6, 0x004C4EB9) and 0x0048FC52; not known */

static u32 word(u32 address);

static u32 s_entry;                 /* 0x00691668: the scene's entry */
static unsigned s_ticks;
static int s_cleared;
static int s_turn;                      /* 0x0056B7CC: the enemy weighed */
static int s_harmless;                  /* 0x0056B7D0: those found harmless this round */

/* A door's flags word in the scene's entry, or NULL. */
static u8 *flags_word(int letter)
{
    return s_entry != 0 && letter >= 0 && letter < DOOR_LETTERS
               ? script_memory(s_entry + SCENE_ENTRY_DOORS + 4 * (u32)letter, 4)
               : NULL;
}

static void set_flags(int letter, int flags)
{
    u8 *p = flags_word(letter);

    if (p != NULL) {
        wr_u32(p, (u32)flags);
    }
}

/* silver.exe 0x0053B6D8 doors_unclear, 0x0053C94C (its last part) */
void door_enter_scene(u32 entry, int letter)
{
    int i;

    s_entry = entry;
    for (i = 0; i < DOOR_LETTERS; i++) {
        set_flags(i, door_flags(i) & ~DOOR_CLEARED);
    }
    if (letter >= 0 && letter < DOOR_LETTERS) {
        set_flags(letter, door_flags(letter) | DOOR_CLEARED);
    }
    s_ticks = 0;
    s_cleared = 0;
    s_turn = 0;
    s_harmless = 0;
}

/* silver.exe 0x0053B488 door_clear_tick(1), 0x0053B6D8 doors_unclear */
void door_enemy_came(void)
{
    int i;

    for (i = 0; i < DOOR_LETTERS; i++) {
        set_flags(i, door_flags(i) & ~DOOR_CLEARED);
    }
    s_ticks = 0;
    s_cleared = 0;
    s_turn = 0;
    s_harmless = 0;
}

/* silver.exe 0x0053B63C doors_clear */
static void clear_all(void)
{
    int i;

    for (i = 0; i < DOOR_LETTERS; i++) {
        if (!(door_flags(i) & DOOR_STAYS)) {
            set_flags(i, door_flags(i) | DOOR_CLEARED);
        }
    }
}

/* silver.exe 0x004BA578: 1 while an enemy can come at the first hero:
 * it runs behaviour 9, flies, or has a path to the hero. */
static int threat(int enemy)
{
    u32 address = object_address(enemy), part;
    int hero = object_hero(0);

    if (hero < 0) {
        return 1;
    }
    part = word(address + OBJECT_PART_7C);
    return (ai_running_mask(address) & (1u << BEHAVIOUR_9)) || (word(address + OBJECT_FLAGS) & FLAGS_FLIES)
        || (part != 0 && word(part + PART_7C_F8) != 0) || movement_can_reach(enemy, hero);
}

/* silver.exe 0x0053B488 door_clear_tick: every 32 ticks one enemy in
 * turn is weighed; the doors clear once the enemies counted harmless
 * in a round make all of them. The heroes' part at 0x0053B59F (their
 * model's +0xA8) is not done. */
void door_tick(void)
{
    int count = object_enemy_count();

    s_ticks++;
    if (s_ticks % DOOR_CLEAR_TICKS != 0 || s_cleared) {
        return;
    }
    if (count == s_harmless) {
        clear_all();
        s_cleared = 1;
        return;
    }
    if (count == 0) {
        return;                         /* 0x0053B513: no enemy to weigh */
    }
    if (++s_turn >= count) {
        s_turn = 0;
        s_harmless = 0;
    }
    if (!threat(object_enemy(s_turn))) {
        s_harmless++;
    }
}

int door_flags(int letter)
{
    const u8 *p = flags_word(letter);

    return p != NULL ? (int)rd_u32(p) : 0;
}

static u32 word(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static void put(u32 address, u32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, value);
    }
}

/* silver.exe 0x004BAC9C: each lock's level and scene found by name, and
 * its door locked in that scene's entry. */
void door_lock_all(void)
{
    u32 lock = (u32)script_variable(SCRIPT_VAR_DOOR_KEYS);
    int n, level, scene;

    for (n = 0; lock != 0 && n < LOCKS_MAX && word(lock) != 0; n++, lock += LOCK_SIZE) {
        const char *l = script_string(word(lock + LOCK_LEVEL_NAME)), *s = script_string(word(lock + LOCK_SCENE_NAME));
        u32 entry, door = word(lock + LOCK_DOOR);

        if (l == NULL || s == NULL || !level_find(l, s, &level, &scene)
            || (entry = level_scene_entry(level, scene)) == 0 || door > SCENE_ENTRY_DOOR_LAST) {
            slv_log("door_key: lock %d is not in the level table\n", n);
            continue;
        }
        put(lock + LOCK_LEVEL, (u32)level);
        put(lock + LOCK_SCENE, (u32)scene);
        put(entry + SCENE_ENTRY_DOORS + 4 * door, word(entry + SCENE_ENTRY_DOORS + 4 * door) | DOOR_LOCKED);
    }
}

/* silver.exe 0x004BAE34: the scene's lock on a door, or 0. */
static u32 lock_of(int letter)
{
    u32 lock = (u32)script_variable(SCRIPT_VAR_DOOR_KEYS);
    int n;

    for (n = 0; lock != 0 && n < LOCKS_MAX && word(lock) != 0; n++, lock += LOCK_SIZE) {
        if ((s32)word(lock + LOCK_LEVEL) == script_variable(SCRIPT_VAR_LEVEL)
            && (s32)word(lock + LOCK_SCENE) == script_variable(SCRIPT_VAR_SCENE)
            && (s32)word(lock + LOCK_DOOR) == letter) {
            return lock;
        }
    }
    return 0;
}

/* silver.exe 0x004BAD2C and 0x004BAD90: the first selected hero with
 * a key to the door walks to the lock with it. */
static int try_keys(int letter)
{
    u32 lock = lock_of(letter), key;
    int n, hero;

    if (lock == 0 || !(word(lock + LOCK_FLAGS) & LOCK_USABLE)) {
        return 0;
    }
    for (n = 0; (hero = object_selected(n)) >= 0; n++) {
        if ((key = pie_free_item_of(object_address(hero), (int)word(lock + LOCK_KEY))) != 0) {
            float at[3];
            int i;

            for (i = 0; i < 3; i++) {
                at[i] = (float)(s32)word(lock + LOCK_POINT + 4 * (u32)i);
            }
            return use_unlock(hero, at, letter, key);
        }
    }
    return 0;
}

/* silver.exe 0x0053B3A0: the hero came to the lock with the key. */
void door_unlock(int letter, int hero, u32 key)
{
    u32 address = object_address(hero), model;

    if (!(door_flags(letter) & DOOR_LOCKED)) {
        return;
    }
    set_flags(letter, door_flags(letter) & ~DOOR_LOCKED);
    slv_log("Door unlocked...\n");
    pie_remove_item(address, key);      /* 0x0044E694 pie_take_away */
    pie_item_free(key);
    model = word(address + OBJECT_MODEL);
    script_call(NATIVE_SFX_PLAY, SOUND_UNLOCKED, 0, 0, model != 0 ? (s32)(model + MODEL_POSITION) : 0);
}

/* silver.exe 0x0053AAB4 door_use */
int door_use(const struct scenemap_door *door)
{
    int flags = door_flags(door->letter);

    if (flags & DOOR_SECRET) {
        return 0;
    }
    script_set_variable(SCRIPT_VAR_DOOR_USED, door->letter);
    if ((flags & DOOR_LOCKED) && (flags & DOOR_CLEARED) && !try_keys(door->letter)) {
        u32 lock = lock_of(door->letter);

        slv_log("door %c: locked (key %d)\n", 'A' + door->letter, lock != 0 ? (int)word(lock + LOCK_KEY) : -1);
    }
    return !(flags & DOOR_LOCKED) && (flags & DOOR_CLEARED);
}
