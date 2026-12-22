/*
 * lift.c - lifts and rafts: see lift.h.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "charanim.h"
#include "clock.h"
#include "lift.h"
#include "object.h"
#include "script.h"

#define NATIVE_LIFT_GO 0                /* 0x00514108 */
#define NATIVE_LIFT_NEW 157             /* 0x005138B0 */
#define NATIVE_LIFT_MOVE 148
#define NATIVE_LIFT_RIDE 225
#define NATIVE_LIFT_OFF 252

#define STATS_TICKS_LEFT 0x64           /* the statistics' +0x64: the lift's ticks to go */
#define PART_80_LIFT 0x3C               /* part +0x80's +0x3C: the lift ridden */
#define PART_7C_F8 0xF8                 /* set while it flies or rides (0x004C4EB9); not known */
#define FLAGS_FLIES 0x40000u            /* +0x20 (+0x22 bit 4) */
#define LIFTS_MAX OBJECT_VIEW_MAX       /* ours: one an object */

struct lift {
    int moving;
    float velocity[3];                  /* movement +0x58 */
    int riding;
    u32 lift;                           /* the object ridden */
    float offset[3];                    /* movement +0x00: the lift's point less the rider's */
};

static struct lift s_lifts[LIFTS_MAX];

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

static int slot(s32 address)
{
    int index = object_index((u32)address);

    return index >= 0 && index < LIFTS_MAX ? index : -1;
}

static void set_part(u32 object, u32 part, u32 field, u32 value)
{
    u32 p = get(object + part);

    if (p != 0) {
        put(p + field, value);
    }
}

/* silver.exe 0x00514920: f148(lift, point, speed), the lift flies to a
 * point (three whole numbers) at `speed` (a float's bits) a tick. */
static s32 native_lift_move(s32 object, s32 point, s32 speed_bits, s32 d)
{
    int index = slot(object), i;
    const u8 *at = script_memory((u32)point, 12);
    struct object_view v;
    struct lift *l;
    float speed, length = 0.0f;
    u32 bits = (u32)speed_bits;

    (void)d;
    if (index < 0 || at == NULL || !object_view(index, &v)) {
        slv_log("lift: engine function %d on a bad object\n", NATIVE_LIFT_MOVE);
        return 0;
    }
    memcpy(&speed, &bits, sizeof(speed));
    l = &s_lifts[index];
    put((u32)object + OBJECT_FLAGS, get((u32)object + OBJECT_FLAGS) | FLAGS_FLIES);
    set_part((u32)object, OBJECT_PART_7C, PART_7C_F8, 1);
    for (i = 0; i < 3; i++) {
        l->velocity[i] = (float)(s32)rd_u32(at + 4 * i) - v.position[i];
        length += l->velocity[i] * l->velocity[i];
    }
    length = sqrtf(length);             /* 0x00475F28 */
    for (i = 0; i < 3; i++) {
        l->velocity[i] = length > 0.0f ? l->velocity[i] / length * speed : 0.0f;
    }
    set_part((u32)object, OBJECT_STATS, STATS_TICKS_LEFT, speed > 0.0f ? (u32)(s32)(length / speed) : 0);
    l->moving = 1;
    return 0;
}

/* silver.exe 0x0051417C: f225(rider, lift), the rider goes with the
 * lift where it stands now. */
static s32 native_lift_ride(s32 rider, s32 lift, s32 c, s32 d)
{
    int index = slot(rider), on = slot(lift), i;
    struct object_view r, v;
    struct lift *l;

    (void)c;
    (void)d;
    if (index < 0 || on < 0 || !object_view(index, &r) || !object_view(on, &v)) {
        slv_log("lift: engine function %d on a bad object\n", NATIVE_LIFT_RIDE);
        return 0;
    }
    l = &s_lifts[index];
    set_part((u32)rider, OBJECT_PART_80, PART_80_LIFT, (u32)lift);
    set_part((u32)rider, OBJECT_PART_7C, PART_7C_F8, 1);
    for (i = 0; i < 3; i++) {
        l->offset[i] = v.position[i] - r.position[i];
    }
    l->lift = (u32)lift;
    l->riding = 1;
    return 0;
}

/* silver.exe 0x005147E0: f252(rider), off the lift. */
static s32 native_lift_off(s32 rider, s32 b, s32 c, s32 d)
{
    int index = slot(rider);

    (void)b;
    (void)c;
    (void)d;
    if (index < 0) {
        slv_log("lift: engine function %d on a bad object\n", NATIVE_LIFT_OFF);
        return 0;
    }
    set_part((u32)rider, OBJECT_PART_80, PART_80_LIFT, 0);
    set_part((u32)rider, OBJECT_PART_7C, PART_7C_F8, 0);
    s_lifts[index].riding = 0;
    return 0;
}

/* ---- the lift that is a model of its own (lift.c 0x005138B0) ---- */

#define MODEL_LIFTS 2                   /* ours: in a scene */
#define MODEL_LIFT_HANDLE 0x4C460000    /* ours: "LF", and its place */
#define MODEL_LIFT_NAME 40
#define MODEL_LIFT_REACH 200.0f         /* ours, for the floor face it stands on (+0x74) */
#define LIFT_BONE 1                     /* 0x0051401C: its riders' height is this bone's */
static struct model_lift {
    int used, goes;                     /* +0x68 */
    char name[MODEL_LIFT_NAME];
    float at[3];
    int anim;                           /* +0x84 */
    float since;                        /* the clock as it set off */
} s_model_lifts[MODEL_LIFTS];

/* f157(name, &point, a, animation), a lift of the model `name`, moved by
 * the animation once engine function 0 sets it going. */
static s32 native_lift_new(s32 name, s32 point, s32 a, s32 anim)
{
    const char *n = script_string((u32)name);
    const u8 *p = script_memory((u32)point, 12);
    struct model_lift *l;
    int i, k;

    (void)a;
    for (i = 0; i < MODEL_LIFTS && s_model_lifts[i].used; i++) {
    }
    if (n == NULL || p == NULL || i == MODEL_LIFTS) {
        slv_log("lift: engine function %d refused\n", NATIVE_LIFT_NEW);
        return 0;
    }
    l = &s_model_lifts[i];
    memset(l, 0, sizeof(*l));
    l->used = 1;
    snprintf(l->name, sizeof(l->name), "%s", n);
    for (k = 0; k < 3; k++) {
        l->at[k] = (float)(s32)rd_u32(p + 4 * k);
    }
    l->anim = anim;
    return MODEL_LIFT_HANDLE + i;
}

/* silver.exe 0x00514108 lift_set_68: f0(lift, value), 1 sets it going. */
static s32 native_lift_go(s32 lift, s32 value, s32 c, s32 d)
{
    int i = lift - MODEL_LIFT_HANDLE;

    (void)c;
    (void)d;
    if (i < 0 || i >= MODEL_LIFTS || !s_model_lifts[i].used) {
        slv_log("Ensure Failed. (lift_object_p != NULL)\n");
        return 0;
    }
    s_model_lifts[i].goes = value;
    s_model_lifts[i].since = g_clock;
    return 0;
}

int lift_view(int i, const char **name, float at[3], const struct anim **anim, float *frame)
{
    const struct model_lift *l;
    const struct anim *a;

    if (i < 0 || i >= MODEL_LIFTS || !s_model_lifts[i].used) {
        return 0;
    }
    l = &s_model_lifts[i];
    a = charanim_get(l->anim);
    *name = l->name;
    memcpy(at, l->at, sizeof(l->at));
    *anim = a;
    *frame = a == NULL || !l->goes ? 0 : SLV_MIN(g_clock - l->since, (float)(a->frames - 1));
    return 1;
}

/* silver.exe 0x0051401C: who stands on it goes down with it. */
static void model_lift_tick(struct model_lift *l)
{
    const struct anim *a = charanim_get(l->anim);
    struct anim_bone now[LIFT_BONE + 1], was[LIFT_BONE + 1];
    float frame = g_clock - l->since, down;
    int i, b;

    if (!l->goes || a == NULL || frame > (float)(a->frames - 1)) {
        return;
    }
    anim_pose(a, frame, now, LIFT_BONE + 1);
    anim_pose(a, SLV_MAX(frame - CLOCK_STEP, 0.0f), was, LIFT_BONE + 1);
    for (b = 0, down = 0; b <= LIFT_BONE; b++) {
        down += now[b].has_position ? now[b].position[1] - was[b].position[1] : 0;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct object_view v;
        float dx, dz;

        if (!object_view(i, &v)) {
            continue;
        }
        dx = v.position[0] - l->at[0];
        dz = v.position[2] - l->at[2];
        if (dx * dx + dz * dz < MODEL_LIFT_REACH * MODEL_LIFT_REACH) {
            v.position[1] += down;
            object_place(i, v.position, v.angle);
        }
    }
}

void lift_init_natives(void)
{
    script_set_native(NATIVE_LIFT_NEW, native_lift_new);
    script_set_native(NATIVE_LIFT_GO, native_lift_go);
    script_set_native(NATIVE_LIFT_MOVE, native_lift_move);
    script_set_native(NATIVE_LIFT_RIDE, native_lift_ride);
    script_set_native(NATIVE_LIFT_OFF, native_lift_off);
}

/* silver.exe 0x00514B24: a lift's tick. */
static void lift_step(int index)
{
    u32 object = object_address(index), stats = get(object + OBJECT_STATS);
    struct lift *l = &s_lifts[index];
    struct object_view v;
    s32 left = stats != 0 ? (s32)get(stats + STATS_TICKS_LEFT) : 0;
    float at[3];
    int i;

    if (left <= 0 || !object_view(index, &v)) {
        set_part(object, OBJECT_PART_7C, PART_7C_F8, 1);
        l->moving = 0;                  /* back to 0x004C73A0 */
        object_stand(index);
        return;
    }
    for (i = 0; i < 3; i++) {
        at[i] = v.position[i] + l->velocity[i];
    }
    object_place(index, at, v.angle);
    put(stats + STATS_TICKS_LEFT, (u32)(left - 1));
}

/* silver.exe 0x00514480: a rider's tick. */
static void ride(int index)
{
    struct lift *l = &s_lifts[index];
    u32 object = object_address(index), part = get(object + OBJECT_PART_80);
    int on = object_index(l->lift), i;
    struct object_view r, v;
    float at[3];

    if (part == 0 || get(part + PART_80_LIFT) == 0 || on < 0 || !object_view(on, &v)
        || !object_view(index, &r)) {
        l->riding = 0;
        object_stand(index);
        return;
    }
    for (i = 0; i < 3; i++) {
        at[i] = v.position[i] - l->offset[i];
    }
    object_place(index, at, r.angle);
}

void lift_tick(void)
{
    int i;

    for (i = 0; i < MODEL_LIFTS; i++) {
        if (s_model_lifts[i].used) {
            model_lift_tick(&s_model_lifts[i]);
        }
    }
    for (i = 0; i < LIFTS_MAX; i++) {
        if (s_lifts[i].moving) {
            if (object_address(i) == 0) {
                s_lifts[i].moving = 0;
            } else {
                lift_step(i);
            }
        }
    }
    for (i = 0; i < LIFTS_MAX; i++) {
        if (s_lifts[i].riding) {
            if (object_address(i) == 0) {
                s_lifts[i].riding = 0;
            } else {
                ride(i);
            }
        }
    }
}

void lift_leave_scene(void)
{
    memset(s_lifts, 0, sizeof(s_lifts));
    memset(s_model_lifts, 0, sizeof(s_model_lifts));
}
