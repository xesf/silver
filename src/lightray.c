/*
 * lightray.c - a light orb's rays (lightray.h): thin triangles, bright at
 * the orb and nothing at their tip, that grow, turn and shrink.
 */

#include <math.h>
#include <string.h>

#include "blend.h"
#include "clock.h"
#include "ground.h"
#include "lightray.h"

#define RAYS 15                         /* +0x84 of kind 1 */
#define LONG_MIN 100                    /* +0x88 .. +0x9C: its ranges */
#define LONG_MAX 200
#define WIDE_MIN 5
#define WIDE_MAX 15
#define LIFE_MIN 40
#define LIFE_MAX 80
#define SHADE 15.0f                     /* +0xA4, at the orb; +0xA0, 0, at the tip */
#define LIGHT 1                         /* 0x005D7D94, of blend.h's lights */
#define AXIS_MOST 10                    /* an axis' parts are 0 .. 10 */
#define FULL_TURN 92160
#define ANGLE (6.2831853f / FULL_TURN)
#define STEP_SHARE 0.7f                 /* 0x0057865C */
#define FROM 0.1f                       /* 0x0057866C: a ray starts this share out */
#define WIDE_X 640.0f                   /* 0x0057867C, 0x00578680 */
#define WIDE_Y 480.0f
#define NEAR_DEPTH 1.0f
#define CATCH_UP 140                    /* ours: no more ticks at once */

static struct ray {
    int life, age;                      /* +0xCC, +0xC8 */
    float length, wide;                 /* +0x104, +0x108 */
    float axis[2][3];                   /* +0xD4, +0xE0 */
    int turn[2], step[2];               /* +0xF0, +0xF8 */
    int spin, spin_step;                /* +0xEC, +0x100: how wide it is seen */
} s_rays[GROUND_MAX][RAYS];
static u32 s_ticks[GROUND_MAX];

static void begin(struct ray *r)
{
    int i, k;

    memset(r, 0, sizeof(*r));
    r->length = (float)clock_random_range(LONG_MIN, LONG_MAX + 1);
    r->wide = (float)clock_random_range(WIDE_MIN, WIDE_MAX + 1);
    r->life = clock_random_range(LIFE_MIN, LIFE_MAX + 1);
    for (i = 0; i < 2; i++) {
        float len = 0;

        for (k = 0; k < 3; k++) {
            r->axis[i][k] = (float)clock_random_range(0, AXIS_MOST + 1);
            len += r->axis[i][k] * r->axis[i][k];
        }
        if (len == 0) {
            r->axis[i][1] = len = 1.0f;
        }
        for (k = 0; k < 3; k++) {
            r->axis[i][k] /= sqrtf(len);
        }
        r->turn[i] = clock_random_range(0, FULL_TURN + 1);
    }
    r->step[0] = (int)((float)clock_random_range(-512, 257) * STEP_SHARE);
    r->step[1] = (int)((float)clock_random_range(-512, 513) * STEP_SHARE);
    r->spin_step = clock_random_range(-512, 513);
}

/* silver.exe 0x00476100: v turned about an axis. */
static void turn(float v[3], const float axis[3], float angle)
{
    float c = cosf(angle), s = sinf(angle), dot = 0, out[3];
    int k;

    for (k = 0; k < 3; k++) {
        dot += v[k] * axis[k];
    }
    for (k = 0; k < 3; k++) {
        int a = (k + 1) % 3, b = (k + 2) % 3;

        out[k] = v[k] * c + (axis[a] * v[b] - axis[b] * v[a]) * s + axis[k] * dot * (1.0f - c);
    }
    memcpy(v, out, sizeof(out));
}

/* A triangle, SHADE at its first corner and 0 at the others. */
static void triangle(struct render3d_target *t, const float x[3], const float y[3])
{
    const u8 *table = blend_table(LIGHT);
    float whole = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    int x0 = (int)SLV_MIN(x[0], SLV_MIN(x[1], x[2])), x1 = (int)SLV_MAX(x[0], SLV_MAX(x[1], x[2])) + 1;
    int y0 = (int)SLV_MIN(y[0], SLV_MIN(y[1], y[2])), y1 = (int)SLV_MAX(y[0], SLV_MAX(y[1], y[2])) + 1;
    int i, j;

    if (whole == 0) {
        return;
    }
    x0 = SLV_MAX(x0, t->clip_x0);
    x1 = SLV_MIN(x1, t->clip_x1);
    y0 = SLV_MAX(y0, t->clip_y0);
    y1 = SLV_MIN(y1, t->clip_y1);
    for (j = y0; j < y1; j++) {
        for (i = x0; i < x1; i++) {
            float px = (float)i + 0.5f, py = (float)j + 0.5f;
            float b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / whole;
            float c = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / whole;

            if (b >= 0 && c >= 0 && b + c <= 1.0f) {
                u8 *p = &t->pixels[(size_t)j * (size_t)t->pitch + (size_t)i];

                *p = table[(int)((1.0f - b - c) * SHADE) * 256 + *p];
            }
        }
    }
}

/* silver.exe 0x00420A8C, what it draws. */
static void draw(const struct ray *r, const float at[3], const struct camera *cam, struct render3d_target *t)
{
    float out = sinf((float)r->age / (float)r->life * 3.1415927f), v[2][3], sx[2], sy[2], z[2], dx, dy, len, w, x[3], y[3];
    int i, k;

    for (i = 0; i < 2; i++) {
        v[i][0] = v[i][2] = 0;
        v[i][1] = r->length * (i == 0 ? FROM : out);
        turn(v[i], r->axis[0], (float)r->turn[0] * ANGLE);
        turn(v[i], r->axis[1], (float)r->turn[1] * ANGLE);
        for (k = 0; k < 3; k++) {
            v[i][k] += at[k];
        }
        if (!camera_project(cam, v[i], &sx[i], &sy[i], &z[i]) || z[i] < NEAR_DEPTH) {
            return;
        }
        sx[i] += (float)t->origin_x;
        sy[i] += (float)t->origin_y;
    }
    dx = sx[1] - sx[0];
    dy = sy[1] - sy[0];
    len = sqrtf(dx * dx + dy * dy);
    if (len <= 0) {
        return;
    }
    w = cosf((float)r->spin * ANGLE) * out * r->wide / z[1] / len;
    x[0] = sx[0];
    y[0] = sy[0];
    x[1] = sx[1] - w * WIDE_Y * dy;
    y[1] = sy[1] + w * WIDE_X * dx;
    x[2] = sx[1] + w * WIDE_Y * dy;
    y[2] = sy[1] - w * WIDE_X * dx;
    triangle(t, x, y);
}

void lightray_draw(int slot, const float at[3], const struct camera *cam, struct render3d_target *target)
{
    u32 ticks;
    int i;

    if (slot < 0 || slot >= GROUND_MAX) {
        return;
    }
    ticks = SLV_MIN(g_tick_count - s_ticks[slot], (u32)CATCH_UP);
    s_ticks[slot] = g_tick_count;
    for (i = 0; i < RAYS; i++) {
        struct ray *r = &s_rays[slot][i];

        r->age += (int)ticks;
        if (r->age >= r->life) {
            begin(r);
        } else {
            r->turn[0] = (r->turn[0] + r->step[0] * (int)ticks) % FULL_TURN;
            r->turn[1] = (r->turn[1] + r->step[1] * (int)ticks) % FULL_TURN;
            r->spin = (r->spin + r->spin_step * (int)ticks) % FULL_TURN;
        }
        draw(r, at, cam, target);
    }
}

void lightray_leave_scene(void)
{
    memset(s_rays, 0, sizeof(s_rays));
    memset(s_ticks, 0, sizeof(s_ticks));
}
