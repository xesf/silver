/*
 * floatnum.c - the numbers over the characters (floatnum.h).
 *
 * Not done: four of the pictures behind them (CRITICAL's 2 to 5), as
 * what picks them is in the hit routine (0x00543800), not read.
 */

#include <stdio.h>
#include <string.h>

#include "actors.h"
#include "banks.h"
#include "clock.h"
#include "control.h"
#include "floatnum.h"
#include "object.h"
#include "screen.h"
#include "script.h"
#include "sprite.h"

#define NUMBERS_MAX 16                  /* 0x00563700 */
#define NUMBER_SIZE 12
#define NUMBER_TICKS 60
#define NUMBER_RISES 4                  /* a pixel each so many ticks */
#define NUMBER_ABOVE 20                 /* 0x0048B816: over the character's top */
#define LETTER_WIDE 8
#define HIT_REST 10                     /* 0x0048B642: not two in so many ticks, but the last */
#define BANK_MEDFONT 29                 /* 0x005D7748: sets of the digits and the minus */
#define GLYPH_MINUS 10
/* The sets: by the share of the hit points left, and two more. */
#define SET_MOST 11                     /* over 75 % */
#define SET_HALF 22                     /* over 50 %, and what heals */
#define SET_QUARTER 33                  /* over 25 % */
#define SET_LEAST 44
#define SET_MAGIC 55
#define BANK_CRITICAL 6                 /* 0x005681F8 */
#define NO_BURST (-1)
#define BURST_HERO 0
#define BURST_OTHER 1
#define STATS_HIT_POINTS 0x1C
#define STATS_HIT_POINTS_MOST 0x24

static struct number {
    int left;                           /* ticks, 0: free */
    int set, x, y;
    int burst, burst_x;                 /* the picture behind, -1 none */
    char text[NUMBER_SIZE];
} s_numbers[NUMBERS_MAX];

static u32 s_last[OBJECT_VIEW_MAX];     /* part +0x70's +0x160: the tick of its last */

static void add(int index, int amount, int set, int burst)
{
    int x0, y0, x1, y1, i;
    struct number *n;

    if (control_mode() == CONTROL_DIALOG || !actors_drawn(index, &x0, &y0, &x1, &y1)) {
        return;
    }
    for (i = 0; i < NUMBERS_MAX && s_numbers[i].left > 0; i++) {
    }
    if (i == NUMBERS_MAX) {
        return;
    }
    n = &s_numbers[i];
    snprintf(n->text, sizeof(n->text), "%d", amount);
    n->left = NUMBER_TICKS;
    n->set = set;
    n->x = (x0 + x1) / 2 - ((int)strlen(n->text) - 1) * LETTER_WIDE / 2;
    n->burst = burst;
    n->burst_x = (x0 + x1) / 2;
    n->y = SLV_MAX(y0 - NUMBER_ABOVE, 0);
}

void floatnum_hit(int index, int amount, int critical)
{
    u32 address = object_address(index);
    const u8 *o = address != 0 ? script_memory(address, OBJECT_SIZE) : NULL, *stats;
    float share;
    s32 now;

    if (o == NULL || (stats = script_memory(rd_u32(o + OBJECT_STATS), STATS_HIT_POINTS_MOST + 4)) == NULL) {
        return;
    }
    now = rd_s32(stats + STATS_HIT_POINTS);
    if (now > 0 && g_tick_count - s_last[index] <= HIT_REST) {
        return;
    }
    s_last[index] = g_tick_count;
    share = 100.0f * (float)now / SLV_MAX((float)rd_s32(stats + STATS_HIT_POINTS_MOST), 1.0f);
    add(index, amount, share > 75.0f ? SET_MOST : share > 50.0f ? SET_HALF : share > 25.0f ? SET_QUARTER : SET_LEAST,
        !critical ? NO_BURST : rd_u32(o + OBJECT_FLAGS) & OBJECT_FLAG_HERO ? BURST_HERO : BURST_OTHER);
}

void floatnum_healed(int index, int amount)
{
    add(index, amount, SET_HALF, NO_BURST);
}

void floatnum_magic(int index, int amount)
{
    add(index, amount, SET_MAGIC, NO_BURST);
}

/* silver.exe 0x00456238 */
void floatnum_tick(void)
{
    int i;

    for (i = 0; i < NUMBERS_MAX; i++) {
        if (s_numbers[i].left > 0 && --s_numbers[i].left % NUMBER_RISES == 0) {
            s_numbers[i].y--;
        }
    }
}

/* silver.exe 0x00405CE3 */
void floatnum_draw(void)
{
    const struct sprite_bank *b = banks_get(BANK_MEDFONT), *bursts = banks_get(BANK_CRITICAL);
    int i, k;

    for (i = 0; b != NULL && i < NUMBERS_MAX; i++) {
        const struct number *n = &s_numbers[i];

        if (n->left > 0 && n->burst != NO_BURST && bursts != NULL && n->burst < bursts->frame_count) {
            sprite_draw(bursts, n->burst, n->burst_x, n->y, g_screen.pixels, g_screen.width, g_screen.origin_x, 0,
                        g_screen.view_width, g_screen.height);
        }
        for (k = 0; n->left > 0 && n->text[k] != 0; k++) {
            int frame = n->set + (n->text[k] == '-' ? GLYPH_MINUS : n->text[k] - '0');

            if (frame < b->frame_count) {
                sprite_draw(b, frame, n->x + k * LETTER_WIDE, n->y, g_screen.pixels, g_screen.width, g_screen.origin_x, 0,
                            g_screen.view_width, g_screen.height);
            }
        }
    }
}

void floatnum_leave_scene(void)
{
    memset(s_numbers, 0, sizeof(s_numbers));
    memset(s_last, 0, sizeof(s_last));
}
