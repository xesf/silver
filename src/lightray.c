/*
 * lightray.c - rays of light (lightray.h): thin triangles, bright at
 * the orb and nothing at their tip, that grow, turn and shrink.
 */

#include <math.h>
#include <string.h>

#include "actors.h"
#include "blend.h"
#include "clock.h"
#include "ground.h"
#include "lightray.h"
#include "object.h"
#include "script.h"

#define RAYS 15                         /* +0x84 of kind 1 */
#define RAYS_MOST 30                    /* ours: of any; what the kinds ask for */
#define GENS_MAX 8                      /* ours: at once */
#define FOR_EVER (-1)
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

/* What a maker gives its rays (+0x88 .. +0xA4): ranges, and the shade at
 * their tip and at the point. */
struct gen_kind {
    int count;
    int long_min, long_max, wide_min, wide_max, life_min, life_max;
    int shade_tip, shade;
};
static const struct gen_kind ORB_ON_GROUND = { RAYS, 100, 200, 5, 15, 40, 80, 0, 15 };

static struct ray {
    int life, age;                      /* +0xCC, +0xC8 */
    float length, wide;                 /* +0x104, +0x108 */
    float axis[2][3];                   /* +0xD4, +0xE0 */
    int turn[2], step[2];               /* +0xF0, +0xF8 */
    int spin, spin_step;                /* +0xEC, +0x100: how wide it is seen */
} s_rays[GROUND_MAX][RAYS];
static u32 s_ticks[GROUND_MAX];

static struct gen {
    int used, kind, follow;
    u32 address, words;
    float at[3];
    int age, life;                      /* +0x78, +0x7C */
    struct gen_kind now;
    struct ray rays[RAYS_MOST];         /* life 0: none */
} s_gens[GENS_MAX];

#define SPELL_LIFE 300                  /* 0x0041F8C5 */
#define BRIGHTNESS_ONE 65536.0f
#define NATIVE_BRIGHTNESS 243           /* 0x0043A428 */
#define NATIVE_LIGHTGEN 158             /* 0x004204F4 */
#define BONE 1

static void begin(struct ray *r, const struct gen_kind *g)
{
    int i, k;

    memset(r, 0, sizeof(*r));
    r->length = (float)clock_random_range(g->long_min, g->long_max + 1);
    r->wide = (float)clock_random_range(g->wide_min, g->wide_max + 1);
    r->life = SLV_MAX(clock_random_range(g->life_min, g->life_max + 1), 1);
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

/* A triangle, a shade at its first corner and another at the others. */
static void triangle(struct render3d_target *t, const float x[3], const float y[3], float shade, float tip)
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

                *p = table[(int)(tip + (1.0f - b - c) * (shade - tip)) * 256 + *p];
            }
        }
    }
}

static void turn_on(struct ray *r, int ticks)
{
    r->turn[0] = (r->turn[0] + r->step[0] * ticks) % FULL_TURN;
    r->turn[1] = (r->turn[1] + r->step[1] * ticks) % FULL_TURN;
    r->spin = (r->spin + r->spin_step * ticks) % FULL_TURN;
}

/* silver.exe 0x00420A8C, what it draws. */
static void draw(const struct ray *r, const struct gen_kind *g, const float at[3], const struct camera *cam, struct render3d_target *t)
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
    triangle(t, x, y, (float)g->shade, (float)g->shade_tip);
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
            begin(r, &ORB_ON_GROUND);
        } else {
            turn_on(r, (int)ticks);
        }
        draw(r, &ORB_ON_GROUND, at, cam, target);
    }
}

void lightray_leave_scene(void)
{
    memset(s_rays, 0, sizeof(s_rays));
    memset(s_ticks, 0, sizeof(s_ticks));
    memset(s_gens, 0, sizeof(s_gens));
}

static void brightness(float share)
{
    script_call(NATIVE_BRIGHTNESS, (s32)(share * BRIGHTNESS_ONE), 0, 0, 0);
}

/* The most of the ranges, and the least half of it (0x0041FD98). */
static void ranges(struct gen_kind *g, int count, float length, float wide, float life)
{
    g->count = SLV_MIN(count, RAYS_MOST);
    g->long_max = (int)length;
    g->long_min = g->long_max / 2;
    g->wide_max = (int)wide;
    g->wide_min = g->wide_max / 2;
    g->life_max = (int)life;
    g->life_min = g->life_max / 2;
}

/* silver.exe 0x0041FC5F: the spell's light grows, bursts and dies. */
static void spell_step(struct gen *g)
{
    float t = (float)g->age / (float)g->life, u;

    if (t < 0.4f) {
        u = t / 0.4f;
        ranges(&g->now, (int)(1.0f + 29.0f * u), 200.0f + 800.0f * u, 2.0f + 48.0f * u, 60.0f - 30.0f * u);
        brightness(1.0f + 2.0f * u);
    } else if (t < 0.5f) {
        u = (t - 0.4f) / 0.1f;
        ranges(&g->now, 30, 1000.0f + 2000.0f * u, 50.0f + 50.0f * u, 30.0f + 30.0f * u);
        brightness(3.0f + 12.0f * u);
    } else if (t < 0.6f) {
        u = (t - 0.5f) / 0.1f;
        ranges(&g->now, (int)(30.0f - 10.0f * u), 3000.0f - 1000.0f * u, 100.0f - 85.0f * u, 60.0f + 30.0f * u);
        brightness(15.0f - 6.0f * u);
    } else {
        u = (t - 0.6f) / 0.4f;
        ranges(&g->now, (int)(20.0f - 20.0f * u), 2000.0f - 1500.0f * u, 15.0f - 10.0f * u, 90.0f - 89.0f * u);
        brightness(9.0f - 8.0f * u);
    }
}

/* silver.exe 0x0041F808 */
int lightgen_start(int kind, const float at[3], int follow, u32 words)
{
    static const struct { int kind; struct gen_kind g; } KINDS[] = {
        { LIGHTGEN_SPELL, { 0, 0, 0, 0, 0, 0, 0, 0, 15 } },
        { LIGHTGEN_SCRIPT, { 0, 0, 0, 0, 0, 0, 0, 0, 15 } },
        { LIGHTGEN_APOCALYPSE, { 15, 1000, 1500, 100, 150, 120, 240, 16, 36 } },
        { LIGHTGEN_ORB, { 15, 300, 450, 60, 90, 50, 100, 0, 15 } },
        { LIGHTGEN_BURST, { 30, 1000, 1500, 100, 200, 40, 80, 74, 86 } }
    };
    struct gen *g;
    int i, k;

    for (k = 0; k < (int)(sizeof(KINDS) / sizeof(KINDS[0])) && KINDS[k].kind != kind; k++) {
    }
    for (i = 0; i < GENS_MAX && s_gens[i].used; i++) {
    }
    if (i == GENS_MAX || k == (int)(sizeof(KINDS) / sizeof(KINDS[0]))) {
        return 0;
    }
    g = &s_gens[i];
    memset(g, 0, sizeof(*g));
    g->used = 1;
    g->kind = kind;
    g->now = KINDS[k].g;
    g->follow = follow;
    g->address = follow >= 0 ? object_address(follow) : 0;
    g->words = words;
    g->life = kind == LIGHTGEN_SPELL ? SPELL_LIFE : FOR_EVER;
    if (at != NULL) {
        memcpy(g->at, at, sizeof(g->at));
    }
    return i + 1;
}

void lightgen_stop(int handle)
{
    if (handle > 0 && handle <= GENS_MAX && s_gens[handle - 1].used) {
        struct gen *g = &s_gens[handle - 1];

        g->life = g->now.life_max + g->age + 2;
        g->now.count = 0;
    }
}

void lightgen_free(int handle)
{
    if (handle > 0 && handle <= GENS_MAX && s_gens[handle - 1].used) {
        if (s_gens[handle - 1].kind == LIGHTGEN_SPELL || s_gens[handle - 1].kind == LIGHTGEN_SCRIPT) {
            brightness(1.0f);
        }
        s_gens[handle - 1].used = 0;
    }
}

/* silver.exe 0x0041FBA4, and 0x00420A8C for each ray. */
void lightray_tick(void)
{
    int i, k, out;

    for (i = 0; i < GENS_MAX; i++) {
        struct gen *g = &s_gens[i];

        if (!g->used) {
            continue;
        }
        if (++g->age >= g->life && g->life != FOR_EVER) {
            lightgen_free(i + 1);
            continue;
        }
        if (g->follow >= 0 && object_address(g->follow) == g->address) {
            actors_bone(g->follow, BONE, g->at);
        }
        if (g->kind == LIGHTGEN_SPELL) {
            spell_step(g);
        } else if (g->kind == LIGHTGEN_SCRIPT) {
            const u8 *p = script_memory(g->words, 28);

            if (p == NULL) {
                g->used = 0;
                continue;
            }
            for (k = 0; k < 3; k++) {
                g->at[k] = (float)rd_s32(p + 4 * k);
            }
            ranges(&g->now, rd_s32(p + 12), (float)rd_s32(p + 16), (float)rd_s32(p + 20), (float)rd_s32(p + 24));
        }
        for (k = out = 0; k < RAYS_MOST; k++) {
            struct ray *r = &g->rays[k];

            if (r->life > 0 && ++r->age >= r->life) {
                r->life = 0;
            }
            if (r->life > 0) {
                turn_on(r, 1);
                out++;
            }
        }
        for (k = 0; k < RAYS_MOST && out < g->now.count; k++) {
            if (g->rays[k].life == 0) {
                begin(&g->rays[k], &g->now);
                out++;
            }
        }
    }
}

void lightray_draw_all(const struct camera *cam, struct render3d_target *target)
{
    int i, k;

    for (i = 0; i < GENS_MAX; i++) {
        for (k = 0; s_gens[i].used && k < RAYS_MOST; k++) {
            if (s_gens[i].rays[k].life > 0) {
                draw(&s_gens[i].rays[k], &s_gens[i].now, s_gens[i].at, cam, target);
            }
        }
    }
}

/* silver.exe 0x004204F4: f158(words). The original answers the maker;
 * nothing asks for it. */
static s32 native_lightgen(s32 words, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    lightgen_start(LIGHTGEN_SCRIPT, NULL, -1, (u32)words);
    return 0;
}

void lightray_init_natives(void)
{
    script_set_native(NATIVE_LIGHTGEN, native_lightgen);
}
