/*
 * combat.c - the characters' moves in a fight (combat.h).
 */

#include <string.h>

#include "charanim.h"
#include "clock.h"
#include "combat.h"
#include "movement.h"
#include "object.h"
#include "script.h"

#define NATIVE_MOVE 13                  /* 0x004350B0 */
#define NATIVE_DODGE 19             /* 0x004D5FA4 */
#define NATIVE_PARRY 47            /* 0x004D6AA0 */

#define SLOTS 28                        /* a move set's */
#define SLOT_SIZE 4
#define SET_SIZE (SLOTS * SLOT_SIZE)    /* 0x70 */
/* A slot's entry. */
#define ENTRY_KIND 0
#define ENTRY_NAME 4

/* Part +0x70's fields (0x004B656C). */
#define PART_70_KIND_NOW 0x2C           /* the move being made; the scripts read it */
#define PART_70_WEAPON 0xF0             /* EQUIPPED_PROF_2_3 (pie.c) */
#define PART_70_POINT 0xC0
#define PART_70_TARGET 0xCC
#define PART_70_WAITS 0xD4
#define PART_70_KIND 0xD8

/* The item entry's fields the weapon class reads (0x0046E4E0). */
#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_KIND 0x04
#define ITEM_PROF 0x14
#define ITEM_SECOND 0x1C
#define PROF_2 2
#define KIND_6 6
#define KIND_16 16
#define KIND_1 1
#define KIND_7 7

/* A general animation's entry (0x0046DC74). */
#define GEN_ANIM_SIZE 0x14
#define GEN_ANIM_NAME 0

/* States (+0x14). */
#define STATE_MOVE 3                    /* 0x004D3E18 */
#define STATE_DODGE 26              /* 0x004D60F1 */
#define STATE_PARRY 37             /* 0x004D6BF9 */
/* Their general animations (gen_anim.sct). */
#define GEN_DODGE_BACK 13               /* "DodgeB" (0x004D69D5) */
#define GEN_PARRY_RIGHT 17              /* "RParryR" (0x004D6C4C) */
#define GEN_PARRY_LEFT 18               /* "LParryL" (0x004D6C3B) */

/* The kinds past the slots: their first slot and how many (0x0046E3D8). */
static const struct { int kind, first, count; } KIND_SLOTS[] = {
    { COMBAT_NORMAL_ATTACK, 0, 6 },
    { COMBAT_LUNGE_ATTACK, 10, 2 },
    { COMBAT_SLICE_LEFT_ATTACK, 12, 2 },
    { COMBAT_SLICE_RIGHT_ATTACK, 14, 2 },
    { COMBAT_AIR_ATTACK, 18, 2 },
};
#define KIND_SLOT_COUNT ((int)(sizeof(KIND_SLOTS) / sizeof(KIND_SLOTS[0])))

static struct mover {
    int waits;                          /* a move from function 13 waits */
    int kind;
    float point[3];
    int playing;                        /* a move plays; the character stands when it ends */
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

/* silver.exe 0x0046E4E0: the set by the weapon in the hand, as the
 * offset from the first. */
static u32 set_of(u32 part)
{
    u32 weapon = get(part + PART_70_WEAPON), entry;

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

/* silver.exe 0x0046E594: one of `count` slots at random, of those
 * filled. With one filled it answers the first slot, filled or not. */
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
    return 1;
}

int combat_move(int index, int kind, const float point[3])
{
    u32 address = object_address(index), part;

    if (index < 0 || index >= OBJECT_VIEW_MAX || address == 0 || (part = get(address + OBJECT_PART_70)) == 0) {
        return 0;
    }
    if (point != NULL) {
        movement_face(index, point);
    }
    if (!play(index, kind, 0, STATE_MOVE)) {
        return 0;
    }
    put(part + PART_70_KIND_NOW, (u32)kind);
    put(part + PART_70_WAITS, 0);
    return 1;
}

int combat_dodge(int index)
{
    if (index < 0 || index >= OBJECT_VIEW_MAX || object_address(index) == 0) {
        return 0;
    }
    return play(index, GEN_DODGE_BACK, 1, STATE_DODGE);
}

int combat_busy(int index)
{
    return index >= 0 && index < OBJECT_VIEW_MAX && s_moves[index].playing;
}

void combat_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct mover *m = &s_moves[i];

        const struct anim *a;
        float frame;

        if (m->playing && !charanim_playing(i, &a, &frame)) {
            m->playing = 0;
            object_stand(i);
        }
        if (m->waits && !m->playing && !movement_walking(i)) {
            m->waits = 0;
            combat_move(i, m->kind, m->point);
        }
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

void combat_init_natives(void)
{
    script_set_native(NATIVE_MOVE, native_move);
    script_set_native(NATIVE_DODGE, native_dodge);
    script_set_native(NATIVE_PARRY, native_parry);
}
