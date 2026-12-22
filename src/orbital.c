/*
 * orbital.c - the area spells that circle their caster (orbital.h).
 */

#include <math.h>
#include <string.h>

#include "combat.h"
#include "fxwave.h"
#include "magic.h"
#include "object.h"
#include "orbital.h"
#include "psys.h"
#include "script.h"
#include "sfx.h"
#include "silver.h"

#define ORBITALS_MAX 8                  /* ours */
#define BALLS_MAX 3
#define ORBIT_TICKS 700                 /* +0x78 */
#define ORBIT_RADIUS 140.0f             /* +0xA8, and the rocks' particles' (0x00517A70) */
#define FULL_TURN 360
#define DEGREES_RADIAN 0.017453292f

#define ROCKS 3
#define ROCK_TURN 6                     /* degrees a tick (0x00517A70) */
#define ROCK_HITS 9                     /* +0x80: of the three together */
#define ROCK_REACH 60.0f                /* projectile 38's radius */
#define ROCK_ROW 24                     /* its damage row */
#define ROCK_REST 60                    /* ours: a foe is struck once a turn of the ring */
#define ROCK_PARTICLES 0x00517A70u
#define SOUND_ROCKS 0x9A
#define SOUND_ROCKS_END 0x97

#define BALLS 2
#define BALL_TURN 4                     /* +0xA4 */
#define BALL_UP 100.0f                  /* +0x98 */
#define BALL_HITS 20                    /* +0x80 */
#define BALL_FIRST 50                   /* +0x88: ticks to the first strike, */
#define BALL_EVERY 100                  /* +0x84: and between them */
#define BALL_FAR 700.0f                 /* 0x00516B49 */
#define BALL_AHEAD 28.125f              /* 0x00516AC0: 0x1400 of 0x10000: a foe that far from outward */
#define BALL_ROW 22                     /* projectile 42's damage row */
#define BALL_TICKS 20                   /* and its life */
#define BALL_WIDTH 8                    /* ours: the lightning's */
#define BALL_PARTICLES 0x0051AF74u
#define SOUND_LIGHTNING 0x8C

#define STATS_HEIGHT 0x30               /* a character's box, as projectile.c's */
#define STATS_WIDTH 0x34

static struct orbital {
    int used;
    enum orbital_kind kind;
    int caster;
    u32 caster_address;
    int left, count, angle;
    int hits[BALLS_MAX];                /* of each ball; the rocks' go together */
    int wait[BALLS_MAX];
    u32 look[BALLS_MAX];
    int rest[OBJECT_VIEW_MAX];          /* the ticks before a rock strikes it again */
} s_orbitals[ORBITALS_MAX];

static float stat(int index, u32 at)
{
    const u8 *p = script_memory(object_address(index) + OBJECT_STATS, 4);
    const u8 *s = p != NULL && rd_u32(p) != 0 ? script_memory(rd_u32(p) + at, 4) : NULL;

    return s != NULL ? (float)(s32)rd_u32(s) : 0;
}

static int foe_there(int caster, int index, struct object_view *v)
{
    return object_address(index) != 0 && !combat_dying(index)
        && combat_foes(object_address(caster), object_address(index)) && object_view(index, v);
}

static void ball_at(const struct orbital *o, int n, const struct object_view *v, float at[3])
{
    float a = (float)((o->angle + n * FULL_TURN / o->count) % FULL_TURN) * DEGREES_RADIAN;

    at[0] = v->position[0] + sinf(a) * ORBIT_RADIUS;
    at[1] = v->position[1] + (o->kind == ORBITAL_LIGHTNINGS ? BALL_UP : 0) + stat(o->caster, STATS_HEIGHT) / 2;
    at[2] = v->position[2] + cosf(a) * ORBIT_RADIUS;
}

static void end(struct orbital *o)
{
    int i;

    for (i = 0; i < o->count; i++) {
        psys_stop(o->look[i]);
    }
    if (o->kind == ORBITAL_ROCKS) {
        sfx_play(SOUND_ROCKS_END);
    }
    o->used = 0;
}

/* silver.exe 0x00516424 magic_earth_ring and 0x0051738C
 * magic_lightning_ring. */
int orbital_start(enum orbital_kind kind, int caster)
{
    struct object_view v;
    struct orbital *o = NULL;
    float at[3];
    int i;

    for (i = 0; i < ORBITALS_MAX && o == NULL; i++) {
        if (!s_orbitals[i].used) {
            o = &s_orbitals[i];
        }
    }
    if (o == NULL || orbital_about(caster) || !object_view(caster, &v)) {
        return 0;
    }
    memset(o, 0, sizeof(*o));
    o->used = 1;
    o->kind = kind;
    o->caster = caster;
    o->caster_address = object_address(caster);
    o->left = ORBIT_TICKS;
    o->count = kind == ORBITAL_ROCKS ? ROCKS : BALLS;
    for (i = 0; i < o->count; i++) {
        ball_at(o, i, &v, at);
        o->wait[i] = BALL_FIRST;
        o->look[i] = psys_start(kind == ORBITAL_ROCKS ? ROCK_PARTICLES : BALL_PARTICLES, at, NULL, 0, 0);
    }
    sfx_play(kind == ORBITAL_ROCKS ? SOUND_ROCKS : SOUND_LIGHTNING);
    return 1;
}

int orbital_about(int caster)
{
    int i;

    for (i = 0; i < ORBITALS_MAX; i++) {
        if (s_orbitals[i].used && s_orbitals[i].caster == caster) {
            return 1;
        }
    }
    return 0;
}

static void rock_strikes(struct orbital *o, const float at[3])
{
    struct object_view v;
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX && o->hits[0] < ROCK_HITS; i++) {
        float dx, dz, reach;

        if (o->rest[i] > 0 || !foe_there(o->caster, i, &v)) {
            continue;
        }
        dx = v.position[0] - at[0];
        dz = v.position[2] - at[2];
        reach = ROCK_REACH + stat(i, STATS_WIDTH);
        if (dx * dx + dz * dz > reach * reach || at[1] + ROCK_REACH < v.position[1]
            || at[1] - ROCK_REACH > v.position[1] + stat(i, STATS_HEIGHT)) {
            continue;
        }
        o->rest[i] = ROCK_REST;
        o->hits[0]++;
        slv_log("magic: a rock strikes %s\n", v.name);
        combat_shot_hit(o->caster, i, ROCK_ROW, 1, 0);
        if (object_kind(o->caster) == 'H') {
            magic_practise();
        }
    }
}

/* silver.exe 0x00516A0C: the first foe outward of the ball. Not done:
 * a wall between (0x004C082C). */
static void ball_strikes(struct orbital *o, int n, const struct object_view *caster, const float at[3])
{
    float out = atan2f(at[0] - caster->position[0], at[2] - caster->position[2]);
    struct object_view v;
    float to[3];
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        float dx, dz, turn;

        if (!foe_there(o->caster, i, &v)) {
            continue;
        }
        dx = v.position[0] - at[0];
        dz = v.position[2] - at[2];
        turn = fabsf(atan2f(dx, dz) - out) / DEGREES_RADIAN;
        if (turn > (float)FULL_TURN / 2) {
            turn = (float)FULL_TURN - turn;
        }
        if (turn >= BALL_AHEAD || dx * dx + dz * dz >= BALL_FAR * BALL_FAR) {
            continue;
        }
        memcpy(to, v.position, sizeof(to));
        to[1] += stat(i, STATS_HEIGHT) / 2;
        fxwave_lightning(at, to, BALL_WIDTH, BALL_TICKS, 0);
        slv_log("magic: a lightning ball strikes %s\n", v.name);
        o->wait[n] = BALL_EVERY;
        o->hits[n]++;
        combat_shot_hit(o->caster, i, BALL_ROW, 1, 0);
        if (object_kind(o->caster) == 'H') {
            magic_practise();
        }
        return;
    }
}

/* silver.exe 0x00516B88 */
void orbital_tick(void)
{
    struct object_view v;
    float at[3];
    int i, n, done;

    for (i = 0; i < ORBITALS_MAX; i++) {
        struct orbital *o = &s_orbitals[i];

        if (!o->used) {
            continue;
        }
        if (--o->left <= 0 || object_address(o->caster) != o->caster_address || combat_dying(o->caster)
            || !object_view(o->caster, &v)) {
            end(o);
            continue;
        }
        for (n = 0; n < OBJECT_VIEW_MAX; n++) {
            o->rest[n] -= o->rest[n] > 0;
        }
        o->angle = (o->angle + (o->kind == ORBITAL_ROCKS ? ROCK_TURN : BALL_TURN)) % FULL_TURN;
        done = 1;
        for (n = 0; n < o->count; n++) {
            ball_at(o, n, &v, at);
            psys_move(o->look[n], at);
            if (o->kind == ORBITAL_ROCKS) {
                rock_strikes(o, at);
                done = o->hits[0] >= ROCK_HITS;
            } else if (o->hits[n] < BALL_HITS) {
                done = 0;
                if (--o->wait[n] <= 0) {
                    ball_strikes(o, n, &v, at);
                }
            }
        }
        if (done) {
            end(o);
        }
    }
}

void orbital_leave_scene(void)
{
    memset(s_orbitals, 0, sizeof(s_orbitals));
}
