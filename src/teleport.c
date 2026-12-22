/*
 * teleport.c - the heroes' teleports: see teleport.h.
 */

#include <string.h>

#include "movement.h"
#include "object.h"
#include "script.h"
#include "teleport.h"

#define NATIVE_HERO_TELEPORT 153        /* 0x00536AA0 */
#define TELEPORTS_MAX 8                 /* ours */
#define KIND_LIST 0                     /* +0x64 0: through a list of points */
#define KIND_PAIR 1                     /* +0x64 1: between two points */
#define PAIR_A 0x00                     /* kind 1's data: the first point's address */
#define PAIR_RADIUS 0x04
#define PAIR_B 0x08
#define LIST_COUNT 0x08                 /* kind 0's data: how many points */
#define LIST_POINTS 0x0C                /* and their address (x y z each) */
#define POINT_SIZE 12

/* 0x004E40F8: busy, by +0x18's flags and the state. */
#define BUSY_FLAGS 0x08200100u

struct teleport {
    int used, kind;
    u32 data;                           /* +0x68 */
    u32 next;                           /* +0x6C: kind 0's next point */
};

/* A hero sent, waiting to leave its arrival point (part +0x80 +0x124
 * the teleport, +0x118 which end). */
struct sent {
    int teleport;                       /* -1: none */
    u32 point;                          /* the arrival point's address */
};

static struct teleport s_teleports[TELEPORTS_MAX];
static struct sent s_sent[OBJECT_VIEW_MAX];
static int s_ready;

static u32 get(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static void ready(void)
{
    int i;

    if (!s_ready) {
        for (i = 0; i < OBJECT_VIEW_MAX; i++) {
            s_sent[i].teleport = -1;
        }
        s_ready = 1;
    }
}

static int read_point(u32 address, float out[3])
{
    const u8 *p = script_memory(address, 12);
    int k;

    if (p == NULL) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        out[k] = (float)(s32)rd_u32(p + 4 * k);
    }
    return 1;
}

/* silver.exe 0x00432238 char_near_point: within the radius of the point. */
static int near_point(int index, u32 point, s32 radius)
{
    struct object_view v;
    float at[3], d[3];

    if (!object_view(index, &v) || !read_point(point, at)) {
        return 0;
    }
    d[0] = v.position[0] - at[0];
    d[1] = v.position[1] - at[1];
    d[2] = v.position[2] - at[2];
    return d[0] * d[0] + d[1] * d[1] + d[2] * d[2] <= (float)radius * (float)radius;
}

/* silver.exe 0x004E40F8 char_busy: down, dying, casting and the like (states 4,
 * 6, 21 .. 23, 27 .. 31, 34, 36, 39). Not done: its part +0x70 +0x118
 * test, not known. */
static int busy(int index)
{
    u32 object = object_address(index), state;

    if (object == 0 || (get(object + OBJECT_FLAGS_18) & BUSY_FLAGS)) {
        return 1;
    }
    state = get(object + OBJECT_STATE);
    return state == 4 || state == 6 || (state >= 21 && state <= 23) || (state >= 27 && state <= 31)
        || state == 34 || state == 36 || state == 39;
}

/* The other heroes walk to the pad the leader left by (ours: the
 * original's followers walk after the leader and step on it). */
static void followers_to(int leader, u32 pad)
{
    float at[3];
    int n, hero;

    if (!read_point(pad, at)) {
        return;
    }
    for (n = 0; (hero = object_hero(n)) >= 0; n++) {
        if (hero != leader && s_sent[hero].teleport < 0) {
            movement_walk_to(hero, at);
        }
    }
}

/* silver.exe 0x00537544 teleport_hero_start .. 0x00537B8C
 * teleport_hero_end, ours at once. */
static void send(int index, int teleport, u32 from, u32 point)
{
    float at[3], position[3], angle;

    if (!read_point(point, at) || !object_get_place(index, position, &angle)) {
        return;
    }
    movement_forget(index);
    object_place(index, at, angle);
    object_stand(index);
    s_sent[index].teleport = teleport;
    s_sent[index].point = point;
    if (index == object_first_selected()) {
        followers_to(index, from);
    }
    slv_log("teleport: %s to %.0f %.0f %.0f\n", (const char *)script_memory(object_address(index) + OBJECT_NAME, 1),
            at[0], at[1], at[2]);
}

/* Engine function 153 (silver.exe 0x00536AA0 teleport_new): f153(kind, data). */
static s32 native_hero_teleport(s32 kind, s32 data, s32 c, s32 d)
{
    int i;

    (void)c;
    (void)d;
    ready();
    if (data == 0) {
        slv_log("Ensure Failed. (data_p != NULL)\n");
        return 0;
    }
    for (i = 0; i < TELEPORTS_MAX; i++) {
        if (!s_teleports[i].used) {
            s_teleports[i].used = 1;
            s_teleports[i].kind = (int)kind;
            s_teleports[i].data = (u32)data;
            s_teleports[i].next = 0;
            if (kind != KIND_PAIR && kind != KIND_LIST) {
                slv_log("teleport: kind %d not done yet\n", (int)kind);
            } else if (kind == KIND_LIST) {
                float a[3] = { 0, 0, 0 };

                read_point(get((u32)data + PAIR_A), a);
                slv_log("teleport: %.0f %.0f %.0f to %d points, radius %d\n", a[0], a[1], a[2],
                        (int)get((u32)data + LIST_COUNT), (int)(s32)get((u32)data + PAIR_RADIUS));
            } else {
                float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 };

                read_point(get((u32)data + PAIR_A), a);
                read_point(get((u32)data + PAIR_B), b);
                slv_log("teleport: %.0f %.0f %.0f and %.0f %.0f %.0f, radius %d\n", a[0], a[1], a[2], b[0], b[1],
                        b[2], (int)(s32)get((u32)data + PAIR_RADIUS));
            }
            return 0;
        }
    }
    slv_log("teleport: no room (ours: %d)\n", TELEPORTS_MAX);
    return 0;
}

/* silver.exe 0x00536D84 teleport_tick and 0x00537E40
 * teleport_hero_leave_wait. */
void teleport_tick(void)
{
    int n, t, hero;

    ready();
    for (n = 0; (hero = object_hero(n)) >= 0; n++) {
        struct sent *s = &s_sent[hero];

        if (s->teleport >= 0) {
            const struct teleport *tp = &s_teleports[s->teleport];

            if (!tp->used || !near_point(hero, s->point, (s32)get(tp->data + PAIR_RADIUS))) {
                s->teleport = -1;
            }
            continue;
        }
        if (busy(hero)) {
            continue;
        }
        for (t = 0; t < TELEPORTS_MAX; t++) {
            const struct teleport *tp = &s_teleports[t];
            u32 a, b;
            s32 radius;

            if (!tp->used) {
                continue;
            }
            a = get(tp->data + PAIR_A);
            if (tp->kind == KIND_LIST) {
                u32 count = get(tp->data + LIST_COUNT);

                if (count != 0 && near_point(hero, a, (s32)get(tp->data + PAIR_RADIUS))) {
                    send(hero, -1, a, get(tp->data + LIST_POINTS) + POINT_SIZE * s_teleports[t].next);
                    s_teleports[t].next = (s_teleports[t].next + 1) % count;
                    break;
                }
                continue;
            }
            if (tp->kind != KIND_PAIR) {
                continue;
            }
            b = get(tp->data + PAIR_B);
            radius = (s32)get(tp->data + PAIR_RADIUS);
            if (near_point(hero, a, radius)) {
                send(hero, t, a, b);
                break;
            }
            if (near_point(hero, b, radius)) {
                send(hero, t, b, a);
                break;
            }
        }
    }
}

void teleport_leave_scene(void)
{
    memset(s_teleports, 0, sizeof(s_teleports));
    s_ready = 0;
}

void teleport_init_natives(void)
{
    script_set_native(NATIVE_HERO_TELEPORT, native_hero_teleport);
}
