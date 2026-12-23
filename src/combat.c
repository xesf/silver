/*
 * combat.c - the characters' moves in a fight (combat.h).
 */

#include <math.h>
#include <string.h>

#include "ai.h"
#include "charanim.h"
#include "charfx.h"
#include "clock.h"
#include "combat.h"
#include "floatnum.h"
#include "glow.h"
#include "control.h"
#include "gameover.h"
#include "items.h"
#include "lightray.h"
#include "magic.h"
#include "movement.h"
#include "object.h"
#include "orbital.h"
#include "pie.h"
#include "potion.h"
#include "psys.h"
#include "fxscript.h"
#include "projectile.h"
#include "script.h"
#include "silvorb.h"
#include "summon.h"
#include "sfx.h"

#define NATIVE_MOVE 13                  /* 0x004350B0 */
#define NATIVE_QUEUE_MOVE 12            /* 0x004B656C (control.c) */
#define NATIVE_CAST_AT 31               /* 0x00436804 (dialog.c) */
#define NATIVE_SPECIAL 152              /* 0x004375C4 (dialog.c) */
#define SPECIAL_FIRST 20                /* the specials f152 plays */
#define SPECIAL_LAST 27
#define SPECIAL_REACH 200.0f            /* ours: the point ahead the move is aimed at */
#define NATIVE_DODGE 19             /* 0x004D5FA4 */
#define NATIVE_FIGHT 199                /* 0x004E2A40 */
#define NATIVE_STOP_FIGHT 214           /* 0x00514FC0 */
#define NATIVE_NOT_FIGHTING 135         /* 0x004E2D20 */
#define NATIVE_PARRY 47            /* 0x004D6AA0 */
#define NATIVE_END_FIGHTS 60            /* 0x0051512C (att_rnds.c) */
#define NATIVE_DIE 67                   /* 0x00433C44 */
#define NATIVE_KILL 234                 /* 0x00530B58 */
#define NATIVE_KNOCK_DOWN 39            /* 0x004E4344 */
#define NATIVE_GO_FOR_HERO 50           /* 0x004961E0 */
#define NATIVE_KILL_ENEMIES 133         /* 0x005309B0 */
#define NATIVE_STOP_ENEMIES 177         /* 0x0048C250 */
#define GEN_KNOCKED_DOWN 0x17           /* f39's, then GEN_GETS_UP */
#define GEN_GETS_UP 0x18
#define KNOCKED_TICKS 80                /* 0x004E44EF: it lies there */
#define KILL_EVERY 10                   /* 0x005309C8, ticks */
#define KILL_FOR 600                    /* 0x005309BE: and on, once none is left */
#define PART_70_0C 0x0C                 /* cleared with the target (0x00515405) */
#define PART_70_608 0x608               /* cleared as its fights end (0x0051524E); not known */
#define MOVE_MODE 0x104                 /* movement +0x104 */
#define STATE_WALKING 1
#define STATE_RUNNING 2

#define SLOTS 28                        /* a move set's */
#define SLOT_SIZE 4
#define SET_SIZE (SLOTS * SLOT_SIZE)    /* 0x70 */
/* A slot's entry. */
#define ENTRY_KIND 0
#define ENTRY_NAME 4

/* Part +0x70's fields (0x004B656C). */
#define PART_70_TARGET_NOW 0x04         /* function 199's target (0x004E2C7D) */
#define PART_70_HIT_LAST 0x144          /* who hit it last (0x004D8CCC) */
#define PART_70_KIND_NOW 0x2C           /* the move being made; the scripts read it */
#define PART_70_WEAPON 0xF0             /* EQUIPPED_PROF_2_3 (pie.c) */
#define KIND_BLADE 1                    /* an item entry's kinds */
#define KIND_WAND 7
#define PART_70_POINT 0xC0
#define PART_70_TARGET 0xCC
#define PART_70_WAITS 0xD4
#define PART_70_KIND 0xD8

/* The item entry's fields the weapon class reads (0x0046E4E0). */
#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_OBJECT_EQUIPPED_BY 0x11C   /* pie.c */
#define ITEM_PROF 0x14
#define PROF_2 2
#define KIND_6 6
#define KIND_16 16
#define KIND_1 1
#define KIND_2 2                        /* the bows (BowBob's stand, 0x004C76D4) */
#define KIND_11 11                      /* what is thrown (0x004CDD54) */
#define KIND_12 12                      /* the rings and the amulet (charfx.c) */
#define KIND_7 7                        /* the wands (the ice staff, ...): they cast (0x004CDD40) */
#define ITEM_CODE 0x34                  /* the entry's own number; a wand's picks its shot (0x004D1C56) */
#define CODE_ICE_STAFF 0x30
#define CODE_FIRE_SWORD 0x32
#define CODE_LIGHTNING_STAFF 0x34

/* A general animation's entry (0x0046DC74). */
#define GEN_ANIM_SIZE 0x14
#define GEN_ANIM_NAME 0

/* States (+0x14). */
#define STATE_MOVE 3                    /* 0x004D3E18 */
#define STATE_DODGE 26              /* 0x004D60F1 */
#define STATE_PARRY 37             /* 0x004D6BF9 */
#define STATE_SHIELD 24                 /* 0x004E2280: the shield up */
#define STATE_STANDING 13
#define GEN_SHIELD_UP 106               /* 0x004E2280 (116 .. 119 when it turns first: not done) */
#define GEN_SHIELD_HELD 107             /* 0x004E2720: after it, while it stays up */
#define GEN_SHIELD_DOWN 108             /* 0x004E2840 */
#define PART_70_SCROLL 0x108           /* the prof 5 item (pie.c EQUIPPED_PROF_5): a special move's scroll */
#define PART_70_OFF_HAND 0xE4           /* the prof 1 item (pie.c EQUIPPED_PROF_1): a shield (input_dispatch) */
/* Their general animations (gen_anim.sct). */
#define GEN_DODGE_BACK 13               /* "DodgeB" (0x004D69D5) */
#define GEN_PARRY_RIGHT 17              /* "RParryR" (0x004D6C4C) */
#define GEN_PARRY_LEFT 18               /* "LParryL" (0x004D6C3B) */
#define GEN_DIE 38                      /* "DieTwist": ours, the original's choice of death not read */
#define GEN_HIT_FACE 21
#define GEN_MENDS 113
#define FLAGS_BREAKS 0x01000000u        /* +0x20 */
#define FLAGS_18_BROKEN 0x02A00800u     /* 0x004D9C3E */
#define STATS_FALLS 0x44
#define STATS_FALLS_MOST 0xA4
enum { BROKEN_FALLS = 1, BROKEN_LIES, BROKEN_RISES };
#define GEN_STAND 0x54                  /* any other item */
#define GEN_UNC_FALL 72                 /* "unc_fall" (0x004DADCA) */
#define GEN_UNC_PANT 73                 /* "unc_pant" */
#define GEN_FCAST 0x60                  /* "fcast", a cast ahead (0x004D1848) */
#define GEN_ANIM_FIRE 0x08              /* a general animation's frame a cast fires at (0x004D18FB) */
#define STATE_CAST 8                    /* 0x004D18CF */
#define CAST_HAND 0.75f                 /* ours: a shot leaves at this share of the caster's height, as
                                         * the hand bone (model +4's +0x4C, 0x004D1D1A) is not read */
#define STATS_HEIGHT 0x30               /* its box's height (0x004EDA58) */
#define SOUND_FALL 0x55                 /* the engine's sound event as a hero falls (0x004DAD3A) */                 /* "HitFace": ours, the original's choice of hit animation not read */

/* Ours, until the attack state's tick and the AI's fight are read. */
#define HIT_REACH 300.0f                /* a move hits within this */
#define HIT_COS 0.5f                    /* and within 60 degrees of the facing */
#define FIGHT_REACH 220.0f              /* a fighter walks to within this */
#define FIGHT_PAUSE_MIN (CLOCK_TICKS_PER_SECOND)
#define FIGHT_PAUSE_MAX (5 * CLOCK_TICKS_PER_SECOND / 2)
#define DEGREES_RADIAN 0.017453292f

/* The kinds past the slots: their first slot and how many (0x0046E3D8). */
static const struct { int kind, first, count; } KIND_SLOTS[] = {
    { COMBAT_NORMAL_ATTACK, 0, 6 },
    { COMBAT_LUNGE_ATTACK, 10, 2 },
    { COMBAT_SLICE_LEFT_ATTACK, 12, 2 },
    { COMBAT_SLICE_RIGHT_ATTACK, 14, 2 },
    { COMBAT_AIR_ATTACK, 18, 2 },
};
#define KIND_SLOT_COUNT ((int)(sizeof(KIND_SLOTS) / sizeof(KIND_SLOTS[0])))

#define DEGREES_A_RADIAN 57.29577951308232f

static struct mover {
    int waits;                          /* a move from function 13 waits */
    int kind;
    float point[3];
    int playing;                        /* a move plays; the character stands when it ends */
    int strikes;                        /* the move may hit, once, at its middle (ours) */
    int any_side;                       /* ours: a script's move, which hits whoever is in front */
    int dying;                          /* ours: it leaves the game when its death animation ends */
    int down;                           /* a hero fallen: it pants on the ground */
    float goes, from[2];                /* a special move: how far its animation carries it, and x z where it began */
    int broken;                         /* BROKEN_: a golem that will be raised */
    int target;                         /* function 199's, its pool index + 1, or 0 */
    u32 next;                           /* ours: the tick a fighter attacks again */
    int casting;                        /* a wand's cast plays: its projectile kind + 1 */
    u32 reels;                          /* ours: the tick from which a shot makes it reel again */
    int timed;                          /* time magic's ticks left */
    u32 timed_look;                     /* its particles */
    int lies;                           /* knocked down (f39): the ticks left there, + 1 */
    int self;                           /* a cast about itself: its area spell + 1, or SELF_LIFE */
    int shield;                         /* the shield is up (state 24) */
    int cast_at;                        /* its target, pool index + 1; 0: at cast_point */
    float cast_point[3];
    float fire_frame;                   /* the frame it fires at */
    u32 orb;                            /* a magic cast's orb: its cost taken as it fires */
} s_moves[OBJECT_VIEW_MAX];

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

/* silver.exe 0x0046E4E0: the set an item is used with, as the offset
 * from the first (its weapon class is this set's, below). */
static u32 set_of_item(u32 weapon)
{
    u32 entry;

    if (weapon == 0 || (entry = get(weapon + ITEM_OBJECT_ENTRY)) == 0) {
        return 0;
    }
    if (get(entry + ITEM_PROF) == PROF_2 && get(entry + ITEM_KIND) != KIND_6 && get(entry + ITEM_KIND) != KIND_16) {
        return get(entry + ITEM_SECOND) != 0 ? 3 * SET_SIZE : 1 * SET_SIZE;
    }
    if (get(entry + ITEM_KIND) == KIND_1 || get(entry + ITEM_KIND) == KIND_7) {
        return 2 * SET_SIZE;
    }
    return 0;
}

/* The set by the weapon in the hand. */
static u32 set_of(u32 part)
{
    return set_of_item(get(part + PART_70_WEAPON));
}

/* silver.exe 0x0046E4AC: the weapon class, 0x10000 for set 0 .. 0x50000
 * for set 4. */
static u32 weapon_class(u32 part)
{
    return (set_of(part) / SET_SIZE + 1) << 16;
}

/* ---- damage (silver.exe 0x0048A818) ------------------------------------ */

/* The statistics (part +0x6C) it reads. */
#define STATS_LEVEL 0x04
#define STATS_STRENGTH 0x08             /* not named in the original; the damage's measure */
#define STATS_MAGIC_POINTS 0x20             /* (invpage.c) */
#define STATS_MAGIC_POINTS_MOST 0x28
#define STATS_MAGIC_PART 0xD4               /* what the next magic point has so far */
#define STATS_HIT_POINTS 0x1C           /* now (0x0048A0D8) */
#define STATS_HIT_POINTS_MOST 0x24
#define FLAGS_18_KILLED 0x00300000u     /* +0x1A bits 0x30, set as it is killed (0x00530C6F); not known */
#define STATS_MAGIC 0x14                /* a spell's (+0xAC) */
#define STATS_IMMUNE 0x6C               /* damage kinds that do nothing to it (life 4, time 0x40; a fire sprite 1) */
#define STATS_ABSORBS 0x70              /* damage kinds that heal it (0x00543CB7) */
#define STATS_WEAK 0x74                 /* damage kinds it takes at the attacker's strength */
#define STATS_STRENGTH_BASE 0xAC
#define STATS_MISSILE 0x10              /* not named: a missile's measure (+0xB0 of the shot) */
#define STATS_MISSILE_BASE 0xB4         /* 0x004EA56D */
#define STATS_FAVOURITE_CLASS 0xD8      /* its favourite weapon class, 0x10000 unarmed */
#define STATS_FAVOURITE_ITEM 0xDC       /* and item, -1 none */
#define FAVOURITE_NONE 0xFFFFFFFFu
#define UNARMED_CLASS 0x10000u
/* The weapon's entry. */
#define WEAPON_DAMAGE_KINDS 0x10
#define WEAPON_TABLE ITEM_STATS         /* {normal, slice, turn, lunge} damage */
#define TABLE_SLICE 1                   /* its words */
#define TABLE_LUNGE 3
#define WEAPON_LEVEL 0x54               /* (0x0048A8C3); a stacking item's count (items.h) */
#define WEAPON_KIND_SWORD KIND_1
#define WEAPON_KIND_7 KIND_7
#define PART_70_CRITICAL 0x34           /* 1 after a critical hit, else 50 (0x0048AD77) */
#define CRITICAL 1
#define NOT_CRITICAL 50

/* 0x00563704: a level's measure, levels 1 to 16. */
static const float LEVEL_MEASURE[] = {
    0, 40, 52, 68, 88, 114, 149, 193, 251, 326, 424, 551, 717, 932, 1212, 1575, 2047
};
#define LEVEL_TOP 16

static float stat(u32 stats, u32 at)
{
    return (float)(s32)get(stats + at);
}

static int level_of(u32 stats)
{
    s32 l = (s32)get(stats + STATS_LEVEL);

    return l < 1 ? 1 : l > LEVEL_TOP ? LEVEL_TOP : (int)l;
}

/* The weapon's damage of a move kind (0x0048A9A0): the table's, or the
 * specials' own, with the special's level (0 for none). */
static float move_damage(u32 table, s32 kind, int *special)
{
    static const float SPECIAL[] = { 10, 20, 30, 40, 50, 60, 70, 100 };
    static const int SPECIAL_LEVEL[] = { 1, 2, 3, 6, 7, 9, 10, 10 };

    *special = 0;
    switch (kind) {
    case 12: case 13: case 14: case 15: case 30: case 31:
        return stat(table, 4);
    case 16: case 17:
        return stat(table, 8);
    case 10: case 11: case 29:
        return stat(table, 12);
    default:
        if (kind >= 20 && kind <= 27) {
            *special = SPECIAL_LEVEL[kind - 20];
            return SPECIAL[kind - 20];
        }
        return stat(table, 0);
    }
}

/* Unarmed, by the move kind (0x0048AB6C). */
static double unarmed_share(s32 kind)
{
    switch (kind) {
    case 12: case 13: case 14: case 15: case 30: case 31:
        return 0.25;
    case 16: case 17:
        return 0.25;
    case 10: case 11: case 29:
        return 0.5;
    default:
        return 0.3;
    }
}

static int roll(int n)
{
    return n > 0 ? clock_random_range(0, n) + 1 : 1;
}

/* silver.exe 0x0048A818: the damage `attacker` does to `target` with the
 * move it makes (part +0x70's +0x2C). */
static int weapon_damage(u32 attacker, u32 target)
{
    u32 st = get(attacker + OBJECT_STATS), part = get(attacker + OBJECT_PART_70);
    u32 weapon = get(part + PART_70_WEAPON), entry = weapon != 0 ? get(weapon + ITEM_OBJECT_ENTRY) : 0;
    s32 kind = (s32)get(part + PART_70_KIND_NOW);
    u32 flags = get(attacker + OBJECT_FLAGS);
    float d, measure, most;
    int level = level_of(st), i, special = 0, r;

    if (entry != 0 && (get(entry + ITEM_KIND) == WEAPON_KIND_SWORD || get(entry + ITEM_KIND) == WEAPON_KIND_7)) {
        int at = level;

        if (get(get(target + OBJECT_STATS) + STATS_WEAK) & get(entry + WEAPON_DAMAGE_KINDS)) {
            measure = stat(st, STATS_STRENGTH);
        } else if ((at = (int)(s32)get(entry + WEAPON_LEVEL)) >= level) {
            measure = stat(st, STATS_STRENGTH);
            at = level;
        } else {
            measure = stat(st, STATS_STRENGTH_BASE);
            for (i = 1; i < at; i++) {
                measure = (float)(measure * 0.3 + measure);
            }
        }
        at = at < 1 ? 1 : at > LEVEL_TOP ? LEVEL_TOP : at;
        d = move_damage(get(entry + WEAPON_TABLE), kind, &special);
        for (i = 1; i < at; i++) {
            d = (float)(d * 0.2 + d);
        }
        d = measure / LEVEL_MEASURE[at] * d * 0.5f;
        if (weapon_class(part) == get(st + STATS_FAVOURITE_CLASS)
            && (u32)items_index(entry) == get(st + STATS_FAVOURITE_ITEM)) {
            d = (float)(d * 1.7);
        }
        if ((flags & OBJECT_FLAG_ENEMY) && special != 0 && special > level) {
            d = (float)level / (float)special * d;
            d = d < 1 ? 1 : d;
        }
    } else {
        if (get(st + STATS_FAVOURITE_CLASS) == UNARMED_CLASS && get(st + STATS_FAVOURITE_ITEM) == FAVOURITE_NONE) {
            d = (float)(stat(st, STATS_STRENGTH_BASE) * unarmed_share(kind));
        } else {
            d = (float)(stat(st, STATS_STRENGTH_BASE) * 0.04);
        }
        for (i = 1; i < level; i++) {
            d = (float)(d * 0.2 + d);
        }
        d = stat(st, STATS_STRENGTH) / LEVEL_MEASURE[level] * d;
    }
    most = (float)(d * 0.4);
    r = roll((int)(most < 1 ? 1 : most));
    slv_log("%s Weapon Damage %d   RDamage %d\n", (const char *)script_memory(attacker + OBJECT_NAME, 1),
            (int)(d + 0.5f), (int)(d * 0.8 + r + 0.5));
    d = (float)(d * 0.8 + r);
    r = roll(100);
    put(get(target + OBJECT_PART_70) + PART_70_CRITICAL, NOT_CRITICAL);
    if (flags & (OBJECT_FLAG_HERO | OBJECT_FLAG_NPC) ? r <= 5 : r <= 3) {
        d = (float)(d * (flags & (OBJECT_FLAG_HERO | OBJECT_FLAG_NPC) ? 1.85 : 1.72));
        put(get(target + OBJECT_PART_70) + PART_70_CRITICAL, CRITICAL);
    }
    return (int)(d + 0.5f);
}

/* silver.exe 0x0046E594: one of `count` slots at random, of those
 * filled. With one filled it answers the first slot, filled or not. */
#define SLOT_BLOW_TURNS 6               /* a quarter turn left, right, a half left, right */

static u32 pick(u32 slots, int count)
{
    int filled[SLOTS], n = 0, i;

    for (i = 0; i < count; i++) {
        if (get(slots + (u32)i * SLOT_SIZE) != 0) {
            filled[n++] = i;
        }
    }
    if (n == 0) {
        return 0;
    }
    if (n == 1) {
        return get(slots);
    }
    return get(slots + (u32)filled[clock_random_range(0, n)] * SLOT_SIZE);
}

const char *combat_move_anim(int index, int kind)
{
    u32 address = object_address(index), part, set, entry = 0;
    int i;

    if (address == 0 || (part = get(address + OBJECT_PART_70)) == 0) {
        return NULL;
    }
    set = part + COMBAT_MOVE_SETS + set_of(part);
    if (kind >= 0 && kind < SLOTS) {
        entry = get(set + (u32)kind * SLOT_SIZE);
    }
    for (i = 0; i < KIND_SLOT_COUNT; i++) {
        if (KIND_SLOTS[i].kind == kind) {
            entry = pick(set + (u32)KIND_SLOTS[i].first * SLOT_SIZE, KIND_SLOTS[i].count);
        }
    }
    return entry != 0 ? script_string(get(entry + ENTRY_NAME)) : NULL;
}

/* A general animation: the character's own for that slot first, else
 * gen_anim.sct's (0x0046DDE4). */
static int general_handle(int index, int slot)
{
    const char *character = NULL, *name = object_own_anim(index, slot, &character);
    u32 table = script_variable(SCRIPT_VAR_GEN_ANIMS);

    if (name != NULL) {
        return charanim_load_own(character, name);
    }
    name = table != 0 ? script_string(get(table + (u32)slot * GEN_ANIM_SIZE + GEN_ANIM_NAME)) : NULL;
    return name != NULL ? charanim_load(name) : 0;
}

int combat_general_anim(int index, int slot)
{
    return general_handle(index, slot);
}

/* A move's animation, from the character's move set. */
static int move_handle(int index, int kind)
{
    const char *name = combat_move_anim(index, kind);

    return name != NULL ? charanim_load(name) : 0;
}

static int play(int index, int kind, int general, u32 state)
{
    u32 address = object_address(index);
    int handle = general ? general_handle(index, kind) : move_handle(index, kind);

    if (handle == 0 || address == 0) {
        slv_log("Character %s, does not have a %d anim (weapon 0x%x)\n",
                address != 0 ? (const char *)script_memory(address + OBJECT_NAME, 1) : "?", kind,
                (unsigned)get(get(address + OBJECT_PART_70) + PART_70_WEAPON));
        return 0;
    }
    movement_forget(index);
    put(address + OBJECT_STATE, state);
    charanim_play(index, handle, 0);
    s_moves[index].playing = 1;
    s_moves[index].strikes = !general && state == STATE_MOVE;
    s_moves[index].any_side = 0;
    return 1;
}

/* It faces so that the animation's own turn ends at the point. */
static void face_through(int index, const float at[3], int handle)
{
    struct object_view v;
    float turn = charanim_turn(handle), angle;

    movement_face(index, at);
    if (turn != 0 && object_view(index, &v)) {
        angle = v.angle - turn;
        object_place(index, v.position, angle - 360.0f * floorf(angle / 360.0f));
    }
}

/* How far to turn to a point, -180 .. 180. */
static float turn_to(const struct object_view *v, const float at[3])
{
    float turn = atan2f(at[0] - v->position[0], at[2] - v->position[2]) * DEGREES_A_RADIAN - v->angle;

    return turn - 360.0f * floorf(turn / 360.0f + 0.5f);
}

/* The casts by the turn to make (0x004CEC54 .. 0x004CED3D): ahead,
 * then +1 a quarter turn to the left, +2 to the right, +3 a half turn
 * to the left, +4 to the right; the other set when the level entry's
 * flag 0 is set. Above, the cast up (0x004CEB5F). */
#define GEN_CAST_AHEAD 0x4D
#define GEN_CAST_AHEAD_FLAGGED 0x84
#define GEN_CAST_UP 0x91
#define GEN_CAST_UP_FLAGGED 0x92
#define CAST_NO_TURN 45.0f              /* 0x2D00 in 1/256 degrees */
#define CAST_QUARTER_TURN 135.0f        /* 0x8700 */
#define CAST_UP 65.0f                   /* 0x46820000, 16640 in 1/256 degrees: above, a cast up */
#define LEVEL_FLAG_OTHER 0x1u
#define STATS_CAST_LEVEL 0x68           /* part +0x6C: the level being cast (0x004CEBAA) */
#define MAGIC_REACH 6000.0f             /* ours: the foe a cast goes for, as a pad has no
                                         * pointer on it (docs/controls.md) */

/* Whether the character holds an orb it may cast a bolt with now. */
static int magic_castable(int index)
{
    u32 address = object_address(index), orb = magic_orb(address);
    int code = magic_code(orb);

    return orb != 0 && code != MAGIC_LIFE && code != MAGIC_TIME && magic_can_cast(address, orb, MAGIC_COST_CAST);
}

/* Ours: the nearest foe within MAGIC_REACH, or -1. */
static int magic_target(int index)
{
    struct object_view v, t;
    u32 address = object_address(index);
    float best = MAGIC_REACH * MAGIC_REACH;
    int i, found = -1, orb, element = silvorb_element(&orb);

    /* Ours: with the element that hurts Silver's orb, at the orb. */
    if (element >= 0 && get(magic_orb(address) + ITEM_OBJECT_ENTRY) == items_entry(element)) {
        return orb;
    }

    if (!object_view(index, &v)) {
        return -1;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i);
        float dx, dz;

        if (i == index || other == 0 || !combat_foes(address, other) || charfx_unseen(other) || s_moves[i].dying
            || s_moves[i].broken || s_moves[i].down
            || !object_view(i, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if (dx * dx + dz * dz < best) {
            best = dx * dx + dz * dz;
            found = i;
        }
    }
    return found;
}

/* silver.exe 0x004CE528 (magic's ranged strike) and 0x004CF168: a
 * character with an orb ready casts its bolt at a foe or a point: the
 * cast by the turn to make, the bolt (0x004D068C) at the animation's
 * fire frame, and its cost then. The animation makes the quarter or
 * half turn; ours takes the rest at once, not a part of it a tick (part
 * +0x7C's +0x24). Not done: the other
 * casts' routines (0x004CF5A0, 0x004CFC90: ours plays their animation
 * and fires as the others), the turning casts' own animations (an
 * entry's +0x0C), the bolt from the hand bone (model part 0x17). */
static int magic_strike(int index, u32 orb, const float point[3], int target)
{
    struct mover *m = &s_moves[index];
    struct object_view v, t;
    u32 address = object_address(index), table = script_variable(SCRIPT_VAR_GEN_ANIMS);
    int level = magic_level(orb), shot = magic_bolt_kind(magic_code(orb), level);
    int flagged = (magic_level_flags(orb) & LEVEL_FLAG_OTHER) != 0, anim;
    float at[3], turn, rise, across;

    if (shot < 0 || !object_view(index, &v)) {
        return 0;
    }
    if (target < 0) {
        target = magic_target(index);
    }
    if (target >= 0 && object_view(target, &t)) {
        memcpy(at, t.position, sizeof(at));
    } else if (point != NULL) {
        memcpy(at, point, sizeof(at));
        target = -1;
    } else {
        at[0] = v.position[0] + sinf(v.angle / DEGREES_A_RADIAN) * MAGIC_REACH;
        at[1] = v.position[1];
        at[2] = v.position[2] + cosf(v.angle / DEGREES_A_RADIAN) * MAGIC_REACH;
        target = -1;
    }
    across = sqrtf((at[0] - v.position[0]) * (at[0] - v.position[0]) + (at[2] - v.position[2]) * (at[2] - v.position[2]));
    rise = atan2f(at[1] - v.position[1], across) * DEGREES_A_RADIAN;
    turn = turn_to(&v, at);
    if (rise > CAST_UP) {
        anim = flagged ? GEN_CAST_UP_FLAGGED : GEN_CAST_UP;
    } else {
        anim = flagged ? GEN_CAST_AHEAD_FLAGGED : GEN_CAST_AHEAD;
        if (fabsf(turn) >= CAST_NO_TURN) {
            anim += fabsf(turn) > CAST_QUARTER_TURN ? (turn < 0 ? 3 : 4) : (turn < 0 ? 1 : 2);
        }
    }
    face_through(index, at, general_handle(index, anim));
    put(get(address + OBJECT_STATS) + STATS_CAST_LEVEL, (u32)level);
    if (!play(index, anim, 1, STATE_CAST)) {
        return 0;
    }
    slv_log("magic: %s casts kind %d (code 0x%x, level %d, flags 0x%x) with animation 0x%x at %s\n",
            (const char *)script_memory(address + OBJECT_NAME, 1), shot, (unsigned)magic_code(orb), level,
            (unsigned)magic_level_flags(orb), (unsigned)anim, target >= 0 ? "a foe" : "a point");
    m->casting = shot + 1;
    m->cast_at = target + 1;
    memcpy(m->cast_point, at, sizeof(at));
    m->fire_frame = (float)(s32)get(table + (u32)anim * GEN_ANIM_SIZE + GEN_ANIM_FIRE);
    m->orb = orb;
    return 1;
}

static int s_kill_for, s_kill_wait;    /* f133, native_kill_enemies */
static int missile_held(int index);
static int weapon_paid(int index);
static int wand_charged(int index);
static int wand_shot(int index);
static int cast(int index, int target, int kind);
static void kill_enemies_tick(void);
static int time_strike(int index, u32 orb);
static int missile_strike(int index, int held, int target, const float point[3]);

int combat_move(int index, int kind, const float point[3])
{
    struct object_view v;
    int held, slot;
    u32 address = object_address(index), part, orb;

    if (index < 0 || index >= OBJECT_VIEW_MAX || address == 0 || (part = get(address + OBJECT_PART_70)) == 0) {
        return 0;
    }
    /* char_do_move 0x004CDC4F: an orb casts when it may; life, time and
     * a cast it cannot pay for make the normal attack (move 0x1C). */
    if ((orb = magic_orb(address)) != 0) {
        int code = magic_code(orb);

        if (code != MAGIC_LIFE && code != MAGIC_TIME && magic_can_cast(address, orb, MAGIC_COST_CAST)) {
            return magic_strike(index, orb, point, -1);
        }
        if ((code == MAGIC_TIME || code == MAGIC_LIFE) && time_strike(index, orb)) {
            return 1;
        }
        kind = COMBAT_NORMAL_ATTACK;
    }
    if ((held = missile_held(index)) >= 0) {
        return weapon_paid(index) && missile_strike(index, held, -1, point);
    }
    if (kind == COMBAT_NORMAL_ATTACK && (held = wand_shot(index)) >= 0 && wand_charged(index)) {
        int foe = magic_target(index);  /* char_do_move 0x004CDD40 */

        if (foe >= 0 && weapon_paid(index)) {
            return cast(index, foe, held);
        }
    }
    /* A sword's blow to the side or behind turns as it falls (0x004CE048:
     * with the slot 8 filled); the turning slice goes round from where
     * it faces. */
    slot = kind;
    if (point != NULL && object_view(index, &v)) {
        float turn = turn_to(&v, point);

        if (kind == COMBAT_NORMAL_ATTACK && fabsf(turn) >= CAST_NO_TURN && move_handle(index, SLOT_BLOW_TURNS + 2) != 0) {
            slot = SLOT_BLOW_TURNS + (fabsf(turn) > CAST_QUARTER_TURN ? (turn < 0 ? 2 : 3) : (turn < 0 ? 0 : 1));
            if (move_handle(index, slot) == 0) {
                slot = kind;
            }
        }
        if (slot != kind) {
            face_through(index, point, move_handle(index, slot));
        } else if (kind != COMBAT_SLOT_TURN_SLICE && kind != COMBAT_SLOT_TURN_SLICE + 1) {
            movement_face(index, point);
        }
    }
    if (!play(index, slot, 0, STATE_MOVE)) {
        return 0;
    }
    put(part + PART_70_KIND_NOW, (u32)kind);
    put(part + PART_70_WAITS, 0);
    s_moves[index].goes = 0;
    return 1;
}

int combat_dodge(int index)
{
    if (index < 0 || index >= OBJECT_VIEW_MAX || object_address(index) == 0) {
        return 0;
    }
    return play(index, GEN_DODGE_BACK, 1, STATE_DODGE);
}

/* silver.exe 0x004E2280 (up, from the stance's right button held,
 * input_dispatch 0x004B24D0) and 0x004E2840 (down, at its release): only with a
 * shield in the off hand. */
int combat_shield(int index, int up)
{
    u32 address = index >= 0 && index < OBJECT_VIEW_MAX ? object_address(index) : 0;
    u32 part = address != 0 ? get(address + OBJECT_PART_70) : 0;
    u32 item = part != 0 ? get(part + PART_70_OFF_HAND) : 0;
    u32 entry = item != 0 ? get(item + ITEM_OBJECT_ENTRY) : 0;

    if (entry == 0 || get(entry + ITEM_KIND) != ITEM_KIND_SHIELD) {
        return 0;
    }
    if (up) {
        if (s_moves[index].shield || s_moves[index].playing) {
            return s_moves[index].shield;
        }
        s_moves[index].shield = play(index, GEN_SHIELD_UP, 1, STATE_SHIELD);
        return s_moves[index].shield;
    }
    if (!s_moves[index].shield) {
        return 0;
    }
    s_moves[index].shield = 0;
    return play(index, GEN_SHIELD_DOWN, 1, STATE_STANDING);
}

/* An item's cost (ITEM_COST): */
#define COST_GAIN 0x00              /* float: the power a tick gives back (0x004F679C) */
#define COST_NEED 0x04              /* float: a use takes it, and the power is charged from it */
#define COST_FREE 0x08              /* byte: sign bit clear, the first selected hero uses it uncharged */
#define COST_CHARGES 0x09           /* byte: sign bit set, it recharges, and is refused uncharged */
#define COST_SIGN 0x80
/* A scroll's power is the character's: its place (0x80000 + slot) picks
 * one of eight floats in the statistics, each with a word of flags. */
#define SCROLL_PLACE_FIRST 0x80000u
#define SCROLL_SLOTS 8
#define STATS_SCROLL_POWER 0xE0     /* object.c's eight floats of 1 */
#define STATS_SCROLL_FLAGS 0x100
/* Another item keeps its own, in the item object. */
#define ITEM_POWER 0x168            /* float */
#define ITEM_POWER_FLAGS 0x16C
#define POWER_USED 0x04             /* set by a use */
#define POWER_FULL 0x08             /* at 1 */
#define POWER_CHARGED 0x10          /* at the cost's COST_NEED */
#define POWER_MOST 1.0f
#define COUNTER_NOW 4               /* an item's counter: {most, now, gives} */
#define COST_REFUSED 2              /* item_use_cost's answers */
#define COST_PAID 3

/* The power word of a use: a scroll's in the character's statistics,
 * another's in the item. NULL when there is none. */
static u8 *power_of(u32 item, u32 character, int flags)
{
    u32 entry = get(item + ITEM_OBJECT_ENTRY), slot;

    if (get(entry + ITEM_KIND) != ITEM_KIND_SCROLL) {
        return script_memory(item + (flags ? ITEM_POWER_FLAGS : ITEM_POWER), 4);
    }
    slot = get(entry + ITEM_PLACE) - SCROLL_PLACE_FIRST;
    if (slot >= SCROLL_SLOTS || get(character + OBJECT_STATS) == 0) {
        return NULL;
    }
    return script_memory(get(character + OBJECT_STATS) + (flags ? STATS_SCROLL_FLAGS : STATS_SCROLL_POWER) + 4 * slot, 4);
}

/* silver.exe 0x0050374C item_use_cost: a use of the item by the
 * character. Its cost is taken when charged, or for nothing from the
 * first selected hero when the cost allows; else refused (COST_REFUSED)
 * when it charges, or 0 for a character not a hero. A hero's use counts
 * down the item's counter. COST_PAID when it may go on. Not done: the
 * 0x00565E74 character's icon 0x2E answers 0, and the counter's
 * display (0x005080F8). */
static int item_use_cost(u32 item, u32 character)
{
    u32 entry = get(item + ITEM_OBJECT_ENTRY), cost = get(entry + ITEM_COST), counter = get(entry + ITEM_COUNTER);
    int hero = (get(character + OBJECT_FLAGS) & OBJECT_FLAG_HERO) != 0;
    int index = object_first_selected();

    if (cost != 0) {
        const u8 *c = script_memory(cost, COST_CHARGES + 1);
        u8 *power = power_of(item, character, 0), *flags = power_of(item, character, 1);
        int free_use = index >= 0 && object_address(index) == character && !(c[COST_FREE] & COST_SIGN);

        if (power == NULL || flags == NULL) {
            return 0;
        }
        if ((flags[0] & POWER_CHARGED) || free_use) {
            wr_f32(power, rd_f32(power) - rd_f32(c + COST_NEED));
            flags[0] |= POWER_USED;
        } else if (c[COST_CHARGES] & COST_SIGN) {
            return COST_REFUSED;
        } else if (!hero) {
            return 0;
        }
    }
    if (counter != 0 && hero) {
        u8 *now = script_memory(counter + COUNTER_NOW, 4);

        wr_u32(now, rd_u32(now) - 1);
    }
    return COST_PAID;
}

/* silver.exe 0x004F679C: a tick of a scroll's power back, when its cost
 * charges: up to 1, charged from COST_NEED. Not done: the sound and
 * the item shown when the selected hero's gets charged. */
static void scroll_recharge(u32 character, u32 item)
{
    u32 cost = get(get(item + ITEM_OBJECT_ENTRY) + ITEM_COST);
    const u8 *c = cost != 0 ? script_memory(cost, COST_CHARGES + 1) : NULL;
    u8 *power = power_of(item, character, 0), *flags = power_of(item, character, 1);
    float p;

    if (c == NULL || power == NULL || flags == NULL || !(c[COST_CHARGES] & COST_SIGN)) {
        return;
    }
    p = rd_f32(power) + rd_f32(c + COST_GAIN);  /* 0x005600F4 (magic for nothing) is never set */
    flags[0] = (u8)(p >= rd_f32(c + COST_NEED) ? flags[0] | POWER_CHARGED : flags[0] & ~POWER_CHARGED);
    if (p >= POWER_MOST) {
        p = POWER_MOST;
        flags[0] |= POWER_FULL;
    } else {
        flags[0] &= (u8)~POWER_FULL;
    }
    wr_f32(power, p < 0 ? 0 : p);
}

/* silver.exe 0x004F65D4: each hero's timed event (0x004F6590, each
 * tick): the scrolls in the party's SPECIALS node recharge, but not in
 * a cutscene or a conversation (0x004B69D4). */
/* 0x00569B3C: what a bow's power gains is times this, by the holder's
 * skill (STATS_MISSILE / 60). */
#define SKILL_STEP 60
static const float SKILL_GAIN[] = {
    0.6f, 0.7f, 0.8f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f, 1.7f, 1.8f, 1.9f, 2.0f
};
#define SKILL_GAINS ((int)(sizeof(SKILL_GAIN) / sizeof(SKILL_GAIN[0])))

/* silver.exe 0x004F6A90: a tick of another item's power, its own. A worn
 * ring or amulet runs down; what is held comes back once used, a bow by
 * its holder's skill. Not done: the sound and the item shown when one
 * with COST_TELLS is full again. */
#define COST_TELLS 0x04                 /* of COST_CHARGES: it runs down as a ring does */
#define COST_STILL 0x40                 /* no ticks of its own (0x004F404C): a scroll's */
static void item_recharge(u32 item)
{
    u32 entry = get(item + ITEM_OBJECT_ENTRY), cost = entry != 0 ? get(entry + ITEM_COST) : 0;
    u32 by = get(item + ITEM_OBJECT_EQUIPPED_BY);
    const u8 *c = cost != 0 ? script_memory(cost, COST_CHARGES + 1) : NULL;
    u8 *power, *flags;
    float p;

    if (c == NULL || (c[COST_CHARGES] & COST_STILL) || (power = script_memory(item + ITEM_POWER, 4)) == NULL
        || (flags = script_memory(item + ITEM_POWER_FLAGS, 4)) == NULL) {
        return;
    }
    p = rd_f32(power);
    if (c[COST_CHARGES] & COST_SIGN) {
        if ((c[COST_CHARGES] & COST_TELLS) || get(entry + ITEM_KIND) == KIND_12) {
            p += by != 0 ? -rd_f32(c + COST_NEED) : rd_f32(c + COST_GAIN);
        } else if (flags[0] & POWER_USED) {
            p += rd_f32(c + COST_GAIN);
        }
    } else if (!(flags[0] & POWER_USED)) {
        p = POWER_MOST;                 /* ours: a saved game from before the items had it */
    } else if (by != 0) {
        int skill = (int)(s32)get(get(by + OBJECT_STATS) + STATS_MISSILE) / SKILL_STEP;

        p += rd_f32(c + COST_GAIN) * SKILL_GAIN[skill < 0 ? 0 : skill >= SKILL_GAINS ? SKILL_GAINS - 1 : skill];
    }
    flags[0] = (u8)(p >= rd_f32(c + COST_NEED) ? flags[0] | POWER_CHARGED : flags[0] & ~POWER_CHARGED);
    flags[0] = (u8)(p >= POWER_MOST ? flags[0] | POWER_FULL : flags[0] & ~POWER_FULL);
    wr_f32(power, p < 0 ? 0 : p > POWER_MOST ? POWER_MOST : p);
}

static void items_recharge(void)
{
    int i;

    if (control_mode() == CONTROL_2 || control_mode() == CONTROL_DIALOG) {
        return;
    }
    for (i = 0; i < PIE_ITEM_OBJECTS; i++) {
        u32 item = pie_item_object(i);

        if (item != 0) {
            item_recharge(item);
        }
    }
}

/* The weapon in hand's use paid (0x004CDB75, ai_shoot 0x004B0462): 0
 * when it is not charged for one, and is to wait. */
static int weapon_paid(int index)
{
    u32 address = object_address(index), weapon = get(get(address + OBJECT_PART_70) + PART_70_WEAPON);

    return weapon != 0 && item_use_cost(weapon, address) == COST_PAID;
}

/* Whether the staff in hand has the power for a cast. Without it the
 * original turns the cast into the normal attack (0x004CDBB6). */
static int wand_charged(int index)
{
    u32 weapon = get(get(object_address(index) + OBJECT_PART_70) + PART_70_WEAPON);

    return weapon != 0 && (get(weapon + ITEM_POWER_FLAGS) & POWER_CHARGED) != 0;
}

static void scrolls_recharge(void)
{
    int i, octant, k;

    if (control_mode() == CONTROL_2 || control_mode() == CONTROL_DIALOG) {
        return;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i);

        if (address == 0 || !(get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO)) {
            continue;
        }
        for (octant = 0; octant < PIE_OCTANTS; octant++) {
            u32 items[PIE_OCTANT_ITEMS];

            pie_octant(0, PIE_SPECIALS, octant, items);
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                if (items[k] != 0 && get(get(items[k] + ITEM_OBJECT_ENTRY) + ITEM_KIND) == ITEM_KIND_SCROLL) {
                    scroll_recharge(address, items[k]);
                }
            }
        }
    }
}

/* silver.exe 0x004B4194 char_special_move: with a sword (kind 1) in
 * hand and an item readied (+0x108) whose use is paid (item_use_cost),
 * the item's icon picks the move (0x005380C0 .. 0x00538B7C, each "move
 * kind, its animation, attack"). Ours pays only for a move it makes.
 * Not done: state 34, icon 0x6E's cast (0x00515BE4) and 0x6C's +0x80
 * +0x118 = 16. */
static const struct { u32 icon; int kind; } SPECIAL_MOVES[] = {
    { 0x60, 20 }, { 0x62, 21 }, { 0x64, 22 }, { 0x66, 23 }, { 0x68, 24 }, { 0x6A, 26 }, { 0x6C, 25 }
};

/* How far forward the animation playing carries its root. */
static float move_goes(int index)
{
    struct anim_bone bones[1];
    const struct anim *a = charanim_get(charanim_handle(index));

    if (a == NULL || a->frames < 2) {
        return 0;
    }
    anim_pose(a, (float)(a->frames - 1), bones, 1);
    return bones[0].has_position ? SLV_MAX(bones[0].position[2], 0.0f) : 0;
}

int combat_special(int index, const float point[3])
{
    u32 address = index >= 0 && index < OBJECT_VIEW_MAX ? object_address(index) : 0;
    u32 part = address != 0 ? get(address + OBJECT_PART_70) : 0;
    u32 weapon = part != 0 ? get(part + PART_70_WEAPON) : 0, scroll = part != 0 ? get(part + PART_70_SCROLL) : 0;
    u32 entry = weapon != 0 ? get(weapon + ITEM_OBJECT_ENTRY) : 0, icon;
    struct object_view v;
    size_t i;

    if (entry == 0 || get(entry + ITEM_KIND) != KIND_1 || scroll == 0 || get(scroll + ITEM_OBJECT_ENTRY) == 0) {
        return 0;
    }
    icon = get(get(scroll + ITEM_OBJECT_ENTRY) + ITEM_ICON);
    for (i = 0; i < sizeof(SPECIAL_MOVES) / sizeof(SPECIAL_MOVES[0]); i++) {
        if (SPECIAL_MOVES[i].icon == icon) {
            int paid = item_use_cost(scroll, address);

            if (paid != COST_PAID) {
                slv_log("combat: %s's special move refused (%d)\n", (const char *)script_memory(address + OBJECT_NAME, 1),
                        paid);
                return 0;
            }
            slv_log("combat: %s's special move %d\n", (const char *)script_memory(address + OBJECT_NAME, 1),
                    SPECIAL_MOVES[i].kind);
            if (!combat_move(index, SPECIAL_MOVES[i].kind, point)) {
                return 0;
            }
            s_moves[index].goes = move_goes(index);
            if (object_view(index, &v)) {
                s_moves[index].from[0] = v.position[0];
                s_moves[index].from[1] = v.position[2];
            }
            return 1;
        }
    }
    slv_log("combat: the special move of icon 0x%x is not done yet\n", (unsigned)icon);
    return 0;
}

/* The area spells (0x00515DD8), by the orb and level: the animation
 * (0x00569B80), the effects started at its fire frame (0x00569BD4) and
 * the sound (0x00569C28). An effect is table << 8 | index of
 * fxscript.h's; 0 none. Level 1 of lightning and earth circle the caster
 * (orbital.h). Not done: that some need a high ceiling (0x00569CD0). */
#define EFFECT(table, index) ((table) << 8 | (index))
#define AREA_EFFECTS 3
static const struct { int code, level, anim, sound, effects[AREA_EFFECTS]; } AREA_SPELLS[] = {
    { MAGIC_FIRE, 1, 0x83, 0x7C, { EFFECT(FXSCRIPT_TABLE_0, 0), 0, 0 } },
    { MAGIC_FIRE, 2, 0x83, 0x7D, { EFFECT(FXSCRIPT_TABLE_0, 1), 0, 0 } },
    { MAGIC_FIRE, 3, 0x8B, 0, { EFFECT(FXSCRIPT_TABLE_0, 2), 0, 0 } },
    { MAGIC_LIGHTNING, 1, 0x8B, 0, { 0, 0, 0 } },
    { MAGIC_LIGHTNING, 2, 0x83, 0x8E, { EFFECT(FXSCRIPT_TABLE_1, 3), 0, 0 } },
    { MAGIC_LIGHTNING, 3, 0x8B, 0, { EFFECT(FXSCRIPT_TABLE_1, 0), 0, 0 } },
    { MAGIC_EARTH, 1, 0x8B, 0, { 0, 0, 0 } },
    { MAGIC_EARTH, 2, 0x8B, 0x9C, { EFFECT(FXSCRIPT_TABLE_2, 0), 0, 0 } },
    { MAGIC_EARTH, 3, 0x83, 0, { EFFECT(FXSCRIPT_TABLE_2, 2), EFFECT(FXSCRIPT_TABLE_2, 3), EFFECT(FXSCRIPT_TABLE_2, 5) } },
    { MAGIC_ACID, 1, 0x8B, 0, { EFFECT(FXSCRIPT_TABLE_3, 2), 0, 0 } },
    { MAGIC_ACID, 2, 0x83, 0xA8, { EFFECT(FXSCRIPT_TABLE_3, 0), 0, 0 } },
    { MAGIC_ACID, 3, 0x83, 0, { EFFECT(FXSCRIPT_TABLE_3, 4), 0, 0 } },
    { MAGIC_ICE, 1, 0x83, 0x85, { EFFECT(FXSCRIPT_TABLE_4, 6), 0, 0 } },
    { MAGIC_ICE, 2, 0x83, 0x86, { EFFECT(FXSCRIPT_TABLE_4, 7), 0, 0 } },
    { MAGIC_ICE, 3, 0x8B, 0, { EFFECT(FXSCRIPT_TABLE_4, 0), 0, 0 } },
    { MAGIC_LIGHT, 1, 0x83, 0xAE, { EFFECT(FXSCRIPT_TABLE_5, 2), 0, 0 } },
    { MAGIC_LIGHT, 2, 0x83, 0xAE, { EFFECT(FXSCRIPT_TABLE_5, 2), 0, 0 } },
    { MAGIC_LIGHT, 3, 0x83, 0xAE, { EFFECT(FXSCRIPT_TABLE_5, 2), 0, 0 } },
};
#define AREA_COUNT ((int)(sizeof(AREA_SPELLS) / sizeof(AREA_SPELLS[0])))
#define SOUND_CANNOT 0x66               /* pie's refusal (piemenu.c); ours for 0x00500D94 */
#define STATE_AREA 31                   /* 0x00515F9A */
#define SELF_LIFE (AREA_COUNT + 1)      /* ours, of mover.self */
#define LIGHT_ON_ENEMY 1                /* 0x005167CB: on each enemy */
#define LIGHT_HITS_ENEMY 3
#define SELF_TIME (AREA_COUNT + 2)
#define PARTICLES_QUICK 0x004700D0u
#define PARTICLES_SLOW 0x00470340u
#define SOUND_QUICK 0xB0
#define SOUND_SLOW 0xB1
#define FLAGS_18_TIME 0x10u             /* time magic works on it */
#define PARTICLES_HEAL 0x0046FD14u
#define PARTICLES_RAISE 0x0046FEF0u
#define SOUND_HEAL 0xB2
#define SOUND_RAISE 0xB3

/* An attack with the time orb: it slows the nearest foe not slowed. With
 * life, only at Silver's orb. */
static int time_strike(int index, u32 orb)
{
    int life = magic_code(orb) == MAGIC_LIFE;
    int foe = magic_target(index);
    u32 table = script_variable(SCRIPT_VAR_GEN_ANIMS);
    struct object_view t;

    if (life && (foe < 0 || !silvorb_is(object_address(foe)))) {
        return 0;
    }
    if (foe < 0 || !object_view(foe, &t) || (get(object_address(foe) + OBJECT_FLAGS_18) & FLAGS_18_TIME)
        || !magic_can_cast(object_address(index), orb, MAGIC_COST_CAST)) {
        return 0;
    }
    movement_face(index, t.position);
    if (!play(index, GEN_CAST_AHEAD, 1, STATE_CAST)) {
        return 0;
    }
    s_moves[index].self = life ? SELF_LIFE : SELF_TIME;
    s_moves[index].cast_at = foe + 1;
    s_moves[index].orb = orb;
    s_moves[index].fire_frame = (float)(s32)get(table + GEN_CAST_AHEAD * GEN_ANIM_SIZE + GEN_ANIM_FIRE);
    return 1;
}

/* Whom life goes to. Ours, as a pad points at nobody: a fallen hero, or
 * the one with the least of its hit points; -1 when none needs it. */
static int life_for(void)
{
    float least = 1.0f;
    int i, whom = -1;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i), st = get(address + OBJECT_STATS);
        struct object_view v;
        float share;

        if (address == 0 || !(get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO) || !object_view(i, &v)) {
            continue;
        }
        if (s_moves[i].down) {
            return i;
        }
        share = stat(st, STATS_HIT_POINTS) / SLV_MAX(stat(st, STATS_HIT_POINTS_MOST), 1.0f);
        if (share < least) {
            least = share;
            whom = i;
        }
    }
    return whom;
}

int combat_cast_self(int index)
{
    u32 address = object_address(index), orb = magic_orb(address), table = script_variable(SCRIPT_VAR_GEN_ANIMS);
    int code = magic_code(orb), level = magic_level(orb), i, anim = GEN_CAST_UP, self = 0;

    if (orb == 0 || s_moves[index].playing) {
        return 0;
    }
    if (code == MAGIC_LIFE) {
        self = life_for() >= 0 ? SELF_LIFE : 0;
        s_moves[index].cast_at = 0;
    } else if (code == MAGIC_TIME) {
        self = get(address + OBJECT_FLAGS_18) & FLAGS_18_TIME ? 0 : SELF_TIME;
        s_moves[index].cast_at = 0;
    } else {
        for (i = 0; i < AREA_COUNT; i++) {
            if (AREA_SPELLS[i].code == code && AREA_SPELLS[i].level == level) {
                self = i + 1;
                anim = AREA_SPELLS[i].anim;
            }
        }
        if (orbital_about(index)) {     /* its +0x18 bit 0x40000000 */
            self = 0;
        } else if (self == 0) {
            slv_log("magic: the area spell of code 0x%x, level %d is not done\n", (unsigned)code, level);
        }
    }
    if (self == 0 || !magic_can_cast(address, orb, code == MAGIC_LIFE || code == MAGIC_TIME ? MAGIC_COST_CAST : MAGIC_COST_SECOND)) {
        if (get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
            sfx_play(SOUND_CANNOT);
        }
        return 0;
    }
    if (!play(index, anim, 1, code == MAGIC_LIFE || code == MAGIC_TIME ? STATE_CAST : STATE_AREA)) {
        return 0;
    }
    s_moves[index].self = self;
    s_moves[index].orb = orb;
    s_moves[index].fire_frame = (float)(s32)get(table + (u32)anim * GEN_ANIM_SIZE + GEN_ANIM_FIRE);
    slv_log("magic: %s casts code 0x%x, level %d, about it\n", (const char *)script_memory(address + OBJECT_NAME, 1),
            (unsigned)code, level);
    return 1;
}

#define RAISED_GLOW 80                  /* 0x00523D74, ticks */
#define ORB_STRUCK_DAMAGE 0x50          /* 0x00523EEA, 0x00524308 */

/* silver.exe 0x00523CE2, 0x005242AE: life and time hurt no foe but
 * Silver's orb, while it is their element. Elsewhere a 0 shows. 1 when
 * the foe is the orb. */
static int orb_struck(int index, int foe, u32 orb)
{
    u32 st = get(object_address(index) + OBJECT_STATS), kinds = get(get(orb + ITEM_OBJECT_ENTRY) + ITEM_DAMAGE_KINDS);

    if (foe < 0 || !silvorb_is(object_address(foe))) {
        return 0;
    }
    if ((get(get(object_address(foe) + OBJECT_STATS) + STATS_IMMUNE) & kinds) != 0) {
        floatnum_hit(foe, 0, 0);
        return 1;
    }
    combat_area_hit(index, foe, ORB_STRUCK_DAMAGE, 0, level_of(st), (s32)get(st + STATS_MAGIC), kinds);
    sfx_play(magic_code(orb) == MAGIC_LIFE ? SOUND_HEAL : SOUND_SLOW);
    if (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
        magic_practise();
    }
    magic_spend(object_address(index), orb, MAGIC_COST_CAST);
    return 1;
}

/* silver.exe 0x00523BDC, for a hero. */
static void life_fire(int index, u32 orb)
{
    int whom = life_for(), raises;
    struct object_view v;
    u32 st;
    s32 hp;

    if (whom < 0 || !object_view(whom, &v)) {
        return;
    }
    st = get(object_address(whom) + OBJECT_STATS);
    raises = s_moves[whom].down;
    hp = magic_life_heals(magic_level(orb), raises) + (raises ? 0 : (s32)get(st + STATS_HIT_POINTS));
    put(st + STATS_HIT_POINTS, (u32)SLV_MIN(hp, (s32)get(st + STATS_HIT_POINTS_MOST)));
    floatnum_healed(whom, magic_life_heals(magic_level(orb), raises));
    if (raises) {
        s_moves[whom].down = 0;
        s_moves[whom].playing = 0;
        put(object_address(whom) + OBJECT_STATE, STATE_STANDING);
        charanim_play(whom, general_handle(whom, GEN_STAND), 1);
    }
    slv_log("magic: life %s %s, %d hit points\n", raises ? "raises" : "heals",
            (const char *)script_memory(object_address(whom) + OBJECT_NAME, 1), (int)get(st + STATS_HIT_POINTS));
    psys_start(raises ? PARTICLES_RAISE : PARTICLES_HEAL, v.position, NULL, 0, 0);
    if (raises) {
        glow_start(whom, RAISED_GLOW, GLOW_RAISED);
    }
    sfx_play(raises ? SOUND_RAISE : SOUND_HEAL);
    if (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
        magic_practise();
    }
    magic_spend(object_address(index), orb, MAGIC_COST_CAST);
}

/* silver.exe 0x005240C0 magic_time: a hero lives faster, a foe slower,
 * for a while. */
static void time_fire(int index, int whom, u32 orb)
{
    static const float RATE[2][3] = { { 1.25f, 1.5f, 2.0f }, { 0.5f, 0.25f, 0.125f } };     /* 0x00569D7C, 0x00569D88 */
    static const int TICKS[3] = { 900, 1500, 1200 };
    u32 address = object_address(whom);
    int level = magic_level(orb), foe = (get(address + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) != 0;
    struct object_view v;

    if (level < 1 || !object_view(whom, &v) || (get(address + OBJECT_FLAGS_18) & FLAGS_18_TIME)) {
        return;
    }
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) | FLAGS_18_TIME);
    charanim_set_rate(whom, RATE[foe][level - 1]);
    s_moves[whom].timed = TICKS[level - 1];
    s_moves[whom].timed_look = psys_start(foe ? PARTICLES_SLOW : PARTICLES_QUICK, v.position, NULL, 0, 0);
    sfx_play(foe ? SOUND_SLOW : SOUND_QUICK);
    slv_log("magic: time %s %s\n", foe ? "slows" : "quickens", (const char *)script_memory(address + OBJECT_NAME, 1));
    if (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
        magic_practise();
    }
    magic_spend(object_address(index), orb, MAGIC_COST_CAST);
}

/* silver.exe 0x00524458: until it runs out. */
static void time_tick(int index)
{
    struct mover *m = &s_moves[index];
    u32 address = object_address(index);
    struct object_view v;

    if (m->timed <= 0) {
        return;
    }
    if (object_view(index, &v)) {
        psys_move(m->timed_look, v.position);
    }
    if (--m->timed == 0) {
        charanim_set_rate(index, 1.0f);
        psys_stop(m->timed_look);
        put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) & ~FLAGS_18_TIME);
    }
}

void combat_time_ends(int index)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].timed > 0) {
        s_moves[index].timed = 1;
        time_tick(index);
    }
}

/* silver.exe 0x0051610C: the spell at its animation's fire frame. */
static void self_fire(int index)
{
    struct mover *m = &s_moves[index];
    int self = m->self, i;
    u32 orb = m->orb;
    struct object_view v;

    m->self = 0;
    m->orb = 0;
    if (m->cast_at > 0 && (self == SELF_TIME || self == SELF_LIFE) && orb_struck(index, m->cast_at - 1, orb)) {
        return;
    }
    if (self == SELF_TIME) {
        time_fire(index, m->cast_at > 0 ? m->cast_at - 1 : index, orb);
        return;
    }
    if (self == SELF_LIFE) {
        life_fire(index, orb);
        return;
    }
    if (self <= 0 || self > AREA_COUNT || !object_view(index, &v)) {
        return;
    }
    for (i = 0; i < AREA_EFFECTS; i++) {
        int e = AREA_SPELLS[self - 1].effects[i];

        if (e != 0) {
            fxscript_start(e >> 8, e & 0xFF, v.position, index);
        }
    }
    if (AREA_SPELLS[self - 1].level == 1 && (AREA_SPELLS[self - 1].code == MAGIC_LIGHTNING
        || AREA_SPELLS[self - 1].code == MAGIC_EARTH)) {
        orbital_start(AREA_SPELLS[self - 1].code == MAGIC_EARTH ? ORBITAL_ROCKS : ORBITAL_LIGHTNINGS, index);
    }
    if (AREA_SPELLS[self - 1].code == MAGIC_LIGHT) {
        lightgen_start(LIGHTGEN_SPELL, v.position, index, 0);      /* 0x00516796 */
        for (i = 0; i < OBJECT_VIEW_MAX; i++) {
            u32 other = object_address(i);

            if (other != 0 && (get(other + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) && !s_moves[i].dying) {
                fxscript_start(FXSCRIPT_TABLE_5, LIGHT_ON_ENEMY, v.position, i);
                fxscript_start_on(FXSCRIPT_TABLE_5, LIGHT_HITS_ENEMY, v.position, index, i);
            }
        }
    }
    if (AREA_SPELLS[self - 1].sound != 0) {
        sfx_play(AREA_SPELLS[self - 1].sound);
    }
    magic_spend(object_address(index), orb, MAGIC_COST_SECOND);
    if (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
        magic_practise();
    }
}

int combat_play_general(int index, int slot, u32 state)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && play(index, slot, 1, state);
}

void combat_end_move(int index)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].playing && !s_moves[index].dying && !s_moves[index].down) {
        s_moves[index].playing = 0;
        s_moves[index].strikes = 0;
        object_stand(index);
    }
}

int combat_use_paid(u32 item, u32 character)
{
    return item_use_cost(item, character) == COST_PAID;
}

int combat_busy(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].playing;
}

int combat_move_any(int index, int kind, const float point[3])
{
    if (!combat_move(index, kind, point)) {
        return 0;
    }
    s_moves[index].any_side = 1;
    return 1;
}

/* The sides that fight each other: a hero and an enemy. */
int combat_foes(u32 a, u32 b)
{
    u32 fa = get(a + OBJECT_FLAGS), fb = get(b + OBJECT_FLAGS);
    int ours_a = (fa & OBJECT_FLAG_HERO) || (fa & SUMMON_GOLEM_FLAGS) == SUMMON_GOLEM_FLAGS;
    int ours_b = (fb & OBJECT_FLAG_HERO) || (fb & SUMMON_GOLEM_FLAGS) == SUMMON_GOLEM_FLAGS;

    if (get(b + OBJECT_FLAGS_18) & OBJECT_UNTOUCHED) {
        return 0;
    }
    return (ours_a && (fb & OBJECT_FLAG_ENEMY)) || ((fa & OBJECT_FLAG_ENEMY) && ours_b);
}

/* silver.exe 0x004DAC14 char_fall: a hero with no hit points left falls
 * (keeping 1, 0x004E15D6): its sound, state OBJECT_STATE_DOWN, out of
 * its fight, "unc_fall". With no hero selected (and no hero of
 * character 6 with +0x20 bit 0x20000 standing, 0x004DAE24: not done)
 * the game is over (0x00534F60). Not done: what the original clears and
 * unequips, the routine it then runs (0x004DAE9C: getting up?). Ours:
 * the fallen hero leaves the selection (0x0053976C is not read). */
/* silver.exe 0x004DA9A8: every hero, NPC and enemy but the fallen one
 * forgets it (0x004DA6B0): its AI, and the fight it had with it. Not
 * done: the other fields 0x004DA6B0 clears (part +0x70's +0x68 to
 * +0x144, part +0x80's +0x148). */
void combat_forget_fallen(int index)
{
    u32 gone = object_address(index);
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        int kind = object_kind(i);

        if (i == index || (kind != 'H' && kind != 'N' && kind != 'F')) {
            continue;
        }
        ai_forget_character(object_address(i), gone);
        if (s_moves[i].target == index + 1 || get(get(object_address(i) + OBJECT_PART_70) + PART_70_TARGET_NOW) == gone) {
            combat_stop(i);
        }
    }
}

static void fall(int index)
{
    u32 address = object_address(index);

    put(get(address + OBJECT_STATS) + STATS_HIT_POINTS, 1);
    sfx_play(SOUND_FALL);
    s_moves[index].target = 0;
    s_moves[index].waits = 0;
    s_moves[index].down = 1;
    play(index, GEN_UNC_FALL, 1, OBJECT_STATE_DOWN);
    combat_forget_fallen(index);
    object_unselect(index);
    slv_log("combat: %s falls\n", (const char *)script_memory(address + OBJECT_NAME, 1));
    if (object_first_selected() < 0) {
        gameover_start();
    }
}

/* silver.exe 0x004D9A5C, the death of one whose +0x20 has bit 0x01000000
 * (the golem's script sets it): while an enemy that raises them is about
 * and it has not fallen its last time (stats +0xA4), it breaks and lies
 * there, its hit points the most halved for each time. 0x004D9C6C: it
 * gets up when it is raised, or there is no one to raise it. */
static int breaks(int index)
{
    u32 address = object_address(index), st = get(address + OBJECT_STATS), falls;

    if (!(get(address + OBJECT_FLAGS) & FLAGS_BREAKS) || st == 0) {
        return 0;
    }
    falls = get(st + STATS_FALLS) + 1;
    put(st + STATS_FALLS, falls);
    if (falls == get(st + STATS_FALLS_MOST) || !ai_raiser() || !play(index, GEN_DIE, 1, OBJECT_STATE_DOWN)) {
        return 0;
    }
    put(st + STATS_HIT_POINTS, SLV_MAX(get(st + STATS_HIT_POINTS_MOST) >> SLV_MIN(falls, 31u), 1u));
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) | FLAGS_18_BROKEN);
    ai_pause(address, 0xFFFFFFFFu);
    s_moves[index].target = 0;
    s_moves[index].waits = 0;
    s_moves[index].broken = BROKEN_FALLS;
    combat_forget_fallen(index);
    slv_log("combat: %s breaks, and can be raised\n", (const char *)script_memory(address + OBJECT_NAME, 1));
    return 1;
}

/* 1 while it is down. */
static int broken_tick(int index)
{
    struct mover *m = &s_moves[index];
    u32 address = object_address(index);

    if (address == 0) {
        m->broken = 0;
        return 0;
    }
    if (m->broken == BROKEN_FALLS && !m->playing) {
        m->broken = BROKEN_LIES;
    } else if (m->broken == BROKEN_LIES
               && (!(get(address + OBJECT_FLAGS_18) & FLAGS_18_BROKEN) || !ai_raiser())) {
        m->broken = play(index, GEN_MENDS, 1, OBJECT_STATE_DOWN) ? BROKEN_RISES : 0;
    } else if (m->broken == BROKEN_RISES && !m->playing) {
        m->broken = 0;
        put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) & ~FLAGS_18_BROKEN);
        ai_resume(address);
        object_stand(index);
    }
    return m->broken != 0;
}

/* No hit points left: a hero falls, any other plays its death and
 * leaves the game. */
static void die(int index)
{
    u32 address = object_address(index);

    if (get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
        fall(index);
        return;
    }
    if (silvorb_beaten(address) || breaks(index) || ai_death(address)) {
        return;
    }
    s_moves[index].target = 0;
    s_moves[index].waits = 0;
    pie_drop_all(address);              /* 0x004DA470 */
    if (play(index, GEN_DIE, 1, OBJECT_STATE_DYING)) {     /* 0x004DA110 */
        s_moves[index].dying = 1;
    } else {
        object_remove(index);
    }
}

/* silver.exe 0x00530B58 char_kill: flags +0x18 bits 0x00300000 set, no
 * hit points, and its death routine (part +0x70's +0x154: 0x004DA110,
 * which puts it in state 27) takes it from there: ours, the death
 * above. */
void combat_kill(int index)
{
    u32 address = object_address(index), st = get(address + OBJECT_STATS);

    if (address == 0 || s_moves[index].dying || s_moves[index].down) {
        return;
    }
    put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) | FLAGS_18_KILLED);
    if (st != 0) {
        put(st + STATS_HIT_POINTS, 0);
    }
    die(index);
}

#define FLASH_COLOUR 15                 /* 0x004E3222, 0x004E32D1 */
#define FLASH_TICKS 5

/* A hit's damage (weapon_damage), taken off the hit points, which do not
 * go below 0. Ours, as the hit routine (0x00543800) is not read: one
 * with none left plays its death and leaves the game (not a hero: the
 * heroes' death is not done); an enemy a hero hits fights back. */
static void hurt_by(int attacker, int target, int damage)
{
    u32 a = object_address(attacker), t = object_address(target), st = get(t + OBJECT_STATS);
    s32 hp;

    if (st == 0 || s_moves[target].dying || s_moves[target].broken || s_moves[target].down) {
        return;
    }
    /* Ours, as the hit routine (0x00543800) is not read: "Absolute
     * Protection" takes all of it, "Enchanted Armour" half. */
    if (potion_on(t) == POTION_PROTECTION) {
        charfx_flash(target, FLASH_COLOUR, FLASH_TICKS);    /* 0x004E3227 */
        return;
    }
    if (potion_on(t) == POTION_ARMOUR) {
        damage = SLV_MAX(damage / 2, 1);
    }
    hp = (s32)get(st + STATS_HIT_POINTS) - damage;
    put(st + STATS_HIT_POINTS, (u32)(hp < 0 ? 0 : hp));
    slv_log("combat: %s has %d hit points\n", (const char *)script_memory(t + OBJECT_NAME, 1), hp < 0 ? 0 : (int)hp);
    floatnum_hit(target, damage, get(get(t + OBJECT_PART_70) + PART_70_CRITICAL) == CRITICAL);
    if (hp <= 0) {
        die(target);
        return;
    }
    if ((get(a + OBJECT_FLAGS) & OBJECT_FLAG_HERO) && (get(t + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)
        && s_moves[target].target == 0 && !ai_fights_alone(t)) {
        s_moves[target].target = attacker + 1;
        s_moves[target].next = g_tick_count + FIGHT_PAUSE_MIN;
    }
}

static void hurt(int attacker, int target)
{
    u32 weapon = get(get(object_address(attacker) + OBJECT_PART_70) + PART_70_WEAPON);
    u32 kinds = weapon != 0 ? get(get(weapon + ITEM_OBJECT_ENTRY) + WEAPON_DAMAGE_KINDS) : 0;
    u32 immune = get(get(object_address(target) + OBJECT_STATS) + STATS_IMMUNE);

    /* Ours, as for the shots: what it is immune to does nothing to it,
     * and bare hands do nothing to Silver's orb. */
    if (kinds != 0 ? (immune & kinds) == kinds : silvorb_is(object_address(target))) {
        floatnum_hit(target, 0, 0);
        return;
    }
    if (!s_moves[target].dying && !s_moves[target].broken && !s_moves[target].down) {
        hurt_by(attacker, target, weapon_damage(object_address(attacker), object_address(target)));
    }
}

#define REEL_REST 140                   /* ours: two seconds */
#define VAR_DAMAGE 72                   /* 0x006919EC: chars/damage.SCT, 12 words a row */
#define DAMAGE_LEVEL 0x00
#define DAMAGE_SHOT 0x04
#define DAMAGE_BY_STRENGTH 0x0C
#define DAMAGE_MOST 0x10
#define DAMAGE_KINDS 0x28

/* What a shot or an area does once its damage is known: rolled (0.8 of
 * it and 1 .. 0.4), a kind the target absorbs heals it. */
static void hit_for(int attacker, int target, float d, s32 most_done, u32 kinds, const char *what)
{
    u32 t = object_address(target), part = get(t + OBJECT_PART_70), st = get(t + OBJECT_STATS), state = get(t + OBJECT_STATE);
    float most = (float)(d * 0.4);
    int n = (int)(d * 0.8 + roll((int)(most < 1 ? 1 : most)) + 0.5);

    if (most_done != 0 && n > most_done) {
        n = (int)most_done;
    }
    slv_log("%s Damage %d   RDamage %d: %s\n", what, (int)(d + 0.5f), n, (const char *)script_memory(t + OBJECT_NAME, 1));
    if (kinds != 0 && (get(st + STATS_IMMUNE) & kinds) == kinds) {
        floatnum_hit(target, 0, 0);     /* ours: as life and time show it (0x00523EC1) */
        return;
    }
    if (get(st + STATS_ABSORBS) & kinds) {
        floatnum_healed(target, n);
        n += (int)get(st + STATS_HIT_POINTS);
        put(st + STATS_HIT_POINTS, (u32)SLV_MIN(n, (int)get(st + STATS_HIT_POINTS_MOST)));
        return;
    }
    put(part + PART_70_CRITICAL, NOT_CRITICAL);
    put(part + PART_70_HITS, get(part + PART_70_HITS) + 1);
    if (attacker >= 0) {
        put(part + PART_70_HIT_LAST, object_address(attacker));
    }
    hurt_by(attacker, target, n);
    /* Ours: whoever reeled lately stands the next, or shots from afar
     * would hold a character where it is. */
    if (!s_moves[target].dying && !s_moves[target].broken && !s_moves[target].down && (!s_moves[target].playing || !s_moves[target].strikes)
        && !ai_fights_alone(t) && (s32)(g_tick_count - s_moves[target].reels) >= 0) {
        s_moves[target].reels = g_tick_count + REEL_REST;
        play(target, GEN_HIT_FACE, 1, state);
    }
}

static int can_be_hit(int target)
{
    u32 t = object_address(target);

    return t != 0 && !(get(t + OBJECT_FLAGS_18) & OBJECT_UNTOUCHED) && get(t + OBJECT_PART_70) != 0
        && get(t + OBJECT_STATS) != 0 && !s_moves[target].dying
        && !s_moves[target].broken
        && !s_moves[target].down;
}

/* silver.exe 0x004E32C6, 0x004E333C: the Ring of Resist Magic takes it,
 * with a flash. */
static int resists_magic(int target)
{
    if (!charfx_resists_magic(object_address(target))) {
        return 0;
    }
    charfx_flash(target, FLASH_COLOUR, FLASH_TICKS);
    return 1;
}

int combat_weapon_level(int index)
{
    u32 weapon = get(get(object_address(index) + OBJECT_PART_70) + PART_70_WEAPON);
    u32 entry = weapon != 0 ? get(weapon + ITEM_OBJECT_ENTRY) : 0;

    switch (entry != 0 ? get(entry + ITEM_KIND) : 0) {
    case KIND_1: case KIND_2: case KIND_7: case KIND_11:
        return (int)(s32)get(entry + WEAPON_LEVEL);
    default:
        return 0;
    }
}

/* silver.exe 0x0048ADF0 projectile_damage. An archer above the bow's
 * level shoots at the bow's, with the skill of its base grown to it. */
void combat_shot_hit(int attacker, int target, int row, int magic, int weapon_level)
{
    u32 rows = (u32)script_variable(VAR_DAMAGE), r = rows != 0 && row >= 0 ? get(rows + 4u * (u32)row) : 0;
    u32 a = object_address(attacker), st = get(a + OBJECT_STATS);
    int level = level_of(st), i;
    float d = (float)(s32)get(r + DAMAGE_SHOT), measure;

    if (!can_be_hit(target) || r == 0 || (magic && resists_magic(target))) {
        return;
    }
    if (d <= 0) {
        return;                         /* its end's effect does the harm */
    }
    if (magic) {
        measure = stat(st, get(r + DAMAGE_BY_STRENGTH) != 0 ? STATS_STRENGTH : STATS_MAGIC);
    } else if (weapon_level > 0 && weapon_level < level) {
        level = weapon_level;
        measure = stat(st, STATS_MISSILE_BASE);
        for (i = 1; i < level; i++) {
            measure = (float)(measure * 0.2 + measure);     /* 0x0057EB64 */
        }
    } else {
        measure = stat(st, STATS_MISSILE);
    }
    for (i = 1; i < level; i++) {
        d = (float)(magic ? d * 0.15 + d : d * 0.2 + d + i);     /* 0x0057EB5C, 0x0057EB6C */
    }
    d = measure / LEVEL_MEASURE[level] * d;
    if ((get(a + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) && (s32)get(r + DAMAGE_LEVEL) > level) {
        d = (float)level / (float)(s32)get(r + DAMAGE_LEVEL) * d;
        d = d < 1 ? 1 : d;
    }
    hit_for(attacker, target, d, (s32)get(r + DAMAGE_MOST), get(r + DAMAGE_KINDS), "Shot");
}

/* silver.exe 0x0048B148: "Area Damage %d   RDamage %d". */
void combat_area_hit(int attacker, int target, s32 damage, s32 row_level, s32 level, s32 measure, u32 kinds)
{
    int at = level < 1 ? 1 : level > LEVEL_TOP ? LEVEL_TOP : (int)level, i;
    float d = (float)damage;

    if (!can_be_hit(target) || resists_magic(target)) {
        return;
    }
    for (i = 1; i < at; i++) {
        d = (float)(d * 0.2 + d);
    }
    d = (float)measure / LEVEL_MEASURE[at] * d;
    if (row_level > at) {
        d = (float)at / (float)row_level * d;
        d = d < 1 ? 1 : d;
    }
    hit_for(attacker, target, d, 0, kinds, "Area");
}

#define SIDES (OBJECT_FLAG_HERO | OBJECT_FLAG_NPC | OBJECT_FLAG_ENEMY)

/* Ours: a move at its middle hits the foes in front within reach (a
 * script's move, combat_move_any, any character of another side); one
 * dodging or parrying is not hit. A hit counts at part +0x70's +0x3C
 * (as 0x004E09F0 does) and plays "HitFace". Not done: the damage, the
 * knock back. */
static void strike(int index)
{
    struct object_view v, t;
    u32 address = object_address(index);
    float fx, fz, to_go = 0;
    int i;

    if (!object_view(index, &v)) {
        return;
    }
    v.angle += charanim_turn(charanim_handle(index));   /* where it will have turned to */
    fx = sinf(v.angle * DEGREES_RADIAN);
    fz = cosf(v.angle * DEGREES_RADIAN);
    if (s_moves[index].goes > 0) {
        float x = v.position[0] - s_moves[index].from[0], z = v.position[2] - s_moves[index].from[1];

        to_go = SLV_MAX(s_moves[index].goes - sqrtf(x * x + z * z), 0.0f);
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i), state;
        float dx, dz, d, along;

        if (i == index || other == 0 || s_moves[i].dying || s_moves[i].broken || s_moves[i].down || !object_view(i, &t)
            || !(combat_foes(address, other) || (s_moves[index].any_side && (get(other + OBJECT_FLAGS) & SIDES)
                                                  && !(get(other + OBJECT_FLAGS) & get(address + OBJECT_FLAGS) & SIDES)))) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        /* A special move's blow is along the way its animation has still to
         * go: ours, as an edge stops it here (Falcon goes 600: Apocalypse
         * over the lava is hit so from the ledge). */
        along = SLV_MAX(0.0f, SLV_MIN(dx * fx + dz * fz, to_go));
        dx -= along * fx;
        dz -= along * fz;
        d = sqrtf(dx * dx + dz * dz);
        if (along > 0 && d < HIT_REACH) {
            dx = fx;
            dz = fz;
            d = 1;
        }
        if (d > HIT_REACH || (d > 0 && (dx * fx + dz * fz) / d < HIT_COS)) {
            continue;
        }
        state = get(other + OBJECT_STATE);
        if (state == STATE_DODGE || state == STATE_PARRY || (get(other + OBJECT_FLAGS_18) & OBJECT_UNTOUCHED)) {
            continue;
        }
        /* Ours: a shield up stops a blow from in front of its bearer
         * (the original's guard box in state 24, 0x004D8717, is not
         * done). */
        if (state == STATE_SHIELD && -(dx * sinf(t.angle * DEGREES_RADIAN) + dz * cosf(t.angle * DEGREES_RADIAN)) > 0) {
            slv_log("combat: %s's shield stops %s\n", (const char *)script_memory(other + OBJECT_NAME, 1),
                    (const char *)script_memory(address + OBJECT_NAME, 1));
            continue;
        }
        combat_hit(index, i);
    }
}

void combat_hit(int index, int target)
{
    u32 address = object_address(index), other = object_address(target);
    u32 part = get(other + OBJECT_PART_70), state = get(other + OBJECT_STATE);

    if (address == 0 || other == 0 || part == 0) {
        return;
    }
    put(part + PART_70_HITS, get(part + PART_70_HITS) + 1);
    put(part + PART_70_HIT_LAST, address);
    hurt(index, target);
    slv_log("combat: %s hits %s (tick %u, control %d)\n", (const char *)script_memory(address + OBJECT_NAME, 1),
            (const char *)script_memory(other + OBJECT_NAME, 1), (unsigned)g_tick_count, control_mode());
    if (!s_moves[target].dying && !s_moves[target].broken && !s_moves[target].down && (!s_moves[target].playing || !s_moves[target].strikes)
        && !ai_fights_alone(other)) {
        play(target, GEN_HIT_FACE, 1, state);
    }
}

int combat_nearest_foe(int index, float position[3])
{
    struct object_view v, t;
    u32 address = object_address(index);
    float best = (2 * HIT_REACH) * (2 * HIT_REACH);
    int i, found = -1;

    if (address == 0 || !object_view(index, &v)) {
        return -1;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i);
        float dx, dz;

        if (i == index || other == 0 || charfx_unseen(other) || !combat_foes(address, other) || !object_view(i, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if (dx * dx + dz * dz < best) {
            best = dx * dx + dz * dz;
            found = i;
            memcpy(position, t.position, sizeof(t.position));
        }
    }
    return found;
}

int combat_next_foe(int index, int after, float position[3])
{
    struct object_view v, t;
    u32 address = object_address(index);
    int n, i;

    if (address == 0 || !object_view(index, &v)) {
        return -1;
    }
    for (n = 1; n <= OBJECT_VIEW_MAX; n++) {
        u32 other;
        float dx, dz;

        i = ((after < 0 ? -1 : after) + n + OBJECT_VIEW_MAX) % OBJECT_VIEW_MAX;
        other = object_address(i);
        if (i == index || other == 0 || s_moves[i].dying || s_moves[i].broken || charfx_unseen(other)
            || !combat_foes(address, other) || !object_view(i, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if (dx * dx + dz * dz < (2 * HIT_REACH) * (2 * HIT_REACH)) {
            memcpy(position, t.position, sizeof(t.position));
            return i;
        }
    }
    return -1;
}

#define FLIER_OUT_OF_REACH (2 * HIT_REACH) /* ours */

static int wand_shot(int index);

int combat_engage(int index)
{
    struct object_view v, t;
    u32 address = object_address(index);
    float best = 0;
    int i, found = -1, found_reached = 0, shoots;

    if (address == 0 || !object_view(index, &v)) {
        return 0;
    }
    shoots = wand_shot(index) >= 0 || magic_castable(index) || missile_held(index) >= 0;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i);
        float dx, dz, d;
        int reached;

        /* Ours: the player's fight leaves a flier high out of reach. */
        if (i == index || other == 0 || !combat_foes(address, other) || charfx_unseen(other) || s_moves[i].dying
            || s_moves[i].broken || s_moves[i].down
            || !object_view(i, &t)
            || (object_flies(other) && fabsf(t.position[1] - v.position[1]) > FLIER_OUT_OF_REACH)) {
            continue;
        }
        /* Ours: a foe a way leads to (or any, for one who shoots) before
         * the nearest, as one on a ledge would hold the fight. */
        reached = shoots || object_flies(other) || movement_can_reach(index, i);
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        d = dx * dx + dz * dz;
        if (found < 0 || (reached && !found_reached) || (reached == found_reached && d < best)) {
            best = d;
            found = i;
            found_reached = reached;
        }
    }
    if (found < 0) {
        return 0;
    }
    s_moves[index].target = found + 1;
    s_moves[index].next = g_tick_count;
    return 1;
}

/* silver.exe 0x004D0EC0 (the bows, by the item's +0x34) and 0x004D217C
 * (what is thrown): the shots of the weapons that leave the hand. */
#define GEN_BOW_SHOOT 0x2F              /* "bowshoot" */
#define GEN_BOW_TURNS 0x3C              /* a quarter turn left, right, a half left, right */
#define GEN_THROW 0x7F                  /* "throw" */
#define GEN_THROW_TURNS 0x7B            /* the same four */
static const struct { u32 code; int kind, anim; } MISSILES[] = {
    { 0x20, 1, GEN_BOW_SHOOT }, { 0x24, 3, GEN_BOW_SHOOT }, { 0x26, 4, GEN_BOW_SHOOT }, { 0x2C, 5, GEN_BOW_SHOOT },
    { 0x22, 2, GEN_THROW }, { 0x28, 28, GEN_THROW }, { 0x2A, 29, GEN_THROW }, { 0x2E, 31, GEN_THROW },
    { 0xB8, 32, GEN_THROW }, { 0xBA, 33, GEN_THROW }, { 0xBC, 34, GEN_THROW }, { 0x10000, 44, GEN_THROW },
    { 0x30000, 46, GEN_THROW }
};
#define MISSILE_COUNT ((int)(sizeof(MISSILES) / sizeof(MISSILES[0])))

/* The missile weapon in a character's hand, its place in MISSILES, or
 * -1; for a hero only while its counter has some left. */
static int missile_held(int index)
{
    u32 address = object_address(index), weapon = get(get(address + OBJECT_PART_70) + PART_70_WEAPON);
    u32 entry = weapon != 0 ? get(weapon + ITEM_OBJECT_ENTRY) : 0, counter;
    int i;

    if (entry == 0) {
        return -1;
    }
    for (i = 0; i < MISSILE_COUNT && MISSILES[i].code != get(entry + ITEM_CODE); i++) {
    }
    if (i == MISSILE_COUNT) {
        return -1;
    }
    counter = get(entry + ITEM_COUNTER);
    if (counter != 0 && (get(address + OBJECT_FLAGS) & OBJECT_FLAG_HERO) && (s32)get(counter + COUNTER_NOW) <= 0) {
        return -1;
    }
    return i;
}

/* It looses one at a foe, or a point. */
static int missile_strike(int index, int held, int target, const float point[3])
{
    struct mover *m = &s_moves[index];
    struct object_view v, t;
    u32 table = script_variable(SCRIPT_VAR_GEN_ANIMS);
    float at[3], turn;
    int anim;

    if (!object_view(index, &v)) {
        return 0;
    }
    if (target < 0) {
        target = magic_target(index);
    }
    if (target >= 0 && object_view(target, &t)) {
        memcpy(at, t.position, sizeof(at));
    } else if (point != NULL) {
        memcpy(at, point, sizeof(at));
    } else {
        at[0] = v.position[0] + sinf(v.angle / DEGREES_A_RADIAN) * MAGIC_REACH;
        at[1] = v.position[1];
        at[2] = v.position[2] + cosf(v.angle / DEGREES_A_RADIAN) * MAGIC_REACH;
    }
    anim = MISSILES[held].anim;
    turn = turn_to(&v, at);
    if (fabsf(turn) >= CAST_NO_TURN) {
        anim = (anim == GEN_BOW_SHOOT ? GEN_BOW_TURNS : GEN_THROW_TURNS)
             + (fabsf(turn) > CAST_QUARTER_TURN ? (turn < 0 ? 2 : 3) : (turn < 0 ? 0 : 1));
        if (general_handle(index, anim) == 0) {
            anim = MISSILES[held].anim;
        }
    }
    face_through(index, at, general_handle(index, anim));
    if (!play(index, anim, 1, STATE_CAST)) {
        return 0;
    }
    m->casting = MISSILES[held].kind + 1;
    m->cast_at = target + 1;
    memcpy(m->cast_point, at, sizeof(at));
    m->fire_frame = (float)(s32)get(table + (u32)anim * GEN_ANIM_SIZE + GEN_ANIM_FIRE);
    return 1;
}

/* silver.exe 0x004D1C56: the projectile of the wand in a character's
 * hand, or -1 when it holds none. */
static int wand_shot(int index)
{
    u32 part = get(object_address(index) + OBJECT_PART_70), weapon = get(part + PART_70_WEAPON), entry;

    if (part == 0 || weapon == 0 || (entry = get(weapon + ITEM_OBJECT_ENTRY)) == 0 || get(entry + ITEM_KIND) != KIND_7) {
        return -1;
    }
    switch (get(entry + ITEM_CODE)) {
    case CODE_ICE_STAFF:
        return PROJECTILE_ICE;
    case CODE_FIRE_SWORD:
        return PROJECTILE_FIRE_SWORD;
    case CODE_LIGHTNING_STAFF:
        return PROJECTILE_LIGHTNING;
    default:
        slv_log("Unknown Wand Type\n");
        return -1;
    }
}

/* silver.exe 0x004D16B4: a character with a wand casts at `target`: it
 * turns to it and plays "fcast" (state 8); 0x004D1990 fires at the
 * animation's frame. Not done: the turning casts (cast90a .. cast180c,
 * by the angle to turn), and "Stand" with the stand event 0x004C7798
 * after it. */
static int cast(int index, int target, int kind)
{
    struct mover *m = &s_moves[index];
    struct object_view t;
    u32 table = script_variable(SCRIPT_VAR_GEN_ANIMS);

    if (!object_view(target, &t)) {
        return 0;
    }
    movement_face(index, t.position);
    if (!play(index, GEN_FCAST, 1, STATE_CAST)) {
        return 0;
    }
    m->casting = kind + 1;
    m->cast_at = target + 1;
    m->fire_frame = (float)(s32)get(table + GEN_FCAST * GEN_ANIM_SIZE + GEN_ANIM_FIRE);
    return 1;
}

/* silver.exe 0x004D1990, at the frame: the projectile leaves. */
static void cast_fire(int index)
{
    struct mover *m = &s_moves[index];
    struct object_view v;
    u32 stats = get(object_address(index) + OBJECT_STATS);
    float from[3];

    if (object_view(index, &v) && (m->cast_at == 0 || object_address(m->cast_at - 1) != 0)) {
        memcpy(from, v.position, sizeof(from));
        from[1] += (float)(s32)get(stats + STATS_HEIGHT) * CAST_HAND;
        projectile_fire(m->casting - 1, index, from, m->cast_at - 1, m->cast_at == 0 ? m->cast_point : NULL);
        if (m->casting - 1 == PROJECTILE_SPREAD) {
            projectile_spread(PROJECTILE_SPREAD, index, from, m->cast_at - 1, m->cast_point);
        }
        if (m->orb != 0) {
            magic_spend(object_address(index), m->orb, MAGIC_COST_CAST);    /* 0x004CF40D */
        }
    }
    m->casting = 0;
    m->orb = 0;
}

int combat_shoots(int index)
{
    return wand_shot(index) >= 0 || magic_castable(index) || missile_held(index) >= 0;
}

int combat_target(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX ? s_moves[index].target - 1 : -1;
}

int combat_holds_blade(int index)
{
    u32 weapon = get(get(object_address(index) + OBJECT_PART_70) + PART_70_WEAPON);
    u32 kind = weapon != 0 ? get(get(weapon + ITEM_OBJECT_ENTRY) + ITEM_KIND) : 0;

    return kind == KIND_BLADE || kind == KIND_WAND;
}

int combat_shoot(int index, int target)
{
    int held = missile_held(index);

    if (held >= 0 && !s_moves[index].playing) {
        return missile_strike(index, held, target, NULL);
    }
    return combat_strike(index, target);
}

/* silver.exe 0x00491338 (engine function 30) and 0x004CE528: the
 * character strikes `target` from where it stands, with the wand in
 * its hand, else its orb ready (any side: a script's strike). */
int combat_strike(int index, int target)
{
    u32 orb = magic_orb(object_address(index));
    int shot = wand_shot(index);

    if (s_moves[index].playing || s_moves[index].casting) {
        return 0;
    }
    if (shot >= 0) {
        return cast(index, target, shot);
    }
    if (orb != 0) {
        return magic_strike(index, orb, NULL, target);
    }
    return 0;
}

/* Ours: a walk toward a foe there may be no way to, as far as there is
 * one: 0 when it can go no nearer. */
#define NEARER_STEPS 8
static int step_nearer(int index, const float from[3], const float to[3])
{
    float at[3];
    int i;

    for (i = 1; i < NEARER_STEPS; i++) {
        float share = (float)i / NEARER_STEPS;

        at[0] = from[0] + (to[0] - from[0]) * share;
        at[1] = from[1];
        at[2] = from[2] + (to[2] - from[2]) * share;
        if (movement_walk_to(index, at) && movement_walking(index)) {
            return 1;
        }
    }
    return 0;
}

/* Ours: a fighter (function 199) walks to its target and attacks; one
 * with a wand casts from where it stands. */
static void fight(int index)
{
    struct mover *m = &s_moves[index];
    struct object_view v, t;
    float dx, dz;
    int shot, held = -1;

    if (object_address(m->target - 1) == 0 || s_moves[m->target - 1].down || s_moves[m->target - 1].dying
        || s_moves[m->target - 1].broken
        || !object_view(index, &v) || !object_view(m->target - 1, &t)) {
        combat_stop(index);
        return;
    }
    if (m->playing || m->waits) {
        return;
    }
    shot = wand_shot(index);
    if (shot >= 0 && (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO) && !wand_charged(index)) {
        shot = -1;                      /* it strikes with the staff */
    }
    if (shot >= 0 || magic_castable(index) || (held = missile_held(index)) >= 0) {
        if (shot < 0 && held >= 0 && !projectile_carries(MISSILES[held].kind, v.position, t.position)) {
            if (movement_walking(index) || step_nearer(index, v.position, t.position)) {
                return;
            }
        }
        if (movement_walking(index)) {
            object_stand(index);
        }
        if ((s32)(g_tick_count - m->next) >= 0) {
            if ((shot >= 0 || held >= 0) && !weapon_paid(index)) {
                movement_face(index, t.position);
                return;                 /* 0x004B0467: it waits for its weapon */
            }
            if (shot >= 0) {
                cast(index, m->target - 1, shot);
            } else if (held >= 0) {
                missile_strike(index, held, m->target - 1, NULL);
            } else {
                combat_move(index, COMBAT_NORMAL_ATTACK, t.position);
            }
            m->next = g_tick_count + (u32)((float)clock_random_range(FIGHT_PAUSE_MIN, FIGHT_PAUSE_MAX) / charanim_rate(index));
        } else {
            movement_face(index, t.position);
        }
        return;
    }
    dx = t.position[0] - v.position[0];
    dz = t.position[2] - v.position[2];
    if (dx * dx + dz * dz > FIGHT_REACH * FIGHT_REACH) {
        /* Ours: a hero with no way to it lets it go, to choose another. */
        if (!movement_walking(index) && !movement_walk_to(index, t.position)
            && (get(object_address(index) + OBJECT_FLAGS) & OBJECT_FLAG_HERO)) {
            combat_stop(index);
        }
        return;
    }
    if (movement_walking(index)) {
        object_stand(index);
    }
    if ((s32)(g_tick_count - m->next) >= 0) {
        combat_move(index, COMBAT_NORMAL_ATTACK, t.position);
        m->next = g_tick_count + (u32)((float)clock_random_range(FIGHT_PAUSE_MIN, FIGHT_PAUSE_MAX) / charanim_rate(index));
    } else {
        movement_face(index, t.position);
    }
}

/* The stands (general animations), by the item readied (0x004C759C). */
#define GEN_USTAND 0x00                 /* none readied */
#define GEN_BOW_BOB 0x2C                /* a bow (KIND_2) */
#define GEN_MAGIC_BOB 0x4C              /* magic (KIND_6): "magkbob" */

/* silver.exe 0x004C759C char_stand_anim: the stand for what it has
 * readied (part +0x70's +0xF0). */
static int stand_slot(int index)
{
    u32 part = get(object_address(index) + OBJECT_PART_70), weapon = part != 0 ? get(part + PART_70_WEAPON) : 0;
    u32 entry = weapon != 0 ? get(weapon + ITEM_OBJECT_ENTRY) : 0;

    if (weapon == 0 || entry == 0) {
        return GEN_USTAND;
    }
    if (get(entry + ITEM_KIND) == KIND_2) {
        return GEN_BOW_BOB;
    }
    return get(entry + ITEM_KIND) == KIND_6 ? GEN_MAGIC_BOB : GEN_STAND;
}

/* silver.exe 0x004C7798 char_stand's tick, the part done: a character
 * standing (state 13) whose animation has ended plays its stand
 * (0x004C759C) when another plays (0x004DCB70), magkbob with magic
 * readied (0x004C7932); a stand that loops plays on. Not while it
 * walks, on a path or steered by the stick or keys (ours: the steering
 * is our own state, and a walk that loops has "ended" after its first
 * round). Not done: the
 * fliers (0x004C7DC4), +0x10 0xC50000 (0x0053DE24), 0x0053B3A0 and
 * what follows 0x004C87A8. */
static void stand_tick(int index)
{
    u32 address = object_address(index);
    struct mover *m = &s_moves[index];
    int handle;

    if (address == 0 || m->playing || m->dying || m->down || get(address + OBJECT_STATE) != OBJECT_STANDING
        || !charanim_ended(index) || movement_holds_root(index) || movement_flying(index)
        || (handle = general_handle(index, stand_slot(index))) == 0 || handle == charanim_handle(index)) {
        return;
    }
    charanim_play(index, handle, 0);
}

/* Part of silver.exe 0x004C3D44, a character's tick: a hero's magic points
 * come back, by its level. */
#define MAGIC_POINT_WHOLE 15000
static void magic_comes_back(void)
{
    static const s32 A_TICK[] = {   /* 0x00565DC4 */
        0, 42, 55, 71, 92, 120, 156, 203, 264, 343, 445, 579, 753, 979, 1272, 1654
    };
    int n, hero;

    for (n = 0; (hero = object_hero(n)) >= 0; n++) {
        u32 st = get(object_address(hero) + OBJECT_STATS);
        s32 now = (s32)get(st + STATS_MAGIC_POINTS), level = (s32)get(st + STATS_LEVEL), part;

        if (st == 0 || now >= (s32)get(st + STATS_MAGIC_POINTS_MOST)) {
            continue;
        }
        level = SLV_CLAMP(level, 0, (s32)(sizeof(A_TICK) / sizeof(A_TICK[0])) - 1);
        part = (s32)get(st + STATS_MAGIC_PART) + A_TICK[level];
        if (part > MAGIC_POINT_WHOLE) {
            put(st + STATS_MAGIC_POINTS, (u32)(now + 1));
            part -= MAGIC_POINT_WHOLE;
        }
        put(st + STATS_MAGIC_PART, (u32)part);
    }
}

void combat_tick(void)
{
    int i;

    items_recharge();
    scrolls_recharge();
    magic_comes_back();
    kill_enemies_tick();
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct mover *m = &s_moves[i];
        const struct anim *a;
        float frame;

        time_tick(i);
        if (m->playing && m->strikes && charanim_playing(i, &a, &frame) && frame >= (float)a->frames / 2) {
            m->strikes = 0;
            strike(i);
        }
        if (m->playing && m->self && charanim_playing(i, &a, &frame) && frame >= m->fire_frame) {
            self_fire(i);
        }
        if (m->playing && m->casting && charanim_playing(i, &a, &frame) && frame >= m->fire_frame) {
            cast_fire(i);
        }
        if (m->target != 0) {
            fight(i);
        }
        if (m->playing && !charanim_playing(i, &a, &frame)) {
            m->playing = 0;
            m->casting = 0;
            m->self = 0;
            if (m->dying) {
                combat_forget(i);
                object_remove(i);
                continue;
            }
            if (m->lies == KNOCKED_TICKS + 1) {
                m->lies--;              /* down: it stays so, held at the last frame */
                continue;
            }
            if (m->broken) {
                continue;               /* held at the last frame */
            }
            if (m->down) {
                play(i, GEN_UNC_PANT, 1, OBJECT_STATE_DOWN);
                continue;
            }
            if (m->shield && get(object_address(i) + OBJECT_STATE) == STATE_SHIELD) {
                play(i, GEN_SHIELD_HELD, 1, STATE_SHIELD);
                continue;
            }
            m->shield = 0;
            object_stand(i);
        }
        if (!m->broken && (get(object_address(i) + OBJECT_FLAGS_18) & FLAGS_18_BROKEN) == FLAGS_18_BROKEN
            && (get(object_address(i) + OBJECT_FLAGS) & FLAGS_BREAKS)) {
            m->broken = BROKEN_LIES;    /* from a saved game */
        }
        if (m->broken && broken_tick(i)) {
            continue;
        }
        if (m->lies > 0 && m->lies <= KNOCKED_TICKS && !m->playing && --m->lies == 0) {
            play(i, GEN_GETS_UP, 1, OBJECT_STATE_DOWN);
        }
        if (m->waits && !m->playing && !movement_walking(i)) {
            m->waits = 0;
            combat_move(i, m->kind, m->point);
        }
        stand_tick(i);
    }
}

void combat_heal(int index)
{
    u32 st = get(object_address(index) + OBJECT_STATS);

    if (st != 0) {
        put(st + STATS_HIT_POINTS, get(st + STATS_HIT_POINTS_MOST));
        put(st + STATS_MAGIC_POINTS, get(st + STATS_MAGIC_POINTS_MOST));
    }
}

void combat_heal_if_low(int index)
{
    u32 st = get(object_address(index) + OBJECT_STATS);

    if (st != 0 && (s32)get(st + STATS_HIT_POINTS) < (s32)get(st + STATS_HIT_POINTS_MOST) / 2) {
        combat_heal(index);
    }
}

/* silver.exe 0x0048A620 calc_weapon_stat: what the inventory page shows
 * of a weapon (kinds 1 and 7), its damage in the character's hands, the
 * largest of its normal, slice and lunge, as a hit's (weapon_damage) but
 * neither the target's nor the move's; of a shield (kind 3), its
 * defence. 0 for others ("passed a non weapon or shield"). */
int combat_item_stat(u32 character, u32 item)
{
    u32 st = get(character + OBJECT_STATS), entry = get(item + ITEM_OBJECT_ENTRY), table;
    u32 kind = get(entry + ITEM_KIND);
    float d, measure, most;
    int level, at, i;

    if (st == 0 || entry == 0) {
        return 0;
    }
    if (kind == ITEM_KIND_SHIELD) {
        return (int)(s32)get(entry + WEAPON_TABLE);
    }
    if (kind != WEAPON_KIND_SWORD && kind != WEAPON_KIND_7) {
        return 0;
    }
    level = (int)(s32)get(st + STATS_LEVEL);
    at = (int)(s32)get(entry + WEAPON_LEVEL);
    if (at >= level) {
        measure = stat(st, STATS_STRENGTH);
        at = level;
    } else {
        measure = stat(st, STATS_STRENGTH_BASE);
        for (i = 1; i < at; i++) {
            measure = (float)(measure * 0.3 + measure);
        }
    }
    at = at < 1 ? 1 : at > LEVEL_TOP ? LEVEL_TOP : at;
    table = get(entry + WEAPON_TABLE);
    d = (float)(s32)get(table);
    most = (float)(s32)get(table + 4 * TABLE_LUNGE);
    d = most > d ? most : d;
    most = (float)(s32)get(table + 4 * TABLE_SLICE);
    d = most > d ? most : d;
    for (i = 1; i < at; i++) {
        d = (float)(d * 0.2 + d);
    }
    d = measure / LEVEL_MEASURE[at] * d * 0.5f;
    if (((set_of_item(item) / SET_SIZE + 1) << 16) == get(st + STATS_FAVOURITE_CLASS)
        && (u32)items_index(entry) == get(st + STATS_FAVOURITE_ITEM)) {
        d = (float)(d * 1.7);
    }
    return (int)(d + 0.5);
}

void combat_hurt(int index, int n)
{
    u32 st = get(object_address(index) + OBJECT_STATS);
    s32 hp;

    if (st != 0) {
        hp = (s32)get(st + STATS_HIT_POINTS) - n;
        put(st + STATS_HIT_POINTS, (u32)(hp < 1 ? 1 : hp));
    }
}

void combat_forget(int index)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX) {
        memset(&s_moves[index], 0, sizeof(s_moves[index]));
    }
}

void combat_leave_scene(void)
{
    s_kill_for = 0;
    memset(s_moves, 0, sizeof(s_moves));
}

/* ---- the engine functions ---------------------------------------------- */

static int character(s32 address, int fn)
{
    int index = object_index((u32)address);

    if (address == 0 || index < 0) {
        slv_log("Accessing NULL Object (f%d)\n", fn);
    }
    return index;
}

/* silver.exe 0x004350B0: f13(character, kind, point, target), a move
 * toward a point of three whole numbers (0x004B656C). */
static s32 native_move(s32 object, s32 kind, s32 point, s32 target)
{
    int index = character(object, NATIVE_MOVE), i;
    const u8 *p = script_memory((u32)point, 12);
    u32 part;

    if (index < 0 || p == NULL || (part = get((u32)object + OBJECT_PART_70)) == 0) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        float f = (float)(s32)rd_u32(p + 4 * i);
        u32 bits;

        memcpy(&bits, &f, sizeof(bits));
        s_moves[index].point[i] = f;
        put(part + PART_70_POINT + 4 * (u32)i, bits);
    }
    put(part + PART_70_TARGET, (u32)target);
    put(part + PART_70_KIND, (u32)kind);
    put(part + PART_70_WAITS, 1);
    s_moves[index].kind = kind;
    s_moves[index].waits = 1;
    return 0;
}

/* silver.exe 0x004B656C char_queue_move: f12(character, kind, &point,
 * target), the same with the point in floats. */
static s32 native_queue_move(s32 object, s32 kind, s32 point, s32 target)
{
    int index = character(object, NATIVE_QUEUE_MOVE), i;
    const u8 *p = script_memory((u32)point, 12);
    u32 part;

    if (index < 0 || p == NULL || (part = get((u32)object + OBJECT_PART_70)) == 0) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        s_moves[index].point[i] = rd_f32(p + 4 * i);
        put(part + PART_70_POINT + 4 * (u32)i, rd_u32(p + 4 * i));
    }
    put(part + PART_70_TARGET, (u32)target);
    put(part + PART_70_KIND, (u32)kind);
    put(part + PART_70_WAITS, 1);
    s_moves[index].kind = kind;
    s_moves[index].waits = 1;
    return 0;
}

/* silver.exe 0x00436804: f31(character, &point), it casts what its orb
 * holds at a point of three whole numbers (char_init_cast_ranged). */
static s32 native_cast_at(s32 object, s32 point, s32 c, s32 d)
{
    int index = character(object, NATIVE_CAST_AT), i;
    const u8 *p = script_memory((u32)point, 12);
    float at[3];

    (void)c;
    (void)d;
    if (index < 0 || p == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        at[i] = (float)(s32)rd_u32(p + 4 * i);
    }
    combat_move_any(index, COMBAT_NORMAL_ATTACK, at);
    return 0;
}

/* silver.exe 0x004375C4 "perform special": f152(character, special
 * 20 .. 27), the character shows a special move (state 0x22, the move's
 * routine 0x005380C0 .. 0x00538B7C as its event): specials 20 to 24 play
 * the moves of their number, 25 plays move 26 and 26 move 25. Not done:
 * 27 (0x00515BE4 with 6, 1). Ben shows his new move at the camp. */
static s32 native_special(s32 object, s32 special, s32 c, s32 d)
{
    static const int MOVE[SPECIAL_LAST - SPECIAL_FIRST] = { 20, 21, 22, 23, 24, 26, 25 };
    int index = character(object, NATIVE_SPECIAL);
    struct object_view v;
    float at[3];

    (void)c;
    (void)d;
    if (index < 0 || !object_view(index, &v)) {
        return 0;
    }
    if (special < SPECIAL_FIRST || special >= SPECIAL_LAST) {
        slv_log("Perform special %d is not done\n", (int)special);
        return 0;
    }
    at[0] = v.position[0] + sinf(v.angle / DEGREES_A_RADIAN) * SPECIAL_REACH;
    at[1] = v.position[1];
    at[2] = v.position[2] + cosf(v.angle / DEGREES_A_RADIAN) * SPECIAL_REACH;
    combat_move(index, MOVE[special - SPECIAL_FIRST], at);
    return 0;
}

/* silver.exe 0x004D5FA4, its event 0x004D60D4: f19(character) dodges
 * back ("DodgeB"). Not done: the room behind it (0x004D69B8), the target
 * forgotten when it is the selected hero. */
static s32 native_dodge(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_DODGE);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0) {
        combat_dodge(index);
    }
    return 0;
}

/* silver.exe 0x004D6AA0, its event 0x004D6BD0: f47(character) parries:
 * left ("LParryL") when 0x004D70A4 answers 15, else right ("RParryR").
 * Not done: 0x004D70A4 (ours: at random). */
static s32 native_parry(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_PARRY);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0) {
        play(index, clock_random_range(0, 2) ? GEN_PARRY_LEFT : GEN_PARRY_RIGHT, 1, STATE_PARRY);
    }
    return 0;
}

/* silver.exe 0x004E2A40: f199(character, target), the character fights
 * the target: +4 the target, a normal attack ready (+0x2C 28, +8 its
 * animation, +0x10 its length), and it joins the attack rounds
 * (0x00514DE8, att_rnds.c). Ours does the fight (fight()). */
static s32 native_fight(s32 object, s32 target, s32 c, s32 d)
{
    int index = character(object, NATIVE_FIGHT), other = character(target, NATIVE_FIGHT);

    (void)c;
    (void)d;
    if (index >= 0 && other >= 0) {
        combat_fight(index, other);
    }
    return 0;
}

/* silver.exe 0x0048E9DC char_engage ("%s engaged combat with %s"). */
void combat_fight(int index, int other)
{
    u32 part = get(object_address(index) + OBJECT_PART_70);

    if (part == 0 || object_address(other) == 0) {
        return;
    }
    put(part + PART_70_TARGET_NOW, object_address(other));
    put(part + PART_70_KIND_NOW, COMBAT_NORMAL_ATTACK);
    put(part + PART_70_WAITS, 0);
    s_moves[index].target = other + 1;
    s_moves[index].next = g_tick_count + FIGHT_PAUSE_MIN;
}

/* Ours: the attack rounds left (0x0051512C is not read), the target
 * it attacked forgotten. */
void combat_stop(int index)
{
    u32 address = object_address(index), part;

    if (index >= 0 && index < OBJECT_VIEW_MAX) {
        s_moves[index].target = 0;
        if (address != 0 && (part = get(address + OBJECT_PART_70)) != 0) {
            put(part + PART_70_TARGET_NOW, 0);
        }
    }
}

int combat_dying(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && (s_moves[index].dying || s_moves[index].broken);
}

int combat_broken(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].broken == BROKEN_LIES;
}

void combat_mend(int index)
{
    u32 address = object_address(index);

    if (combat_broken(index)) {
        put(address + OBJECT_FLAGS_18, get(address + OBJECT_FLAGS_18) & ~FLAGS_18_BROKEN);
    }
}

int combat_fighting(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].target != 0;
}

/* silver.exe 0x004E2D20: f135(character), whether it is in no fight
 * (part +0x70's +0xE0, the attack rounds, is 0). */
static s32 native_not_fighting(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_NOT_FIGHTING);

    (void)b;
    (void)c;
    (void)d;
    return index >= 0 && !combat_fighting(index);
}

/* silver.exe 0x00514FC0: f214(character) leaves the attack rounds. */
static s32 native_stop_fight(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_STOP_FIGHT);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0) {
        s_moves[index].target = 0;
    }
    return 0;
}

/* silver.exe 0x0051512C: f60(character), every fight about it ends: it
 * leaves the attack rounds (0x00514FC0) and drops its target, and each
 * one fighting it leaves them too; one whose target it was drops it,
 * and walking or running stands (0x004C73A0). */
static s32 native_end_fights(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_END_FIGHTS), i;
    u32 part, move;

    (void)b;
    (void)c;
    (void)d;
    if (index < 0) {
        return 0;
    }
    s_moves[index].target = 0;
    if ((part = get((u32)object + OBJECT_PART_70)) != 0) {
        put(part + PART_70_608, 0);
        put(part + PART_70_TARGET_NOW, 0);
    }
    if ((move = get((u32)object + OBJECT_PART_7C)) != 0) {
        put(move + MOVE_MODE, 0);
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i), state;

        if (i == index || other == 0 || s_moves[i].target != index + 1) {
            continue;
        }
        s_moves[i].target = 0;
        part = get(other + OBJECT_PART_70);
        if (part != 0 && get(part + PART_70_TARGET_NOW) == (u32)object) {
            put(part + PART_70_TARGET_NOW, 0);
            put(part + PART_70_0C, 0);
            state = get(other + OBJECT_STATE);
            if (state == STATE_RUNNING || state == STATE_WALKING) {
                object_stand(i);
            }
        }
    }
    return 0;
}

/* silver.exe 0x00433C44: f67(character), its death routine (part
 * +0x70's +0x154) runs: it dies, its hit points as they are. */
static s32 native_die(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_DIE);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0 && !s_moves[index].dying) {
        s_moves[index].down = 0;
        die(index);
    }
    return 0;
}

/* silver.exe 0x00530B58: f234(character, direction) kills it. Not done:
 * the direction it is thrown. */
static s32 native_kill(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_KILL);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0) {
        combat_kill(index);
    }
    return 0;
}

/* silver.exe 0x004E4344, its event 0x004E449C: f39(character) falls,
 * lies there a while and gets up. */
static s32 native_knock_down(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_KNOCK_DOWN);

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0 && !s_moves[index].dying && !s_moves[index].down
        && play(index, GEN_KNOCKED_DOWN, 1, OBJECT_STATE_DOWN)) {
        s_moves[index].lies = KNOCKED_TICKS + 1;
    }
    return 0;
}

/* silver.exe 0x004961E0 (ai_hand.c): f50(character) goes for the
 * selected hero with a normal attack. */
static s32 native_go_for_hero(s32 object, s32 b, s32 c, s32 d)
{
    int index = character(object, NATIVE_GO_FOR_HERO), hero = object_first_selected();

    (void)b;
    (void)c;
    (void)d;
    if (index >= 0 && hero >= 0) {
        combat_fight(index, hero);
    }
    return 0;
}

/* silver.exe 0x005309B0, its event 0x005309F8
 * ("maintain_gib_all_enemy_chars"): f133() kills each enemy that
 * stands, one every 10 ticks, until none has been there for 600. */
static s32 native_kill_enemies(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    s_kill_for = KILL_FOR;
    s_kill_wait = KILL_EVERY;
    return 0;
}

#define FLAGS_18_NOT_KILLED 0x8000u     /* 0x00530A31: Silver by his orb */

static void kill_enemies_tick(void)
{
    int i, there = 0;

    if (s_kill_for <= 0) {
        return;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i);

        if (address == 0 || !(get(address + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) || s_moves[i].dying
            || (get(address + OBJECT_FLAGS_18) & FLAGS_18_NOT_KILLED)) {
            continue;
        }
        s_kill_for = KILL_FOR;
        if (get(address + OBJECT_STATE) != OBJECT_STANDING) {
            there = 1;
        } else {
            if (--s_kill_wait <= 0) {
                s_kill_wait = KILL_EVERY;
                combat_kill(i);
            }
            return;
        }
    }
    if (!there) {
        s_kill_for--;
        s_kill_wait = KILL_EVERY;
    }
}

/* silver.exe 0x0048C250: f177(), every enemy leaves its fight. */
static s32 native_stop_enemies(s32 a, s32 b, s32 c, s32 d)
{
    int i;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i);

        if (address != 0 && (get(address + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
            combat_stop(i);
        }
    }
    return 0;
}

void combat_init_natives(void)
{
    script_set_native(NATIVE_KILL, native_kill);
    script_set_native(NATIVE_KNOCK_DOWN, native_knock_down);
    script_set_native(NATIVE_GO_FOR_HERO, native_go_for_hero);
    script_set_native(NATIVE_KILL_ENEMIES, native_kill_enemies);
    script_set_native(NATIVE_STOP_ENEMIES, native_stop_enemies);
    script_set_native(NATIVE_DIE, native_die);
    script_set_native(NATIVE_END_FIGHTS, native_end_fights);
    script_set_native(NATIVE_FIGHT, native_fight);
    script_set_native(NATIVE_SPECIAL, native_special);
    script_set_native(NATIVE_STOP_FIGHT, native_stop_fight);
    script_set_native(NATIVE_NOT_FIGHTING, native_not_fighting);
    script_set_native(NATIVE_MOVE, native_move);
    script_set_native(NATIVE_QUEUE_MOVE, native_queue_move);
    script_set_native(NATIVE_CAST_AT, native_cast_at);
    script_set_native(NATIVE_DODGE, native_dodge);
    script_set_native(NATIVE_PARRY, native_parry);
}

