/*
 * movement.c - characters walking across their scene (movement.h).
 */

#include <math.h>
#include <string.h>

#include "charanim.h"
#include "clock.h"
#include "findpath.h"
#include "movement.h"
#include "object.h"
#include "script.h"

#define NATIVE_WALK_TO 24           /* 0x0042E5BC */
#define NATIVE_ARRIVED 37           /* 0x0042FFCC */
#define NATIVE_FACE 54              /* 0x0042EDCC */
#define WALK_ANIM "WALK"            /* gen_anim.sct slot 2, "Walk" */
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
};

static const struct scenemap *s_map;
static struct mover s_movers[OBJECT_VIEW_MAX];

void movement_set_scene_map(const struct scenemap *map)
{
    s_map = map;
    memset(s_movers, 0, sizeof(s_movers));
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

int movement_walk_to(int object, const float target[3])
{
    struct object_view v;
    struct mover *m;
    int walk;

    if (object < 0 || object >= OBJECT_VIEW_MAX || s_map == NULL || !object_view(object, &v)) {
        return 0;
    }
    m = &s_movers[object];
    if (!findpath_find(s_map, v.position, target, &m->path) || m->path.count < 2) {
        slv_log("findpath: no way for %s to %.0f %.0f %.0f\n", v.name, target[0], target[1], target[2]);
        m->walking = 0;
        return 0;
    }
    walk = charanim_load(WALK_ANIM);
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

int movement_walking(int object)
{
    return object >= 0 && object < OBJECT_VIEW_MAX && s_movers[object].walking;
}

int movement_holds_root(int object)
{
    return movement_walking(object) || (object >= 0 && object < OBJECT_VIEW_MAX && s_movers[object].steering);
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

void movement_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct mover *m = &s_movers[i];
        struct object_view v;
        float left, angle;

        if (!m->walking) {
            continue;
        }
        if (!object_view(i, &v)) {
            m->walking = 0;
            continue;
        }
        left = m->step;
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

/* Where a step from `from` by dx dz lands on the floor; 0 when off it. */
static int step_to(const float from[3], float dx, float dz, float out[3])
{
    int zone = scenemap_zone_at(s_map, from[0] + dx, from[2] + dz);

    if (zone < 0) {
        return 0;
    }
    out[0] = from[0] + dx;
    out[1] = scenemap_floor(s_map, zone, out[0], from[2] + dz);
    out[2] = from[2] + dz;
    return 1;
}

void movement_steer(int object, float dx, float dz)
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
    if (!m->steering) {
        walk = charanim_load(WALK_ANIM);
        if (!m->walking) {
            m->had = charanim_handle(object);
        }
        m->walking = 0;
        m->steering = 1;
        m->step = root_step(charanim_get(walk));
        charanim_play(object, walk, 0);
    }
    dx *= m->step / d;
    dz *= m->step / d;
    /* Straight on, else along one axis: slides along an edge. */
    if (step_to(v.position, dx, dz, to) || step_to(v.position, dx, 0, to) || step_to(v.position, 0, dz, to)) {
        object_place(object, to, heading(dx, dz));
    } else {
        object_place(object, v.position, heading(dx, dz));
    }
}

void movement_forget(int object)
{
    if (object >= 0 && object < OBJECT_VIEW_MAX) {
        s_movers[object].walking = 0;
        s_movers[object].steering = 0;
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
    movement_walk_to(object_index((u32)object), p);
    return 0;
}

/* silver.exe 0x0042FFCC: f37(object), 1 when it is not walking. */
static s32 native_arrived(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    return !movement_walking(object_index((u32)object));
}

/* silver.exe 0x0042EDCC: f54(object, x, y, z). */
static s32 native_face(s32 object, s32 x, s32 y, s32 z)
{
    float p[3];

    point_of(x, y, z, p);
    movement_face(object_index((u32)object), p);
    return 0;
}

void movement_init_natives(void)
{
    script_set_native(NATIVE_WALK_TO, native_walk_to);
    script_set_native(NATIVE_ARRIVED, native_arrived);
    script_set_native(NATIVE_FACE, native_face);
}
