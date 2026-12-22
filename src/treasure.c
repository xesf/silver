/*
 * treasure.c - the treasure chests (treasure.h).
 */

#include <math.h>
#include <string.h>

#include "charanim.h"
#include "ai.h"
#include "clock.h"
#include "combat.h"
#include "door.h"
#include "ground.h"
#include "object.h"
#include "pie.h"
#include "script.h"
#include "treasure.h"

#define CHESTS_MAX 8                /* ours: INANIMATE_L holds 8 */
#define ITEMS_MAX 12                /* "Too Many Items In Treasure Chest." past this */
#define STATS_34 0x34               /* the statistics' +0x34: 80 for a chest (0x00541BCE); not known */
#define STATS_34_CHEST 80
#define FLAGS_18_OPENED 0x08000800u /* set when it opens (0x00541F14); +0x1B bit 8 keeps it shut after */
#define FLAGS_18_OPEN_TESTED 0x08000000u
#define FLAGS_1C_HIDDEN 0x400000u   /* +0x1E bit 0x40: it does not open (0x00541E5E, 0x004E0D7E); hidden, charfx.c */
#define ANIM_OPENING 0              /* its own animation slots (treasure.sct): FLIPOPEN */
#define ANIM_OPEN 2                 /* OPENED */
#define ANIM_ONCE 1                 /* 0x004DC950's third argument */
#define THROW_FRAME 14              /* 0x00541FF7 */
#define WAIT_MAX 15                 /* 0x00542111: 0x00406B20(0, 15) */
#define GEN_MIMIC_SHUT 57           /* 0x00542420: general animation 0x39 */
#define GEN_MIMIC_OPEN 58           /* 0x00542828: 0x3A */
#define NATIVE_SET_SIDE 15          /* 0x00435254 */
#define AI_SENSE 0                  /* behaviours started (0x00542653, 0x0054265D) */
#define AI_COMBAT 7
#define GROUND_BUSY 20              /* 0x0054218C: no throw while 20 item slots are used */

/* Angles in 1/256 degree, as the original's (0x004BC4E2: a place's
 * degrees << 8). */
#define DEGREES 256
#define FULL_TURN (360 * DEGREES)   /* 0x16800 */
#define RIGHT (90 * DEGREES)        /* 0x5A00 */
#define FAN (135 * DEGREES)         /* 0x8700 */
#define HALF_FAN (FAN / 2)          /* 0x4380 */
#define THROW_OUT 3.0f              /* 0x0058A138: times the angle's cosine and sine */
#define THROW_UP 20.0f              /* 0x005421F0 */

struct chest {
    int index;                      /* the object's pool index; -1 for a free slot */
    s32 base, step;                 /* part +0x70's +0x10 and +0x18 */
    int next;                       /* +0x1C: the items thrown */
    float wait;                     /* +0x48: ticks to the next */
    u8 order[ITEMS_MAX];            /* +0x70: each item's place in the fan */
    int mimic;                      /* ours: a mimic opening */
};

static struct chest s_chests[CHESTS_MAX];
static int s_ready;

static void ready(void)
{
    int i;

    if (!s_ready) {
        for (i = 0; i < CHESTS_MAX; i++) {
            s_chests[i].index = -1;
        }
        s_ready = 1;
    }
}

static u32 get(u32 address)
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

static struct chest *chest_of(int index, int make)
{
    int i;

    ready();
    for (i = 0; i < CHESTS_MAX; i++) {
        if (s_chests[i].index == index) {
            return &s_chests[i];
        }
    }
    for (i = 0; make && i < CHESTS_MAX; i++) {
        if (s_chests[i].index < 0) {
            memset(&s_chests[i], 0, sizeof(s_chests[i]));
            s_chests[i].index = index;
            return &s_chests[i];
        }
    }
    return NULL;
}

/* silver.exe 0x004DC950: an object plays its own animation. */
static void play_own(int index, int slot)
{
    const char *character, *name = object_own_anim(index, slot, &character);

    if (name != NULL) {
        charanim_play(index, charanim_load_own(character, name), 0);
    }
}

/* silver.exe 0x00541A80 and 0x00541CA4. The original also clears part
 * +0x80's +0x10, +0x14, +0x20 and +0x30, new here, and adds two events:
 * 0x00425AE4 (the model's) and 0x00541C14 (the debug view's). */
void treasure_start(int index, int open)
{
    u32 object = object_address(index);

    if (object == 0) {
        return;
    }
    put(get(object + OBJECT_STATS) + STATS_34, STATS_34_CHEST);
    if (open) {
        play_own(index, ANIM_OPEN);
    }
}

int treasure_open(int index)
{
    u32 object = object_address(index), count;
    u8 taken[ITEMS_MAX];
    struct chest *c;
    int i;

    if (object == 0) {
        return 0;
    }
    count = get(object + OBJECT_DROP_COUNT);
    if (count == 0 || (get(object + OBJECT_FLAGS_18) & FLAGS_18_OPEN_TESTED)) {
        return 0;
    }
    if (count > ITEMS_MAX) {
        slv_log("Too Many Items In Treasure Chest.\n");
        count = ITEMS_MAX;
    }
    if (get(object + OBJECT_FLAGS_1C) & FLAGS_1C_HIDDEN) {
        return 0;
    }
    if ((c = chest_of(index, 1)) == NULL) {
        return 0;
    }
    play_own(index, ANIM_OPENING);
    put(object + OBJECT_STATE, TREASURE_OPENING);
    memset(taken, 0, sizeof(taken));
    for (i = 0; i < (int)count; i++) {
        int r = clock_random_range(0, (s32)count);

        while (taken[r]) {
            if (++r >= (int)count) {
                r = 0;
            }
        }
        c->order[i] = (u8)r;
        taken[r]++;
    }
    put(object + OBJECT_FLAGS_18, get(object + OBJECT_FLAGS_18) | FLAGS_18_OPENED);
    return 1;
}

/* silver.exe 0x00541FDD: the fan, from the frame it throws at. */
static void start_throwing(struct chest *c, u32 object)
{
    struct object_view v;
    s32 count = (s32)get(object + OBJECT_DROP_COUNT);
    const struct anim *a;
    float frame;

    if (charanim_playing(c->index, &a, &frame) && frame < THROW_FRAME) {
        return;
    }
    if (!object_view(c->index, &v)) {
        return;
    }
    c->base = RIGHT - (s32)(v.angle * DEGREES);
    if (count == 1) {
        c->step = 0;
    } else if (count == 2) {
        c->step = FAN / (count + 1);
        c->base -= c->step >> 1;
    } else {
        c->step = FAN / (count - 1);
        c->base -= HALF_FAN;
    }
    c->next = 0;
    c->wait = 0;
    put(object + OBJECT_STATE, TREASURE_THROWING);
}

/* silver.exe 0x005420D6: an item every few ticks. */
static void throw_next(struct chest *c, u32 object)
{
    struct object_view v;
    float velocity[3], radians;
    s32 angle;
    u32 item;
    int i, used = 0;

    put(object + OBJECT_START_WORD, TREASURE_EMPTY);
    if (c->wait != 0) {
        c->wait -= 1.0f;
        return;
    }
    c->wait = (float)clock_random_range(0, WAIT_MAX);
    for (i = 0; i < GROUND_MAX; i++) {
        used += ground_item(i) != 0;
    }
    item = pie_first_item(object);
    if (item == 0 || used >= GROUND_BUSY || !object_view(c->index, &v)) {
        return;
    }
    angle = c->base + (c->next < ITEMS_MAX ? c->order[c->next] : 0) * c->step;
    if (angle < 0) {
        angle += FULL_TURN;
    } else if (angle >= FULL_TURN) {
        angle -= FULL_TURN;
    }
    /* The tables 0x005D8E7C (cosine) and 0x00632E7C (sine), by 1/256 degree. */
    radians = (float)angle / DEGREES * 3.14159265f / 180.0f;
    velocity[0] = cosf(radians) * THROW_OUT;
    velocity[1] = THROW_UP;
    velocity[2] = sinf(radians) * THROW_OUT;
    if (ground_drop(object, item, v.position, velocity)) {
        c->next++;
    }
    if (get(object + OBJECT_DROP_COUNT) == 0) {
        put(object + OBJECT_STATE, TREASURE_EMPTY);
    }
}

/* silver.exe 0x005422EC: a mimic stands shut. */
void treasure_mimic_start(int index)
{
    int handle = combat_general_anim(index, GEN_MIMIC_SHUT);

    if (handle != 0) {
        charanim_play(index, handle, 0);
    }
}

/* silver.exe 0x005426F4: the hero opens it. */
int treasure_mimic_open(int index)
{
    u32 object = object_address(index);
    struct chest *c;
    int handle;

    if (object == 0 || get(object + OBJECT_STATE) != MIMIC_SHUT
        || (get(object + OBJECT_FLAGS_18) & FLAGS_18_OPEN_TESTED) || (c = chest_of(index, 1)) == NULL) {
        return 0;
    }
    put(object + OBJECT_FLAGS_18, get(object + OBJECT_FLAGS_18) | FLAGS_18_OPENED);
    if ((handle = combat_general_anim(index, GEN_MIMIC_OPEN)) != 0) {
        charanim_play(index, handle, 0);
    }
    c->mimic = 1;
    return 1;
}

/* silver.exe 0x00542578 char_become_enemy, at the end of the opening. */
static void become_enemy(struct chest *c, u32 object)
{
    put(object + OBJECT_FLAGS, get(object + OBJECT_FLAGS) & ~OBJECT_FLAG_INANIMATE);
    put(object + OBJECT_FLAGS_18, get(object + OBJECT_FLAGS_18) & ~FLAGS_18_OPENED);
    script_call(NATIVE_SET_SIDE, (s32)object, (s32)OBJECT_FLAG_ENEMY, 0, 0);
    door_enemy_came();
    object_stand(c->index);
    ai_start(object, AI_SENSE);
    ai_start(object, AI_COMBAT);
    slv_log("%s becomes an enemy\n", (const char *)script_memory(object + OBJECT_NAME, 1));
    c->index = -1;
}

void treasure_tick(void)
{
    int i;

    ready();
    for (i = 0; i < CHESTS_MAX; i++) {
        struct chest *c = &s_chests[i];
        u32 object = c->index >= 0 ? object_address(c->index) : 0;
        if (c->index < 0) {
            continue;
        }
        if (object == 0) {
            c->index = -1;
            continue;
        }
        if (c->mimic) {
            if (charanim_ended(c->index)) {
                become_enemy(c, object);
            }
            continue;
        }
        switch (get(object + OBJECT_STATE)) {
        case TREASURE_OPENING:
            start_throwing(c, object);
            break;
        case TREASURE_THROWING:
            throw_next(c, object);
            break;
        default:
            put(object + OBJECT_START_WORD, TREASURE_EMPTY);
            break;
        }
    }
}

void treasure_leave_scene(void)
{
    int i;

    for (i = 0; i < CHESTS_MAX; i++) {
        s_chests[i].index = -1;
    }
    s_ready = 1;
}
