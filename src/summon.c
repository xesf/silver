/*
 * summon.c - the golem and the werewolf (summon.h).
 */

#include <string.h>

#include "charanim.h"
#include "combat.h"
#include "items.h"
#include "movement.h"
#include "object.h"
#include "pie.h"
#include "psys.h"
#include "script.h"
#include "summon.h"

#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_POWER_FLAGS 0x16C          /* combat.c's */
#define POWER_CHARGED 0x10u
#define PART_70_WEAPON 0xF0             /* pie.c's EQUIPPED_PROF_2_3 */
#define PART_80_CLASS 0x138             /* the favourites a wolf had (0x005070F5) */
#define PART_80_ITEM 0x13C
#define STATS_LEVEL 0x04
#define STATS_HITS 0x1C
#define STATS_SIGHT 0x3C                /* ai.c's; 0x004F9D40 */
#define STATS_HEARING 0x40
#define STATS_TIME 0x64                 /* the ticks it stays (0x004F9D92) */
#define STATS_FAVOURITE_CLASS 0xD8
#define STATS_FAVOURITE_ITEM 0xDC

#define TEMPLATE_GOLEM 213              /* 0x004F9D16 */
#define GOLEM_BESIDE 20                 /* 0x004F9CD6: x and z from its caller */
#define GOLEM_SENSES 50000              /* it finds every foe */
#define GOLEM_FLAGS_18 0x04000000u      /* +0x1B 4; not known */
#define GOLEM_FLAGS_1C 0x7800u          /* +0x1D 0x78; not known */
#define GOLEM_TIME_UNIT 60              /* 0x004F9D88: its time is in these */
#define STACK_ROW 16                    /* pie.c's SCRIPT_VAR_STACK_ROWS: icon, time, scale, level */
#define STACK_ROW_LEVEL 12
#define SOUND_GOLEM 3                   /* 0x004F9D72 */
#define GEN_GOLEM_ENDS 72               /* 0x004F9E75 */
#define SOUND_GOLEM_ENDS 0x55
#define STATE_DYING 6
#define STATE_STANDING 13

#define GEN_CHANGES 143                 /* 0x005069FD: into the wolf, or back */
#define GEN_CHANGED 140                 /* 0x00507027 */
#define SOUND_WOLF 0xF3                 /* 0x00506A3F */
#define SOUND_WOLF_ENDS 0xF8            /* 0x0050773B */
#define WOLF_LEVELS 2                   /* 0x005070D5 */
#define UNARMED_CLASS 0x10000u          /* 0x0050711C: it fights with its claws */
#define FAVOURITE_NONE 0xFFFFFFFFu
#define FLAGS_18_ONLY_FOOD 0x10000000u  /* pie.c: nothing else is readied */
#define SMOKE 0x0052C4C4u               /* "pantosmoke" */
#define NATIVE_SFX_PLAY 162

enum { WOLF_NONE, WOLF_COMES, WOLF_IS, WOLF_GOES };
static struct {
    u32 address;
    int phase;
} s_wolves[OBJECT_VIEW_MAX];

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

static void sound_at(u32 character, int sound)
{
    script_call(NATIVE_SFX_PLAY, sound, 0, 0, (s32)(get(character + OBJECT_MODEL) + MODEL_POSITION));
}

static void smoke_at(int index)
{
    struct object_view v;

    if (object_view(index, &v)) {
        psys_start(SMOKE, v.position, NULL, 0, 0);
    }
}

/* ---- the golem ----------------------------------------------------------- */

int summon_golem(u32 character, u32 item)
{
    struct object_view v;
    u32 entry = get(item + ITEM_OBJECT_ENTRY), row, golem, stats;
    s32 count = (s32)get(entry + ITEM_STACKED), at[3];
    int i, made;

    if (!object_view(object_index(character), &v) || !combat_use_paid(item, character)) {
        return 0;
    }
    count = count < 1 ? 1 : count > 3 ? 3 : count;
    row = (u32)script_variable(SCRIPT_VAR_STACK_ROWS) + (u32)(count - 1) * STACK_ROW;
    for (i = 0; i < 3; i++) {
        at[i] = (s32)v.position[i] + (i == 1 ? 0 : GOLEM_BESIDE);
    }
    made = object_new_from_template(TEMPLATE_GOLEM, at);
    if (made < 0) {
        return 0;
    }
    golem = object_address(made);
    stats = get(golem + OBJECT_STATS);
    put(golem + OBJECT_FLAGS, get(golem + OBJECT_FLAGS) | SUMMON_GOLEM_FLAGS);
    put(golem + OBJECT_FLAGS_18, get(golem + OBJECT_FLAGS_18) | GOLEM_FLAGS_18);
    put(golem + OBJECT_FLAGS_1C, get(golem + OBJECT_FLAGS_1C) | GOLEM_FLAGS_1C);
    object_set_level(made, (int)get(row + STACK_ROW_LEVEL));
    put(stats + STATS_SIGHT, GOLEM_SENSES);
    put(stats + STATS_HEARING, GOLEM_SENSES);
    put(stats + STATS_TIME, get(row + 4) * GOLEM_TIME_UNIT);
    smoke_at(made);
    sound_at(golem, SOUND_GOLEM);
    slv_log("summon: a golem of level %d for %d ticks\n", (int)get(row + STACK_ROW_LEVEL), (int)get(stats + STATS_TIME));
    return 1;
}

static void golem_tick(int index, u32 golem)
{
    u32 stats = get(golem + OBJECT_STATS);
    s32 left = (s32)get(stats + STATS_TIME);

    if (left > 0) {
        put(stats + STATS_TIME, (u32)--left);
        if (left > 0) {
            return;
        }
        put(stats + STATS_HITS, 1);
        combat_stop(index);
        if (combat_play_general(index, GEN_GOLEM_ENDS, STATE_DYING)) {
            sound_at(golem, SOUND_GOLEM_ENDS);
            return;
        }
    }
    if (left <= 0 && !combat_busy(index)) {
        slv_log("summon: the golem goes\n");
        object_remove(index);           /* 0x004F9EC0 */
    }
}

/* ---- the werewolf -------------------------------------------------------- */

void summon_wolf(u32 character)
{
    int index = object_index(character);

    if (index < 0 || index >= OBJECT_VIEW_MAX) {
        return;
    }
    s_wolves[index].address = character;
    s_wolves[index].phase = WOLF_COMES;
    put(character + OBJECT_FLAGS_18, get(character + OBJECT_FLAGS_18) | FLAGS_18_ONLY_FOOD);
    combat_stop(index);
    combat_play_general(index, GEN_CHANGES, STATE_STANDING);
    smoke_at(index);
    sound_at(character, SOUND_WOLF);
}

/* 0x00507088: the change itself, both ways (0x00507950). */
static void change(int index, u32 character, u32 looks)
{
    u32 stats = get(character + OBJECT_STATS), part80 = get(character + OBJECT_PART_80);
    int level = (int)get(stats + STATS_LEVEL);

    object_disguise(index, looks);
    if (looks != 0) {
        object_set_level(index, level + WOLF_LEVELS);
        put(part80 + PART_80_CLASS, get(stats + STATS_FAVOURITE_CLASS));
        put(part80 + PART_80_ITEM, get(stats + STATS_FAVOURITE_ITEM));
        put(stats + STATS_FAVOURITE_CLASS, UNARMED_CLASS);
        put(stats + STATS_FAVOURITE_ITEM, FAVOURITE_NONE);
    } else {
        put(character + OBJECT_FLAGS_18, get(character + OBJECT_FLAGS_18) & ~FLAGS_18_ONLY_FOOD);
        object_set_level(index, level - WOLF_LEVELS);
        put(stats + STATS_FAVOURITE_CLASS, get(part80 + PART_80_CLASS));
        put(stats + STATS_FAVOURITE_ITEM, get(part80 + PART_80_ITEM));
    }
    combat_play_general(index, GEN_CHANGED, STATE_STANDING);
}

static u32 amulet_of(u32 character)
{
    u32 item = get(get(character + OBJECT_PART_70) + PART_70_WEAPON);

    return item != 0 && get(get(item + ITEM_OBJECT_ENTRY) + ITEM_KIND) == ITEM_KIND_WOLF ? item : 0;
}

static void wolf_tick(int index, u32 character)
{
    u32 item = amulet_of(character);

    if (s_wolves[index].address != character) {
        /* A saved game's wolf goes on. */
        s_wolves[index].address = character;
        s_wolves[index].phase = object_disguised(index) ? WOLF_IS : WOLF_COMES;
    }
    switch (s_wolves[index].phase) {
    case WOLF_COMES:
        if (!combat_busy(index)) {
            change(index, character, item != 0 ? get(get(item + ITEM_OBJECT_ENTRY) + ITEM_LOOKS) : 0);
            s_wolves[index].phase = WOLF_IS;
        }
        break;
    case WOLF_IS:                       /* 0x00507692: until it is spent */
        if (combat_busy(index) || get(character + OBJECT_STATE) == STATE_DYING
            || (item != 0 && (get(item + ITEM_POWER_FLAGS) & POWER_CHARGED))) {
            break;
        }
        combat_stop(index);
        combat_play_general(index, GEN_CHANGES, STATE_STANDING);     /* 0x005076D0 */
        smoke_at(index);
        sound_at(character, SOUND_WOLF_ENDS);
        s_wolves[index].phase = WOLF_GOES;
        break;
    case WOLF_GOES:
        if (!combat_busy(index)) {
            pie_take_off(character, item);
            change(index, character, 0);
            s_wolves[index].address = 0;
            s_wolves[index].phase = WOLF_NONE;
        }
        break;
    default:
        break;
    }
}

void summon_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 character = object_address(i);

        if (character == 0) {
            s_wolves[i].address = 0;
            continue;
        }
        if ((get(character + OBJECT_FLAGS) & SUMMON_GOLEM_FLAGS) == SUMMON_GOLEM_FLAGS) {
            golem_tick(i, character);
        } else if (amulet_of(character) != 0 && (get(character + OBJECT_FLAGS) & OBJECT_FLAG_HERO)) {
            wolf_tick(i, character);
        }
    }
}

void summon_leave_scene(void)
{
    memset(s_wolves, 0, sizeof(s_wolves));
}
