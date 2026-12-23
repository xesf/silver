/*
 * use.c - the hero uses a thing (use.h).
 */

#include <math.h>
#include <string.h>

#include "dialog.h"
#include "door.h"
#include "ground.h"
#include "items.h"
#include "movement.h"
#include "object.h"
#include "pie.h"
#include "script.h"
#include "treasure.h"
#include "use.h"

/* The aims (part +0x7C's +0x104). */
enum aim { AIM_NONE = 0, AIM_PICK_UP = 5, AIM_UNLOCK = 6, AIM_OPEN = 7, AIM_TALK = 8 };  /* AIM_TALK ours */
#define TALK_REACH 350.0f           /* 0x005837D4: the hero talks from nearer than this */

#define AIMS_MAX 8                  /* ours: the heroes */
#define NATIVE_PICK_UP 202          /* 0x004F54F8 (items.c) */
#define OPEN_STAND_OFF 200.0f       /* 0x00583F74: before the chest, along its facing */
#define OPEN_REACH 350.0f           /* 0x0058380C: the chest opens from nearer than this */
#define OBJECT_STATE_17 17          /* 0x004C96E2: opens like a shut chest; not known */
#define FLAGS_18_LOCKED 0x1000u     /* +0x19 bit 0x10: a key opens it (0x004E0E28) */
#define FLAGS_1C_HIDDEN 0x400000u   /* +0x1E bit 0x40: it does not open (0x004E0D7E); hidden, charfx.c */
#define PICK_UP_HEIGHT 200.0f       /* 0x00584F34: farther up or down, out of reach */
#define STATS_34 0x34               /* the statistics' +0x34 (0x004F76D3); not known */
#define PICK_UP_REACH 1.2f          /* 0x00584F3C: times the statistics' +0x34 */
#define ITEM_REACH 0x30             /* the item entry's +0x30, added (0x004F77A2) */
#define DEGREES_RADIAN (3.14159265f / 180.0f)

struct aim_of {
    int hero;                       /* -1: free */
    enum aim aim;
    int object;                     /* AIM_OPEN: its pool index */
    int slot;                       /* AIM_PICK_UP: the ground slot; AIM_UNLOCK: the door */
    u32 item;                       /* and the item there */
};

static struct aim_of s_aims[AIMS_MAX];
static int s_ready;

static u32 get(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static struct aim_of *aim_of(int hero, int make)
{
    int i;

    if (!s_ready) {
        for (i = 0; i < AIMS_MAX; i++) {
            s_aims[i].hero = -1;
        }
        s_ready = 1;
    }
    for (i = 0; i < AIMS_MAX; i++) {
        if (s_aims[i].hero == hero) {
            return &s_aims[i];
        }
    }
    for (i = 0; make && i < AIMS_MAX; i++) {
        if (s_aims[i].hero < 0) {
            memset(&s_aims[i], 0, sizeof(s_aims[i]));
            s_aims[i].hero = hero;
            return &s_aims[i];
        }
    }
    return NULL;
}

/* silver.exe 0x004B85A0: the hero walks to a point with an aim. */
static int walk_with(int hero, const float point[3], enum aim aim, int object, int slot, u32 item)
{
    struct aim_of *a;

    movement_set_run(hero, 0);          /* the player's walk (ours: a use never runs) */
    if (!movement_walk_to(hero, point) || (a = aim_of(hero, 1)) == NULL) {
        return 0;
    }
    a->aim = aim;
    a->object = object;
    a->slot = slot;
    a->item = item;
    return 1;
}

void use_cancel(int hero)
{
    struct aim_of *a = aim_of(hero, 0);

    if (a != NULL) {
        a->hero = -1;
    }
}

/* silver.exe 0x004E0D68: to the chest, or the mimic. A locked chest's
 * keys are not done (0x00503294, 0x00500D94). */
static int open_door(int hero, int object)
{
    u32 address = object_address(object), id;
    struct object_view v;
    float at[3], a;

    if (address == 0 || (get(address + OBJECT_FLAGS_1C) & FLAGS_1C_HIDDEN) || !object_view(object, &v)) {
        return 0;
    }
    id = get(address + OBJECT_ID) & OBJECT_ID_CHARACTER;
    if (!(id == TREASURE_ID && get(address + OBJECT_STATE) == TREASURE_SHUT)
        && !(id == MIMIC_ID && get(address + OBJECT_STATE) == MIMIC_SHUT)) {
        return 0;
    }
    if (get(address + OBJECT_FLAGS_18) & FLAGS_18_LOCKED) {
        slv_log("use: %s is locked; keys are not done yet\n", (const char *)script_memory(address + OBJECT_NAME, 1));
        return 0;
    }
    a = v.angle * DEGREES_RADIAN;
    at[0] = v.position[0] + sinf(a) * OPEN_STAND_OFF;
    at[1] = v.position[1];
    at[2] = v.position[2] + cosf(a) * OPEN_STAND_OFF;
    return walk_with(hero, at, AIM_OPEN, object, -1, 0);
}

int use_unlock(int hero, const float at[3], int letter, u32 key)
{
    return walk_with(hero, at, AIM_UNLOCK, -1, letter, key);
}

int use_object(int hero, int object)
{
    u32 address = object_address(object), flags;

    if (address == 0 || object_address(hero) == 0 || hero == object) {
        return 0;
    }
    flags = get(address + OBJECT_FLAGS);
    script_set_variable(SCRIPT_VAR_TALKED_TO, (s32)address);
    if (flags & OBJECT_FLAG_INANIMATE) {
        return open_door(hero, object);
    }
    if (flags & OBJECT_FLAG_NPC) {
        /* silver.exe 0x004B3C0F: talking, when the talk can be had
         * (0x0042D620); 0x00431CE4 walks the hero there. */
        struct object_view v;

        if (!dialog_can_talk(address, object_address(hero)) || !object_view(object, &v)) {
            return 0;
        }
        return walk_with(hero, v.position, AIM_TALK, object, -1, 0);
    } else if (flags & OBJECT_FLAG_ENEMY) {
        slv_log("use: attacking %s is not done yet\n", (const char *)script_memory(address + OBJECT_NAME, 1));
    }
    return 0;
}

static float flat_distance(const float a[3], const float b[3])
{
    float dx = a[0] - b[0], dz = a[2] - b[2];

    return sqrtf(dx * dx + dz * dz);
}

/* silver.exe 0x004F7574: the item is in the hero's reach. Ours: the
 * original's reach also bends by a test against the walls (0x00483A68,
 * 0x004836A8), not done. */
static int in_reach(int hero, int slot)
{
    struct object_view v;
    struct ground_view g;
    u32 address = object_address(hero), item = ground_item(slot);
    float reach;
    int index;

    if (address == 0 || !object_view(hero, &v) || !ground_view(slot, &g)
        || fabsf(v.position[1] - g.position[1]) > PICK_UP_HEIGHT) {
        return 0;
    }
    reach = (float)(s32)get(get(address + OBJECT_STATS) + STATS_34) * PICK_UP_REACH;
    index = pie_item_index(item);
    if (index >= 0) {
        reach += (float)(s32)get(items_entry(index) + ITEM_REACH);
    }
    return flat_distance(v.position, g.position) <= reach;
}

/* silver.exe 0x004F57C4, its common way: the hero stops, the item
 * leaves the ground for the party's pie (pie_take, which shows it). Not
 * done: its sound by item (0x00410E74) and the special items (keys,
 * gold, potions). */
static void pick_up(int hero, int slot)
{
    u32 item = ground_item(slot);

    if (item == 0) {
        return;
    }
    object_stand(hero);
    ground_take(slot);
    if (pie_take(object_address(hero), item) == 0) {
        pie_item_free(item);
    }
}

/* silver.exe 0x004B6BFC. Not done: a full pie (0x004B6CB0, 0x00500D94)
 * and the findpath reach (0x0047EA60). */
static int go_take(int hero, int slot)
{
    struct ground_view g;
    u32 item = ground_item(slot);

    if (item == 0 || object_address(hero) == 0 || !ground_view(slot, &g) || !g.resting) {
        return 0;
    }
    if (in_reach(hero, slot)) {
        pick_up(hero, slot);
        return 1;
    }
    return walk_with(hero, g.position, AIM_PICK_UP, -1, slot, item);
}

int use_ground(int hero, int slot)
{
    u32 item = ground_item(slot);

    if (item != 0) {
        script_set_variable(SCRIPT_VAR_TALKED_TO, (s32)item);
    }
    return go_take(hero, slot);
}

static int ground_slot(u32 item)
{
    int slot;

    for (slot = 0; item != 0 && slot < GROUND_MAX; slot++) {
        if (ground_item(slot) == item) {
            return slot;
        }
    }
    return -1;
}

int use_on_ground(u32 item)
{
    return ground_slot(item) >= 0;
}

int use_take(int character, u32 item)
{
    int slot = ground_slot(item);

    return slot >= 0 && go_take(character, slot);
}

/* silver.exe 0x004F54F8: f202(character, item, 0), the character goes
 * for the item on the ground and takes it (0x0047B974: movement mode 5,
 * part +0x70's +4 the item and +0xC 14, AI +0x1C set): ours, as the
 * player's pick up. */
static s32 native_pick_up(s32 character, s32 item, s32 c, s32 d)
{
    int hero = object_index((u32)character), slot;

    (void)c;
    (void)d;
    if (character == 0 || item == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_PICK_UP);
        return 0;
    }
    if ((slot = ground_slot((u32)item)) < 0) {
        slv_log("f%d: the item is not on the ground\n", NATIVE_PICK_UP);
        return 0;
    }
    use_ground(hero, slot);
    return 0;
}

void use_init_natives(void)
{
    script_set_native(NATIVE_PICK_UP, native_pick_up);
}

/* silver.exe 0x004C8910: the hero arrived; its aim. */
static void arrived(struct aim_of *a)
{
    struct object_view h, v;
    u32 address;

    switch (a->aim) {
    case AIM_PICK_UP:
        if (ground_item(a->slot) == a->item && in_reach(a->hero, a->slot)) {
            pick_up(a->hero, a->slot);
        }
        break;
    case AIM_OPEN:
        address = object_address(a->object);
        if (address != 0 && (get(address + OBJECT_FLAGS) & OBJECT_FLAG_INANIMATE)
            && object_view(a->hero, &h) && object_view(a->object, &v)) {
            u32 state = get(address + OBJECT_STATE);
            float d = sqrtf((h.position[0] - v.position[0]) * (h.position[0] - v.position[0])
                            + (h.position[1] - v.position[1]) * (h.position[1] - v.position[1])
                            + (h.position[2] - v.position[2]) * (h.position[2] - v.position[2]));

            u32 id = get(address + OBJECT_ID) & OBJECT_ID_CHARACTER;

            if (d < OPEN_REACH && id == MIMIC_ID && state == MIMIC_SHUT) {
                treasure_mimic_open(a->object);     /* 0x004C9800 */
            } else if (d < OPEN_REACH && (state == TREASURE_SHUT || state == OBJECT_STATE_17)
                       && id == TREASURE_ID) {
                treasure_open(a->object);
            }
        }
        break;
    case AIM_UNLOCK:
        door_unlock(a->slot, a->hero, a->item);
        break;
    case AIM_TALK:
        /* silver.exe 0x004C92CB: both stand and face each other, and
         * the NPC's event 0x0042DB24 starts the talk. */
        address = object_address(a->object);
        if (address != 0 && object_view(a->hero, &h) && object_view(a->object, &v)) {
            object_stand(a->hero);
            movement_face(a->hero, v.position);
            movement_face(a->object, h.position);
            dialog_talk(address, object_address(a->hero));
        }
        break;
    case AIM_NONE:
        break;
    }
    a->hero = -1;
}

void use_forget_target(int object)
{
    int i;

    for (i = 0; s_ready && i < AIMS_MAX; i++) {
        if (s_aims[i].hero >= 0 && s_aims[i].aim == AIM_OPEN && s_aims[i].object == object) {
            object_stand(s_aims[i].hero);
            s_aims[i].hero = -1;
        }
    }
}

/* silver.exe 0x004C92B7: a talk's hero is near enough. */
static int near_enough(const struct aim_of *a)
{
    struct object_view h, v;

    return object_view(a->hero, &h) && object_view(a->object, &v) && flat_distance(h.position, v.position) <= TALK_REACH;
}

void use_tick(void)
{
    int i;

    for (i = 0; s_ready && i < AIMS_MAX; i++) {
        if (s_aims[i].hero >= 0 && s_aims[i].aim == AIM_TALK && movement_walking(s_aims[i].hero)
            && near_enough(&s_aims[i])) {
            arrived(&s_aims[i]);
        } else if (s_aims[i].hero >= 0 && !movement_walking(s_aims[i].hero)) {
            arrived(&s_aims[i]);
        }
    }
}

/* silver.exe 0x004A99AC hero_coming_to_talk: whether a hero is on its way to talk with
 * `object` (movement mode 10 or 11 aimed at it): ours, a talk aim. */
int use_coming_to_talk(int object)
{
    int i;

    for (i = 0; s_ready && i < AIMS_MAX; i++) {
        if (s_aims[i].hero >= 0 && s_aims[i].aim == AIM_TALK && s_aims[i].object == object) {
            return 1;
        }
    }
    return 0;
}

void use_leave_scene(void)
{
    int i;

    for (i = 0; i < AIMS_MAX; i++) {
        s_aims[i].hero = -1;
    }
    s_ready = 1;
}
