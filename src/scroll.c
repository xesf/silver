/*
 * scroll.c - the scripts' hold on the view (scroll.h).
 */

#include <math.h>
#include <string.h>

#include "camera.h"
#include "script.h"
#include "scroll.h"

#define NATIVE_SCROLL_DONE 94           /* 0x0044B574 */
#define NATIVE_SCROLL_TO_POINT 255      /* 0x0044AFD4 */
#define NATIVE_SCROLL_TO 256            /* 0x0044B058 */
#define NATIVE_SCROLL_TO_POINT_AT 287   /* 0x0044B11C */
#define NATIVE_SCROLL_TO_AT 288         /* 0x0044B0B8 */
#define NATIVE_VIEW_AT 275              /* 0x004B8750 */
#define ORIGINAL_VIEW_WIDTH 640         /* 0x004B876B */
#define ORIGINAL_VIEW_HEIGHT 480        /* 0x004B8784 */

#define SPEED_DEFAULT 4.0f              /* 0x40800000 */
#define SPEED_UNIT (1.0f / 65536)       /* 0x0057C5B4, 0x0057C5B8: 16.16 */
#define MARGIN 120                      /* 0x00562DA0 (240) / 2 */
#define SPEED_UP 0.1f                   /* 0x0057C5D0, 0x0057C600 */
#define SLOW_DOWN 0.05f                 /* 0x0057C5D8, 0x0057C5E0 */
#define SHAKE_LEAST 0.2f                /* 0x00562DF0: under it, it is over */
#define SHAKE_KEEPS 0.9f                /* 0x00562DEC at first */
#define SHAKE_EVERY 2                   /* ours: ticks a step, where the original steps each frame */
#define STOP_BELOW 0.5f                 /* 0x0057C5E8, 0x0057C5F0 */

static struct {
    int held;                           /* +0x74 */
    int own;                            /* +0x68 points at 0x005D6FC8: a point copied */
    float point[3];                     /* 0x005D6FC8 */
    u32 position;                       /* or a position in script memory */
    float speed;                        /* 0x00562DAC */
    float vx, vy;                       /* +0x78, +0x7C */
    int corner_set;                     /* engine function 275 called */
    float corner[2];                    /* 0x005D6FDC, 0x005D6FE0 */
    float shake;                        /* 0x00562DE4, pixels; 0 none */
    float shaken;                       /* how far down it has the view */
    int shake_step;                     /* 0x00562DE8, quarter turns */
} s;
static float s_shake_keeps = SHAKE_KEEPS;

void scroll_shake(float pixels)
{
    s.shake = pixels;
}

void scroll_shake_keeps(float share)
{
    s_shake_keeps = share;
}

/* silver.exe 0x0044B5EA: down by the sine of a quarter turn more each
 * step, on top of where the last left the view. Ours: kept apart from
 * the view's own place, so it ends where it began. */
void scroll_shake_tick(u32 tick)
{
    static const float SINE[4] = { 0, 1, 0, -1 };

    if (s.shake <= 0 || tick % SHAKE_EVERY != 0) {
        return;
    }
    s.shake_step = (s.shake_step + 1) % 4;
    s.shaken += SINE[s.shake_step] * s.shake;
    s.shake *= s_shake_keeps;
    if (s.shake < SHAKE_LEAST) {
        s.shake = s.shaken = 0;
        s.shake_step = 0;
    }
}

float scroll_shaken(void)
{
    return s.shaken;
}

void scroll_reset(void)
{
    memset(&s, 0, sizeof(s));
}

int scroll_held(void)
{
    return s.held;
}

/* One axis (0x0044B1D1 .. 0x0044B306): the speed toward `at` from the
 * view's middle. */
static float axis(float v, float at, float middle)
{
    if (at - MARGIN > middle) {
        v += SPEED_UP;
        return v > s.speed ? s.speed : v;
    }
    if (at + MARGIN < middle) {
        v -= SPEED_UP;
        return v < -s.speed ? -s.speed : v;
    }
    v += v > 0 ? -SLOW_DOWN : SLOW_DOWN;
    return fabsf(v) < STOP_BELOW ? 0 : v;
}

/* silver.exe 0x0044B1A4 */
int scroll_tick(const struct camera *cam, int view_width, int view_height, float *x, float *y,
                float max_x, float max_y)
{
    const u8 *p;
    float world[3], sx, sy, depth;
    int i;

    if (!s.held) {
        return 0;
    }
    if (s.own) {
        memcpy(world, s.point, sizeof(world));
    } else if ((p = script_memory(s.position, 12)) != NULL) {
        for (i = 0; i < 3; i++) {
            world[i] = rd_f32(p + 4 * i);
        }
    } else {
        s.held = 0;
        return 0;
    }
    if (cam == NULL || !camera_project(cam, world, &sx, &sy, &depth)) {
        s.held = 0;
        return 0;
    }
    /* The original's middle is 320, 240: its view was 640 x 480. */
    s.vx = axis(s.vx, (float)(int)sx, *x + (float)view_width * 0.5f);
    s.vy = axis(s.vy, (float)(int)sy, *y + (float)view_height * 0.5f);
    *x += s.vx;
    *y += s.vy;
    *x = *x < 0 ? 0 : *x > max_x ? max_x : *x;
    *y = *y < 0 ? 0 : *y > max_y ? max_y : *y;
    if ((*x == 0 || *x == max_x || s.vx == 0) && (*y == 0 || *y == max_y || s.vy == 0)) {
        s.held = 0;
        s.vx = s.vy = 0;
    }
    return 1;
}

int scroll_take_corner(int view_width, int view_height, float *x, float *y)
{
    if (!s.corner_set) {
        return 0;
    }
    s.corner_set = 0;
    /* Ours: the same middle as the original's 640 x 480 view. */
    *x = s.corner[0] + (float)(ORIGINAL_VIEW_WIDTH - view_width) * 0.5f;
    *y = s.corner[1] + (float)(ORIGINAL_VIEW_HEIGHT - view_height) * 0.5f;
    return 1;
}

static void hold_point(s32 at, float speed)
{
    const u8 *p = script_memory((u32)at, 12);
    int i;

    if (p == NULL) {
        return;
    }
    for (i = 0; i < 3; i++) {
        s.point[i] = (float)(s32)rd_u32(p + 4 * i);
    }
    s.own = 1;
    s.speed = speed;
    s.held = 1;
}

static void hold_position(s32 at, float speed)
{
    s.position = (u32)at;
    s.own = 0;
    s.speed = speed;
    s.held = 1;
}

/* silver.exe 0x0044B574: f94(), whether the scripts do not hold the view. */
static s32 native_scroll_done(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return !s.held;
}

/* silver.exe 0x0044AFD4: f255(point), three whole numbers. */
static s32 native_scroll_to_point(s32 at, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    hold_point(at, SPEED_DEFAULT);
    return 0;
}

/* silver.exe 0x0044B058: f256(position), three floats that may move. */
static s32 native_scroll_to(s32 at, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    hold_position(at, SPEED_DEFAULT);
    return 0;
}

/* silver.exe 0x0044B11C: f287(point, speed). */
static s32 native_scroll_to_point_at(s32 at, s32 speed, s32 c, s32 d)
{
    (void)c;
    (void)d;
    hold_point(at, (float)speed * SPEED_UNIT);
    return 0;
}

/* silver.exe 0x0044B0B8: f288(position, speed). */
static s32 native_scroll_to_at(s32 at, s32 speed, s32 c, s32 d)
{
    (void)c;
    (void)d;
    hold_position(at, (float)speed * SPEED_UNIT);
    return 0;
}

/* silver.exe 0x004B8750 view_set_corner: f275(x, y), the view's top
 * left corner in the background, at least 0 and at most the
 * background's size less 640 x 480 (the caller clamps; ours, the game
 * on taking it). Not done: its Direct3D texture rebuild (0x0055CFC8). */
static s32 native_view_at(s32 x, s32 y, s32 c, s32 d)
{
    (void)c;
    (void)d;
    s.corner[0] = (float)(x < 0 ? 0 : x);
    s.corner[1] = (float)(y < 0 ? 0 : y);
    s.corner_set = 1;
    return 0;
}

void scroll_init_natives(void)
{
    script_set_native(NATIVE_VIEW_AT, native_view_at);
    script_set_native(NATIVE_SCROLL_DONE, native_scroll_done);
    script_set_native(NATIVE_SCROLL_TO_POINT, native_scroll_to_point);
    script_set_native(NATIVE_SCROLL_TO, native_scroll_to);
    script_set_native(NATIVE_SCROLL_TO_POINT_AT, native_scroll_to_point_at);
    script_set_native(NATIVE_SCROLL_TO_AT, native_scroll_to_at);
}
