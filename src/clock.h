/*
 * clock.h - the game's time and its random numbers.
 *
 * The original measures each frame's time in 1/70 s (silver.exe
 * 0x0041D814: the performance counter's ticks * 70, at most 5) and runs
 * that many logic ticks (state_in_game 0x00444D3C). Each tick adds one to
 * the tick count and half a unit to the game clock, so the clock counts
 * 35 units a second. Sound events wait on the clock.
 */

#ifndef SLV_CLOCK_H
#define SLV_CLOCK_H

#include "silver.h"

#define CLOCK_TICKS_PER_SECOND 70   /* 0x00575484 */
#define CLOCK_STEP 0.5f             /* 0x0057B9F0: clock units a tick */

extern u32 g_tick_count;            /* 0x005D3C8C */
extern float g_clock;               /* 0x005636C0 */

/* A new game: the clock and the count from 0. */
void clock_reset(void);

/* One logic tick. */
void clock_tick(void);

/* silver.exe 0x00406AF6: the next random word. */
u32 clock_random(void);

/* silver.exe 0x00406B20: lo .. hi - 1; lo when hi <= lo. */
s32 clock_random_range(s32 lo, s32 hi);

/* Saved games (save.h): the ticks, the clock, the random numbers. */
struct save_out;
struct save_in;
void clock_save(struct save_out *out);
int clock_load_saved(struct save_in *in);

#endif /* SLV_CLOCK_H */
