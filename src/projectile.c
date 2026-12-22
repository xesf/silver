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
#include <string.h>

#include "combat.h"
#include "fxscript.h"
#include "object.h"
#include "projectile.h"
#include "scenemap.h"
#include "script.h"

#define EFFECT_ERUPTION 8               /* in FXSCRIPT_TABLE_2: area damage 54 */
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
#define PART_70_SHOT_BY 0x130           /* the projectile's number (its +0x1B0) */
#define PART_70_SHOT_KIND 0x134         /* its kind; the demon reads it (0x004A0975) */
#define PART_70_SHOT_TICK 0x13C         /* the tick of the hit */

/* 0x00566680, 0x48 bytes a kind: +0x00 its life in ticks, +0x04 its
 * radius, +0x08 its speed a tick. The rest (+0x0C .. +0x44) is not
 * read yet. */
static const struct {
    s32 life;
    s32 radius;
    float speed;
} KIND[PROJECTILE_KINDS] = {
    { LIFE_FOREVER, 50, 40.0f }, { LIFE_FOREVER, 40, 45.0f }, { LIFE_FOREVER, 40, 35.0f },
    { LIFE_FOREVER, 80, 45.0f }, { LIFE_FOREVER, 80, 60.0f }, { LIFE_FOREVER, 80, 60.0f },
    { 1000, 25, 25.0f }, { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 40, 25.0f },
    { 200, 40, 30.0f }, { LIFE_FOREVER, 40, 25.0f }, { LIFE_FOREVER, 40, 30.0f },
    { 1000, 40, 25.0f }, { LIFE_FOREVER, 60, 25.0f }, { LIFE_FOREVER, 80, 30.0f },
    { LIFE_FOREVER, 100, 25.0f }, { 200, 40, 30.0f }, { 50, 40, 0.0f },
    { 50, 40, 0.0f }, { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 40, 35.0f },
    { LIFE_FOREVER, 40, 25.0f }, { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 40, 25.0f },
    { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 50, 35.0f }, { LIFE_FOREVER, 40, 10.0f },
    { LIFE_FOREVER, 40, 45.0f }, { LIFE_FOREVER, 40, 45.0f }, { 180, 40, 20.0f },
    { LIFE_FOREVER, 80, 45.0f }, { LIFE_FOREVER, 40, 45.0f }, { LIFE_FOREVER, 40, 35.0f },
    { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 40, 35.0f }, { LIFE_FOREVER, 40, 60.0f },
    { LIFE_FOREVER, 80, 35.0f }, { LIFE_FOREVER, 30, 35.0f }, { LIFE_FOREVER, 60, 140.0f },
    { 250, 60, 0.0f }, { LIFE_FOREVER, 80, 40.0f }, { LIFE_FOREVER, 40, 60.0f },
    { 20, 40, 0.0f }, { 50, 40, 0.0f }, { LIFE_FOREVER, 40, 30.0f },
    { LIFE_FOREVER, 50, 35.0f }, { LIFE_FOREVER, 40, 30.0f }, { LIFE_FOREVER, 80, 70.0f },
    { LIFE_FOREVER, 40, 35.0f }, { 30, 40, 0.0f },
};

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
    memcpy(p->at, from, sizeof(p->at));
    memcpy(p->was, from, sizeof(p->was));
    for (i = 0; i < 3; i++) {
        d[i] = aim[i] - from[i];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (i = 0; i < 3; i++) {
        p->step[i] = len > 0 ? d[i] / len * KIND[kind].speed : 0.0f;
    }
    p->beam = kind == LIGHTNING_A || kind == LIGHTNING_B;
    memcpy(p->end, aim, sizeof(p->end));
    p->life = KIND[kind].life == LIFE_FOREVER ? LIFE_MOST : KIND[kind].life;
    slv_log("projectile: %s fires kind %d\n", (const char *)script_memory(p->caster_address + OBJECT_NAME, 1), kind);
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
            combat_hit(p->caster, j);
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
            p->used = 0;
            continue;
        }
        if (p->beam) {
            beam_tick(p);
            continue;
        }
        memcpy(p->was, p->at, sizeof(p->was));
        for (k = 0; k < 3; k++) {
            p->at[k] += p->step[k];
        }
        /* silver.exe 0x0050AED4: its way this tick strikes a hotspot of
         * the scene (0x004C082C); 0x004C12D8 notes the number. Not done:
         * the original's test is of every polygon, and stops it at the
         * nearest; ours ends it at a hotspot only. */
        if ((k = scenemap_spot_crossed(s_map, p->was, p->at)) >= 0) {
            slv_log("projectile: kind %d strikes hotspot %d\n", p->kind, s_map->spot[k].id);
            script_set_variable(SCRIPT_VAR_SPOT_STRUCK, s_map->spot[k].id);
            p->used = 0;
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
                if (p->kind == PROJECTILE_ERUPTION) {
                    /* Its own damage is 0 (its row 54), its harm the
                     * area's (0x0043A65C takes a projectile too): ours
                     * by the only effect with that row. */
                    fxscript_start(FXSCRIPT_TABLE_2, EFFECT_ERUPTION, p->at, p->caster);
                } else {
                    combat_hit(p->caster, j);
                }
            }
            p->used = 0;
            break;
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
