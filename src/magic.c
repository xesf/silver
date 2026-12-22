/*
 * magic.c - the magic orbs (magic.h): the original's magic.c and the
 * bolt of char.c's char_fire_magic_bolt.
 */
#include "magic.h"

#include "object.h"
#include "projectile.h"
#include "pie.h"
#include "sfx.h"
#include "script.h"

#define PART_70_WEAPON 0xF0             /* the item held ready */
#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_OBJECT_LEVEL 0x154         /* an orb's magic level, 1 to 3 */
#define ITEM_KIND 0x04
#define ITEM_CODE 0x34
#define ITEM_STATS 0x50
#define KIND_MAGIC 6
#define STATS_COST 0x00                 /* the first cost table, a word a level */
#define STATS_COST_SECOND 0x0C
#define STATS_LEVELS 0x18               /* the level entries, a pointer a level */
#define LEVEL_FLAGS 0x08
#define LEVEL_MIN 1
#define LEVEL_MAX 3
#define CHAR_STATS_MAGIC 0x20           /* part +0x6C's magic points */
#define CHAR_STATS_MAGIC_MOST 0x28
#define FLAGS_18_NO_MAGIC 0x100u        /* +0x19 bit 1: it may not cast (0x00520BCB) */

/* 0x005600F4: magic costs nothing. Never set in the game we know. */
static const int s_free_magic = 0;

static u32 get(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

static void put(u32 address, u32 value)
{
    u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    if (p != NULL) {
        wr_u32(p, value);
    }
}

/* silver.exe 0x00521F78 */
u32 magic_orb(u32 character)
{
    u32 part = character != 0 ? get(character + OBJECT_PART_70) : 0, item = part != 0 ? get(part + PART_70_WEAPON) : 0;

    return item != 0 && get(get(item + ITEM_OBJECT_ENTRY) + ITEM_KIND) == KIND_MAGIC ? item : 0;
}

int magic_code(u32 orb)
{
    return orb != 0 ? (int)get(get(orb + ITEM_OBJECT_ENTRY) + ITEM_CODE) : 0;
}

int magic_level(u32 orb)
{
    s32 level = orb != 0 ? (s32)get(orb + ITEM_OBJECT_LEVEL) : 0;

    if (level < LEVEL_MIN || level > LEVEL_MAX) {
        slv_log("Magic level should be 1-3\n");
        return 0;
    }
    return (int)level;
}

static u32 stats_of(u32 orb)
{
    return get(get(orb + ITEM_OBJECT_ENTRY) + ITEM_STATS);
}

static s32 cost(u32 orb, int table, int level)
{
    u32 at = stats_of(orb) + (u32)(level - 1) * 4;

    return (s32)get(at + (table == MAGIC_COST_SECOND ? STATS_COST_SECOND : STATS_COST));
}

/* silver.exe 0x00520AB0 */
int magic_can_cast(u32 character, u32 orb, int table)
{
    int level = magic_level(orb);

    if (get(character + OBJECT_FLAGS_18) & FLAGS_18_NO_MAGIC) {
        return 0;
    }
    if ((get(character + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) || s_free_magic) {
        return 1;
    }
    return level != 0 && (s32)get(get(character + OBJECT_STATS) + CHAR_STATS_MAGIC) - cost(orb, table, level) >= 0;
}

/* silver.exe 0x00521888, its points taken as char_add_magic does: never
 * below 0 (ours: the original's char_add_magic is not read). */
void magic_spend(u32 character, u32 orb, int table)
{
    u32 stats = get(character + OBJECT_STATS);
    int level = magic_level(orb);
    s32 left;

    if (level == 0 || stats == 0) {
        return;
    }
    slv_log("%d magic used\n", (int)cost(orb, table, level));
    if (s_free_magic) {
        return;
    }
    left = (s32)get(stats + CHAR_STATS_MAGIC) - cost(orb, table, level);
    put(stats + CHAR_STATS_MAGIC, (u32)(left < 0 ? 0 : left));
}

/* silver.exe 0x004D068C: the kinds by code, levels 1 to 3. */
int magic_bolt_kind(int code, int level)
{
    static const struct { int code, kinds[LEVEL_MAX]; } BOLTS[] = {
        { MAGIC_FIRE, { 10, 11, 12 } },
        { MAGIC_EARTH, { 13, 14, 15 } },
        { MAGIC_LIGHTNING, { 16, 17, 18 } },
        { MAGIC_ICE, { 19, 20, 21 } },
        { MAGIC_ACID, { 23, 24, PROJECTILE_SPREAD } },     /* level 3: three of them (0x004F24AC) */
        { MAGIC_LIGHT, { 26, 26, 26 } },
    };
    size_t i;

    if (level < LEVEL_MIN || level > LEVEL_MAX) {
        return -1;
    }
    for (i = 0; i < sizeof(BOLTS) / sizeof(BOLTS[0]); i++) {
        if (BOLTS[i].code == code) {
            return BOLTS[i].kinds[level - 1];
        }
    }
    if (code != MAGIC_LIFE && code != MAGIC_TIME) {
        slv_log("char_fire_magic_bolt: Illegal magic type\n");
    }
    return -1;
}

#define ORBS 8                          /* items 0 to 7 */
#define VAR_PRACTICE 90                 /* 0x006923D0: a count an orb */
#define ITEM_OBJECT_LEVEL_MOST 0x158    /* the level it has reached; +0x154 the one cast */
#define SOUND_ORB_LEVEL 0xB8            /* 0x005217D8 */

/* Not done: that an orb with an inventory show of its own shows it
 * (show_start). */
void magic_practise(void)
{
    static const int NEEDED[ORBS] = { 140, 140, 130, 120, 110, 90, 70, 0x7FFFFFFF };    /* 0x00569D24 */
    u32 counts = (u32)script_variable(VAR_PRACTICE);
    s32 most = 0;
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i);

        if (address != 0 && (get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO)) {
            most = SLV_MAX(most, (s32)get(get(address + OBJECT_STATS) + CHAR_STATS_MAGIC_MOST));    /* 0x005212E8 */
        }
    }
    for (i = 0; i < ORBS && counts != 0; i++) {
        u32 orb = pie_item_in_global(i), level = orb != 0 ? get(orb + ITEM_OBJECT_LEVEL_MOST) : LEVEL_MAX;
        u32 count = get(counts + 4u * (u32)i) + 1;

        if (level < LEVEL_MIN || level >= LEVEL_MAX) {
            continue;
        }
        put(counts + 4u * (u32)i, count);
        if ((s32)count >= NEEDED[i] && most >= (s32)get(stats_of(orb) + STATS_COST_SECOND + 4 * level)) {
            put(orb + ITEM_OBJECT_LEVEL_MOST, level + 1);
            put(orb + ITEM_OBJECT_LEVEL, level + 1);
            put(counts + 4u * (u32)i, 0);
            sfx_play(SOUND_ORB_LEVEL);
            slv_log("magic: orb %d reaches level %d\n", i, (int)level + 1);
        }
    }
}

int magic_life_heals(int level, int raises)
{
    static const int HEALS[2][LEVEL_MAX] = {
        { 200, 600, 1000 }, { 75, 225, 375 }    /* 0x00569D64, 0x00569D70 */
    };

    return level < LEVEL_MIN || level > LEVEL_MAX ? 0 : HEALS[raises != 0][level - 1];
}

u32 magic_level_flags(u32 orb)
{
    int level = magic_level(orb);
    u32 entry = level != 0 ? get(get(stats_of(orb) + STATS_LEVELS) + (u32)(level - 1) * 4) : 0;

    return entry != 0 ? get(entry + LEVEL_FLAGS) : 0;
}
