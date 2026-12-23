/*
 * fxscript.c - the scripted effects (fxscript.h).
 *
 * A script is a word (4, 8, 16, 32 ... by its table, not read by the
 * runner), then operations of three words {op, argument, tick} in the
 * order of their ticks, to a -1. 0x004390A4 runs those of each tick.
 * One that begins with operation 6 is a pattern instead: {6, pattern,
 * radius}, {count, ticks between, height}, then operations run at once,
 * `count` times, each at the pattern's next place (0x00438374,
 * 0x004392C4, 0x00439560).
 *
 * Done: all but the loop (18), whose one script nothing starts: only its
 * maker could end it, and ours gives no handle. 17, 24 and 26 do nothing
 * to be seen in the original either.
 */

#include <math.h>
#include <string.h>

#include "actors.h"
#include "blend.h"
#include "clock.h"
#include "combat.h"
#include "fxscript.h"
#include "object.h"
#include "projectile.h"
#include "psys.h"
#include "script.h"
#include "fxwave.h"
#include "glow.h"
#include "scroll.h"

#define NATIVE_START 246                /* 0x00437B60 */
#define NATIVE_CHARACTER_EFFECT 250     /* 0x004E74F0 */
#define NATIVE_ETHEREAL 241             /* 0x004E7BFC (charfx.c) */
#define NATIVE_SFX_PLAY 162             /* 0x00410E74 sfx_play */
#define NATIVE_SFX_FADE_OUT 159         /* 0x0041296C sfx_fade_out */
#define NATIVE_BRIGHTNESS 243           /* 0x0043A428, 16.16 */
#define BRIGHTNESS_ONE 65536
#define SHAKE_HUNDREDTHS 100.0f         /* 0x00579D78 */
#define SOUND_CHARACTER_EFFECT 0xE9     /* 0x004E7635 */
#define PART_80_EFFECT 0x134            /* the effect object it made */

#define EFFECTS_MAX 64                  /* ours: at once */
#define NEST_MAX 8                      /* ours: scripts in scripts */
#define OP_SIZE 12
#define OPS_MAX 256                     /* ours: a script without its end stops here */
#define SCRIPT_END (-1)
enum {
    OP_DOME = 0, OP_WAVE = 1, OP_PARTICLES = 2, OP_PROJECTILE = 3, OP_AREA = 4, OP_SOUND = 5, OP_PATTERN = 6,
    OP_BRIGHTNESS = 7, OP_SCRIPT = 8, OP_LIGHTNING_THIN = 9, OP_UP = 10, OP_SOLID = 11, OP_LIGHT = 12, OP_FADE = 13,
    OP_WAIT = 14, OP_GLOW = 15, OP_SHADOW = 16, OP_LOOP = 18, OP_LIGHTNING_THICK = 19, OP_HIT = 20,
    OP_SHAKE_KEEPS = 21, OP_SHAKE = 22, OP_HITS_CASTER = 23, OP_SOUND_FADES = 25
};
/* The patterns (0x00439560). */
enum {
    PATTERN_FALL = 0,                   /* round the point, from high above down to the floor */
    PATTERN_BALL = 1,                   /* from the point to one round it at random */
    PATTERN_ROUND = 2,                  /* from the point, round by equal turns */
    PATTERN_RINGS = 3,                  /* two rings on the floor */
    PATTERN_RING = 4,                   /* one ring, facing out */
    PATTERN_TO_RING = 5,                /* from the point to a ring */
    PATTERN_ENEMIES = 6,                /* each enemy in turn */
    PATTERN_FROM_ABOVE = 7,             /* from the height above the point down to it */
    PATTERN_ERUPT = 8                   /* up, leaning towards the first selected hero */
};
#define TURN 6.2831853f
#define DEGREE (TURN / 360.0f)
#define FALL_HEIGHT 1500.0f             /* 0x00579E34 */
#define FALL_TO 100.0f                  /* 0x00579E38: it aims this far under its start */
#define ROUND_REACH 10.0f               /* 0x00579E40 */
#define RING_UP 10.0f                   /* 0x00579E54, 0x00579E60 */
#define ERUPT_REACH 200.0f              /* 0x00579E6C */
#define ERUPT_ASIDE 20                  /* degrees (0x0043A22E) */

/* The damage table (variable 72, chars/damage.SCT), 12 words a row. */
#define VAR_DAMAGE 72                   /* 0x006919EC */
#define DAMAGE_ROW_SIZE 0x30
#define DAMAGE_LEVEL 0x00
#define DAMAGE_SHOT 0x04
#define DAMAGE_AREA 0x08
#define DAMAGE_MEASURE 0x0C             /* set: by the strength (+0x08), else statistics +0x14 */
#define DAMAGE_RADIUS_FIRST 0x14
#define DAMAGE_RADIUS_LAST 0x18
#define DAMAGE_TICKS 0x1C
#define DAMAGE_KINDS 0x28
#define DAMAGE_FLAGS 0x2C
#define DAMAGE_FLAG_4 0x04              /* no harm in an area, unless 0x80 (0x0048B198) */
#define DAMAGE_FLAG_80 0x80
#define STATS_LEVEL 0x04
#define STATS_STRENGTH 0x08
#define STATS_14 0x14                   /* not named: the measure of the magic's harm */
#define MEASURE_NONE 40                 /* of an effect no character made (0x00437F97) */
#define PART_70_SHOT_KIND 0x134         /* as projectile.c's */
#define PART_70_SHOT_TICK 0x13C
#define PART_70_AREA_HIT 0x158          /* the tick of the last effect whose area hit it */

/* The tables of operation 8, by its argument's high half (0x00438935). */
static const int NESTED_TABLE[] = { 56, 57, 58, 59, 60, 61, 64, 71 };

/* 0x0055FDC4: the particle systems of operation 2. */
static const u32 PARTICLES[] = {
    0x00464D34u, 0x00518418u, 0x005185FCu, 0x00518810u, 0x00518A18u, 0x005190ECu,
    0x005197D8u, 0x00519F84u, 0x0051A538u, 0x0051A2F4u, 0x0051A740u, 0x0051A934u,
    0x005199C4u, 0x0051AD7Cu, 0x0046EEA4u, 0x0046F34Cu, 0x0051B2F0u, 0x00460510u,
    0x00460BC8u, 0x0051B8E4u, 0x0051CC58u, 0x00460C3Cu, 0x0051B968u, 0x00464D34u,
    0x0046EED4u, 0x0046F380u, 0x0051B910u, 0x0046EC70u, 0x0047092Cu, 0x00470B34u,
    0x0051B93Cu
};

struct effect {
    int used;
    int fresh;                          /* made this tick: it has run its first already */
    u32 op;                             /* +0x74: the next operation */
    s32 tick, wait;                     /* +0xF0, +0xF4 */
    float origin[3];                    /* +0x90 */
    float at[3], to[3];                 /* +0x78, +0x84 */
    int caster;                         /* +0x64, its pool index or -1 */
    u32 caster_address;
    int target;                         /* +0x68: pattern 6's enemy, or whom it is on, or -1 */
    u32 target_address;
    int enemy;                          /* pattern 6: the next to look at */
    u32 side;                           /* +0x6C: OBJECT_FLAG_HERO or _ENEMY, or neither */
    s32 level, measure, strength;       /* +0xE4, +0x100, +0x104 */
    u32 started;                        /* +0xEC: its tick, the mark of its hits */
    int hits_caster;                    /* +0xF8 bit 0x10 */
    int shot_kind;                      /* +0x10C, or NO_SHOT */
    u32 shot_tick;                      /* +0x110 */
    int nested;                         /* ours: how deep */
    s32 pattern, radius, count, left, every, height, next;  /* +0xAC .. +0xBC, +0xCC */
    s32 sound;                          /* +0x108: the last it played */
    u32 area;                           /* +0xD4: the damage row, 0 none */
    s32 area_ticks;                     /* +0xD8 */
    float area_radius, area_grows;      /* +0xDC, +0xE0 */
};

#define NO_SHOT (-1)
static int s_on = -1;                   /* while an effect on a target starts: whom */
static int s_shot_kind = NO_SHOT;       /* while a shot's end starts its effect */
static struct effect s_effects[EFFECTS_MAX];
static u32 s_place;                     /* 3 floats in the script heap: a sound's place */

static u32 word(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

/* silver.exe 0x0043A65C: the characters of a side in the area, each hit
 * once by an effect. */
static void area_hit_side(const struct effect *e, u32 side)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 address = object_address(i), part;
        struct object_view v;
        float dx, dy, dz;
        u8 *mark;

        if (address == 0 || !(word(address + OBJECT_FLAGS) & side) || !object_view(i, &v) || combat_dying(i)
            || (i == e->caster && !e->hits_caster) || (part = word(address + OBJECT_PART_70)) == 0) {
            continue;
        }
        dx = v.position[0] - e->at[0];
        dy = v.position[1] - e->at[1];
        dz = v.position[2] - e->at[2];
        if (dx * dx + dy * dy + dz * dz > e->area_radius * e->area_radius
            || (mark = script_memory(part + PART_70_AREA_HIT, 4)) == NULL || rd_u32(mark) == e->started) {
            continue;
        }
        if (e->shot_kind != NO_SHOT && word(part + PART_70_SHOT_KIND) == (u32)e->shot_kind
            && word(part + PART_70_SHOT_TICK) == e->shot_tick) {
            continue;
        }
        wr_u32(mark, e->started);
        if ((word(e->area + DAMAGE_FLAGS) & (DAMAGE_FLAG_4 | DAMAGE_FLAG_80)) == DAMAGE_FLAG_4) {
            continue;
        }
        combat_area_hit(e->caster, i, (s32)word(e->area + DAMAGE_AREA), (s32)word(e->area + DAMAGE_LEVEL), e->level,
                        word(e->area + DAMAGE_MEASURE) != 0 ? e->strength : e->measure, word(e->area + DAMAGE_KINDS));
    }
}

/* silver.exe 0x0043A564: a tick of its area, which grows. */
static void area_tick(struct effect *e)
{
    if (e->area_ticks <= 0) {
        return;
    }
    e->area_radius += e->area_grows;
    if (e->side == OBJECT_FLAG_ENEMY) {
        area_hit_side(e, OBJECT_FLAG_HERO);
    }
    if (e->side != 0) {
        area_hit_side(e, OBJECT_FLAG_ENEMY);
    }
    e->area_ticks--;
}

/* silver.exe 0x0043A49C: the area of a row begins. */
static void area_start(struct effect *e, s32 row)
{
    float first, last;

    e->area = row >= 0 ? word((u32)script_variable(VAR_DAMAGE) + 4u * (u32)row) : 0;
    if (e->area == 0 || script_memory(e->area, DAMAGE_ROW_SIZE) == NULL) {
        slv_log("fxscript: no damage %d\n", (int)row);
        e->area_ticks = 0;
        return;
    }
    first = (float)(s32)word(e->area + DAMAGE_RADIUS_FIRST);
    last = (float)(s32)word(e->area + DAMAGE_RADIUS_LAST);
    e->area_ticks = SLV_MAX((s32)word(e->area + DAMAGE_TICKS), 1);
    e->area_radius = first;
    e->area_grows = e->area_ticks > 1 ? (last - first) / (float)e->area_ticks : 0;
    area_tick(e);
}

static s32 sound_at(s32 number, s32 race, const float at[3])
{
    u8 *p;
    int i;

    if (s_place == 0) {
        s_place = script_heap_new(12);
    }
    if ((p = script_memory(s_place, 12)) == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        wr_f32(p + 4 * i, at[i]);
    }
    return script_call(NATIVE_SFX_PLAY, number, 0, race, (s32)s_place);
}

static int start(u32 script, const float at[3], int caster, int nested);

/* silver.exe 0x00438538: one operation. */
static void run_op(struct effect *e, s32 op, s32 argument)
{
    s32 low = argument & 0xFFFF, high = argument >> 16;

    switch (op) {
    case OP_PROJECTILE:
        if (e->caster >= 0) {
            projectile_fire(argument, e->caster, e->at, e->target, e->to);
        }
        break;
    case OP_WAVE:
        fxwave_start(argument, e->at);
        break;
    case OP_PARTICLES:
        if (argument >= 0 && argument < (s32)(sizeof(PARTICLES) / sizeof(PARTICLES[0]))) {
            psys_start(PARTICLES[argument], e->at, NULL, 0, 0);
        }
        break;
    case OP_LIGHTNING_THIN:
    case OP_LIGHTNING_THICK:
        fxwave_lightning(e->at, e->to, low, high, op == OP_LIGHTNING_THIN);
        break;
    case OP_AREA:
        area_start(e, argument);
        break;
    case OP_SOUND:
        e->sound = sound_at(low, high, e->at);
        break;
    case OP_SOUND_FADES:
        if (e->sound != 0) {
            script_call(NATIVE_SFX_FADE_OUT, e->sound, argument, 0, 0);
        }
        break;
    case OP_BRIGHTNESS:                 /* 0x0043A458: 1 the palette as it is */
        script_call(NATIVE_BRIGHTNESS, argument * BRIGHTNESS_ONE, 0, 0, 0);
        break;
    case OP_DOME:
        fxwave_dome(argument, e->at);
        break;
    case OP_GLOW:
        if (e->caster >= 0) {
            glow_start(e->caster, low, high);
        }
        break;
    case OP_SHADOW:
        actors_set_shadow(e->caster, argument);
        break;
    case OP_SHAKE_KEEPS:
        scroll_shake_keeps((float)argument / SHAKE_HUNDREDTHS);
        break;
    case OP_SHAKE:
        scroll_shake((float)argument);
        break;
    case OP_SCRIPT:
        if (high >= 0 && high < (s32)(sizeof(NESTED_TABLE) / sizeof(NESTED_TABLE[0]))) {
            start(word((u32)script_variable(NESTED_TABLE[high]) + 4u * (u32)low), e->at, e->caster, e->nested + 1);
        }
        break;
    case OP_HIT: {
        u32 row = word((u32)script_variable(VAR_DAMAGE) + 4u * (u32)argument);

        if (e->target >= 0 && object_address(e->target) == e->target_address && row != 0) {
            combat_area_hit(e->caster, e->target, (s32)word(row + DAMAGE_SHOT), (s32)word(row + DAMAGE_LEVEL), e->level,
                            e->measure, word(row + DAMAGE_KINDS));
        }
        break;
    }
    case OP_UP:
        e->at[1] += (float)argument;
        break;
    case OP_WAIT:
        e->wait = clock_random_range(low, high + 1);
        break;
    case OP_HITS_CASTER:
        e->hits_caster = 1;
        break;
    case OP_SOLID:                      /* the caster and what it holds */
        actors_set_fade(e->caster, -1);
        actors_set_shadow(e->caster, 0);
        break;
    case OP_LIGHT:
    case OP_FADE:                       /* 0 the most to be seen .. 7 */
        if (argument >= 0 && argument < BLEND_LIGHTS) {
            if (op == OP_FADE) {
                actors_set_shadow(e->caster, argument);     /* 0x00438EC3 */
            }
            actors_set_fade(e->caster, op == OP_FADE ? BLEND_MIXES + argument : argument);
        }
        break;
    default:
        break;
    }
}

/* A point `radius` round the origin, `turn` radians on (the original's
 * tables: the sine on x). */
static void round_origin(const struct effect *e, float radius, float turn, float out[3])
{
    out[0] = e->origin[0] + radius * sinf(turn);
    out[1] = e->origin[1];
    out[2] = e->origin[2] + radius * cosf(turn);
}

/* silver.exe 0x00439560: the pattern's place `i` of `count`; 0 when it
 * has none. Not done: the test that a place is on the walk map
 * (0x004C082C), and for pattern 0 the scene's ceiling. */
static int pattern_place(struct effect *e, int i)
{
    float turn = TURN * (float)i / (float)e->count, a, b;
    int inner = e->count / 3, outer = e->count * 2 / 3;
    struct object_view v;
    float radius = (float)e->radius;

    switch (e->pattern) {
    case PATTERN_FALL:
    case PATTERN_RINGS:
        /* A third of them on a ring at a third of the radius, the rest
         * on one at two thirds. */
        if (inner >= i) {
            turn = inner > 0 ? TURN * (float)i / (float)inner : 0;
            round_origin(e, (float)(e->radius / 3), turn, e->at);
        } else {
            turn = outer > 0 ? TURN * (float)i / (float)outer : 0;
            round_origin(e, (float)(2 * (e->radius / 3)), turn, e->at);
        }
        memcpy(e->to, e->at, sizeof(e->to));
        if (e->pattern == PATTERN_FALL) {
            e->at[1] += FALL_HEIGHT;
            e->to[1] = e->at[1] - FALL_TO;
        } else {
            e->at[1] += RING_UP;
            e->to[1] = e->at[1] + RING_UP;
        }
        return 1;
    case PATTERN_BALL:
        a = (float)clock_random_range(0, 360) * DEGREE;
        b = (float)clock_random_range(0, 360) * DEGREE;
        memcpy(e->at, e->origin, sizeof(e->at));
        e->to[0] = e->origin[0] + radius * sinf(a) * sinf(b);
        e->to[1] = e->origin[1] + radius * cosf(a);
        e->to[2] = e->origin[2] + radius * sinf(a) * cosf(b);
        return 1;
    case PATTERN_ROUND:
        /* Not read: the bounds of its rise (0x004399D6); ours level. */
        round_origin(e, ROUND_REACH, turn, e->to);
        return 1;
    case PATTERN_RING:
        round_origin(e, radius, turn, e->at);
        e->at[1] += RING_UP;
        memcpy(e->to, e->at, sizeof(e->to));
        e->to[1] += RING_UP;
        return 1;
    case PATTERN_TO_RING:
        round_origin(e, radius, turn, e->to);
        return 1;
    case PATTERN_ENEMIES:
        for (; e->enemy < OBJECT_VIEW_MAX; e->enemy++) {
            float d[3], len;
            int k;

            if (object_address(e->enemy) == 0 || !(word(object_address(e->enemy) + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)
                || combat_dying(e->enemy) || !object_view(e->enemy, &v)) {
                continue;
            }
            for (k = 0; k < 3; k++) {
                d[k] = v.position[k] - e->at[k];
            }
            len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (k = 0; k < 3; k++) {
                e->to[k] = v.position[k];
                e->at[k] = e->origin[k] + (len > 0 ? radius * d[k] / len : 0);
            }
            e->target_address = object_address(e->enemy);
            e->target = e->enemy++;
            return 1;
        }
        return 0;
    case PATTERN_FROM_ABOVE:
        memcpy(e->to, e->origin, sizeof(e->to));
        memcpy(e->at, e->origin, sizeof(e->at));
        e->at[1] += (float)e->height;
        return 1;
    case PATTERN_ERUPT:
        if (object_first_selected() < 0 || !object_view(object_first_selected(), &v)) {
            return 0;
        }
        a = atan2f(v.position[0] - e->origin[0], v.position[2] - e->origin[2]);
        a += (float)clock_random_range(-ERUPT_ASIDE, ERUPT_ASIDE + 1) * DEGREE;
        b = (float)clock_random_range(e->radius, e->height + 1) * DEGREE;
        memcpy(e->at, e->origin, sizeof(e->at));
        e->to[0] = e->origin[0] + ERUPT_REACH * cosf(b) * sinf(a);
        e->to[1] = e->origin[1] + ERUPT_REACH * sinf(b);
        e->to[2] = e->origin[2] + ERUPT_REACH * cosf(b) * cosf(a);
        return 1;
    default:
        return 0;
    }
}

/* silver.exe 0x004392C4: a tick of a pattern. Ours takes the places in
 * turn, where the original takes them at random but for a flag. */
static void pattern_tick(struct effect *e)
{
    u32 op;
    int i;

    if (e->left <= 0) {
        return;
    }
    if (e->next > 0) {
        e->next--;
        return;
    }
    if (pattern_place(e, (int)(e->count - e->left))) {
        for (op = e->op, i = 0; i < OPS_MAX && (s32)word(op) != SCRIPT_END; op += OP_SIZE, i++) {
            run_op(e, (s32)word(op), (s32)word(op + 4));
        }
    }
    e->next = e->every;
    e->left--;
}

/* silver.exe 0x004390A4: a tick of a script. */
static void script_tick(struct effect *e)
{
    int i;

    if (e->wait > 0) {
        e->wait--;
        return;
    }
    for (i = 0; i < OPS_MAX && (s32)word(e->op) != SCRIPT_END && (s32)word(e->op + 8) == e->tick; i++) {
        run_op(e, (s32)word(e->op), (s32)word(e->op + 4));
        e->op += OP_SIZE;
    }
    e->tick++;
}

static void effect_tick(struct effect *e)
{
    if (e->caster >= 0 && object_address(e->caster) != e->caster_address) {
        e->caster = -1;                 /* ours: its maker is gone */
    }
    if (e->count > 0) {
        pattern_tick(e);
    } else {
        script_tick(e);
    }
}

static int start(u32 script, const float at[3], int caster, int nested)
{
    struct effect *e;
    struct object_view v;
    u32 op, flags, stats;
    int i;

    if (script == 0 || nested > NEST_MAX || script_memory(script, 4 + OP_SIZE) == NULL) {
        return 0;
    }
    for (op = script + 4, i = 0; i < OPS_MAX && (s32)word(op) != SCRIPT_END; op += OP_SIZE, i++) {
        if (word(op) == OP_LOOP) {
            slv_log("fxscript: a loop is not done\n");
            return 0;
        }
    }
    for (i = 0; i < EFFECTS_MAX && s_effects[i].used; i++) {
    }
    if (i == EFFECTS_MAX) {
        slv_log("fxscript: no room\n");
        return 0;
    }
    e = &s_effects[i];
    memset(e, 0, sizeof(*e));
    if (at != NULL) {
        memcpy(e->origin, at, sizeof(e->origin));
    } else if (caster >= 0 && object_view(caster, &v)) {
        memcpy(e->origin, v.position, sizeof(e->origin));   /* ours: the scripts place these themselves */
    }
    memcpy(e->at, e->origin, sizeof(e->at));
    memcpy(e->to, e->origin, sizeof(e->to));
    e->used = 1;
    e->fresh = 1;
    e->op = script + 4;
    e->started = g_tick_count;
    e->target = s_on;
    e->target_address = s_on >= 0 ? object_address(s_on) : 0;
    e->nested = nested;
    e->shot_kind = s_shot_kind;
    e->shot_tick = (u32)script_variable(SCRIPT_VAR_TICKS);
    e->caster = caster;
    if (caster >= 0) {
        e->caster_address = object_address(caster);
        flags = word(e->caster_address + OBJECT_FLAGS);
        stats = word(e->caster_address + OBJECT_STATS);
        e->side = flags & OBJECT_FLAG_ENEMY ? OBJECT_FLAG_ENEMY
                  : flags & (OBJECT_FLAG_HERO | OBJECT_FLAG_NPC) ? OBJECT_FLAG_HERO : 0;
        e->level = (s32)word(stats + STATS_LEVEL);
        e->measure = (s32)word(stats + STATS_14);
        e->strength = (s32)word(stats + STATS_STRENGTH);
    } else {
        e->side = OBJECT_FLAG_HERO;
        e->level = 1;
        e->measure = MEASURE_NONE;
    }
    if (word(e->op) == OP_PATTERN) {
        e->pattern = (s32)word(e->op + 4);
        e->radius = (s32)word(e->op + 8);
        e->count = e->left = (s32)word(e->op + 12);
        e->every = (s32)word(e->op + 16);
        e->height = (s32)word(e->op + 20);
        e->op += 2 * OP_SIZE;
        if (e->count <= 0) {
            e->used = 0;
            return 0;
        }
    }
    effect_tick(e);
    return 1;
}

int fxscript_start(int table, int index, const float at[3], int caster)
{
    u32 scripts = (u32)script_variable(table);

    return scripts != 0 && index >= 0 && start(word(scripts + 4u * (u32)index), at, caster, 0);
}

int fxscript_start_on(int table, int index, const float at[3], int caster, int target)
{
    int started;

    s_on = target;
    started = fxscript_start(table, index, at, caster);
    s_on = -1;
    return started;
}

int fxscript_start_shot(int table, int index, const float at[3], int caster, int kind)
{
    int started;

    s_shot_kind = kind;
    started = fxscript_start(table, index, at, caster);
    s_shot_kind = NO_SHOT;
    return started;
}

void fxscript_tick(void)
{
    int i;

    for (i = 0; i < EFFECTS_MAX; i++) {
        struct effect *e = &s_effects[i];

        if (!e->used) {
            continue;
        }
        if (e->fresh) {
            e->fresh = 0;
            continue;
        }
        area_tick(e);
        effect_tick(e);
        if (e->area_ticks <= 0 && (e->count > 0 ? e->left <= 0 : (s32)word(e->op) == SCRIPT_END)) {
            e->used = 0;
        }
    }
}

void fxscript_leave_scene(void)
{
    memset(s_effects, 0, sizeof(s_effects));
    actors_leave_scene();
}

/* silver.exe 0x00437B60 fxscript_start: f246(table, index, &point,
 * character). The original answers the effect object; ours 0. */
static s32 native_start(s32 table, s32 index, s32 point, s32 character)
{
    const u8 *entry = table != 0 && index >= 0 ? script_memory((u32)table + 4u * (u32)index, 4) : NULL;
    const u8 *object = character != 0 ? script_memory((u32)character, OBJECT_SIZE) : NULL;
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    float at[3];
    int i;

    if (character != 0 && (object == NULL || rd_u32(object) != OBJECT_MAGIC)) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_START);
        return 0;
    }
    if (entry == NULL) {
        slv_log("f%d: no effect %d\n", NATIVE_START, (int)index);
        return 0;
    }
    for (i = 0; p != NULL && i < 3; i++) {
        at[i] = (float)rd_s32(p + 4 * i);
    }
    start(rd_u32(entry), p != NULL ? at : NULL, character != 0 ? object_index((u32)character) : -1, 0);
    return 0;
}

/* silver.exe 0x004E74F0 (charfx.c): f250(character), the effect
 * 0x00592AD8's +0x20 names on the character (fxscript_new, its handle
 * kept at part +0x80's +0x134: ours 0) and sound 0xE9 at its place. */
static s32 native_character_effect(s32 character, s32 b, s32 c, s32 d)
{
    const u8 *o = character != 0 ? script_memory((u32)character, OBJECT_SIZE) : NULL;
    u8 *part80;

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_CHARACTER_EFFECT);
        return 0;
    }
    if ((part80 = script_memory(rd_u32(o + OBJECT_PART_80) + PART_80_EFFECT, 4)) != NULL) {
        wr_u32(part80, 0);
    }
    fxscript_start(FXSCRIPT_TABLE_6, FXSCRIPT_VANISH, NULL, object_index((u32)character));
    script_call(NATIVE_SFX_PLAY, SOUND_CHARACTER_EFFECT, 0, 0, (s32)(rd_u32(o + OBJECT_MODEL) + MODEL_POSITION));
    return 0;
}

/* silver.exe 0x004E7BFC charfx_ethereal_step: f241(character, step), the
 * tables 0x005D7D90 on: 8 up mix it with what is behind, below 8 they
 * add its light. */
static s32 native_ethereal(s32 character, s32 step, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (character != 0 && step >= 0 && step < 2 * BLEND_LIGHTS) {
        actors_set_fade(object_index((u32)character), step < BLEND_LIGHTS ? step : BLEND_MIXES + step - BLEND_LIGHTS);
    }
    return 0;
}

void fxscript_init_natives(void)
{
    script_set_native(NATIVE_ETHEREAL, native_ethereal);
    script_set_native(NATIVE_START, native_start);
    script_set_native(NATIVE_CHARACTER_EFFECT, native_character_effect);
}

void fxscript_free(void)
{
    fxscript_leave_scene();
    s_place = 0;
    script_set_native(NATIVE_START, NULL);
    script_set_native(NATIVE_ETHEREAL, NULL);
    script_set_native(NATIVE_CHARACTER_EFFECT, NULL);
}
