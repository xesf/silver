/*
 * charfx.c - what is unseen, and the worn rings and amulets (charfx.h).
 *
 * Engine function 170 hides a chest: its polygons show the picture behind
 * them a few pixels off (0x00404B33, the span 0x00405314), and it does
 * not open. The Amulet of Seeing, worn by anybody, shows them again.
 */

#include <math.h>
#include <string.h>

#include "actors.h"
#include "charfx.h"
#include "clock.h"
#include "fxscript.h"
#include "items.h"
#include "object.h"
#include "pie.h"
#include "script.h"

#define PART_70_WORN 0xFC               /* pie.c's EQUIPPED_PROF_4_6 */
#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_POWER_FLAGS 0x16C          /* combat.c keeps it charged */
#define POWER_CHARGED 0x10u
/* The worn items, by the entry's ITEM_ICON (0x004FCE03). */
#define ICON_INVISIBILITY 0x36u
#define ICON_SEEING 0x38u
#define ICON_RESIST_MAGIC 0x3Au

#define FLAGS_18_UNSEEN 0x40u           /* ai.c: it is not sensed */
#define FLAGS_18_RESISTS_MAGIC 0x80u    /* modify_damage 0x004E32C6 */
#define FLAGS_1C_SHOWN 0x40u            /* an amulet has shown it */
#define FLAGS_1C_HIDDEN 0x400000u       /* function 170's: a chest that does not open */

#define NATIVE_SFX_PLAY 162             /* 0x00410E74 sfx_play */
#define SOUND_TAKEN_OFF 0x6F            /* 0x004FD1DA */
#define FXSCRIPT_SHOWN 18               /* 0x004E9E8D: from faint to solid */

/* 0x004E9978: the two distances swing, each at its pace. */
#define HAZE_TURN 92160.0               /* 0x00632E7C's full turn */
#define HAZE_LOW_STEP 512.0             /* 0x005845C4 */
#define HAZE_HIGH_STEP 284.751951872    /* 0x005845D0 */
#define HAZE_LOW 2.0f                   /* 0x005845B0 */
#define HAZE_HIGH 4.1f                  /* 0x005845B8 */
#define HAZE_LESS 0.01f                 /* 0x005845A8, a tick as it is shown */
#define TURN 6.283185307179586

static struct {
    u32 address, icon;                  /* what it wore at the last tick */
    float less;                         /* of the haze, as a chest is shown */
    int flash;                          /* ticks to go (+0x1B bit 0x80 meanwhile) */
} s_of[OBJECT_VIEW_MAX];

static u32 get(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

static void put(u32 address, u32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, value);
    }
}

static u32 worn_by(u32 character)
{
    return get(get(character + OBJECT_PART_70) + PART_70_WORN);
}

static u32 icon_of(u32 item)
{
    return item != 0 ? get(get(item + ITEM_OBJECT_ENTRY) + ITEM_ICON) : 0;
}

int charfx_resists_magic(u32 character)
{
    return character != 0 && (get(character + OBJECT_FLAGS_18) & FLAGS_18_RESISTS_MAGIC) != 0;
}

int charfx_unseen(u32 character)
{
    return character != 0 && (get(character + OBJECT_FLAGS_18) & FLAGS_18_UNSEEN) != 0;
}

int charfx_haze(int index, float *low, float *high)
{
    u32 address = object_address(index);
    double t = (double)g_tick_count;
    float left;

    if (address == 0) {
        return 0;
    }
    if (!(get(address + OBJECT_FLAGS_1C) & FLAGS_1C_HIDDEN)
        && !(s_of[index].address == address && s_of[index].icon == ICON_INVISIBILITY)) {
        return 0;
    }
    left = s_of[index].address == address ? 1.0f - s_of[index].less : 1.0f;
    /* Ours: all swing together, by the tick count. */
    *low = ((float)sin(fmod(t * HAZE_LOW_STEP, HAZE_TURN) / HAZE_TURN * TURN) + HAZE_LOW) * left;
    *high = ((float)sin(fmod(t * HAZE_HIGH_STEP, HAZE_TURN) / HAZE_TURN * TURN) + HAZE_HIGH) * left;
    return 1;
}

void charfx_flash(int index, int colour, int ticks)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX && s_of[index].flash <= 0) {
        s_of[index].flash = ticks;
        actors_set_flat(index, colour);
    }
}

/* silver.exe 0x004FC7D8 ("equip_ring") and 0x004FD324, what a ring does
 * as it is put on and off. Ours: invisibility comes and goes at once,
 * where the original's sweeps up the character (0x004E8310, 0x004E8704). */
static void ring_change(u32 character, u32 icon, int on)
{
    u32 bit = icon == ICON_INVISIBILITY ? FLAGS_18_UNSEEN : icon == ICON_RESIST_MAGIC ? FLAGS_18_RESISTS_MAGIC : 0;
    u32 flags = get(character + OBJECT_FLAGS_18);

    put(character + OBJECT_FLAGS_18, on ? flags | bit : flags & ~bit);
    if (on && icon == ICON_INVISIBILITY) {
        put(character + OBJECT_FLAGS_1C, get(character + OBJECT_FLAGS_1C) & ~FLAGS_1C_SHOWN);
    }
}

static void ring_off(u32 character)
{
    u32 model = get(character + OBJECT_MODEL);

    pie_take_off(character, worn_by(character));
    if (model != 0) {
        script_call(NATIVE_SFX_PLAY, SOUND_TAKEN_OFF, 0, 0, (s32)(model + MODEL_POSITION));
    }
}

/* silver.exe 0x004FCE69: the amulet's wearer sees what is hidden: the
 * enemies' rings of invisibility come off, the chests show. */
static void see_all(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i), flags = other != 0 ? get(other + OBJECT_FLAGS) : 0, shown;

        if (other == 0 || ((shown = get(other + OBJECT_FLAGS_1C)) & FLAGS_1C_SHOWN)) {
            continue;
        }
        if ((flags & OBJECT_FLAG_ENEMY) && (get(other + OBJECT_FLAGS_18) & FLAGS_18_UNSEEN)
            && icon_of(worn_by(other)) == ICON_INVISIBILITY) {
            put(other + OBJECT_FLAGS_1C, shown | FLAGS_1C_SHOWN);
            ring_off(other);
        } else if ((flags & OBJECT_FLAG_INANIMATE) && (shown & FLAGS_1C_HIDDEN)) {
            put(other + OBJECT_FLAGS_1C, shown | FLAGS_1C_SHOWN);
        }
    }
}

/* silver.exe 0x004FCBA4 ("maintain_equipped_ring"): each tick. One not
 * charged comes off, but an enemy's (0x004FCF86). */
void charfx_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 character = object_address(i), item, icon, flags;

        if (character == 0) {
            s_of[i].address = 0;
            continue;
        }
        if (s_of[i].address != character) {
            memset(&s_of[i], 0, sizeof(s_of[i]));
            s_of[i].address = character;
        }
        if (s_of[i].flash > 0 && --s_of[i].flash == 0) {
            actors_set_flat(i, -1);
        }
        flags = get(character + OBJECT_FLAGS_1C);
        if ((flags & FLAGS_1C_HIDDEN) && (flags & FLAGS_1C_SHOWN)) {
            /* 0x004E9978, its end 0x004E9C44. */
            s_of[i].less += HAZE_LESS;
            if (s_of[i].less >= 1.0f) {
                s_of[i].less = 0;
                put(character + OBJECT_FLAGS_1C, flags & ~FLAGS_1C_HIDDEN);
                fxscript_start(FXSCRIPT_TABLE_6, FXSCRIPT_SHOWN, NULL, i);
            }
        }
        if (!(get(character + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER)) {
            continue;
        }
        item = worn_by(character);
        icon = icon_of(item);
        if (icon != s_of[i].icon) {
            ring_change(character, s_of[i].icon, 0);
            ring_change(character, icon, 1);
            s_of[i].icon = icon;
        }
        if (icon == ICON_SEEING) {
            see_all();
        }
        if ((icon == ICON_SEEING || icon == ICON_INVISIBILITY || icon == ICON_RESIST_MAGIC)
            && !(get(character + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)
            && !(get(item + ITEM_POWER_FLAGS) & POWER_CHARGED)) {
            ring_off(character);
        }
    }
}

void charfx_leave_scene(void)
{
    memset(s_of, 0, sizeof(s_of));
}
