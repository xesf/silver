/*
 * projectile.c - the shots of wands, spells and missiles (projectile.h).
 *
 * silver.exe makes a projectile as an object of the OBJECT pool
 * (0x004E9EC8, flags 0x00100000, its kind at +0x7C) and walks it each
 * tick (0x004EEBA0). Ours keeps its own list. Read so far: the kind
 * table, the start (0x004E9EC8: the caster's stats copied in, the
 * radius and the speed from the table, the speed scaled by the caster's
 * model +0x5C) and the hit on a character (0x004ED818). Not done: the
 * homing and gravity of the kinds that have them (table +0x0C .. +0x14,
 * flags +0x44), the hits on the scene's walls and floors, the effects
 * and sprites they draw, and the hit routine 0x004EDE20 beyond the
 * damage (ours: combat_hit).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "combat.h"
#include "fxscript.h"
#include "fxwave.h"
#include "object.h"
#include "projectile.h"
#include "pie.h"
#include "magic.h"
#include "psys.h"
#include "scenemap.h"
#include "script.h"

#define THROWN_SIZE 16
#define KIND_WITH_WAVE 48               /* 0x00529C34 */
#define WAVE_AT_END 16
#define KIND_ARROW_FIRST 3              /* the bows' */
#define KIND_ARROW_LAST 5
#define DEGREES_A_RADIAN 57.29577951308232f
#define FLOOR_GAP 5.0f                  /* ours */
#define PROJECTILES_MAX 0x80            /* PROJECT_L's size (0x00445B86) */
#define LIFE_FOREVER 0x7FFFFFFF         /* the table's: until it hits */
#define LIFE_MOST 350                   /* ours: a shot that hits nothing goes after 5 seconds */
#define LIGHTNING_A 17                  /* the kinds drawn as lightning (0x00565EB0's */
#define LIGHTNING_B 18                  /* draw kind 2, 0x0050AB00): a beam, no speed */
#define STRUCK_MAX 8                    /* ours: the most one beam strikes */
#define SIDE_HERO 4                     /* +0xA4 of a hero's or an NPC's */
#define SIDE_ENEMY 8                    /* of an enemy's */
#define RADIUS_SHARE 0.5f               /* 0x00584804: half its radius widens a character's box */

/* A character's statistics (object +0x6C) the hit reads (0x004ED8F4). */
#define STATS_HEIGHT 0x30               /* its box's height above its feet */
#define STATS_WIDTH 0x34                /* its box's half width */

/* Part +0x70's record of the last projectile that hit it (0x004EDD9B). */
#define PART_70_WEAPON 0xF0
#define PART_70_SHOT_BY 0x130           /* the projectile's number (its +0x1B0) */
#define PART_70_SHOT_KIND 0x134         /* its kind; the demon reads it (0x004A0975) */
#define PART_70_SHOT_TICK 0x13C         /* the tick of the hit */

/* 0x00566680, 0x48 bytes a kind, and 0x00565EB0, 0x28 bytes: its life
 * in ticks (+0x00), radius (+0x04), speed a tick (+0x08), damage row
 * (+0x24), flight (+0x38) and how it turns (+0x3C), flags (+0x44); then
 * its body's and its trail's particles (+0x04, +0x18: psys.h), and what
 * its end makes (+0x08, +0x0C): an effect of a table (fxscript.h) or
 * particles. The meteors' (13 to 15, 36, 47) body is by the kind:
 * psys.c numbers them 0x0052A510 on. */
static const struct {
    s32 life;
    s32 radius;
    float speed;
    int row;
    int flight, turn;
    u32 flags;
    u32 body, trail;
    int end_table, end_effect;
    u32 end_particles;
} KIND[PROJECTILE_KINDS] = {
    { LIFE_FOREVER, 50, 40.0f, 45, 1, 0, 0x80000000u, 0x52BAF8u, 0x0u, 0, 0, 0x51D750u },
    { LIFE_FOREVER, 40, 45.0f, 31, 1, 0, 0x0u, 0x0u, 0x0u, 0, 0, 0x465168u },
    { LIFE_FOREVER, 40, 35.0f, 32, 0, 0, 0x228u, 0x0u, 0x0u, 0, 0, 0x52F3FCu },
    { LIFE_FOREVER, 80, 45.0f, 33, 1, 0, 0x220u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 80, 60.0f, 34, 1, 0, 0x220u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 80, 60.0f, 35, 1, 0, 0x1000u, 0x0u, 0x51CE34u, 71, 9, 0x0u },
    { 1000, 25, 25.0f, 46, 2, 4, 0xA0000000u, 0x463120u, 0x0u, 0, 0, 0x464D34u },
    { LIFE_FOREVER, 40, 35.0f, 39, 0, 0, 0x80000080u, 0x0u, 0x462F70u, 0, 0, 0x52D64Cu },
    { LIFE_FOREVER, 40, 25.0f, 65, 2, 1, 0x80000000u, 0x463528u, 0x0u, 0, 0, 0x464D34u },
    { 200, 40, 30.0f, 66, 2, 1, 0x80000000u, 0x529D3Cu, 0x0u, 0, 0, 0x52A0ECu },
    { LIFE_FOREVER, 40, 25.0f, 0, 2, 1, 0x80000400u, 0x463528u, 0x0u, 0, 0, 0x464D34u },
    { LIFE_FOREVER, 40, 30.0f, 1, 2, 2, 0x90001400u, 0x4638D0u, 0x0u, 56, 4, 0x0u },
    { 1000, 40, 25.0f, 2, 2, 3, 0x90001400u, 0x463D6Cu, 0x0u, 71, 10, 0x0u },
    { LIFE_FOREVER, 60, 25.0f, 9, 2, 1, 0x80000400u, 0x52A511u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 80, 30.0f, 10, 2, 2, 0x80000400u, 0x52A512u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 100, 25.0f, 11, 2, 3, 0x80000400u, 0x52A513u, 0x0u, 0, 0, 0x0u },
    { 200, 40, 30.0f, 6, 2, 1, 0x80000400u, 0x529D3Cu, 0x0u, 0, 0, 0x52A0ECu },
    { 50, 40, 0.0f, 7, 0, 0, 0x80000400u, 0x0u, 0x0u, 0, 0, 0x0u },
    { 50, 40, 0.0f, 8, 0, 0, 0x80000400u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 35.0f, 3, 2, 1, 0x80004480u, 0x0u, 0x0u, 0, 0, 0x52D64Cu },
    { LIFE_FOREVER, 40, 35.0f, 4, 0, 0, 0x80000480u, 0x0u, 0x52C9E0u, 0, 0, 0x52CF6Cu },
    { LIFE_FOREVER, 40, 25.0f, 5, 2, 3, 0x80000480u, 0x0u, 0x52C9E0u, 0, 0, 0x52D64Cu },
    { LIFE_FOREVER, 40, 35.0f, 4, 2, 4, 0x80000480u, 0x0u, 0x52C9E0u, 0, 0, 0x52CF6Cu },
    { LIFE_FOREVER, 40, 25.0f, 12, 2, 1, 0x80000400u, 0x52BAF8u, 0x0u, 0, 0, 0x51D750u },
    { LIFE_FOREVER, 40, 35.0f, 13, 0, 0, 0x80000480u, 0x519300u, 0x0u, 0, 0, 0x52CF6Cu },
    { LIFE_FOREVER, 50, 35.0f, 14, 2, 5, 0x80000400u, 0x52BAF8u, 0x0u, 0, 0, 0x51D750u },
    { LIFE_FOREVER, 40, 10.0f, 15, 2, 3, 0x80020480u, 0x0u, 0x0u, 0, 0, 0x52DF34u },
    { LIFE_FOREVER, 40, 45.0f, 51, 5, 0, 0x0u, 0x518C2Cu, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 45.0f, 36, 0, 0, 0x228u, 0x0u, 0x0u, 0, 0, 0x52F3FCu },
    { 180, 40, 20.0f, 40, 1, 0, 0x801080u, 0x0u, 0x51B4DCu, 71, 0, 0x0u },
    { LIFE_FOREVER, 80, 45.0f, 37, 1, 0, 0x220u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 45.0f, 38, 4, 0, 0x80u, 0x0u, 0x52C9E0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 35.0f, 41, 1, 0, 0x481080u, 0x0u, 0x51CE34u, 71, 1, 0x0u },
    { LIFE_FOREVER, 40, 35.0f, 42, 1, 0, 0x481080u, 0x0u, 0x51D0ACu, 59, 8, 0x0u },
    { LIFE_FOREVER, 40, 35.0f, 43, 1, 0, 0x0u, 0x0u, 0x0u, 0, 0, 0x5270A8u },
    { LIFE_FOREVER, 40, 60.0f, 68, 0, 0, 0x82001000u, 0x464218u, 0x0u, 56, 3, 0x0u },
    { LIFE_FOREVER, 80, 35.0f, 68, 0, 0, 0x82001000u, 0x52A510u, 0x0u, 58, 1, 0x0u },
    { LIFE_FOREVER, 30, 35.0f, 68, 0, 0, 0x82001000u, 0x519300u, 0x0u, 59, 3, 0x0u },
    { LIFE_FOREVER, 60, 140.0f, 24, 0, 0, 0x86001001u, 0x517A70u, 0x0u, 58, 1, 0x0u },
    { 250, 60, 0.0f, 68, 0, 0, 0x8200A001u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 80, 40.0f, 26, 0, 0, 0x82001000u, 0x517F48u, 0x0u, 58, 4, 0x0u },
    { LIFE_FOREVER, 40, 60.0f, 68, 0, 0, 0x8208B080u, 0x0u, 0x51D50Cu, 60, 1, 0x0u },
    { 20, 40, 0.0f, 22, 0, 0, 0x82000000u, 0x0u, 0x0u, 0, 0, 0x0u },
    { 50, 40, 0.0f, 7, 0, 0, 0x80000400u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 30.0f, 44, 0, 0, 0x82000080u, 0x0u, 0x0u, 0, 0, 0x464D34u },
    { LIFE_FOREVER, 50, 35.0f, 52, 2, 4, 0xA0000000u, 0x52BAF8u, 0x0u, 0, 0, 0x51D750u },
    { LIFE_FOREVER, 40, 30.0f, 68, 1, 0, 0x80000080u, 0x0u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 80, 70.0f, 54, 0, 0, 0x82000000u, 0x52A510u, 0x0u, 0, 0, 0x0u },
    { LIFE_FOREVER, 40, 35.0f, 1, 2, 2, 0x80000000u, 0x4638D0u, 0x0u, 0, 0, 0x464D34u },
    { 30, 40, 0.0f, 57, 0, 0, 0x80000000u, 0x0u, 0x0u, 0, 0, 0x0u },
};
#define FLIGHT_LOBBED 1
#define FLIGHT_TURNS 2
#define KIND_TURNS_FOR_ALL 0x20000000u  /* else only a hero's turns (0x004EB5D0) */
#define KIND_MAGIC 0x80000000u          /* its damage by the maker's level (0x0048ADFF) */
#define KIND_NO_END 0x100u
#define LOB_GRAVITY 0.5f                /* 0x00584774 */
#define TURNS 6
static const int TURN_AFTER[TURNS] = { 9, 9, 6, 4, 9, 15 };                             /* 0x00565E80 */
static const float TURN_SHARE[TURNS] = { 0.05f, 0.07f, 0.13f, 0.18f, 0.05f, 0.18f };    /* 0x00565E98 */
#define END_AWAY 20.0f                  /* 0x00584784: an end's effect is this far up */

static struct projectile {
    int used;
    int kind;
    int caster;                         /* its pool index */
    u32 caster_address;                 /* to see that it is still the same */
    u32 side;                           /* +0xA4: SIDE_HERO, SIDE_ENEMY or 0 */
    u32 number;                         /* +0x1B0 */
    float at[3], was[3];                /* +0xC8 and +0xBC: now and a tick before */
    float step[3];                      /* its way a tick */
    s32 life;
    int beam;                           /* a lightning: from `at` to `end` */
    float end[3];
    int weapon_level;                   /* +0x1A4: of the weapon it left, 0 none */
    int target;                         /* whom it turns to, or -1 */
    u32 target_address;
    int turn_in;                        /* +0x1A0: ticks before it does */
    u32 body, trail;                    /* its particles (psys.h) */
    char thrown[THROWN_SIZE];           /* the model of a weapon thrown (0x00565EB0's draw kind 9) */
    u32 struck[STRUCK_MAX];             /* whom it struck (0x004EE258: once a cast) */
    int struck_count;
} s_shots[PROJECTILES_MAX];

static u32 s_numbers;
static const struct scenemap *s_map;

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

static float stat(u32 stats, u32 at)
{
    return (float)(s32)get(stats + at);
}

/* The middle of a character's box. */
static int middle_of(int index, float out[3])
{
    struct object_view v;
    u32 stats = get(object_address(index) + OBJECT_STATS);

    if (!object_view(index, &v)) {
        return 0;
    }
    memcpy(out, v.position, sizeof(v.position));
    out[1] += stat(stats, STATS_HEIGHT) / 2;
    return 1;
}

/* silver.exe 0x004E9EC8: the side of a projectile is its caster's, a
 * hero's or an NPC's 4, an enemy's 8 (it wins). */
static u32 caster_side(u32 flags)
{
    if (flags & OBJECT_FLAG_ENEMY) {
        return SIDE_ENEMY;
    }
    return flags & (OBJECT_FLAG_HERO | OBJECT_FLAG_NPC) ? SIDE_HERO : 0;
}

/* silver.exe 0x004ED278: whom it strikes by its side: an enemy's the
 * heroes and the enemies, a hero's the enemies, and every one the NPCs.
 * Not read: 0x004ED400, which walks each list (ours skips the caster). */
static int struck(u32 side, int kind)
{
    switch (kind) {
    case 'H':
        return side == SIDE_ENEMY;
    case 'F':
        return side == SIDE_ENEMY || side == SIDE_HERO;
    case 'N':
        return 1;
    default:
        return 0;
    }
}

/* silver.exe 0x004F0AE4: thrown so that it falls on its aim, the lower
 * of the two ways; at 45 degrees when it is too far. */
static void lob(struct projectile *p, const float d[3], float speed)
{
    float flat = sqrtf(d[0] * d[0] + d[2] * d[2]), v2 = speed * speed;
    float under = v2 * v2 - LOB_GRAVITY * (LOB_GRAVITY * flat * flat + 2.0f * d[1] * v2);
    float slope = under >= 0 && flat > 0 ? (v2 - sqrtf(under)) / (LOB_GRAVITY * flat) : 1.0f;
    float along = speed / sqrtf(1.0f + slope * slope);

    if (flat <= 0) {
        return;
    }
    p->step[0] = d[0] / flat * along;
    p->step[1] = slope * along + LOB_GRAVITY / 2;
    p->step[2] = d[2] / flat * along;
}

/* silver.exe 0x004F0404: it leans to its target a tick, until it has
 * passed it or the target is gone. */
static void turn(struct projectile *p)
{
    float to[3], d[3], len = 0, dot = 0, speed = KIND[p->kind].speed, n = 0;
    float part = TURN_SHARE[KIND[p->kind].turn];
    int k;

    if (p->turn_in > 0) {
        p->turn_in--;
        return;
    }
    if (p->target < 0 || object_address(p->target) != p->target_address || combat_dying(p->target)
        || !middle_of(p->target, to) || speed <= 0) {
        p->target = -1;
        return;
    }
    for (k = 0; k < 3; k++) {
        d[k] = to[k] - p->at[k];
        len += d[k] * d[k];
        dot += d[k] * p->step[k];
    }
    len = sqrtf(len);
    if (dot <= 0 || len <= 0) {
        p->target = -1;
        return;
    }
    for (k = 0; k < 3; k++) {
        float was = p->step[k] / speed;

        d[k] = (d[k] / len - was) * part + was;
        n += d[k] * d[k];
    }
    n = sqrtf(n);
    for (k = 0; k < 3 && n > 0; k++) {
        p->step[k] = d[k] / n * speed;
    }
}

/* silver.exe 0x004EB756 on: a shot ends, at a hit or its life's, and
 * makes its effect there. */
static void finish(struct projectile *p)
{
    /* The earth bolts' dust, and the area they hurt, by the kind. */
    static const struct { int kind; u32 particles; int effect; } DUST[] = {
        { 13, 0x0051C14Du, -1 }, { 14, 0x0051C14Eu, 6 }, { 15, 0x0051C14Fu, 7 }, { PROJECTILE_ERUPTION, 0x0051C14Eu, 8 }
    };
    int caster = object_address(p->caster) == p->caster_address ? p->caster : -1, i;
    float at[3];

    memcpy(at, p->at, sizeof(at));
    if (!p->beam && !(KIND[p->kind].flags & KIND_NO_END)) {
        if (KIND[p->kind].end_table != 0) {
            at[1] += END_AWAY;
            fxscript_start_shot(KIND[p->kind].end_table, KIND[p->kind].end_effect, at, caster, p->kind);
        }
        for (i = 0; i < (int)(sizeof(DUST) / sizeof(DUST[0])); i++) {
            if (DUST[i].kind == p->kind) {          /* 0x0051C14C, 0x0051C5F0 */
                psys_start(DUST[i].particles, at, NULL, 0, 0);
                if (DUST[i].effect >= 0) {
                    fxscript_start_shot(FXSCRIPT_TABLE_2, DUST[i].effect, at, caster, p->kind);
                }
            }
        }
        if (p->kind == KIND_WITH_WAVE) {
            fxwave_start(WAVE_AT_END, at);
        }
        if (KIND[p->kind].end_particles != 0) {
            psys_start(KIND[p->kind].end_particles, at, NULL, (float)KIND[p->kind].radius, 0);
        }
    }
    psys_stop(p->body);
    psys_stop(p->trail);
    p->used = 0;
}

/* Ours, for 0x0050AED4's look at the scene's polygons: whether its way
 * this tick went through the floor under it. */
static int through_floor(const struct projectile *p)
{
    int zone = s_map != NULL ? scenemap_zone_below(s_map, p->was[0], p->was[1], p->was[2], FLOOR_GAP) : -1;

    return zone >= 0 && p->at[1] < scenemap_floor(s_map, zone, p->was[0], p->was[2]);
}

/* Ours: the most it can climb at that distance, by its speed and the
 * gravity, against how far up the point is. */
int projectile_carries(int kind, const float from[3], const float to[3])
{
    float dx = to[0] - from[0], dz = to[2] - from[2], v2;

    if (kind < 0 || kind >= PROJECTILE_KINDS || KIND[kind].flight != FLIGHT_LOBBED) {
        return 1;
    }
    v2 = KIND[kind].speed * KIND[kind].speed;
    return v2 / (2 * LOB_GRAVITY) - LOB_GRAVITY * (dx * dx + dz * dz) / (2 * v2) > to[1] - from[1];
}

/* Kinds that are the weapon itself, thrown. */
static int is_thrown(int kind)
{
    return kind == 2 || kind == 28 || kind == 29 || (kind >= 31 && kind <= 34);
}

int projectile_fire(int kind, int caster, const float from[3], int target, const float to[3])
{
    struct projectile *p;
    float aim[3], d[3], len;
    int i;

    if (kind < 0 || kind >= PROJECTILE_KINDS) {
        return 0;
    }
    if (target >= 0) {
        if (!middle_of(target, aim)) {
            return 0;
        }
    } else if (to != NULL) {
        memcpy(aim, to, sizeof(aim));
    } else {
        return 0;
    }
    for (i = 0; i < PROJECTILES_MAX && s_shots[i].used; i++) {
    }
    if (i == PROJECTILES_MAX) {
        slv_log("projectile: no room for kind %d\n", kind);
        return 0;
    }
    p = &s_shots[i];
    memset(p, 0, sizeof(*p));
    p->used = 1;
    p->kind = kind;
    p->caster = caster;
    p->caster_address = object_address(caster);
    p->side = caster_side(get(p->caster_address + OBJECT_FLAGS));
    p->number = ++s_numbers;
    p->weapon_level = combat_weapon_level(caster);
    memcpy(p->at, from, sizeof(p->at));
    memcpy(p->was, from, sizeof(p->was));
    for (i = 0; i < 3; i++) {
        d[i] = aim[i] - from[i];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (i = 0; i < 3; i++) {
        p->step[i] = len > 0 ? d[i] / len * KIND[kind].speed : 0.0f;
    }
    if (KIND[kind].flight == FLIGHT_LOBBED) {
        lob(p, d, KIND[kind].speed);
    }
    p->target = target;
    p->target_address = target >= 0 ? object_address(target) : 0;
    p->turn_in = KIND[kind].flight == FLIGHT_TURNS && KIND[kind].turn < TURNS ? TURN_AFTER[KIND[kind].turn] : 0;
    p->beam = kind == LIGHTNING_A || kind == LIGHTNING_B;
    memcpy(p->end, aim, sizeof(p->end));
    p->life = KIND[kind].life == LIFE_FOREVER ? LIFE_MOST : KIND[kind].life;
    if (is_thrown(kind)) {
        u32 weapon = get(get(p->caster_address + OBJECT_PART_70) + PART_70_WEAPON);
        const char *model = weapon != 0 ? pie_item_model(weapon) : NULL;

        snprintf(p->thrown, sizeof(p->thrown), "%s", model != NULL ? model : "");
    }
    p->body = psys_start(KIND[kind].body, p->at, NULL, (float)KIND[kind].radius, 0);
    p->trail = psys_start(KIND[kind].trail, p->at, NULL, (float)KIND[kind].radius, 0);
    slv_log("projectile: %s fires kind %d\n", (const char *)script_memory(p->caster_address + OBJECT_NAME, 1), kind);
    return 1;
}

/* 0x00567490 +0x0C, 0x004E6628: the models that are drawn see-through. */
#define KIND_LIGHT_BOLT 26
#define KIND_COMET 41

/* chars/extra.SCT's list (0x005D3A14), by the kind's row of 0x00567490. */
static const char *model_of(const struct projectile *p)
{
    static const struct { int kind; const char *model; } MODELS[] = {
        { 7, "iceshard" }, { 19, "wandbolt" }, { 20, "iceshard" }, { 21, "icomet" }, { 22, "iceshard" },
        { 26, "lightorb" }, { 39, "erock1" }, { 41, "eicerock" }, { 44, "moonmine" }, { 46, "tooth" }
    };
    size_t i;

    for (i = 0; i < sizeof(MODELS) / sizeof(MODELS[0]); i++) {
        if (MODELS[i].kind == p->kind) {
            return MODELS[i].model;
        }
    }
    return NULL;
}

int projectile_view(int slot, struct projectile_view *out)
{
    const struct projectile *p;

    if (slot < 0 || slot >= PROJECTILES_MAX || !s_shots[slot].used || s_shots[slot].beam) {
        return 0;
    }
    p = &s_shots[slot];
    out->model = p->thrown[0] != '\0' ? p->thrown : model_of(p);
    if (out->model == NULL && (p->kind < KIND_ARROW_FIRST || p->kind > KIND_ARROW_LAST)) {
        return 0;                       /* its particles alone */
    }
    out->light = p->kind == KIND_LIGHT_BOLT ? 3 : p->kind == KIND_COMET ? 1 : -1;
    memcpy(out->position, p->at, sizeof(out->position));
    memcpy(out->was, p->was, sizeof(out->was));
    out->angle = atan2f(p->step[0], p->step[2]) * DEGREES_A_RADIAN;
    return 1;
}

int projectile_near(int kind, const float point[3], float reach)
{
    int i, k;

    for (i = 0; i < PROJECTILES_MAX; i++) {
        float d = 0;

        if (!s_shots[i].used || s_shots[i].kind != kind) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            d += (s_shots[i].at[k] - point[k]) * (s_shots[i].at[k] - point[k]);
        }
        if (d < reach * reach) {
            return 1;
        }
    }
    return 0;
}

int projectile_count(void)
{
    int i, n = 0;

    for (i = 0; i < PROJECTILES_MAX; i++) {
        n += s_shots[i].used;
    }
    return n;
}

/* silver.exe 0x004ED818: whether the projectile's way this tick crossed
 * character `index`'s box (its feet .. +0x30 high, +0x34 each way),
 * widened by half the projectile's radius, and came within that of its
 * feet across the floor. Not done: the second look of a projectile that
 * hit it lately (+0x130, within the kind table's +0x34 ticks), as ours
 * goes when it hits. */
static int hits(const struct projectile *p, int index)
{
    struct object_view v;
    u32 stats = get(object_address(index) + OBJECT_STATS);
    float w, h, grow, lo[3], hi[3], dx, dz, reach;
    int k;

    if (stats == 0 || !object_view(index, &v)) {
        return 0;
    }
    w = stat(stats, STATS_WIDTH);
    h = stat(stats, STATS_HEIGHT);
    grow = (float)KIND[p->kind].radius * RADIUS_SHARE;
    lo[0] = v.position[0] - w;
    hi[0] = v.position[0] + w;
    lo[1] = v.position[1];
    hi[1] = v.position[1] + h;
    lo[2] = v.position[2] - w;
    hi[2] = v.position[2] + w;
    for (k = 0; k < 3; k++) {
        float a = p->was[k] < p->at[k] ? p->was[k] : p->at[k];
        float b = p->was[k] < p->at[k] ? p->at[k] : p->was[k];

        if (b < lo[k] - grow || a > hi[k] + grow) {
            return 0;
        }
    }
    dx = v.position[0] - p->at[0];
    dz = v.position[2] - p->at[2];
    reach = grow + w;
    return dx * dx + dz * dz < reach * reach;
}

/* silver.exe 0x004ED378: whom a lightning strikes by its side: an
 * enemy's the heroes, and every one the enemies and the NPCs. */
static int beam_struck(u32 side, int kind)
{
    return kind == 'F' || kind == 'N' || (kind == 'H' && side == SIDE_ENEMY);
}

/* silver.exe 0x004EE258 (0x0050B1CC, 0x004C1630): whether the beam's
 * line crosses the character's box, widened by half the kind's radius.
 * Ours: its nearest point to the box's middle line, across and up. */
static int beam_hits(const struct projectile *p, int index)
{
    struct object_view v;
    u32 stats = get(object_address(index) + OBJECT_STATS);
    float d[3], t, len, near[3], w, h, grow, dx, dz;
    int k;

    if (stats == 0 || !object_view(index, &v)) {
        return 0;
    }
    w = stat(stats, STATS_WIDTH);
    h = stat(stats, STATS_HEIGHT);
    grow = (float)KIND[p->kind].radius * RADIUS_SHARE;
    for (k = 0; k < 3; k++) {
        d[k] = p->end[k] - p->at[k];
    }
    len = d[0] * d[0] + d[2] * d[2];
    t = len > 0 ? ((v.position[0] - p->at[0]) * d[0] + (v.position[2] - p->at[2]) * d[2]) / len : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    for (k = 0; k < 3; k++) {
        near[k] = p->at[k] + d[k] * t;
    }
    dx = v.position[0] - near[0];
    dz = v.position[2] - near[2];
    return dx * dx + dz * dz < (w + grow) * (w + grow) && near[1] >= v.position[1] - grow
        && near[1] <= v.position[1] + h + grow;
}

static void beam_tick(struct projectile *p)
{
    int j, k;

    for (j = 0; j < OBJECT_VIEW_MAX && p->struck_count < STRUCK_MAX; j++) {
        u32 other = object_address(j);

        if (j == p->caster || other == 0 || combat_dying(j) || !beam_struck(p->side, object_kind(j))) {
            continue;
        }
        for (k = 0; k < p->struck_count && p->struck[k] != other; k++) {
        }
        if (k < p->struck_count || !beam_hits(p, j)) {
            continue;
        }
        p->struck[p->struck_count++] = other;
        slv_log("projectile: lightning %d strikes %s\n", p->kind, (const char *)script_memory(other + OBJECT_NAME, 1));
        if (object_address(p->caster) == p->caster_address) {
            combat_shot_hit(p->caster, j, KIND[p->kind].row, 1, 0);
        }
    }
}

void projectile_tick(void)
{
    int i, j, k;

    for (i = 0; i < PROJECTILES_MAX; i++) {
        struct projectile *p = &s_shots[i];

        if (!p->used) {
            continue;
        }
        if (--p->life < 0) {
            finish(p);
            continue;
        }
        if (p->beam) {
            beam_tick(p);
            continue;
        }
        memcpy(p->was, p->at, sizeof(p->was));
        if (KIND[p->kind].flight == FLIGHT_LOBBED) {
            p->step[1] -= LOB_GRAVITY;
        } else if (KIND[p->kind].flight == FLIGHT_TURNS && p->target >= 0
                   && (p->side == SIDE_HERO || (KIND[p->kind].flags & KIND_TURNS_FOR_ALL))) {
            turn(p);
        }
        for (k = 0; k < 3; k++) {
            p->at[k] += p->step[k];
        }
        psys_move(p->body, p->at);
        psys_move(p->trail, p->at);
        /* silver.exe 0x0050AED4: its way this tick strikes a hotspot of
         * the scene (0x004C082C); 0x004C12D8 notes the number. Not done:
         * the original's test is of every polygon, and stops it at the
         * nearest; ours ends it at a hotspot only. */
        if ((k = scenemap_spot_crossed(s_map, p->was, p->at)) >= 0) {
            slv_log("projectile: kind %d strikes hotspot %d\n", p->kind, s_map->spot[k].id);
            script_set_variable(SCRIPT_VAR_SPOT_STRUCK, s_map->spot[k].id);
            finish(p);
            continue;
        }
        for (j = 0; j < OBJECT_VIEW_MAX; j++) {
            u32 other = object_address(j), part;
            int kind = object_kind(j);

            if (j == p->caster || other == 0 || (kind != 'H' && kind != 'N' && kind != 'F') || combat_dying(j)
                || !struck(p->side, kind) || !hits(p, j)) {
                continue;
            }
            if ((part = get(other + OBJECT_PART_70)) != 0) {
                put(part + PART_70_SHOT_BY, p->number);
                put(part + PART_70_SHOT_TICK, (u32)script_variable(SCRIPT_VAR_TICKS));
                put(part + PART_70_SHOT_KIND, (u32)p->kind);
            }
            slv_log("projectile: kind %d hits %s\n", p->kind, (const char *)script_memory(other + OBJECT_NAME, 1));
            if (object_address(p->caster) == p->caster_address) {
                combat_shot_hit(p->caster, j, KIND[p->kind].row, (KIND[p->kind].flags & KIND_MAGIC) != 0,
                                p->weapon_level);
                if (kind == 'F' && object_kind(p->caster) == 'H' && magic_orb(p->caster_address) != 0) {
                    magic_practise();   /* 0x004ED33C */
                }
            }
            finish(p);
            break;
        }
        if (p->used && through_floor(p)) {
            finish(p);
        }
    }
}

void projectile_leave_scene(void)
{
    memset(s_shots, 0, sizeof(s_shots));
}

void projectile_set_scene_map(const struct scenemap *map)
{
    s_map = map;
}

#define SPREAD_DEGREES 22.5f            /* 45 (0x004D0E46), halved (0x00584B0C) */
#define SPREAD_MORE 2
void projectile_spread(int kind, int caster, const float from[3], int target, const float to[3])
{
    struct object_view v;
    int others[OBJECT_VIEW_MAX], n = 0, i;
    float at[3], x, z;

    if (target >= 0 && object_view(target, &v)) {
        memcpy(at, v.position, sizeof(at));
    } else if (to != NULL) {
        memcpy(at, to, sizeof(at));
    } else {
        return;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (i != target && i != caster && object_address(i) != 0 && !combat_dying(i)
            && combat_foes(object_address(caster), object_address(i))) {
            others[n++] = i;
        }
    }
    x = at[0] - from[0];
    z = at[2] - from[2];
    for (i = 0; i < SPREAD_MORE; i++) {
        float a = (i == 0 ? -SPREAD_DEGREES : SPREAD_DEGREES) / DEGREES_A_RADIAN;
        int k = n > 0 ? clock_random_range(0, n) : -1;

        if (k >= 0) {
            projectile_fire(kind, caster, from, others[k], NULL);
            others[k] = others[--n];
        } else {
            float side[3];

            side[0] = from[0] + z * sinf(a) + x * cosf(a);
            side[1] = at[1];
            side[2] = from[2] + z * cosf(a) - x * sinf(a);
            projectile_fire(kind, caster, from, -1, side);
        }
    }
}
