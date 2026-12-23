/*
 * potion.c - the potions that last a while (potion.h).
 *
 * The one working is kept in part +0x80 at +0x8C (0x005259BC): the ticks
 * left, by how many hundredths, the level it was reckoned at, two parts
 * of its look, and which. While it works the character's +0x18 has 0x20.
 * Not done: the drinking (char_drink 0x0052478C): it works at once.
 */

#include "control.h"
#include "glow.h"
#include "object.h"
#include "potion.h"
#include "script.h"

#define POTION 0x8C
#define POTION_LEFT 0x00
#define POTION_SHARE 0x04
#define POTION_LEVEL 0x08
#define POTION_WHICH 0x14
#define FLAGS_18_POTION 0x20u
#define NO_LEVEL 0xFFFFFFFFu
#define ENTRY_WHICH 0x34
#define ENTRY_SHARE 0x50
#define ENTRY_TICKS 0x54
#define STATS_LEVEL 0x04
#define STATS_STRENGTH 0x08
#define STATS_STRENGTH_BASE 0xAC
#define HUNDREDTHS 100.0f               /* 0x00587B7C */
#define LEVEL_GAIN 0.3                  /* 0x00587B84 */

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

static u32 potion_of(u32 character)
{
    u32 part = get(character + OBJECT_PART_80);

    return part != 0 ? part + POTION : 0;
}

/* The end of one: the strength is its level's again (0x00525D0C). */
static void run_out(u32 character, u32 p)
{
    u32 stats = get(character + OBJECT_STATS);

    if (get(p + POTION_WHICH) == POTION_STRENGTH) {
        float strength = (float)(s32)get(stats + STATS_STRENGTH_BASE);
        s32 i;

        for (i = 1; i < (s32)get(stats + STATS_LEVEL); i++) {
            strength = (float)(strength * LEVEL_GAIN + strength);
        }
        put(stats + STATS_STRENGTH, (u32)(s32)strength);
    }
    glow_end(object_index(character));
    put(p + POTION_LEFT, 0);
    put(p + POTION_WHICH, 0);
    put(character + OBJECT_FLAGS_18, get(character + OBJECT_FLAGS_18) & ~FLAGS_18_POTION);
    slv_log("potion: %s's runs out\n", (const char *)script_memory(character + OBJECT_NAME, 1));
}

/* silver.exe 0x00525BB0: the strength raised, again when the level
 * changes. */
static void strengthen(u32 character, u32 p)
{
    u32 stats = get(character + OBJECT_STATS);

    if (get(p + POTION_LEVEL) != get(stats + STATS_LEVEL)) {
        float by = (float)(s32)get(p + POTION_SHARE) / HUNDREDTHS + 1.0f;

        put(stats + STATS_STRENGTH, (u32)(s32)((float)(s32)get(stats + STATS_STRENGTH) * by));
        put(p + POTION_LEVEL, get(stats + STATS_LEVEL));
    }
}

int potion_lasts(u32 which)
{
    return which == POTION_STRENGTH || which == POTION_ARMOUR || which == POTION_PROTECTION || which == POTION_ETHEREAL;
}

int potion_drink(u32 character, u32 entry)
{
    u32 p = potion_of(character), which = get(entry + ENTRY_WHICH);

    if (p == 0 || !potion_lasts(which)) {
        return 0;
    }
    if (get(p + POTION_LEFT) != 0) {
        run_out(character, p);          /* 0x005252E8 */
    }
    put(p + POTION_WHICH, which);
    if (which != POTION_ETHEREAL) {
        put(p + POTION_LEFT, get(entry + ENTRY_TICKS));
        put(p + POTION_SHARE, get(entry + ENTRY_SHARE));
        put(p + POTION_LEVEL, NO_LEVEL);
        put(character + OBJECT_FLAGS_18, get(character + OBJECT_FLAGS_18) | FLAGS_18_POTION);
        glow_start(object_index(character), (int)get(p + POTION_LEFT),
                   which == POTION_STRENGTH ? GLOW_STRENGTH : which == POTION_ARMOUR ? GLOW_ARMOUR : GLOW_PROTECTION);
        if (which == POTION_STRENGTH) {
            strengthen(character, p);
        }
    }
    slv_log("potion: %s drinks 0x%x, for %d ticks\n", (const char *)script_memory(character + OBJECT_NAME, 1),
            (unsigned)which, (int)get(p + POTION_LEFT));
    return 1;
}

u32 potion_on(u32 character)
{
    u32 p = potion_of(character);

    return p != 0 && get(p + POTION_LEFT) != 0 ? get(p + POTION_WHICH) : 0;
}

void potion_tick(void)
{
    int i;

    if (control_mode() == CONTROL_2 || control_mode() == CONTROL_DIALOG) {
        return;                         /* control_lets_time_run 0x004B69D4 */
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i), p;

        if (address == 0 || !(get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO) || (p = potion_of(address)) == 0
            || get(p + POTION_LEFT) == 0) {
            continue;
        }
        if (get(p + POTION_WHICH) == POTION_STRENGTH) {
            strengthen(address, p);
        }
        put(p + POTION_LEFT, get(p + POTION_LEFT) - 1);
        if (get(p + POTION_LEFT) == 0) {
            run_out(address, p);
        }
    }
}
