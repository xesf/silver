/*
 * silvorb.c - Silver's orb (silvorb.h).
 */

#include <math.h>
#include <string.h>

#include "actors.h"
#include "banks.h"
#include "blend.h"
#include "clock.h"
#include "combat.h"
#include "control.h"
#include "fxscript.h"
#include "ground.h"
#include "items.h"
#include "lightray.h"
#include "object.h"
#include "particle.h"
#include "psys.h"
#include "script.h"
#include "sfx.h"
#include "silvorb.h"
#include "sprite.h"

#define ORB_ID 0x00C50000u              /* 0x004C4725 */
#define STATE_ORB 19                    /* 0x0053DF88 */
#define FLAG_FLIES 0x00040000u          /* 0x0053DCD3 */
#define FLAGS_18_ORB 0x808u             /* 0x0053DCDA */
#define FLAGS_1C_ORB 0x02000300u        /* 0x0053DCE3 */
#define FLAGS_18_BURSTS 0x08800000u     /* 0x0053E5F4 */
#define FLAGS_18_REELS 0x00200000u      /* 0x0053E599 */
#define FLAGS_1C_8 0x8u                 /* 0x0053E5FD */
#define PART_70_ELEMENT 0x24            /* 0x0053DFC9 */
#define STATS_HIT_POINTS 0x1C
#define STATS_HIT_POINTS_MOST 0x24
#define STATS_IMMUNE 0x6C
#define STATS_WEAK 0x74
#define WEAK_TO 0x01000000u             /* 0x0053DFD2: no weapon or spell is of this kind */

#define ELEMENTS 8                      /* 0x0053E5C9: the first eight items, the orbs */
#define ELEMENT_EARTH 4
#define ELEMENT_LIGHT 7
#define ELEMENT_NONE (-1)
#define EFFECT_CHANGES 7                /* of FXSCRIPT_TABLE_7 (0x0053E003) */
#define SOUND_CHANGES 5                 /* 0x0053E01B, of the list 0x19 */
#define SOUND_LIST 0x19
#define EARTH_TRAIL 0x00418528u         /* "EARTHTRAIL" */

#define HELP_AT 2                       /* 0x0053E0C8: when Silver and it are all the foes */
#define HELP_WAIT 0x1E0                 /* 0x0053E0F7, ticks */
#define TEMPLATE_HELP 0x36              /* 0x0053E0E7 */

#define NATIVE_KILL_ENEMIES 133         /* 0x005309B0 */
#define BONE 1

/* How it bursts (0x0053E69C). */
enum { BURST_NONE = -1, BURST_WAITS, BURST_FADES, BURST_FADED, BURST_WHITENS, BURST_ENDS };
#define BURST_WAIT 40
#define BURST_FADE_TICKS 96             /* ours: until effect 8's last step (its tick 84) is over */
#define WHITEN_EVERY 6                  /* 0x0053E7A4 */
#define WHITEST 16                      /* 0x0053E7CB */
#define LIGHT_SIZE 100                  /* 0x0056B910 */
#define LIGHT_GROWS 2
#define BANK_LIGHT 44                   /* 0x0053E720 */
#define ANIM_LIGHT 1
#define EFFECT_BRIGHTENS 4              /* of FXSCRIPT_TABLE_5 */
#define EFFECT_BURSTS 5
#define SPARKS 0x00419280u              /* "orbsparks" */

/* 0x0056B914: where its help comes from. */
#define HELP_POINTS 16
static const s32 HELP_POINT[HELP_POINTS][3] = {
    { 854, -1100, -4426 }, { 495, -1100, -4447 }, { 606, -1100, -5022 }, { 248, -1100, -4676 },
    { 18, -1100, -5323 }, { 4, -1100, -4817 }, { -601, -1100, -5022 }, { -293, -1100, -4741 },
    { -910, -1100, -4447 }, { -507, -1100, -4447 }, { -617, -1100, -3830 }, { -321, -1100, -4080 },
    { -29, -1100, -3540 }, { -4, -1100, -3997 }, { 661, -1100, -3761 }, { 395, -1100, -4043 }
};

static struct {
    u32 address;                        /* 0: there is none */
    int index;
    int element, was;                   /* 0x006937D0, 0x006937DC */
    int looks;                          /* the element it is drawn as, or none */
    int help;                           /* 0x006937D4 */
    u32 look, trail;
    int light;                          /* 0x006937E0, 0x006937E4 */
    int burst, ticks, white, size;      /* 0x0056B900 .. 0x0056B910 */
} s_orb;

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

int silvorb_is(u32 address)
{
    return address != 0 && (get(address + OBJECT_ID) & OBJECT_ID_CHARACTER) == ORB_ID;
}

int silvorb_element(int *index)
{
    *index = s_orb.index;
    return s_orb.address != 0 && s_orb.burst == BURST_NONE ? s_orb.element : ELEMENT_NONE;
}

void silvorb_start(int index)
{
    u32 address = object_address(index);

    memset(&s_orb, 0, sizeof(s_orb));
    s_orb.address = address;
    s_orb.index = index;
    s_orb.looks = ELEMENT_NONE;
    s_orb.help = HELP_WAIT;
    s_orb.burst = BURST_NONE;
    s_orb.size = LIGHT_SIZE;
    put(address + OBJECT_FLAGS, get(address + OBJECT_FLAGS) | FLAG_FLIES);
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) | FLAGS_18_ORB);
    put(address + OBJECT_FLAGS_1C, get(address + OBJECT_FLAGS_1C) | FLAGS_1C_ORB);
    put(address + OBJECT_STATE, STATE_ORB);
}

/* silver.exe 0x0053E10C */
static void look_ends(void)
{
    psys_stop(s_orb.look);
    psys_stop(s_orb.trail);
    lightgen_stop(s_orb.light);
    s_orb.look = s_orb.trail = 0;
    s_orb.light = 0;
    s_orb.looks = ELEMENT_NONE;
}

/* silver.exe 0x0053E204: it gives off what the element's orb does. */
static void look_starts(void)
{
    float at[3];

    actors_bone(s_orb.index, BONE, at);
    if (s_orb.element == ELEMENT_LIGHT) {
        s_orb.light = lightgen_start(LIGHTGEN_ORB, at, -1, 0);
    } else {
        s_orb.look = ground_orb_effect(s_orb.element, at);
        if (s_orb.element == ELEMENT_EARTH) {
            s_orb.trail = psys_start(EARTH_TRAIL, at, NULL, 0, 0);
        }
    }
    s_orb.looks = s_orb.element;
}

/* silver.exe 0x0053E984: the point farthest from a hero. */
static void help_comes(void)
{
    float most = 0;
    int i, k, best = -1;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct object_view v;

        if (object_address(i) == 0 || !(get(object_address(i) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) || !object_view(i, &v)) {
            continue;
        }
        for (k = 0; k < HELP_POINTS; k++) {
            float dx = (float)HELP_POINT[k][0] - v.position[0], dy = (float)HELP_POINT[k][1] - v.position[1];
            float dz = (float)HELP_POINT[k][2] - v.position[2], d = sqrtf(dx * dx + dy * dy + dz * dz);

            if (d > most) {
                most = d;
                best = k;
            }
        }
    }
    if (best >= 0) {
        object_new_from_template(TEMPLATE_HELP, HELP_POINT[best]);
    }
}

int silvorb_beaten(u32 address)
{
    u32 stats = get(address + OBJECT_STATS);

    if (address == 0 || address != s_orb.address) {
        return 0;
    }
    if (s_orb.burst != BURST_NONE) {
        return 1;
    }
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) & ~FLAGS_18_REELS);
    s_orb.element++;
    slv_log("silvorb: beaten %d times\n", s_orb.element);
    if (s_orb.element < ELEMENTS) {
        put(stats + STATS_HIT_POINTS, get(stats + STATS_HIT_POINTS_MOST));
        return 1;
    }
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) | FLAGS_18_BURSTS);
    put(address + OBJECT_FLAGS_1C, get(address + OBJECT_FLAGS_1C) & ~FLAGS_1C_8);
    put(address + OBJECT_STATE, OBJECT_STATE_DYING);
    look_ends();
    combat_time_ends(s_orb.index);
    script_call(NATIVE_KILL_ENEMIES, 0, 0, 0, 0);
    s_orb.burst = BURST_WAITS;
    s_orb.ticks = 0;
    return 1;
}

/* silver.exe 0x0053E69C */
static void burst_tick(void)
{
    static const float NOWHERE[3] = { 0, 0, 0 };
    float at[3];

    switch (s_orb.burst) {
    case BURST_WAITS:
        if (s_orb.ticks > BURST_WAIT) {
            s_orb.burst = BURST_FADES;
        }
        break;
    case BURST_FADES:
        fxscript_start(FXSCRIPT_TABLE_6, FXSCRIPT_VANISH, NULL, s_orb.index);
        s_orb.ticks = 0;
        s_orb.burst = BURST_FADED;
        break;
    case BURST_FADED:
        if (s_orb.ticks >= BURST_FADE_TICKS) {
            actors_set_fade(s_orb.index, BLEND_MIXES);
            actors_set_flat(s_orb.index, s_orb.white);
            s_orb.light = lightgen_start(LIGHTGEN_BURST, NOWHERE, s_orb.index, 0);
            s_orb.ticks = 0;
            s_orb.burst = BURST_WHITENS;
        }
        break;
    case BURST_WHITENS:
        s_orb.size += LIGHT_GROWS;
        if (s_orb.ticks > WHITEN_EVERY) {
            actors_set_flat(s_orb.index, s_orb.white++);
            s_orb.ticks = 0;
        }
        if (s_orb.white == WHITEST) {
            fxscript_start(FXSCRIPT_TABLE_5, EFFECT_BRIGHTENS, NOWHERE, -1);
            s_orb.ticks = 0;
            s_orb.burst = BURST_ENDS;
        }
        break;
    default:
        if (s_orb.ticks > BURST_WAIT) {
            actors_bone(s_orb.index, BONE, at);
            fxscript_start(FXSCRIPT_TABLE_5, EFFECT_BURSTS, at, -1);
            psys_start(SPARKS, at, NULL, 0, 0);
            lightgen_free(s_orb.light);
            actors_set_fade(s_orb.index, -1);
            actors_set_flat(s_orb.index, -1);
            object_remove(s_orb.index);
            memset(&s_orb, 0, sizeof(s_orb));
            return;
        }
        break;
    }
    s_orb.ticks++;
}

/* Ours: a saved game has the character, and which element it was. */
#define LOOK_FOR_EVERY 16
static void take_up(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i);

        if (silvorb_is(address) && get(address + OBJECT_STATE) == STATE_ORB) {
            u32 element = get(get(address + OBJECT_PART_70) + PART_70_ELEMENT);

            silvorb_start(i);
            s_orb.element = s_orb.was = element < ELEMENTS ? (int)element : 0;
            return;
        }
    }
}

/* silver.exe 0x0053DE24 and 0x0053DF9C */
void silvorb_tick(void)
{
    static const float NOWHERE[3] = { 0, 0, 0 };
    u32 address = s_orb.address, stats = get(address + OBJECT_STATS);

    if (address == 0) {
        if (g_tick_count % LOOK_FOR_EVERY == 0) {
            take_up();
        }
        return;
    }
    if (object_address(s_orb.index) != address || !silvorb_is(address)) {
        look_ends();
        memset(&s_orb, 0, sizeof(s_orb));
        return;
    }
    if (s_orb.burst != BURST_NONE) {
        burst_tick();
        return;
    }
    put(address + OBJECT_STATE, STATE_ORB);
    put(get(address + OBJECT_PART_70) + PART_70_ELEMENT, (u32)s_orb.element);
    put(stats + STATS_WEAK, WEAK_TO);
    put(stats + STATS_IMMUNE, ~get(items_entry(s_orb.element) + ITEM_DAMAGE_KINDS));
    if (s_orb.element != s_orb.was) {
        fxscript_start(FXSCRIPT_TABLE_7, EFFECT_CHANGES, NOWHERE, -1);
        sfx_play_race(SOUND_CHANGES, 0, SOUND_LIST);
        combat_time_ends(s_orb.index);
        look_ends();
        s_orb.was = s_orb.element;
    }
    if (s_orb.looks == ELEMENT_NONE) {
        look_starts();
    }
    if (control_mode() != CONTROL_USER) {
        return;
    }
    if (object_enemy_count() != HELP_AT) {
        s_orb.help = HELP_WAIT;
    } else if (s_orb.help > 0) {
        s_orb.help--;
    } else {
        help_comes();
    }
}

void silvorb_draw(const struct camera *cam, struct render3d_target *target)
{
    const struct sprite_bank *b = banks_get(BANK_LIGHT);
    float at[3], x, y, depth;
    int box[4];

    if (s_orb.address == 0 || s_orb.burst < BURST_WHITENS || b == NULL || b->anim_count <= ANIM_LIGHT
        || !actors_bone(s_orb.index, BONE, at) || !camera_project(cam, at, &x, &y, &depth) || depth <= 1.0f) {
        return;
    }
    psys_draw_scaled(target, b, ANIM_LIGHT, 0, g_tick_count, x + (float)target->origin_x, y + (float)target->origin_y,
                     (float)s_orb.size * cam->focal / depth, blend_table(0), 0, box);
}

void silvorb_leave_scene(void)
{
    memset(&s_orb, 0, sizeof(s_orb));
}
