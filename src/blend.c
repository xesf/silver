/*
 * blend.c - the blend tables (blend.h).
 */

#include <string.h>

#include "blend.h"
#include "script.h"

#define PALETTE_SIZE 768
#define COLOURS 256
#define CUBE_STEPS 64                   /* the nearest colours' cube: 6 bits a channel */
#define NOT_KNOWN 0xFFFFu
#define VAR_RAMPS 21                    /* 0x005D7DD8: sprites/alphamap.SCT's list of ramps */
#define RAMP_ROWS 16
#define RAMP_ROW_SIZE 20                /* the strength, three words, the way */
#define RAMP_STRENGTH 0.0625            /* 0x0057D84C */
#define RAMP_DARK 64.0                  /* 0x0057D850 */

/* 0x00467DA8: how much of a value's own colour each light adds. */
static const float LIGHT[BLEND_LIGHTS] = {
    1.5f * 1.0f, 1.3f * 0.875f, 1.1f * 0.75f, 0.9f * 0.625f, 0.7f * 0.5f, 0.5f * 0.375f, 0.3f * 0.25f, 0.3f * 0.125f
};

/* 0x00467DA8: how much of the colour under a value each mix keeps. */
static const float MIX[BLEND_LIGHTS] = { 0.2f, 0.4f, 0.6f, 0.7f, 0.8f, 0.85f, 0.9f, 0.95f };

static u8 s_palette[PALETTE_SIZE];
static int s_have_palette;
static u16 s_nearest[CUBE_STEPS * CUBE_STEPS * CUBE_STEPS]; /* 0x005D7DE0 */
static u8 s_tables[BLEND_COUNT][BLEND_VALUES * COLOURS];
static int s_made[BLEND_COUNT];

void blend_set_palette(const u8 *palette)
{
    if (s_have_palette && memcmp(s_palette, palette, PALETTE_SIZE) == 0) {
        return;
    }
    memcpy(s_palette, palette, PALETTE_SIZE);
    memset(s_nearest, 0xFF, sizeof(s_nearest));
    memset(s_made, 0, sizeof(s_made));
    s_have_palette = 1;
}

static int channel(double c)
{
    return c < 0 ? 0 : c > 255 ? 255 : (int)c;
}

/* The palette's colour nearest to one. Ours: by the squares of the
 * differences, found when first asked for (0x005D7DE0's making is not
 * read). */
static u8 nearest(double r, double g, double b)
{
    int c[3], i, best = 0;
    u16 *known;
    s32 least = 0x7FFFFFFF;

    c[0] = channel(r) >> 2;
    c[1] = channel(g) >> 2;
    c[2] = channel(b) >> 2;
    known = &s_nearest[(c[0] * CUBE_STEPS + c[1]) * CUBE_STEPS + c[2]];
    if (*known != NOT_KNOWN) {
        return (u8)*known;
    }
    for (i = 0; i < COLOURS; i++) {
        s32 dr = s_palette[3 * i] - (c[0] * 4 + 2), dg = s_palette[3 * i + 1] - (c[1] * 4 + 2);
        s32 db = s_palette[3 * i + 2] - (c[2] * 4 + 2), d = dr * dr + dg * dg + db * db;

        if (d < least) {
            least = d;
            best = i;
        }
    }
    *known = (u16)best;
    return (u8)best;
}

/* silver.exe 0x00467F10: the value's colour, dimmed, added. */
static void make_light(u8 *table, float light)
{
    int v, k;

    for (v = 0; v < BLEND_VALUES; v++) {
        const u8 *a = s_palette + 3 * v;

        for (k = 0; k < COLOURS; k++) {
            const u8 *b = s_palette + 3 * k;

            table[v * COLOURS + k] = nearest(a[0] * light + b[0], a[1] * light + b[1], a[2] * light + b[2]);
        }
    }
}

/* silver.exe 0x0046809C: the value's colour and the one under it mixed,
 * the last tinted by the first. */
static void make_mix(u8 *table, float t)
{
    int v, k, c;

    for (v = 0; v < BLEND_VALUES; v++) {
        for (k = 0; k < COLOURS; k++) {
            double out[3];

            for (c = 0; c < 3; c++) {
                double a = s_palette[3 * v + c] / 255.0, b = s_palette[3 * k + c] / 255.0;

                out[c] = ((a + t - t * a) * (b * t) + (1.0 - t) * a) * 255.0;
            }
            table[v * COLOURS + k] = nearest(out[0], out[1], out[2]);
        }
    }
}

/* silver.exe 0x004682BC: sixteen values a ramp. A row is its strength,
 * three words and its way: 0 towards a colour, 1 darker, 2 a colour of
 * the palette, 3 a colour added. Not done: 4 (0x00468718), left as the
 * colour under it. */
static void make_alpha(u8 *table)
{
    u32 list = (u32)script_variable(VAR_RAMPS);
    int ramp, row, k;

    for (k = 0; k < BLEND_VALUES * COLOURS; k++) {
        table[k] = (u8)(k % COLOURS);
    }
    for (ramp = 0; ramp < BLEND_VALUES / RAMP_ROWS; ramp++) {
        const u8 *entry = list != 0 ? script_memory(list + 4u * (u32)ramp, 4) : NULL;
        const u8 *rows = entry != NULL && rd_u32(entry) != 0
                             ? script_memory(rd_u32(entry), RAMP_ROWS * RAMP_ROW_SIZE) : NULL;

        if (rows == NULL) {
            return;
        }
        for (row = 0; row < RAMP_ROWS; row++, rows += RAMP_ROW_SIZE) {
            double t = rd_s32(rows) * RAMP_STRENGTH;
            s32 r = rd_s32(rows + 4), g = rd_s32(rows + 8), b = rd_s32(rows + 12);
            u8 *out = table + (ramp * RAMP_ROWS + row) * COLOURS;

            for (k = 0; k < COLOURS; k++) {
                const u8 *p = s_palette + 3 * k;

                switch (rd_s32(rows + 16)) {
                case 0:
                    out[k] = nearest(r * t + (1 - t) * p[0], g * t + (1 - t) * p[1], b * t + (1 - t) * p[2]);
                    break;
                case 1:
                    out[k] = nearest(p[0] - t * RAMP_DARK, p[1] - t * RAMP_DARK, p[2] - t * RAMP_DARK);
                    break;
                case 2:
                    out[k] = (u8)r;
                    break;
                case 3:
                    out[k] = nearest(p[0] + r * t, p[1] + g * t, p[2] + b * t);
                    break;
                default:
                    break;
                }
            }
        }
    }
}

const u8 *blend_table(int table)
{
    if (table < 0 || table >= BLEND_COUNT) {
        table = BLEND_LIGHTS - 1;
    }
    if (!s_made[table]) {
        if (table == BLEND_ALPHA) {
            make_alpha(s_tables[table]);
        } else if (table >= BLEND_MIXES) {
            make_mix(s_tables[table], MIX[table - BLEND_MIXES]);
        } else {
            make_light(s_tables[table], LIGHT[table]);
        }
        s_made[table] = 1;
    }
    return s_tables[table];
}
