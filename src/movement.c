/*
 * movement.c - characters walking across their scene (movement.h).
 */

#include <math.h>
#include <string.h>

#include "charanim.h"
#include "clock.h"
#include "findpath.h"
#include "movement.h"
#include "combat.h"
#include "player.h"
#include "object.h"
#include "script.h"

#define NATIVE_WALK_TO 24           /* 0x0042E5BC */
#define NATIVE_ARRIVED 37           /* 0x0042FFCC */
#define NATIVE_FACE 54              /* 0x0042EDCC */
#define NATIVE_FACE_AT 53           /* 0x0042F0B8 */
#define NATIVE_TURN_TO_POINT_2 231  /* 0x004354E4 (dialog.c) */
#define NATIVE_RUN 32      /* 0x004307B0 */
#define NATIVE_WALK 34      /* 0x004308E0 */
#define NATIVE_FLY_CLEAR 197        /* 0x00487F08 */
#define NATIVE_FLY_TO 198           /* 0x00488080 */
#define NATIVE_WALK_TO_CHARACTER 25 /* 0x0042E350 */
#define NATIVE_WALK_TO_POINT 26     /* 0x0042E720 */
#define NATIVE_STOP 93              /* 0x0048953C (findpath.c) */
#define NATIVE_FACE_CHARACTER 23    /* 0x0042F26C */
#define NATIVE_FACE_EACH_OTHER 227  /* 0x0042F750 */
#define NATIVE_WALK_OUT 43          /* 0x00432540 */
#define MOVE_WALKS_OUT 0xF0         /* movement +0xF0: set as it walks out by a door */
#define NATIVE_GROUP_NEW 98         /* 0x00485C38 (findpath.c) */
#define NATIVE_GROUP_ADD 4          /* 0x00485DF4 */
#define NATIVE_GROUP_WALK 99        /* 0x00485F98 */
#define NATIVE_GROUP_WALK_OUT 46    /* 0x004323D8 (dialog.c) */
#define NATIVE_GROUP_ARRIVED 45     /* 0x00485D28 */
#define NATIVE_GROUP_FREE 69        /* 0x00485C84 */
#define NATIVE_TURN_TO_POINT 29     /* 0x0049117C (ai.c) */
#define NATIVE_FACE_NOW 33          /* 0x0043129C (dialog.c) */
#define NATIVE_GO_THROUGH_DOOR 44   /* 0x0042EAF0 (dialog.c) */
#define NATIVE_TURN_TO_CHARACTER 28 /* 0x00490F10 (ai.c) */
#define NATIVE_AIM_AT 30            /* 0x00491338 (ai.c) */
#define NATIVE_DROP_DOWN 41         /* 0x004E1770 (char.c) */
#define NATIVE_PATH_MODE 271        /* 0x00488E64 (findpath.c) */
#define NATIVE_WALK_NEAR 35         /* 0x00434D24 (dialog.c) */
#define NEAR_SPREAD 2.0f            /* 0x0057E7A0 */
#define NEAR_PROBE_ABOVE 250.0f     /* 0x0057E7A4 */
#define NEAR_TURN_STEP 30.0         /* 0x00486FDF: 0x1E00 of 0x16800, in degrees */
#define NEAR_TURNS 12
#define MOVE_PATH 0x40              /* movement +0x40: its path record */
#define PATH_MODE 0x08              /* the path record's +0x08, engine function 271's */
#define FLAGS_18_DROPPED 0x08800000u /* +0x1A |= 0x880 (0x004E18B4) */
#define FLAGS_1C_DROPPED 0x08000000u /* +0x1F |= 8 (0x004E18BD) */
#define DROP_GAP 1.0f               /* ours: a floor lower than this is another one */
#define DROP_STEP 16.0f             /* ours: how far forward each try looks for floor */
#define DROP_REACH 1024.0f          /* ours: no further */
#define DROP_WAYS 8                 /* ours: the ways it looks */
#define DOOR_LETTERS 8              /* 0x0042EC0C: a door is 0 .. 7 */

/* What the flight reads of the object (silver.exe 0x004883DC). */
#define ID_CHARACTER_SHIFT 16
#define ID_B4 0xB4                  /* the character steering harder (templates' 180th) */
#define MODEL_SPEED_SCALE 0x5C      /* 1.0 at first */
#define STATS_34 0x34               /* o3.0x34: five times it is the landing's reach */
#define STATS_34_REACH 5
#define MOVE_FLY_SPEED 0xF4         /* o5.0xF4: units a step (gulls 8) */
#define MOVE_FLY_FACING 0xFC        /* 0: along the way, 1, 2: along the flight */
#define MOVE_FLY_FACING_STRAIGHT 2  /* and the last point flown straight */
#define AI_MOVING 0x1C              /* set while it walks or flies */
#define MOVE_RUNS 0xA0              /* set: a walk is a run, state 2's routine
                                     * (0x004D32FC), else state 1's */

/* The flight's numbers (0x004883DC). */
#define FLY_STEP 0.5f               /* 0x005636C4 */
#define FLY_SPEED_NONE 8.0f         /* a speed of 0 */
#define FLY_REACH 12.0f             /* 0x0057E7E8: a point is passed this many steps away */
#define FLY_LATE 60.0f              /* a point this old ... */
#define FLY_LATE_REACH 1.5f         /* 0x0057E7F0: ... reaches this much further */
#define FLY_LAND_EARLY 1.5f         /* 0x0057E800 */
#define FLY_LAND_FAR 4.0f           /* 0x0057E808 */
#define FLY_LAND_TIME 10.0f         /* 0x0057E7FC */
#define FLY_STALE 120.0f            /* a point this old: the flight points at it */
#define FLY_TURN 0.45f              /* 0x0057E810: of the way added a step */
#define FLY_TURN_B4 0.65f           /* 0x0057E818 */
#define FLY_POINTS_MAX 32
#define WALK_ANIM "WALK"            /* gen_anim.sct slot 2, "Walk" */
#define RUN_ANIM "RUN"              /* gen_anim.sct's "Run" */
#define ROOT_BONES_MAX 64
#define DEGREES_A_RADIAN 57.29577951308232f
#define FULL_TURN 360.0f

struct mover {
    int walking;
    struct findpath path;
    int next;                       /* the path point it goes to */
    float step;                     /* units a tick */
    int had;                        /* the animation it had, to take back */
    int steering;                   /* walked by movement_steer */
    int steer_runs;                 /* and running */
};

/* A flight (the movement part's +0x40 +0x68 queue): points flown to in
 * turn, each with its age in steps. */
struct flier {
    int count;
    float point[FLY_POINTS_MAX][3];
    float age;                      /* the first point's */
    float velocity[3];              /* the movement part's +0x58 */
};

/* A group walked as one (findpath.c's character lists, 0x00448DA8
 * nodes; ours a table, the handle its place + 1). */
#define GROUPS_MAX 16               /* ours */
#define GROUP_MEMBERS_MAX 16        /* ours */
#define GROUP_RING_GAP 2.0f         /* 0x0057E700: the ring's radius, both reaches times this */
#define GROUP_FULL_TURN 92160       /* 0x0057E710, 0x16800: the sine table's full turn */
#define GROUP_TWO_PI 6.283185307179586

struct group {
    int count;
    int member[GROUP_MEMBERS_MAX];
};

static struct group s_groups[GROUPS_MAX];
static int s_group_count;

static const struct scenemap *s_map;
static struct mover s_movers[OBJECT_VIEW_MAX];
static struct flier s_fliers[OBJECT_VIEW_MAX];

static void root_forget_all(void);

void movement_set_scene_map(const struct scenemap *map)
{
    s_map = map;
    memset(s_movers, 0, sizeof(s_movers));
    memset(s_fliers, 0, sizeof(s_fliers));
    root_forget_all();
    memset(s_groups, 0, sizeof(s_groups));
    s_group_count = 0;
}

/* The heading of a direction on the floor, degrees (render3d_place:
 * +z forward at 0, +x at 90). */
static float heading(float dx, float dz)
{
    float a = atan2f(dx, dz) * DEGREES_A_RADIAN;

    return a < 0 ? a + FULL_TURN : a;
}

/* How far an animation's root goes forward each tick, on average. */
static float root_step(const struct anim *a)
{
    struct anim_bone bones[ROOT_BONES_MAX];

    if (a == NULL || a->frames < 2) {
        return 0;
    }
    anim_pose(a, (float)(a->frames - 1), bones, ROOT_BONES_MAX);
    return bones[0].position[2] / (float)(a->frames - 1) * CLOCK_STEP;
}

static u32 word_at(u32 address);

int movement_runs(int object)
{
    u32 move = word_at(object_address(object) + OBJECT_PART_7C);

    return move != 0 && word_at(move + MOVE_RUNS) != 0;
}

void movement_set_run(int object, int on)
{
    u32 move = word_at(object_address(object) + OBJECT_PART_7C);
    u8 *p = move != 0 ? script_memory(move + MOVE_RUNS, 4) : NULL;

    if (p != NULL) {
        wr_u32(p, on ? 1u : 0u);
    }
}

int movement_walk_to(int object, const float target[3])
{
    struct object_view v;
    struct mover *m;
    int walk;

    if (object < 0 || object >= OBJECT_VIEW_MAX || s_map == NULL || !object_view(object, &v)
        || combat_dying(object)) {     /* ours: its death plays to the end */
        return 0;
    }
    m = &s_movers[object];
    if (findpath_find(s_map, v.position, target, &m->path) && m->path.count < 2) {
        m->walking = 0;             /* there already */
        return 1;
    }
    if (!findpath_find(s_map, v.position, target, &m->path)) {
        slv_log("findpath: no way for %s to %.0f %.0f %.0f\n", v.name, target[0], target[1], target[2]);
        m->walking = 0;
        return 0;
    }
    walk = charanim_load(movement_runs(object) ? RUN_ANIM : WALK_ANIM);
    if (!m->walking) {
        m->had = charanim_handle(object);
    }
    m->walking = 1;
    m->steering = 0;
    m->next = 1;
    m->step = root_step(charanim_get(walk));
    charanim_play(object, walk, 0);
    return 1;
}

int movement_can_reach(int from, int to)
{
    static struct findpath path;        /* ours: not on the stack, it is large */
    struct object_view a, b;

    return s_map != NULL && object_view(from, &a) && object_view(to, &b)
        && findpath_find(s_map, a.position, b.position, &path);
}

int movement_walking(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX && s_movers[object].walking;
}

int movement_holds_root(int object)
{
    return movement_walking(object) || (object >= 0 && object < OBJECT_VIEW_MAX && s_movers[object].steering);
}

int movement_draws_held(int object)
{
    int kind = object_kind(object);

    return movement_holds_root(object) || kind == 'H' || kind == 'N' || kind == 'F';
}

void movement_face(int object, const float point[3])
{
    struct object_view v;

    if (object_view(object, &v) && (point[0] != v.position[0] || point[2] != v.position[2])) {
        object_place(object, v.position, heading(point[0] - v.position[0], point[2] - v.position[2]));
    }
}

static void arrive(int object, struct mover *m)
{
    m->walking = 0;
    if (m->had != 0) {
        charanim_play(object, m->had, 0);
    } else {
        charanim_forget(object);
    }
}


static u32 word_at(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static float length(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/* 0x0047605C: to length 1 (a zero vector stays). */
static void normalise(float v[3])
{
    float l = length(v);

    if (l > 0) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
}

static void set_moving(u32 address, u32 moving)
{
    u32 ai = word_at(address + OBJECT_PART_D8);

    if (ai != 0) {
        wr_u32(script_memory(ai + AI_MOVING, 4), moving);
    }
}

/* The first point is passed: the next one starts young. */
static void fly_pop(struct flier *f)
{
    f->count--;
    memmove(f->point[0], f->point[1], sizeof(f->point[0]) * (size_t)f->count);
    f->age = 0;
}

/* silver.exe 0x004883DC: a step of a flight toward its first point.
 * Not done: turning by at most a step's turn (the model's own angle,
 * 0x004DBCC8), facing the AI's target (+0x9E4) and the pitch. */
static void fly_tick(int object, struct flier *f)
{
    u32 address = object_address(object);
    u32 move = word_at(address + OBJECT_PART_7C);
    u32 model = word_at(address + OBJECT_MODEL);
    int b4 = (word_at(address + OBJECT_ID) >> ID_CHARACTER_SHIFT) == ID_B4;
    struct object_view v;
    float speed, reach, land, d, to[3], way[3];
    int last = f->count == 1, landed = 0;

    if (!object_view(object, &v) || move == 0 || model == 0) {
        f->count = 0;
        return;
    }
    speed = (float)(s32)word_at(move + MOVE_FLY_SPEED) * FLY_STEP
          * rd_f32(script_memory(model + MODEL_SPEED_SCALE, 4));
    if (speed == 0) {
        speed = FLY_SPEED_NONE;
    }
    reach = speed * FLY_REACH;
    if (f->age > FLY_LATE) {
        reach *= FLY_LATE_REACH;
    }
    memcpy(to, f->point[0], sizeof(to));
    way[0] = to[0] - v.position[0];
    way[1] = to[1] - v.position[1];
    way[2] = to[2] - v.position[2];
    d = length(way);
    if (last) {
        float near = (float)((s32)word_at(word_at(address + OBJECT_STATS) + STATS_34) * STATS_34_REACH);

        if (near > d && !b4) {
            float early = (float)(s32)(near / speed + FLY_LAND_TIME);

            land = early < f->age ? speed * f->age : speed * FLY_LAND_EARLY;
        } else {
            land = speed * FLY_LAND_FAR;
        }
        if (d < land) {
            landed = 1;
            f->count = 0;
            set_moving(address, 0);
        } else {
            f->age += FLY_STEP;
        }
    } else if (d < reach) {
        fly_pop(f);
    } else {
        f->age += FLY_STEP;
    }
    if (landed) {
        return;
    }
    normalise(way);
    if (f->age > FLY_STALE) {
        float l = length(f->velocity);

        f->velocity[0] = way[0] * l;
        f->velocity[1] = way[1] * l;
        f->velocity[2] = way[2] * l;
    }
    way[0] *= b4 ? FLY_TURN_B4 : FLY_TURN;
    way[1] *= b4 ? FLY_TURN_B4 : FLY_TURN;
    way[2] *= b4 ? FLY_TURN_B4 : FLY_TURN;
    if (word_at(move + MOVE_FLY_FACING) == MOVE_FLY_FACING_STRAIGHT && f->count == 1) {
        memcpy(f->velocity, way, sizeof(way));
        normalise(f->velocity);
        f->velocity[0] *= speed;
        f->velocity[1] *= speed;
        f->velocity[2] *= speed;
    } else {
        f->velocity[0] += way[0];
        f->velocity[1] += way[1];
        f->velocity[2] += way[2];
        if (length(f->velocity) > speed) {
            normalise(f->velocity);
            f->velocity[0] *= speed;
            f->velocity[1] *= speed;
            f->velocity[2] *= speed;
        }
    }
    v.position[0] += f->velocity[0];
    v.position[1] += f->velocity[1];
    v.position[2] += f->velocity[2];
    if (word_at(move + MOVE_FLY_FACING) == 0) {
        object_place(object, v.position, heading(way[0], way[2]));
    } else {
        object_place(object, v.position, heading(f->velocity[0], f->velocity[2]));
    }
}

int movement_flying(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX && s_fliers[object].count > 0;
}

void movement_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct mover *m = &s_movers[i];
        struct object_view v;
        float left, angle;

        if (s_fliers[i].count > 0) {
            fly_tick(i, &s_fliers[i]);
        }
        if (!m->walking) {
            continue;
        }
        if (!object_view(i, &v)) {
            m->walking = 0;
            continue;
        }
        left = m->step * charanim_rate(i);
        angle = v.angle;
        while (left > 0 && m->next < m->path.count) {
            const float *to = m->path.point[m->next];
            float dx = to[0] - v.position[0], dy = to[1] - v.position[1], dz = to[2] - v.position[2];
            float d = sqrtf(dx * dx + dz * dz);

            if (d > 0) {
                angle = heading(dx, dz);
            }
            if (d <= left) {
                memcpy(v.position, to, sizeof(v.position));
                m->next++;
                left -= d;
            } else {
                v.position[0] += dx * left / d;
                v.position[1] += dy * left / d;
                v.position[2] += dz * left / d;
                left = 0;
            }
        }
        object_place(i, v.position, angle);
        if (m->next >= m->path.count) {
            arrive(i, m);
        }
    }
}

/* Ours: how far up or down a steered step may go: more than a stair
 * (the stairs are zones of their own, 50 apart in Davinner), less than
 * a floor's edge over another (its gallery over the room, 675). */
#define STEP_CLIMB 128.0f

/* Where a step from `from` by dx dz lands on the floor; 0 when off it
 * or onto a floor above or below it. */
static int step_to(const float from[3], float dx, float dz, float out[3])
{
    int zone = scenemap_zone_near(s_map, from[0] + dx, from[1], from[2] + dz);
    float climb;

    if (zone < 0) {
        return 0;
    }
    out[0] = from[0] + dx;
    out[1] = scenemap_floor(s_map, zone, out[0], from[2] + dz);
    out[2] = from[2] + dz;
    climb = out[1] - from[1];
    return fabsf(climb) <= STEP_CLIMB;
}

/* silver.exe 0x004DC3C4 (char.c), 0x004DE37C: how far the root bone went
 * this tick is added to the character's place, whatever it plays: a
 * lunge carries it on. Walls (0x004CBC20) and the others (0x004DC0C0)
 * stop it: ours, the floor's edge, and one nearer than the two widths.
 * A walk's is the walker's own (above). */
static struct root {
    int handle;                         /* what it played */
    float frame, x, z;                  /* and where its root was */
    int off;                            /* movement_root_off, this tick */
    float turn;                         /* charanim_turn of what plays */
    float turned;                       /* it has ended, and this is in its angle now */
} s_root[OBJECT_VIEW_MAX];

#define ROOT_LEAST 0.01f
#define ROOT_ENDED 3.0f                 /* ours: this near its last frame, it had ended */
#define ROOT_ON_FLOOR 8.0f              /* ours: one higher keeps its height */

static void root_forget_all(void)
{
    memset(s_root, 0, sizeof(s_root));
}

void movement_root_off(int object)
{
    if (object >= 0 && object < OBJECT_VIEW_MAX) {
        s_root[object].off = 1;
    }
}

static float half_width(int object)
{
    return (float)(s32)word_at(word_at(object_address(object) + OBJECT_STATS) + STATS_34);
}

/* Whether another stands in its way to `to`. */
static int someone_there(int object, const float from[3], const float to[3])
{
    struct object_view o;
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        int kind = object_kind(i);
        float was, now, near, dx, dz;

        if (i == object || (kind != 'H' && kind != 'N' && kind != 'F') || combat_dying(i) || !object_view(i, &o)
            || o.hidden || word_at(object_address(i) + OBJECT_STATE) == OBJECT_STATE_DOWN) {
            continue;
        }
        dx = o.position[0] - to[0];
        dz = o.position[2] - to[2];
        now = dx * dx + dz * dz;
        dx = o.position[0] - from[0];
        dz = o.position[2] - from[2];
        was = dx * dx + dz * dz;
        near = half_width(object) + half_width(i);
        if (now < near * near && now < was && fabsf(o.position[1] - from[1]) < STEP_CLIMB) {
            return 1;
        }
    }
    return 0;
}

static void root_tick(int object)
{
    struct root *r = &s_root[object];
    struct anim_bone bones[ROOT_BONES_MAX];
    struct object_view v;
    const struct anim *a;
    float frame, dx, dz, x, z, to[3], floor_y;
    int handle, zone, off = r->off;

    r->off = 0;
    if (!charanim_playing(object, &a, &frame) || (handle = charanim_handle(object)) == 0) {
        a = charanim_get(r->handle);
        if (r->turn != 0 && a != NULL && r->frame >= (float)(a->frames - 1) - ROOT_ENDED && object_view(object, &v)) {
            float angle = v.angle + r->turn;

            object_place(object, v.position, angle - FULL_TURN * floorf(angle / FULL_TURN));
            r->turned = r->turn;
        }
        r->turn = 0;
        r->handle = 0;
        return;
    }
    r->turned = 0;
    if (handle != r->handle || frame < r->frame) {
        anim_pose(a, 0, bones, ROOT_BONES_MAX);
        r->handle = handle;
        r->turn = charanim_turn(handle);
        r->x = bones[0].has_position ? bones[0].position[0] : 0;
        r->z = bones[0].has_position ? bones[0].position[2] : 0;
    }
    anim_pose(a, frame, bones, ROOT_BONES_MAX);
    x = bones[0].has_position ? bones[0].position[0] - r->x : 0;
    z = bones[0].has_position ? bones[0].position[2] - r->z : 0;
    r->frame = frame;
    r->x += x;
    r->z += z;
    if (off || s_map == NULL || s_movers[object].walking || s_movers[object].steering || s_fliers[object].count > 0
        || fabsf(x) + fabsf(z) < ROOT_LEAST || !object_view(object, &v)) {
        return;
    }
    dx = x * cosf(v.angle / DEGREES_A_RADIAN) + z * sinf(v.angle / DEGREES_A_RADIAN);
    dz = z * cosf(v.angle / DEGREES_A_RADIAN) - x * sinf(v.angle / DEGREES_A_RADIAN);
    to[0] = v.position[0] + dx;
    to[1] = v.position[1];
    to[2] = v.position[2] + dz;
    if (object_flies(object_address(object))) {
        object_place(object, to, v.angle);
        return;
    }
    if (someone_there(object, v.position, to)) {
        return;
    }
    zone = scenemap_zone_near(s_map, v.position[0], v.position[1], v.position[2]);
    floor_y = zone >= 0 ? scenemap_floor(s_map, zone, v.position[0], v.position[2]) : 0;
    if (zone < 0) {
        object_place(object, to, v.angle);      /* a script put it off the floor */
    } else if (step_to(v.position, dx, dz, to) || step_to(v.position, dx, 0, to) || step_to(v.position, 0, dz, to)) {
        if (fabsf(floor_y - v.position[1]) > ROOT_ON_FLOOR) {
            to[1] = v.position[1];
        }
        object_place(object, to, v.angle);
    }
}

float movement_turned(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX ? s_root[object].turned : 0;
}

void movement_root_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        int kind = object_kind(i);

        if (kind == 'H' || kind == 'N' || kind == 'F') {
            root_tick(i);
        }
    }
}

void movement_steer(int object, float dx, float dz)
{
    movement_steer_run(object, dx, dz, 0);
}

void movement_steer_run(int object, float dx, float dz, int run)
{
    struct mover *m;
    struct object_view v;
    float d = sqrtf(dx * dx + dz * dz), to[3];
    int walk;

    if (object < 0 || object >= OBJECT_VIEW_MAX || s_map == NULL || !object_view(object, &v)) {
        return;
    }
    m = &s_movers[object];
    if (d < 1e-6f) {
        if (m->steering) {
            m->steering = 0;
            arrive(object, m);
        }
        return;
    }
    if (!m->steering || m->steer_runs != run) {
        walk = charanim_load(run ? RUN_ANIM : WALK_ANIM);
        m->steer_runs = run;
        if (!m->walking && !m->steering) {
            m->had = charanim_handle(object);
        }
        m->walking = 0;
        m->steering = 1;
        m->step = root_step(charanim_get(walk));
        charanim_play(object, walk, 0);
    }
    dx *= m->step * charanim_rate(object) / d;
    dz *= m->step * charanim_rate(object) / d;
    /* Straight on, else along one axis: slides along an edge. */
    if (step_to(v.position, dx, dz, to) || step_to(v.position, dx, 0, to) || step_to(v.position, 0, dz, to)) {
        object_place(object, to, heading(dx, dz));
    } else {
        object_place(object, v.position, heading(dx, dz));
    }
}

int movement_push(int object, float dx, float dz)
{
    struct object_view v;
    float to[3];

    if (s_map == NULL || !object_view(object, &v) || !step_to(v.position, dx, dz, to)) {
        return 0;
    }
    object_place(object, to, v.angle);
    return 1;
}

void movement_forget(int object)
{
    if (object >= 0 && object < OBJECT_VIEW_MAX) {
        s_movers[object].walking = 0;
        s_movers[object].steering = 0;
        s_fliers[object].count = 0;
    }
}

/* A point from three whole numbers. */
static void point_of(s32 x, s32 y, s32 z, float out[3])
{
    out[0] = (float)x;
    out[1] = (float)y;
    out[2] = (float)z;
}

/* silver.exe 0x0042E5BC: f24(object, x, y, z). */
static s32 native_walk_to(s32 object, s32 x, s32 y, s32 z)
{
    float p[3];

    point_of(x, y, z, p);
    /* A script's walk takes the place of the hero's door walk (its
     * state, 0x0053ACA8). */
    player_stop_door(object_index((u32)object));
    movement_walk_to(object_index((u32)object), p);
    return 0;
}

/* silver.exe 0x00432540: f43(character, letter), the character walks
 * out through a door: movement +0xF0 set (the walks out, 0x004324B2
 * and 0x004348EF, set it too; a character's reset 0x004C5D76 clears it;
 * what reads it is not found yet), then engine function 24 to the
 * point where one stands beyond the door (its slot's +0x10: +0x40 of
 * 0x00691674, whose slots start at +0x30, by the door's +0x2B high
 * nibble), each coordinate cut to a whole number. */
static s32 native_walk_out(s32 object, s32 letter, s32 c, s32 d)
{
    u32 part = word_at((u32)object + OBJECT_PART_7C);
    int i;

    (void)c;
    (void)d;
    if (object_index((u32)object) < 0 || s_map == NULL) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_WALK_OUT);
        return 0;
    }
    if (part != 0) {
        u8 *p = script_memory(part + MOVE_WALKS_OUT, 4);

        if (p != NULL) {
            wr_u32(p, 1);
        }
    }
    for (i = 0; i < s_map->door_count; i++) {
        const struct scenemap_door *door = &s_map->door[i];

        if (door->letter == letter) {
            return native_walk_to(object, (s32)door->x, (s32)door->y, (s32)door->z);
        }
    }
    slv_log("f%d: no door %c\n", NATIVE_WALK_OUT, 'A' + letter);
    return 0;
}

/* silver.exe 0x0048953C: f93(character), it stops: its path emptied
 * (movement +0x40: count 0, state 3), its AI's +0x1C cleared, and its
 * pending 300 tick event dropped (0x004489E0). Ours: it stands. */
static s32 native_stop(s32 object, s32 b, s32 c, s32 d)
{
    int index = object_index((u32)object);

    (void)b;
    (void)c;
    (void)d;
    if (object == 0 || index < 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_STOP);
        return 0;
    }
    object_stand(index);
    return 0;
}

/* silver.exe 0x0042E720: f26(object, &x y z), engine function 24 with
 * the point at an address. */
static s32 native_walk_to_point(s32 object, s32 point, s32 c, s32 d)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;

    (void)c;
    (void)d;
    if (p == NULL) {
        slv_log("Accessing NULL Object (f26)\n");
        return 0;
    }
    return native_walk_to(object, (s32)rd_u32(p), (s32)rd_u32(p + 4), (s32)rd_u32(p + 8));
}

/* silver.exe 0x0042E350: f25(character, other), the character goes to
 * the other: part +0x70's +4 the other, movement mode 3 (+0x104), and
 * 0x0047B834 adds the event that leads it there (0x0047B8C4, not read:
 * ours walks it once to where the other stands). */
static s32 native_walk_to_character(s32 object, s32 other, s32 c, s32 d)
{
    struct object_view v;
    int i = object_index((u32)other);

    (void)c;
    (void)d;
    if (object == 0 || i < 0 || !object_view(i, &v)) {
        slv_log("Accessing NULL Object (f25)\n");
        return 0;
    }
    player_stop_door(object_index((u32)object));
    movement_walk_to(object_index((u32)object), v.position);
    return 0;
}

/* Engine function 35 (silver.exe 0x00434D24 dialog.c, its work in
 * 0x00486E78 char_walk_near): f35(object, other, distance), the object
 * walks to a place on the far side of the other from it, the distance
 * times two away, the place turned on round the other by 30 degrees
 * till the other sees it clear (0x00484094; ours, a way found to it) and
 * it has a floor (0x004DDC38, from 250 above). 1 when it found one. */
static s32 native_walk_near(s32 object, s32 other, s32 distance, s32 d)
{
    static struct findpath path;    /* ours: not on the stack, it is large */
    struct object_view a, b;
    int i = object_index((u32)object), j = object_index((u32)other), k;
    float n[3], off[3];

    (void)d;
    if (i < 0 || j < 0 || !object_view(i, &a) || !object_view(j, &b)) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_WALK_NEAR);
        return 0;
    }
    for (k = 0; k < 3; k++) {
        n[k] = b.position[k] - a.position[k];
    }
    normalise(n);
    off[0] = -n[0] * (float)distance * NEAR_SPREAD;
    off[1] = -n[1] + NEAR_PROBE_ABOVE;
    off[2] = -n[2] * (float)distance * NEAR_SPREAD;
    for (k = 0; k < NEAR_TURNS && s_map != NULL; k++) {
        double t = NEAR_TURN_STEP * 3.14159265358979 / 180.0;
        float spot[3], x;
        int zone;

        spot[0] = b.position[0] + off[0];
        spot[1] = b.position[1] + off[1];
        spot[2] = b.position[2] + off[2];
        zone = scenemap_zone_below(s_map, spot[0], spot[1], spot[2], 0);
        if (zone >= 0) {
            spot[1] = scenemap_floor(s_map, zone, spot[0], spot[2]);
            if (findpath_find(s_map, b.position, spot, &path)) {
                movement_walk_to(i, spot);
                return 1;
            }
        }
        x = off[0];
        off[0] = (float)(x * cos(t) + off[2] * sin(t));
        off[2] = (float)(off[2] * cos(t) - x * sin(t));
    }
    return 0;
}

/* silver.exe 0x0042FFCC: f37(object), 1 when it is not walking. */
static s32 native_arrived(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    int i = object_index((u32)object);

    return !movement_walking(i) && !movement_flying(i);
}

/* silver.exe 0x0042F26C: f23(character, other), the character turns to
 * face the other (0x004CD0A8 with the other's position, then
 * 0x004CD400 as its event routine). */
static s32 native_face_character(s32 object, s32 other, s32 c, s32 d)
{
    struct object_view v;
    int i = object_index((u32)other);

    (void)c;
    (void)d;
    if (object == 0 || i < 0 || !object_view(i, &v)) {
        slv_log("Accessing NULL Object (f23)\n");
        return 0;
    }
    movement_face(object_index((u32)object), v.position);
    return 0;
}

/* silver.exe 0x0042F750 dialog_face_each_other: f227(a, b), the two
 * characters turn to face each other (part +0x80's +0x3C each the
 * other, then each one's event 0x0042F9E0: 0x004CD0A8 toward the
 * other's position). */
static s32 native_face_each_other(s32 a, s32 b, s32 c, s32 d)
{
    struct object_view va, vb;
    int ia = object_index((u32)a), ib = object_index((u32)b);

    (void)c;
    (void)d;
    if (ia < 0 || ib < 0 || !object_view(ia, &va) || !object_view(ib, &vb)) {
        slv_log("Accessing NULL Object (f227)\n");
        return 0;
    }
    movement_face(ia, vb.position);
    movement_face(ib, va.position);
    return 0;
}

/* silver.exe 0x0042F0B8: f53(object, &x y z) turns it to face a point,
 * as engine function 54 does. */
static s32 native_face_at(s32 object, s32 point, s32 c, s32 d)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    float at[3];

    (void)c;
    (void)d;
    if (p == NULL) {
        slv_log("Ensure Failed. (vec_p != NULL)\n");
        return 0;
    }
    point_of((s32)rd_u32(p), (s32)rd_u32(p + 4), (s32)rd_u32(p + 8), at);
    movement_face(object_index((u32)object), at);
    return 0;
}

/* silver.exe 0x004307B0 and 0x004308E0: f32(object) and f34(object) set
 * and clear the movement part's MOVE_RUNS: its walks run, or walk. */
static void set_runs(s32 object, u32 value)
{
    u32 move = object != 0 ? word_at((u32)object + OBJECT_PART_7C) : 0;

    if (move == 0) {
        slv_log("Accessing NULL Object\n");
        return;
    }
    wr_u32(script_memory(move + MOVE_RUNS, 4), value);
}

static s32 native_run(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    set_runs(object, 1);
    return 0;
}

static s32 native_walk(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    set_runs(object, 0);
    return 0;
}

/* silver.exe 0x00487F08: f197(object), the flight's points are dropped
 * and it stops (the movement's mode 3). */
static s32 native_fly_clear(s32 object, s32 b, s32 c, s32 d)
{
    int i = object_index((u32)object);

    (void)b;
    (void)c;
    (void)d;
    if (i < 0) {
        slv_log("Accessing NULL Object (f197)\n");
        return 0;
    }
    s_fliers[i].count = 0;
    set_moving((u32)object, 0);
    return 0;
}

/* silver.exe 0x00488080: f198(object, zone, &x y z) adds a point to the
 * flight (the movement's mode 2). The zone is kept in the original
 * (+0x14 of the point, the zone object's +0x28) and not read by the
 * flight. */
void movement_fly_to(int object, const float point[3])
{
    struct flier *f;

    if (object < 0 || object >= OBJECT_VIEW_MAX) {
        return;
    }
    f = &s_fliers[object];
    if (f->count == 0) {
        f->age = 0;
    }
    if (f->count >= FLY_POINTS_MAX) {
        slv_log("f198: more than %d points\n", FLY_POINTS_MAX);
        return;
    }
    memcpy(f->point[f->count], point, sizeof(f->point[0]));
    f->count++;
    set_moving(object_address(object), 1);
}

static s32 native_fly_to(s32 object, s32 zone, s32 point, s32 d)
{
    int i = object_index((u32)object);
    const u8 *p = script_memory((u32)point, 12);
    float at[3];

    (void)zone;
    (void)d;
    if (i < 0 || p == NULL) {
        slv_log("Accessing NULL Object (f198)\n");
        return 0;
    }
    point_of((s32)rd_u32(p), (s32)rd_u32(p + 4), (s32)rd_u32(p + 8), at);
    movement_fly_to(i, at);
    return 0;
}

/* silver.exe 0x0042EDCC: f54(object, x, y, z). */
static s32 native_face(s32 object, s32 x, s32 y, s32 z)
{
    float p[3];

    point_of(x, y, z, p);
    movement_face(object_index((u32)object), p);
    return 0;
}

static struct group *group_of(s32 handle, int native)
{
    if (handle <= 0 || handle > s_group_count) {
        slv_log("char_list_p != NULL (f%d)\n", native);
        return NULL;
    }
    return &s_groups[handle - 1];
}

/* silver.exe 0x00485C38: f98(), a new group, empty. */
static s32 native_group_new(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    if (s_group_count == GROUPS_MAX) {
        slv_log("f%d: groups full\n", NATIVE_GROUP_NEW);
        return 0;
    }
    memset(&s_groups[s_group_count], 0, sizeof(s_groups[0]));
    return ++s_group_count;
}

/* silver.exe 0x00485DF4: f4(group, character) adds the character. */
static s32 native_group_add(s32 handle, s32 object, s32 c, s32 d)
{
    struct group *g = group_of(handle, NATIVE_GROUP_ADD);
    int index = object_index((u32)object);

    (void)c;
    (void)d;
    if (g == NULL || index < 0) {
        return 0;
    }
    if (g->count < GROUP_MEMBERS_MAX) {
        g->member[g->count++] = index;
    }
    return 0;
}

/* A character's reach (stats +0x34). */
static float reach_of(int index)
{
    return (float)(s32)word_at(word_at(object_address(index) + OBJECT_STATS) + STATS_34);
}

/* silver.exe 0x00485F98: f99(group, &x y z), the first member walks to
 * the point and each other one to a free place on a ring round it,
 * both reaches times two away: from the angle the last one took, on
 * by the arc of its own width, until the point sees the place clear
 * (0x00483D48; ours, a way found to it) or the ring is gone round.
 * 0x00487D2C walks each (AI +0x1C set till it arrives). */
static void group_walk(const struct group *g, const float centre[3])
{
    static struct findpath path;    /* ours: not on the stack, it is large */
    float first;
    long angle = 0;
    int n;

    movement_walk_to(g->member[0], centre);
    first = reach_of(g->member[0]);
    for (n = 1; n < g->count; n++) {
        float own = reach_of(g->member[n]);
        float radius = (own + first) * GROUP_RING_GAP;
        long step = own > 0 ? (long)((float)GROUP_FULL_TURN / ((float)(radius * GROUP_TWO_PI) / (own * 2.0f))) : GROUP_FULL_TURN;
        int placed = 0;

        if (step <= 0) {
            step = 1;
        }
        while (!placed && angle <= GROUP_FULL_TURN) {
            double a = (double)angle * GROUP_TWO_PI / GROUP_FULL_TURN;
            float spot[3];

            spot[0] = centre[0] + radius * (float)sin(a);
            spot[1] = centre[1];
            spot[2] = centre[2] + radius * (float)cos(a);
            if (s_map != NULL && findpath_find(s_map, centre, spot, &path)) {
                movement_walk_to(g->member[n], spot);
                placed = 1;
            }
            angle += step;
        }
    }
}

static s32 native_group_walk(s32 handle, s32 point, s32 c, s32 d)
{
    struct group *g = group_of(handle, NATIVE_GROUP_WALK);
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    float centre[3];

    (void)c;
    (void)d;
    if (g == NULL || g->count == 0) {
        return 0;
    }
    if (p == NULL) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_GROUP_WALK);
        return 0;
    }
    centre[0] = (float)(s32)rd_u32(p);
    centre[1] = (float)(s32)rd_u32(p + 4);
    centre[2] = (float)(s32)rd_u32(p + 8);
    group_walk(g, centre);
    return 0;
}

/* silver.exe 0x004323D8: f46(group, letter), the group walks out by a
 * door: each member's movement +0xF0 set (as engine function 43), then
 * engine function 99 to the same point as that, each coordinate cut to
 * a whole number. The original stops the game for a door past 7. */
static s32 native_group_walk_out(s32 handle, s32 letter, s32 c, s32 d)
{
    struct group *g = group_of(handle, NATIVE_GROUP_WALK_OUT);
    float centre[3];
    int i;

    (void)c;
    (void)d;
    if (g == NULL || s_map == NULL) {
        return 0;
    }
    for (i = 0; i < g->count; i++) {
        u32 part = word_at(object_address(g->member[i]) + OBJECT_PART_7C);
        u8 *p = part != 0 ? script_memory(part + MOVE_WALKS_OUT, 4) : NULL;

        if (p != NULL) {
            wr_u32(p, 1);
        }
    }
    for (i = 0; i < s_map->door_count; i++) {
        const struct scenemap_door *door = &s_map->door[i];

        if (door->letter == letter) {
            centre[0] = (float)(s32)door->x;
            centre[1] = (float)(s32)door->y;
            centre[2] = (float)(s32)door->z;
            if (g->count > 0) {
                group_walk(g, centre);
            }
            return 0;
        }
    }
    slv_log("f%d: no door %c\n", NATIVE_GROUP_WALK_OUT, 'A' + letter);
    return 0;
}

/* silver.exe 0x00485C84: f69(group) frees it: ours empties it (the
 * handles stay till the scene goes). */
static s32 native_group_free(s32 handle, s32 b, s32 c, s32 d)
{
    struct group *g = group_of(handle, NATIVE_GROUP_FREE);

    (void)b;
    (void)c;
    (void)d;
    if (g != NULL) {
        g->count = 0;
    }
    return 0;
}

/* silver.exe 0x0049117C: f29(character, &x y z), part +0x70's +0x6C
 * mode 1 and +0x5C the point, then the event routine 0x004CE0F0 turns
 * it on the spot (state 8, turn animations 60 to 63 by the angle, 47
 * under 0x2D00): ours, engine function 53's turn. */
static s32 native_turn_to_point(s32 object, s32 point, s32 c, s32 d)
{
    if (object == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_TURN_TO_POINT);
        return 0;
    }
    return native_face_at(object, point, c, d);
}

/* silver.exe 0x004354E4: f231(character, &x y z), as engine function
 * 29 with the event routine 0x004CE528 (not read): part +0x70's +0x6C
 * mode 1 and +0x5C the point. Ours: engine function 53's turn. */
static s32 native_turn_to_point_2(s32 object, s32 point, s32 c, s32 d)
{
    if (object == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_TURN_TO_POINT_2);
        return 0;
    }
    return native_face_at(object, point, c, d);
}

/* silver.exe 0x00490F10: f28(character, other), it turns to face the
 * other (part +0x70 +0x6C mode 2, +0x68 the other, the turn routine
 * 0x004CE0F0 as engine function 29's). Ours: at once. */
static s32 native_turn_to_character(s32 object, s32 other, s32 c, s32 d)
{
    struct object_view v;

    (void)c;
    (void)d;
    if (object == 0 || other == 0 || !object_view(object_index((u32)other), &v)) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_TURN_TO_CHARACTER);
        return 0;
    }
    movement_face(object_index((u32)object), v.position);
    return 0;
}

/* silver.exe 0x00491338: f30(character, other), it attacks the other
 * with what it holds: part +0x70 +0x6C mode 2, +0x68 the other, the
 * ranged strike routine 0x004CE528 (combat_strike). Ours: it turns to
 * the other, then strikes at once. */
static s32 native_aim_at(s32 object, s32 other, s32 c, s32 d)
{
    native_turn_to_character(object, other, c, d);
    if (object != 0 && other != 0 && !combat_strike(object_index((u32)object), object_index((u32)other))) {
        slv_log("f%d: %s has nothing to strike with\n", NATIVE_AIM_AT,
                (const char *)script_memory((u32)object + OBJECT_NAME, 1));
    }
    return 0;
}

/* silver.exe 0x004E1770: f41(character), 200 ticks on (0x00448658) it
 * drops (0x004E18A0): flags +0x1A |= 0x880 and +0x1F |= 8, its flight
 * stopped, then it falls to the floor under it (0x004BC9F0), state 0x22
 * when it is near, else 0x23 and a jump down in steps (0x004E19E8,
 * the floor looked up at each, its velocity movement +0x58). Ours: at
 * once, on the first floor below its own (a perch, a walk zone no other
 * joins) straight down, else the nearest ahead or about it: eight
 * ways, its facing first. Landed, the flags go (0x004E1F0B): nothing
 * touches a character with +0x18 bit 0x800000. */
int movement_drop(int i)
{
    u32 object = object_address(i);
    struct object_view v;
    int zone = -1;
    u8 *p;

    if (object == 0 || !object_view(i, &v)) {
        return 0;
    }
    if ((p = script_memory((u32)object + OBJECT_FLAGS_18, 8)) != NULL) {
        wr_u32(p, rd_u32(p) & ~FLAGS_18_DROPPED);
        wr_u32(p + 4, rd_u32(p + 4) & ~FLAGS_1C_DROPPED);
    }
    s_fliers[i].count = 0;
    set_moving((u32)object, 0);
    if (s_map != NULL) {
        float out;
        int way;

        for (out = 0; zone < 0 && out <= DROP_REACH; out += DROP_STEP) {
            for (way = 0; zone < 0 && way < DROP_WAYS; way++) {
                float a = (v.angle + 360.0f * (float)way / DROP_WAYS) / DEGREES_A_RADIAN;
                float x = v.position[0] + sinf(a) * out, z = v.position[2] + cosf(a) * out;

                zone = scenemap_zone_below(s_map, x, v.position[1], z, DROP_GAP);
                if (zone >= 0) {
                    v.position[0] = x;
                    v.position[2] = z;
                    v.position[1] = scenemap_floor(s_map, zone, x, z);
                    object_place(i, v.position, v.angle);
                }
            }
        }
    }
    return zone >= 0;
}

static s32 native_drop_down(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (object == 0 || object_index((u32)object) < 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_DROP_DOWN);
        return 0;
    }
    movement_drop(object_index((u32)object));
    return 0;
}

/* silver.exe 0x00488E64: f271(character, mode), its path record's +0x08
 * (movement +0x40). Not read by ours yet. */
static s32 native_path_mode(s32 object, s32 mode, s32 c, s32 d)
{
    u32 move = word_at((u32)object + OBJECT_PART_7C);
    u32 path = move != 0 ? word_at(move + MOVE_PATH) : 0;
    u8 *p = path != 0 ? script_memory(path + PATH_MODE, 4) : NULL;

    (void)c;
    (void)d;
    if (object == 0 || object_index((u32)object) < 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_PATH_MODE);
        return 0;
    }
    if (p != NULL) {
        wr_u32(p, (u32)mode);
    }
    return 0;
}

/* silver.exe 0x0042EAF0: f44(character, door 0 .. 7), the character
 * goes through the door (0x004B7C28 scene_door_find, then 0x0053AD70,
 * the door walk: from the door slot's +0x40 point through its +0x10
 * one, movement +0x98 .. +0xB0). Ours: the first selected hero takes
 * the party through at once; another character walks to where one stands
 * beyond it. */
s32 movement_go_through_door(s32 object, s32 letter, s32 c, s32 d)
{
    int i;

    (void)c;
    (void)d;
    if (object_index((u32)object) < 0 || s_map == NULL) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_GO_THROUGH_DOOR);
        return 0;
    }
    if (letter < 0 || letter >= DOOR_LETTERS) {
        slv_log("f%d: door %d out of range\n", NATIVE_GO_THROUGH_DOOR, (int)letter);
        return 0;
    }
    for (i = 0; i < s_map->door_count; i++) {
        const struct scenemap_door *door = &s_map->door[i];

        if (door->letter == letter) {
            if (player_door_walk(object_index((u32)object), (int)letter)) {
                return 0;
            }
            return native_walk_to(object, (s32)door->x, (s32)door->y, (s32)door->z);
        }
    }
    slv_log("f%d: no door %c\n", NATIVE_GO_THROUGH_DOOR, 'A' + letter);
    return 0;
}

/* silver.exe 0x0043129C: f33(character, &x y z), it faces the point
 * at once: the model's angle (+0x2C, 92160 a turn) moved by the turn
 * 0x004DBA2C finds. */
static s32 native_face_now(s32 object, s32 point, s32 c, s32 d)
{
    if (object == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_FACE_NOW);
        return 0;
    }
    return native_face_at(object, point, c, d);
}

/* silver.exe 0x00485D28: f45(group), 1 when no member walks (AI +0x1C
 * clear on each). */
static s32 native_group_arrived(s32 handle, s32 b, s32 c, s32 d)
{
    struct group *g = group_of(handle, NATIVE_GROUP_ARRIVED);
    int n;

    (void)b;
    (void)c;
    (void)d;
    if (g == NULL) {
        return 1;
    }
    for (n = 0; n < g->count; n++) {
        if (movement_walking(g->member[n]) || movement_flying(g->member[n])) {
            return 0;
        }
    }
    return 1;
}

void movement_init_natives(void)
{
    script_set_native(NATIVE_GROUP_NEW, native_group_new);
    script_set_native(NATIVE_GROUP_ADD, native_group_add);
    script_set_native(NATIVE_GROUP_WALK, native_group_walk);
    script_set_native(NATIVE_GROUP_WALK_OUT, native_group_walk_out);
    script_set_native(NATIVE_GROUP_ARRIVED, native_group_arrived);
    script_set_native(NATIVE_GROUP_FREE, native_group_free);
    script_set_native(NATIVE_TURN_TO_POINT, native_turn_to_point);
    script_set_native(NATIVE_TURN_TO_POINT_2, native_turn_to_point_2);
    script_set_native(NATIVE_FACE_NOW, native_face_now);
    script_set_native(NATIVE_GO_THROUGH_DOOR, movement_go_through_door);
    script_set_native(NATIVE_TURN_TO_CHARACTER, native_turn_to_character);
    script_set_native(NATIVE_AIM_AT, native_aim_at);
    script_set_native(NATIVE_DROP_DOWN, native_drop_down);
    script_set_native(NATIVE_PATH_MODE, native_path_mode);
    script_set_native(NATIVE_WALK_TO, native_walk_to);
    script_set_native(NATIVE_WALK_TO_POINT, native_walk_to_point);
    script_set_native(NATIVE_STOP, native_stop);
    script_set_native(NATIVE_ARRIVED, native_arrived);
    script_set_native(NATIVE_FACE, native_face);
    script_set_native(NATIVE_FACE_CHARACTER, native_face_character);
    script_set_native(NATIVE_FACE_EACH_OTHER, native_face_each_other);
    script_set_native(NATIVE_FLY_CLEAR, native_fly_clear);
    script_set_native(NATIVE_FACE_AT, native_face_at);
    script_set_native(NATIVE_RUN, native_run);
    script_set_native(NATIVE_WALK, native_walk);
    script_set_native(NATIVE_FLY_TO, native_fly_to);
    script_set_native(NATIVE_WALK_TO_CHARACTER, native_walk_to_character);
    script_set_native(NATIVE_WALK_NEAR, native_walk_near);
    script_set_native(NATIVE_WALK_OUT, native_walk_out);
}
