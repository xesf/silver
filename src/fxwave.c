/*
 * fxwave.c - the shock waves and the lightnings (fxwave.h).
 *
 * Both are textured quads of SOLIDTEX, SHADOW and BIGTEX drawn through a blend
 * table (blend.h): the light tables add the texture's colour, the
 * fainter the higher their number. The domes ("hemi", operation 0) are
 * rings of quads up to a point, textured or shaded corner by corner.
 * Not done: 0x00425770, a wave or a dome tilted to a direction, a wave
 * following its maker (flags 0x800000), its hiding by the scene quad by
 * quad, and the glow at a lightning's end.
 */

#include <math.h>
#include <string.h>

#include "banks.h"
#include "blend.h"
#include "clock.h"
#include "fxscript.h"
#include "sprite.h"
#include "fxwave.h"

#define WAVES_MAX 64                    /* ours: at once, of each */
#define BANK_BIGTEX 4
#define BANK_SHADOW 38
#define BANK_SOLIDTEX 42
#define TURN 6.2831853f
#define SEGMENTS_MAX 25
#define SHAKE_LEAST 40                  /* lightning_new, +0x90 and +0x8C: twice how far a point is off the line */
#define SHAKE_MOST 100

/* 0x0055D170: a texture's rectangle: x, y, width, height, and the bank
 * it is in (0x00427249). */
enum { IN_SOLIDTEX, IN_SHADOW, IN_BIGTEX };
static const struct rect {
    int u, v, w, h, bank;
} RECTS[] = {
    { 0, 0, 63, 63, 1 }, { 64, 0, 63, 63, 1 }, { 128, 0, 63, 63, 1 }, { 192, 0, 63, 63, 1 },
    { 0, 64, 63, 63, 1 }, { 64, 64, 63, 63, 1 }, { 128, 64, 63, 63, 1 }, { 192, 64, 63, 63, 1 },
    { 0, 0, 31, 31, 0 }, { 32, 0, 31, 31, 0 }, { 0, 64, 63, 63, 0 }, { 64, 0, 31, 31, 0 },
    { 96, 0, 31, 31, 0 }, { 128, 0, 31, 31, 0 }, { 160, 0, 13, 31, 0 }, { 174, 0, 17, 31, 0 },
    { 192, 0, 31, 31, 0 }, { 224, 0, 31, 31, 0 }, { 0, 32, 31, 31, 0 }, { 32, 32, 31, 31, 0 },
    { 64, 32, 31, 31, 0 }, { 96, 32, 31, 31, 0 }, { 128, 32, 31, 31, 0 }, { 160, 32, 31, 31, 0 },
    { 192, 32, 31, 31, 0 }, { 224, 32, 31, 31, 0 }, { 160, 0, 13, 3, 0 }, { 160, 4, 13, 3, 0 },
    { 160, 8, 13, 3, 0 }, { 160, 12, 13, 3, 0 }, { 0, 64, 20, 3, 0 }, { 32, 64, 3, 20, 0 },
    { 96, 64, 63, 31, 0 }, { 0, 96, 31, 15, 0 }, { 192, 64, 31, 31, 0 }, { 192, 96, 63, 31, 0 },
    { 0, 128, 31, 31, 0 }, { 32, 128, 31, 31, 0 }, { 64, 128, 31, 31, 0 }, { 96, 128, 31, 31, 0 },
    { 128, 128, 31, 31, 0 }, { 160, 128, 31, 31, 0 }, { 192, 128, 31, 31, 0 }, { 224, 128, 31, 31, 0 },
    { 0, 0, 63, 63, 2 }, { 64, 0, 63, 63, 2 }, { 128, 0, 63, 63, 2 }, { 192, 0, 63, 63, 2 },
    { 0, 64, 63, 63, 2 }, { 64, 64, 63, 63, 2 }, { 128, 64, 63, 63, 2 }, { 192, 64, 63, 63, 2 },
    { 0, 160, 31, 16, 0 }, { 32, 160, 31, 16, 0 }, { 64, 160, 31, 16, 0 }, { 96, 160, 31, 16, 0 },
    { 128, 160, 31, 16, 0 }, { 160, 160, 31, 16, 0 }, { 192, 160, 31, 16, 0 }, { 224, 160, 31, 16, 0 },
    { 0, 0, 63, 63, 2 }, { 64, 0, 63, 63, 2 }, { 128, 0, 63, 63, 2 }, { 192, 0, 63, 63, 2 },
    { 0, 64, 63, 63, 2 }, { 64, 64, 63, 63, 2 }, { 128, 64, 63, 63, 2 }, { 192, 64, 63, 63, 2 },
};
#define RECT_COUNT ((int)(sizeof(RECTS) / sizeof(RECTS[0])))
#define RECT_LIGHTNING_THICK 18         /* 0x0055D368 */
#define RECT_LIGHTNING_THIN 30          /* 0x0055D4B8 */

#define WAVE_TILT_WITH_SIZE 0x8u        /* its width and height grow with its radius */
#define WAVE_FADES_IN 0x2u
#define WAVE_FADES_OUT 0x4u
#define WAVE_RISES 0x10u
#define WAVE_LASTS 0x20u                /* until the scene ends */
#define WAVE_AND_NEXT 0x100u            /* the next row's wave too */
#define WAVE_MIRRORED 0x200u
#define WAVE_WIDENS 0x4000u             /* its width grows, not its radius */
#define WAVE_ALPHA 0x8000u              /* through the alpha table, its values moved by the shade */
#define WAVE_ANIMATED 0x10000u
#define WAVE_ANIMATED_AT_RANDOM 0x20000u
#define WAVE_HEIGHT_CENTRED 0x80000u
#define WAVE_WIDTH_CENTRED 0x100000u
/* How it is filled (+0x1C; the switches at 0x0042701C, 0x00423DB5). */
#define TYPE_FLAT 0                     /* one colour of the palette, solid */
#define TYPE_FLAT_BLENDED 2             /* and 1: one value through the table */
#define TYPE_SHADED 5                   /* 3 to 5: a value a corner; 5 solid */
#define TYPE_TEXTURE 6                  /* solid */
#define TYPE_TEXTURE_OUTSIDE 7          /* through the table, its outside only */
#define TYPE_TEXTURE_BOTH 8
#define TYPE_HAZE 9                     /* and 10: the picture behind, some pixels off */
#define SIZE_SHARE 0.2f                 /* 0x0057878C */
#define SHADE_NONE 8.0f                 /* past the faintest light */

/* 0x0055D930: the waves. */
static const struct wave_row {
    float width, first, last;           /* the inner radius from first to last */
    int life, segments;
    float height, height_last;          /* the outer edge's */
    int type, texture, texture_last, texture_ticks, mapping;
    float grows, shrinks;               /* ticks, 0: over its life, never */
    float spin;                         /* degrees a tick */
    float fade, shade;                  /* the ticks of a fade, and the light it is at */
    int rise;
    u32 flags;
} ROWS[] = {
    { 0, 0, 200, 2000, 12, 550, 550, 8, 16, 0, 0, 0, 50, 50, 2, 10, 3, 0, 0x20u },
    { 60, 160, 160, 80, 18, 0, 0, 8, 28, 0, 0, 0, 0, 0, 0, 20, 0, 10, 0x16u },
    { 50, 0, 100, 30, 8, 300, 200, 8, 16, 0, 0, 0, 0, 0, 2, 15, 0, 0, 0x4004u },
    { 150, 10, 500, 40, 24, 0, 0, 8, 16, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x4u },
    { 150, 10, 500, 40, 24, 0, 0, 8, 13, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x4u },
    { 120, 40, 300, 30, 12, 0, 0, 8, 27, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x100004u },
    { 0, 140, 1000, 80, 12, 120, 120, 8, 27, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x180004u },
    { 60, 10, 150, 160, 12, 0, 0, 8, 26, 0, 0, 0, 0, 0, 0, 160, 0, 0, 0x4u },
    { 60, 200, 200, 200, 18, 0, 0, 8, 27, 0, 0, 0, 0, 0, 0, 40, 0, 10, 0x16u },
    { 120, 250, 1250, 75, 18, 0, 0, 8, 13, 0, 0, 1, 0, 0, 0, 10, 0, 0, 0x4u },
    { 120, 10, 200, 32, 12, 60, 60, 8, 13, 0, 0, 1, 0, 0, 0, 32, 0, 6, 0x14u },
    { 100, 100, 500, 60, 12, 75, 0, 8, 13, 0, 0, 0, 0, 0, 2, 30, 0, 0, 0xcu },
    { 50, 10, 70, 140, 12, 150, 220, 8, 16, 0, 0, 0, 20, 20, 1.5, 20, 0, 0, 0x4u },
    { 50, 100, 100, 300, 12, 350, 350, 8, 35, 0, 0, 4, 0, 0, 5, 50, 0, 0, 0x6u },
    { 125, 25, 25, 300, 12, 350, 350, 7, 35, 0, 0, 4, 0, 0, 7, 50, 0, 0, 0x106u },
    { 125, 25, 25, 300, 12, 350, 350, 7, 35, 0, 0, 4, 0, 0, 7, 50, 4, 0, 0x206u },
    { 150, 5, 195, 50, 12, 0, 0, 8, 37, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x40004u },
    { 150, 5, 195, 50, 12, 0, 0, 8, 38, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x40004u },
    { 150, 5, 195, 50, 12, 0, 0, 8, 39, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x40004u },
    { 0, 40, 340, 50, 12, 500, 150, 8, 37, 0, 0, 0, 0, 0, 2, 20, 0, 0, 0x4u },
    { 0, 40, 340, 50, 12, 0, 0, 8, 37, 0, 0, 1, 0, 0, 2, 20, 0, 0, 0x4004u },
    { 100, 40, 540, 25, 12, 0, 0, 8, 37, 0, 0, 1, 0, 0, 2, 10, 0, 0, 0x4u },
    { 120, 5, 195, 50, 12, 0, 0, 8, 42, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x40004u },
    { 60, 75, 200, 30, 8, 75, 0, 8, 13, 0, 0, 0, 0, 0, 2, 10, 0, 0, 0xcu },
    { 150, 5, 100, 25, 12, 75, 75, 8, 42, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x14u },
    { 150, 5, 100, 25, 12, 75, 75, 8, 43, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0x14u },
    { 100, 20, 160, 50, 18, 0, 0, 8, 43, 0, 0, 0, 0, 0, 0, 20, 0, 10, 0x16u },
    { 0, 10, 100, 100, 8, 200, 700, 7, 16, 0, 0, 0, 10, 10, 0, 30, 0, 0, 0x0u },
    { 40, 10, 100, 20, 12, 0, 0, 8, 26, 0, 0, 0, 0, 0, 0, 160, 20480, 0, 0x8000u },
    { 50, 0, 130, 100, 12, 0, 0, 8, 16, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0x404006u },
    { 100, 40, 340, 50, 12, 0, 0, 8, 52, 59, 4, 5, 0, 0, 0, 20, 0, 0, 0x30004u },
    { 100, 52, 442, 50, 12, 0, 0, 8, 52, 59, 4, 5, 0, 0, 0, 20, 0, 0, 0x30004u },
    { 100, 52, 442, 50, 12, 0, 0, 8, 52, 59, 4, 5, 0, 0, 0, 20, 0, 0, 0x70004u },
    { 0, 1, 100, 40, 12, 550, 550, 8, 16, 0, 0, 0, 10, 0, 0, 10, 0, 0, 0x4u },
    { 60, 100, 300, 40, 12, 0, 0, 8, 28, 0, 0, 0, 0, 0, 0, 20, 0, 10, 0x4u },
    { 20, 10, 130, 100, 18, 0, 0, 8, 26, 0, 0, 0, 0, 0, 0, 160, 3, 0, 0x4u },
    { 20, 60, 180, 120, 18, 0, 0, 8, 26, 0, 0, 0, 0, 0, 0, 160, 3, 0, 0x4u },
    { 100, 100, 800, 60, 12, 75, 0, 8, 13, 0, 0, 0, 0, 0, 2, 20, 0, 0, 0xcu },
    { 50, 0, 300, 30, 12, 0, 0, 8, 16, 0, 0, 1, 0, 0, 0, 30, 0, 0, 0x4u },
    { 20, 1, 80, 60, 9, 0, 0, 10, 26, 0, 0, 0, 0, 0, 0, 60, 3, 0, 0x4u },
    { 20, 5, 150, 120, 12, 0, 0, 10, 26, 0, 0, 0, 0, 0, 0, 120, 5, 0, 0x4u },
    { 20, 10, 200, 160, 18, 0, 0, 10, 26, 0, 0, 0, 0, 0, 0, 160, 8, 0, 0x4u },
    { -50, 100, 150, 200, 12, 100, 200, 8, 16, 0, 0, 0, 0, 0, 3, 60, 0, 0, 0x800006u },
    { 60, 40, 140, 25, 12, 0, 0, 8, 52, 59, 4, 5, 0, 0, 0, 10, 0, 0, 0x30004u },
    { 50, 0, 140, 80, 8, 0, 0, 8, 13, 0, 0, 0, 0, 0, 2, 15, 0, 0, 0x4004u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 16, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 16, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 16, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 33, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 33, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 100, 100, 400, 35, 12, 150, 50, 8, 33, 0, 0, 0, 0, 0, 4, 10, 0, 0, 0x4u },
    { 50, 100, 850, 45, 12, 550, 100, 8, 38, 0, 0, 0, 0, 0, 2, 0, 20480, 10, 0x8000u },
    { 400, 250, 3500, 150, 18, 0, 0, 8, 13, 0, 0, 1, 0, 0, 4, 30, 0, 0, 0x4u },
    { 400, 250, 3500, 150, 18, 0, 0, 8, 16, 0, 0, 1, 0, 0, 4, 30, 0, 0, 0x4u },
    { 150, 10, 500, 40, 24, 400, 50, 8, 13, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0x4u },
};
#define ROW_COUNT ((int)(sizeof(ROWS) / sizeof(ROWS[0])))

/* 0x0055EB00: the domes. The flags are the waves' where they are named
 * alike. */
#define DOME_UNDER 0x80u                /* the half under the point, turned half round */
#define DOME_CONE 0x400u                /* a ring over another, as high as its height */
#define DOME_BENT 0x800u                /* its rings off its axis (0x0055D088) */
#define DOME_OPEN 0x1000u               /* no top */
#define DOME_FLAT 0x200000u             /* no height at all */
#define DOME_MAPPING_DISC 3             /* the texture's middle at the top */
#define DOME_SCRIPTS FXSCRIPT_TABLE_3   /* 0x00592AD4: what the row's +0x40 points at */
static const struct dome_row {
    int first, last;                    /* the radius */
    int segments, rings, life;
    float height, widens;               /* a cone's; what is added to its radius a tick */
    int type, texture, texture_last;    /* or the lowest and the highest value */
    float texture_ticks;
    int mapping;
    float spin;                         /* degrees a tick */
    int fade;
    float shade, rise;
    int end;                            /* the script it ends with, or -1 */
    u32 flags;
} DOMES[] = {
    { 100, 200, 8, 4, 400, 0, 0, 8, 34, 0, 0, 3, 1, 0, 0, 0, -1, 0x0u },
    { 100, 200, 8, 4, 400, 0, 0, 6, 34, 0, 0, 3, 1, 0, 0, 0, -1, 0x0u },
    { 100, 200, 8, 4, 40, 0, 0, 7, 34, 0, 0, 3, 1, 30, 0, 0, -1, 0x4u },
    { 100, 200, 8, 4, 80, 0, 0, 7, 34, 0, 0, 3, 0, 60, 0, 0, -1, 0x4u },
    { 230, 230, 8, 4, 400, 0, 0, 1, 23, 0, 0, 3, 1, 0, 0, 0, -1, 0x0u },
    { 130, 230, 8, 4, 40, 0, 0, 1, 17, 0, 0, 3, 0, 30, 0, 0, -1, 0x4u },
    { 200, 200, 8, 4, 400, 0, 0, 3, 1, 15, 0, 3, 1, 50, 4, 0, -1, 0x6u },
    { 200, 200, 8, 4, 400, 0, 0, 4, 1, 16, 0, 3, 1, 0, 0, 0, -1, 0x0u },
    { 200, 350, 10, 5, 150, 0, 0, 7, 34, 0, 0, 3, 2, 120, 0, 0, -1, 0x104u },
    { 200, 350, 10, 5, 150, 0, 0, 7, 34, 0, 0, 3, 2, 120, 0, 0, -1, 0x184u },
    { 240, 390, 10, 5, 150, 0, 0, 3, 16, 29, 0, 3, 3, 60, 3, 0, -1, 0x104u },
    { 240, 390, 10, 5, 150, 0, 0, 3, 16, 29, 0, 3, 3, 60, 3, 0, -1, 0x84u },
    { 100, 300, 10, 5, 180, 0, 0, 7, 16, 0, 0, 3, 2, 60, 0, 0, -1, 0x104u },
    { 100, 300, 10, 5, 180, 0, 0, 7, 16, 0, 0, 3, 2, 60, 0, 0, -1, 0x184u },
    { 140, 340, 10, 5, 180, 0, 0, 3, 74, 82, 0, 3, 3, 60, 3, 0, -1, 0x104u },
    { 140, 340, 10, 5, 180, 0, 0, 3, 74, 82, 0, 3, 3, 60, 3, 0, -1, 0x84u },
    { 25, 125, 12, 5, 100, 350, 2, 7, 35, 0, 0, 4, 15, 30, 0, 0, -1, 0x1d06u },
    { 25, 125, 12, 5, 100, 350, 2, 7, 35, 0, 0, 4, 15, 30, 0, 0, -1, 0x1c86u },
    { 10, 200, 8, 4, 60, 0, 0, 7, 36, 0, 0, 3, 0, 30, 0, 0, -1, 0x4u },
    { 5, 280, 8, 4, 40, 0, 0, 1, 23, 0, 0, 3, 1, 16, 0, 0, -1, 0x4u },
    { 5, 120, 8, 4, 10, 0, 0, 0, 15, 0, 0, 3, 1, 2, 0, 0, -1, 0x4u },
    { 100, 300, 10, 5, 50, 0, 0, 7, 34, 0, 0, 3, 2, 60, 0, 0, -1, 0x4u },
    { 5, 205, 10, 5, 10, 0, 0, 6, 40, 0, 0, 3, 2, 60, 0, 0, -1, 0x4u },
    { 30, 270, 10, 5, 72, 0, 0, 7, 41, 10, 0, 3, 2, 60, 0, 0, -1, 0x4u },
    { 100, 500, 12, 4, 60, 0, 0, 7, 36, 0, 0, 3, 2, 30, 0, 0, -1, 0x4u },
    { 100, 400, 8, 4, 20, 0, 0, 1, 23, 0, 0, 3, 0, 15, 0, 0, -1, 0x4u },
    { 75, 200, 8, 4, 30, 0, 0, 7, 36, 0, 0, 3, 2, 15, 0, 0, -1, 0x4u },
    { 10, 200, 10, 5, 50, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18100u },
    { 10, 200, 10, 5, 50, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18080u },
    { 200, 200, 10, 5, 150, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18100u },
    { 200, 200, 10, 5, 150, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18080u },
    { 200, 10, 10, 5, 30, 0, 0, 8, 44, 51, 4, 3, 1, 0, 16384, 0, -1, 0x18100u },
    { 200, 10, 10, 5, 30, 0, 0, 8, 44, 51, 4, 3, 1, 0, 16384, 0, -1, 0x18080u },
    { 10, 200, 10, 5, 50, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18100u },
    { 10, 200, 10, 5, 50, 0, 0, 8, 44, 51, 4, 3, 2, 0, 16384, 0, -1, 0x18080u },
    { 100, 400, 10, 5, 40, 0, 0, 3, 60, 68, 4, 3, 3, 30, 0, 0, -1, 0x10004u },
    { 0, 80, 8, 4, 30, 0, 0, 3, 3, 15, 4, 3, 3, 0, 20480, 0, -1, 0x18000u },
    { 0, 80, 8, 4, 60, 0, 0, 3, 5, 15, 4, 3, 2, 0, 20480, 5, 6, 0x18110u },
    { 0, 80, 8, 4, 60, 0, 0, 3, 5, 15, 4, 3, 2, 0, 20480, 5, -1, 0x18090u },
    { 80, 80, 8, 4, 4, 0, 0, 0, 15, 0, 0, 3, 0, 0, 0, 5, -1, 0x100u },
    { 80, 80, 8, 4, 4, 0, 0, 0, 15, 0, 0, 3, 0, 0, 0, 0, -1, 0x80u },
    { 100, 400, 10, 5, 40, 0, 0, 3, 60, 82, 4, 3, 3, 30, 0, 0, -1, 0x10004u },
    { 10, 50, 8, 3, 40, 0, 0, 3, 1, 5, 0, 3, 0, 0, 0, 0, -1, 0x0u },
    { 100, 800, 12, 4, 60, 0, 0, 7, 36, 0, 0, 3, 2, 20, 0, 0, -1, 0x4u },
    { 100, 1000, 8, 4, 20, 0, 0, 1, 23, 0, 0, 3, 0, 10, 0, 0, -1, 0x4u },
    { 10, 200, 10, 3, 100, 0, 0, 8, 36, 0, 2, 3, 2, 0, 0, 0, -1, 0x200000u },
    { 200, 10, 10, 3, 50, 0, 0, 8, 36, 0, 2, 3, 2, 0, 0, 0, -1, 0x200000u },
};
#define DOME_COUNT ((int)(sizeof(DOMES) / sizeof(DOMES[0])))
#define DOME_SEGMENTS_MAX 12
#define DOME_RINGS_MAX 5
#define DOME_POINTS_MAX (DOME_SEGMENTS_MAX * DOME_RINGS_MAX + 1)

/* 0x0055D088: x and z of each ring of a bent cone, the top's first. */
static const float DOME_BEND[DOME_RINGS_MAX][2] = { { 24, -9 }, { 24, -4 }, { -17, 11 }, { 0, 2 }, { 0, 8 } };

enum { GROWS, HOLDS, SHRINKS };

static struct dome {
    const struct dome_row *row;         /* NULL: free */
    float at[3];
    float radius, wider, turn, shade, shade_step;
    int left, texture, texture_tick;
    int value[DOME_POINTS_MAX], way[DOME_POINTS_MAX];   /* +0xA4: a shaded one's corners */
} s_domes[WAVES_MAX];

/* What the demon opens in the floor (0x00422A50, row 1 of 0x0055E984). */
#define PIT_RADIUS 70.0f
#define PIT_TICKS 140
#define PIT_SEGMENTS 12
#define PIT_COLOUR 1
static struct pit {
    float at[3];
    int left;
} s_pits[WAVES_MAX];

static struct wave {
    const struct wave_row *row;         /* NULL: free */
    float at[3];
    float radius, width, height, turn, shade;
    float grow, height_grow, shade_step;
    int stage;                          /* +0xDD */
    int left;
    int texture, texture_tick;
} s_waves[WAVES_MAX];

static struct bolt {
    int left;                           /* 0: free */
    int width, low;
    float from[3], to[3];
    int segments;
    float points[SEGMENTS_MAX + 1][3];
} s_bolts[WAVES_MAX];

/* silver.exe 0x004239BC shockwave_new */
void fxwave_start(int row, const float at[3])
{
    const struct wave_row *r;
    struct wave *w;
    int i;

    if (row < 0 || row >= ROW_COUNT) {
        return;
    }
    r = &ROWS[row];
    if ((r->flags & WAVE_AND_NEXT) != 0) {
        fxwave_start(row + 1, at);
    }
    for (i = 0; i < WAVES_MAX && s_waves[i].row != NULL; i++) {
    }
    if (i == WAVES_MAX) {
        return;
    }
    w = &s_waves[i];
    memset(w, 0, sizeof(*w));
    w->row = r;
    memcpy(w->at, at, sizeof(w->at));
    w->radius = r->first;
    w->width = r->width;
    w->height = r->height;
    w->left = r->life;
    w->stage = r->grows > 0 ? GROWS : HOLDS;
    w->grow = (r->last - r->first) / (r->grows > 0 ? r->grows : (float)r->life);
    w->height_grow = (r->height_last - r->height) / (float)r->life;
    w->shade = r->shade;
    if ((r->flags & (WAVE_FADES_IN | WAVE_FADES_OUT)) != 0 && r->fade > 0) {
        w->shade_step = r->type >= TYPE_HAZE ? -r->shade / r->fade : (SHADE_NONE - r->shade) / r->fade;
        if ((r->flags & WAVE_FADES_IN) != 0) {
            w->shade = SHADE_NONE;
        }
    }
    w->texture = r->texture;
    if ((r->flags & WAVE_ANIMATED_AT_RANDOM) != 0) {
        w->texture = clock_random_range(r->texture, r->texture_last + 1);
    }
}

/* silver.exe 0x00424358, 0x004253B8 and 0x00425124 */
static void wave_step(struct wave *w)
{
    const struct wave_row *r = w->row;

    if ((r->flags & WAVE_TILT_WITH_SIZE) != 0 && r->first > 0) {
        float size = w->radius / r->first * SIZE_SHARE + 1.0f;

        w->width = r->width * size;
        w->height = r->height * size;
    }
    if ((r->flags & WAVE_ALPHA) == 0) {
        if ((r->flags & WAVE_FADES_IN) != 0 && (float)w->left >= (float)r->life - r->fade) {
            w->shade = SLV_MAX(w->shade - w->shade_step, 0.0f);
        }
        if ((r->flags & WAVE_FADES_OUT) != 0 && (float)w->left <= r->fade) {
            w->shade = SLV_MAX(SLV_MIN(w->shade + w->shade_step, (float)(BLEND_LIGHTS - 1)), 0.0f);
        }
    }
    w->turn += r->spin * TURN / 360.0f;
    w->height += w->height_grow;
    if ((r->flags & WAVE_RISES) != 0) {
        w->at[1] += (float)r->rise;
    }
    if ((r->flags & WAVE_WIDENS) != 0) {
        w->width += w->grow;
    } else if (w->stage == SHRINKS) {
        w->radius += (r->first - r->last) / r->shrinks;
    } else {
        w->radius += w->grow;
        if (w->stage == GROWS && (float)w->left < (float)r->life - r->grows) {
            w->stage = HOLDS;
            w->grow = 0;
        } else if (w->stage == HOLDS && r->shrinks > 0 && (float)w->left <= r->shrinks) {
            w->stage = SHRINKS;
        }
    }
    if ((r->flags & WAVE_LASTS) == 0) {
        w->left--;
    }
    if (w->left <= 0) {
        w->row = NULL;
        return;
    }
    if ((r->flags & WAVE_ANIMATED) != 0 && ++w->texture_tick >= r->texture_ticks) {
        w->texture_tick = 0;
        if (++w->texture > r->texture_last) {
            w->texture = r->texture;
        }
    }
}

/* silver.exe 0x00426E18 ("hemi"): a dome of a row at a point. */
void fxwave_dome(int row, const float at[3])
{
    const struct dome_row *r;
    struct dome *d;
    int i;

    if (row < 0 || row >= DOME_COUNT) {
        return;
    }
    r = &DOMES[row];
    if ((r->flags & WAVE_AND_NEXT) != 0) {
        fxwave_dome(row + 1, at);
    }
    for (i = 0; i < WAVES_MAX && s_domes[i].row != NULL; i++) {
    }
    if (i == WAVES_MAX) {
        return;
    }
    d = &s_domes[i];
    memset(d, 0, sizeof(*d));
    d->row = r;
    memcpy(d->at, at, sizeof(d->at));
    d->radius = (float)r->first;
    d->left = r->life;
    d->turn = (r->flags & DOME_UNDER) != 0 ? TURN / 2 : 0;
    d->shade = r->shade;
    d->texture = r->texture;
    if ((r->flags & WAVE_ANIMATED_AT_RANDOM) != 0) {
        d->texture = clock_random_range(r->texture, r->texture_last + 1);
    }
    if ((r->flags & (WAVE_FADES_IN | WAVE_FADES_OUT)) != 0 && r->fade > 0) {
        d->shade_step = (SHADE_NONE - r->shade) / (float)r->fade;
        if ((r->flags & WAVE_FADES_IN) != 0) {
            d->shade = SHADE_NONE;
        }
    }
    for (i = 0; r->type > TYPE_FLAT_BLENDED && r->type <= TYPE_SHADED && i < DOME_POINTS_MAX; i++) {
        d->value[i] = clock_random_range(r->texture, r->texture_last + 1);
        d->way[i] = clock_random_range(0, 2) ? 1 : -1;
    }
}

/* silver.exe 0x00427B2C, 0x00425294 and 0x00429330. */
static void dome_step(struct dome *d)
{
    const struct dome_row *r = d->row;
    int i;

    if ((r->flags & WAVE_RISES) != 0) {
        d->at[1] += r->rise;
    }
    if (--d->left <= 0) {
        d->row = NULL;
        if (r->end >= 0) {              /* "Hemisphere death" */
            fxscript_start(DOME_SCRIPTS, r->end, d->at, -1);
        }
        return;
    }
    if ((r->flags & WAVE_ALPHA) == 0) {
        if ((r->flags & WAVE_FADES_IN) != 0 && d->left >= r->life - r->fade) {
            d->shade = SLV_MAX(d->shade - d->shade_step, 0.0f);
        }
        if ((r->flags & WAVE_FADES_OUT) != 0 && d->left <= r->fade) {
            d->shade = SLV_MIN(d->shade + d->shade_step, (float)(BLEND_LIGHTS - 1));
        }
    }
    d->turn += r->spin * TURN / 360.0f;
    d->radius += (float)(r->last - r->first) / (float)r->life;
    d->wider += r->widens;
    if ((r->flags & WAVE_ANIMATED) == 0 || ++d->texture_tick < (int)r->texture_ticks) {
        return;
    }
    d->texture_tick = 0;
    if (r->type >= TYPE_TEXTURE) {
        if (++d->texture > r->texture_last) {
            d->texture = r->texture;
        }
        return;
    }
    for (i = 0; i < DOME_POINTS_MAX; i++) {
        d->value[i] += d->way[i];
        if (d->value[i] < r->texture) {
            d->value[i] = r->texture + 1;
            d->way[i] = 1;
        }
        if (d->value[i] > r->texture_last) {
            d->value[i] = r->texture_last - 1;
            d->way[i] = -1;
        }
    }
}

/* silver.exe 0x00422A50 */
void fxwave_pit(const float at[3])
{
    int i;

    for (i = 0; i < WAVES_MAX && s_pits[i].left > 0; i++) {
    }
    if (i < WAVES_MAX) {
        memcpy(s_pits[i].at, at, sizeof(s_pits[i].at));
        s_pits[i].left = PIT_TICKS;
    }
}

/* silver.exe 0x0050B494: a lightning's points, off its line at random
 * but for its ends. */
static void bolt_shake(struct bolt *b)
{
    float d[3], a[3], c[3], len, flat;
    int i, k;

    for (k = 0; k < 3; k++) {
        d[k] = b->to[k] - b->from[k];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len <= 0) {
        len = 1;
    }
    for (k = 0; k < 3; k++) {
        d[k] /= len;
    }
    flat = sqrtf(d[0] * d[0] + d[2] * d[2]);
    /* Two ways across it. */
    a[0] = flat > 0.001f ? d[2] / flat : 1.0f;
    a[1] = 0;
    a[2] = flat > 0.001f ? -d[0] / flat : 0;
    c[0] = d[1] * a[2] - d[2] * a[1];
    c[1] = d[2] * a[0] - d[0] * a[2];
    c[2] = d[0] * a[1] - d[1] * a[0];
    for (i = 0; i <= b->segments; i++) {
        float along = len * (float)i / (float)b->segments, x = 0, y = 0;

        if (i != 0 && i != b->segments) {
            x = (float)(clock_random_range(SHAKE_LEAST, SHAKE_MOST) / 2) * (clock_random_range(0, 2) ? -1.0f : 1.0f);
            y = (float)(clock_random_range(SHAKE_LEAST, SHAKE_MOST) / 2) * (clock_random_range(0, 2) ? -1.0f : 1.0f);
        }
        for (k = 0; k < 3; k++) {
            b->points[i][k] = b->from[k] + d[k] * along + a[k] * x + c[k] * y;
        }
    }
}

/* silver.exe 0x0050AB00 lightning_new. Not done: the scene cutting it. */
void fxwave_lightning(const float from[3], const float to[3], int width, int ticks, int low)
{
    struct bolt *b;
    float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
    int i;

    for (i = 0; i < WAVES_MAX && s_bolts[i].left > 0; i++) {
    }
    if (i == WAVES_MAX || ticks <= 0) {
        return;
    }
    b = &s_bolts[i];
    memset(b, 0, sizeof(*b));
    b->left = ticks;
    b->width = width;
    b->low = low;
    memcpy(b->from, from, sizeof(b->from));
    memcpy(b->to, to, sizeof(b->to));
    i = (int)(sqrtf(dx * dx + dy * dy + dz * dz) / 1500.0f * 15.0f);    /* 0x0050B0DC */
    b->segments = i < 8 ? 8 : i > SEGMENTS_MAX ? SEGMENTS_MAX : i;
    bolt_shake(b);
}

void fxwave_tick(void)
{
    int i;

    for (i = 0; i < WAVES_MAX; i++) {
        if (s_waves[i].row != NULL) {
            wave_step(&s_waves[i]);
        }
        if (s_bolts[i].left > 0 && --s_bolts[i].left > 0) {
            bolt_shake(&s_bolts[i]);
        }
        if (s_domes[i].row != NULL) {
            dome_step(&s_domes[i]);
        }
        if (s_pits[i].left > 0) {
            s_pits[i].left--;
        }
    }
}

void fxwave_leave_scene(void)
{
    memset(s_waves, 0, sizeof(s_waves));
    memset(s_bolts, 0, sizeof(s_bolts));
    memset(s_domes, 0, sizeof(s_domes));
    memset(s_pits, 0, sizeof(s_pits));
}

struct corner {
    float x, y, u, v;
};

/* What a triangle is filled with: a bank's first picture, through a
 * blend table (or NULL, as it is); the value 0 is not drawn, and `moved`
 * is added to the others. */
struct paint {
    const struct sprite_frame *f;       /* NULL: the corners' u is the value */
    const u8 *table;
    int moved;
    int haze;                           /* the frame itself, u and v pixels off (0x00405314) */
};

static void triangle(const struct corner *a, const struct corner *b, const struct corner *c, const struct paint *paint,
                     struct render3d_target *t)
{
    const struct sprite_frame *f = paint->f;
    float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    float fx0 = SLV_MIN(a->x, SLV_MIN(b->x, c->x)), fx1 = SLV_MAX(a->x, SLV_MAX(b->x, c->x));
    float fy0 = SLV_MIN(a->y, SLV_MIN(b->y, c->y)), fy1 = SLV_MAX(a->y, SLV_MAX(b->y, c->y));
    int x0, x1, y0, y1, x, y;

    if (fabsf(area) < 0.01f || fx1 < (float)t->clip_x0 || fx0 > (float)t->clip_x1 || fy1 < (float)t->clip_y0
        || fy0 > (float)t->clip_y1) {
        return;
    }
    x0 = SLV_MAX((int)floorf(SLV_MAX(fx0, -1.0f)), t->clip_x0);
    y0 = SLV_MAX((int)floorf(SLV_MAX(fy0, -1.0f)), t->clip_y0);
    x1 = (int)SLV_MIN(ceilf(fx1), (float)t->clip_x1);
    y1 = (int)SLV_MIN(ceilf(fy1), (float)t->clip_y1);
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float wb = ((px - a->x) * (c->y - a->y) - (py - a->y) * (c->x - a->x)) / area;
            float wc = ((b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x)) / area;
            int u, v, value;

            /* One side of a shared edge only: it must not blend twice. */
            if (wb < 0 || wc <= 0 || wb + wc >= 1) {
                continue;
            }
            u = (int)(a->u + wb * (b->u - a->u) + wc * (c->u - a->u));
            v = (int)(a->v + wb * (b->v - a->v) + wc * (c->v - a->v));
            if (paint->haze) {
                u = SLV_MIN(x + u, t->clip_x1 - 1);
                v = SLV_MIN(y + v, t->clip_y1 - 1);
                t->pixels[(size_t)y * (size_t)t->pitch + (size_t)x] = t->pixels[(size_t)v * (size_t)t->pitch + (size_t)u];
                continue;
            }
            if (f == NULL) {
                value = u;
            } else if (u < 0 || v < 0 || u >= f->width || v >= f->height
                       || (value = f->pixels[(size_t)v * (size_t)f->width + (size_t)u]) == 0) {
                continue;
            }
            value += paint->moved;
            if (value >= 0 && value < BLEND_VALUES) {
                u8 *p = &t->pixels[(size_t)y * (size_t)t->pitch + (size_t)x];

                *p = paint->table != NULL ? paint->table[value * 256 + *p] : (u8)value;
            }
        }
    }
}

static const struct sprite_frame *texture_of(int which)
{
    static const struct { int bank; const char *name; } BANKS[] = {
        { BANK_SOLIDTEX, "SOLIDTEX" }, { BANK_SHADOW, "SHADOW" }, { BANK_BIGTEX, "BIGTEX" }
    };
    const struct sprite_bank *b = banks_get(BANKS[which].bank);

    if (b == NULL) {
        banks_load(BANKS[which].name);
        b = banks_get(BANKS[which].bank);
    }
    return b != NULL && b->frame_count > 0 && b->frames[0].pixels != NULL ? &b->frames[0] : NULL;
}

/* The four corners' places in the texture (0x00424D10): the next
 * segment's inner and outer edge, then this one's outer and inner. */
static void map_quad(const struct wave_row *r, const struct rect *q, int i, struct corner p[4])
{
    static const u8 MAPS[6][4][2] = {   /* by the mapping: which side of the rectangle */
        { { 1, 0 }, { 0, 0 }, { 0, 1 }, { 1, 1 } }, { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } },
        { { 1, 1 }, { 0, 1 }, { 0, 0 }, { 1, 0 } }, { { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } },
        { { 1, 1 }, { 1, 0 }, { 0, 0 }, { 0, 1 } }, { { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } }
    };
    float u = (float)q->u, w = (float)q->w;
    int k;

    if (r->mapping == 4) {              /* the rectangle goes once round */
        w = w / (float)r->segments;
        u += w * (float)i;
    }
    for (k = 0; k < 4; k++) {
        p[k].u = u + (MAPS[r->mapping][k][0] ? w : 0);
        p[k].v = (float)q->v + (MAPS[r->mapping][k][1] ? (float)q->h : 0);
    }
}

static int place(const struct camera *cam, const struct render3d_target *t, const float at[3], struct corner *p)
{
    float depth;

    if (!camera_project(cam, at, &p->x, &p->y, &depth)) {
        return 0;
    }
    p->x += (float)t->origin_x;
    p->y += (float)t->origin_y;
    return 1;
}

static void draw_wave(const struct wave *w, const struct camera *cam, struct render3d_target *t)
{
    const struct wave_row *r = w->row;
    const struct rect *q = &RECTS[w->texture];
    int alpha = (r->flags & WAVE_ALPHA) != 0, i, k;
    struct paint paint;
    float inner = w->radius, outer = w->radius + w->width, low = 0, high = w->height;

    paint.f = texture_of(q->bank);
    paint.table = blend_table(alpha ? BLEND_ALPHA : SLV_MIN((int)w->shade, BLEND_LIGHTS - 1));
    paint.moved = alpha ? (int)r->shade / 256 : 0;
    paint.haze = r->type >= TYPE_HAZE;
    if (paint.f == NULL) {
        return;
    }
    if ((r->flags & WAVE_WIDTH_CENTRED) != 0) {
        inner = w->radius - w->width / 2;
        outer = w->radius + w->width / 2;
    }
    if ((r->flags & WAVE_HEIGHT_CENTRED) != 0) {
        low = -w->height / 2;
        high = w->height / 2;
    }
    for (i = 0; i < r->segments; i++) {
        struct corner p[4];
        int seen = 1;

        map_quad(r, q, i, p);
        for (k = 0; k < 4 && paint.haze; k++) {     /* 0x004048A0: the two change places */
            p[k].u = k % 2 == 0 ? w->shade / 2 : w->shade;
            p[k].v = k % 2 == 0 ? w->shade : w->shade / 2;
        }
        for (k = 0; k < 4 && seen; k++) {
            int next = (r->flags & WAVE_MIRRORED) != 0 ? k >= 2 : k < 2, out = k == 1 || k == 2;
            float a = w->turn + TURN * (float)(i + next) / (float)r->segments, d = out ? outer : inner, at[3];

            at[0] = w->at[0] + sinf(a) * d;
            at[1] = w->at[1] + (out ? high : low);
            at[2] = w->at[2] + cosf(a) * d;
            seen = place(cam, t, at, &p[k]);
        }
        if (seen) {
            triangle(&p[0], &p[1], &p[2], &paint, t);
            triangle(&p[0], &p[2], &p[3], &paint, t);
        }
    }
}

/* silver.exe 0x0050BDA4: each segment a band across the screen. */
static void draw_bolt(const struct bolt *b, const struct camera *cam, struct render3d_target *t)
{
    const struct rect *q = &RECTS[b->low ? RECT_LIGHTNING_THIN : RECT_LIGHTNING_THICK];
    struct paint paint = { NULL, NULL, 0, 0 };
    struct corner line[SEGMENTS_MAX + 1] = { { 0, 0, 0, 0 } }, left[SEGMENTS_MAX + 1], right[SEGMENTS_MAX + 1];
    int seen[SEGMENTS_MAX + 1], i;

    paint.f = texture_of(q->bank);
    paint.table = blend_table(0);
    for (i = 0; i <= b->segments; i++) {
        seen[i] = paint.f != NULL && place(cam, t, b->points[i], &line[i]);  /* its top may be behind the eye */
    }
    for (i = 0; i <= b->segments; i++) {
        int first = i > 0 && seen[i - 1] ? i - 1 : i;
        const struct corner *was = &line[first], *is = &line[first == i && i < b->segments ? i + 1 : i];
        float dx = seen[i] ? is->x - was->x : 0, dy = seen[i] ? is->y - was->y : 0, len = sqrtf(dx * dx + dy * dy);
        float nx = len > 0 ? -dy / len : 1.0f, ny = len > 0 ? dx / len : 0;

        left[i].x = line[i].x + nx * (float)b->width;
        left[i].y = line[i].y + ny * (float)b->width;
        right[i].x = line[i].x - nx * (float)b->width;
        right[i].y = line[i].y - ny * (float)b->width;
    }
    for (i = 0; i < b->segments; i++) {
        struct corner p[4];

        if (!seen[i] || !seen[i + 1]) {
            continue;
        }
        p[0] = left[i];
        p[1] = left[i + 1];
        p[2] = right[i + 1];
        p[3] = right[i];
        p[0].u = p[1].u = (float)q->u;  /* its bright core along the line */
        p[2].u = p[3].u = (float)(q->u + q->w);
        p[0].v = p[3].v = (float)q->v;
        p[1].v = p[2].v = (float)(q->v + q->h);
        triangle(&p[0], &p[1], &p[2], &paint, t);
        triangle(&p[0], &p[2], &p[3], &paint, t);
    }
}

/* silver.exe 0x004283A0, 0x004286A8: a dome's point, by its number
 * round and up; the last is its top. */
static void dome_point(const struct dome *d, int ring, int segment, float at[3])
{
    const struct dome_row *r = d->row;
    int under = (r->flags & DOME_UNDER) != 0;
    float turn = d->turn + TURN * (float)segment / (float)r->segments, up, out;

    memcpy(at, d->at, sizeof(d->at));
    if ((r->flags & DOME_CONE) != 0) {
        float share = (float)ring / (float)(r->rings - 1);

        if (ring == r->rings) {
            return;
        }
        out = (float)r->last + d->wider - (float)(r->last - r->first) * share;
        at[0] += cosf(turn) * out;
        at[1] += r->height * (1.0f - share);
        at[2] += sinf(turn) * out;
        if ((r->flags & DOME_BENT) != 0) {
            at[0] += DOME_BEND[ring][0] * cosf(d->turn);
            at[2] += DOME_BEND[ring][1] * sinf(d->turn);
        }
        return;
    }
    up = ring == r->rings ? TURN / 4 : TURN / 4 * (float)ring / (float)r->rings;
    out = ring == r->rings ? 0 : cosf(up) * d->radius * (under ? -1.0f : 1.0f);
    at[0] += cosf(turn) * out;
    at[1] += (r->flags & DOME_FLAT) != 0 ? 0 : sinf(up) * d->radius * (under ? -1.0f : 1.0f);
    at[2] += sinf(turn) * out;
}

/* Its place in the texture (0x004288E8 the disc, 0x00428F28 once round),
 * or its value. */
static void dome_map(const struct dome *d, int ring, int segment, struct corner *p)
{
    const struct dome_row *r = d->row;

    if (r->type <= TYPE_FLAT_BLENDED) {
        p->u = (float)r->texture;
        p->v = 0;
    } else if (r->type <= TYPE_SHADED) {
        p->u = (float)d->value[ring == r->rings ? r->rings * r->segments : ring * r->segments + segment % r->segments];
        p->v = 0;
    } else {
        const struct rect *q = &RECTS[d->texture];

        if (r->mapping == DOME_MAPPING_DISC) {
            float half = (float)(q->w / 2), out = half * (1.0f - (float)ring / (float)r->rings);
            float a = TURN * (float)segment / (float)r->segments, edge = q->w <= 32 ? 1.0f : 2.0f;

            p->u = (float)q->u + half + edge + cosf(a) * out;
            p->v = (float)q->v + half + edge + sinf(a) * out;
        } else {
            p->u = (float)q->u + (float)q->w * (float)segment / (float)r->segments;
            p->v = (float)q->v + (float)q->h * (float)ring / (float)(r->rings - 1);
        }
    }
}

/* A dome (0x00427DC4). Ours: whether a quad shows its outside is told by
 * whether a point a little out of it is nearer the eye. */
static void draw_dome(const struct dome *d, const struct camera *cam, struct render3d_target *t)
{
    const struct dome_row *r = d->row;
    int alpha = (r->flags & WAVE_ALPHA) != 0, both = r->type == TYPE_TEXTURE_BOTH;
    int inside = (r->flags & DOME_CONE) != 0 && (r->flags & DOME_UNDER) != 0, ring, segment, k;
    struct paint paint = { NULL, NULL, 0, 0 };

    if (r->type != TYPE_FLAT && r->type != TYPE_SHADED && r->type != TYPE_TEXTURE) {
        paint.table = blend_table(alpha ? BLEND_ALPHA : SLV_MIN((int)d->shade, BLEND_LIGHTS - 1));
        paint.moved = alpha ? (int)r->shade / 256 : 0;
    }
    if (r->type >= TYPE_TEXTURE
        && (d->texture >= RECT_COUNT || (paint.f = texture_of(RECTS[d->texture].bank)) == NULL)) {
        return;
    }
    for (ring = 0; ring < ((r->flags & DOME_OPEN) != 0 ? r->rings - 1 : r->rings); ring++) {
        for (segment = 0; segment < r->segments; segment++) {
            float at[4][3], middle[3] = { 0, 0, 0 }, out[3], x, y, near_eye, far_eye;
            struct corner p[4];
            int corners = ring == r->rings - 1 ? 3 : 4, seen = 1;

            for (k = 0; k < 4 && seen; k++) {   /* a triangle's last is its first again */
                int up = k == 1 || k == 2, next = k >= 2 && k < corners;

                dome_point(d, ring + up, segment + next, at[k]);
                dome_map(d, ring + up, segment + next, &p[k]);
                middle[0] += at[k][0] / 4;
                middle[1] += at[k][1] / 4;
                middle[2] += at[k][2] / 4;
                seen = place(cam, t, at[k], &p[k]);
            }
            for (k = 0; k < 3; k++) {
                out[k] = middle[k] + (middle[k] - d->at[k]) * 0.05f;
            }
            if ((r->flags & DOME_CONE) != 0) {
                out[1] = middle[1];
            }
            if (corners == 3 && seen) {         /* its base's second corner, not the first */
                dome_point(d, ring, segment + 1, at[3]);
                dome_map(d, ring, segment + 1, &p[3]);
                seen = place(cam, t, at[3], &p[3]);
            }
            if (!seen || !camera_project(cam, middle, &x, &y, &far_eye) || !camera_project(cam, out, &x, &y, &near_eye)
                || (!both && (near_eye < far_eye) == inside)) {
                continue;
            }
            if (corners == 4) {
                triangle(&p[0], &p[1], &p[2], &paint, t);
                triangle(&p[0], &p[2], &p[3], &paint, t);
            } else {
                triangle(&p[0], &p[1], &p[3], &paint, t);
            }
        }
    }
}

static void draw_pit(const struct pit *pit, const struct camera *cam, struct render3d_target *t)
{
    struct paint paint = { NULL, NULL, 0, 0 };
    struct corner p[3];
    int i, k;

    for (i = 0; i < PIT_SEGMENTS; i++) {
        int seen = place(cam, t, pit->at, &p[0]);

        for (k = 0; k < 2 && seen; k++) {
            float a = TURN * (float)(i + k) / (float)PIT_SEGMENTS, at[3];

            at[0] = pit->at[0] + cosf(a) * PIT_RADIUS;
            at[1] = pit->at[1];
            at[2] = pit->at[2] + sinf(a) * PIT_RADIUS;
            seen = place(cam, t, at, &p[k + 1]);
        }
        p[0].u = p[1].u = p[2].u = (float)PIT_COLOUR;
        p[0].v = p[1].v = p[2].v = 0;
        if (seen) {
            triangle(&p[0], &p[1], &p[2], &paint, t);
        }
    }
}

void fxwave_draw(const struct camera *cam, struct render3d_target *target, const u8 *palette)
{
    int i;

    for (i = 0; i < WAVES_MAX; i++) {
        if (s_waves[i].row != NULL && s_waves[i].texture >= 0 && s_waves[i].texture < RECT_COUNT) {
            blend_set_palette(palette);
            draw_wave(&s_waves[i], cam, target);
        }
        if (s_pits[i].left > 0) {
            draw_pit(&s_pits[i], cam, target);
        }
    }
}

void fxwave_draw_lightnings(const struct camera *cam, struct render3d_target *target, const u8 *palette)
{
    int i;

    for (i = 0; i < WAVES_MAX; i++) {
        if (s_bolts[i].left > 0) {
            blend_set_palette(palette);
            draw_bolt(&s_bolts[i], cam, target);
        }
        if (s_domes[i].row != NULL) {   /* ours: over the characters, not sorted with them */
            blend_set_palette(palette);
            draw_dome(&s_domes[i], cam, target);
        }
    }
}
