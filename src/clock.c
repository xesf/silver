/*
 * clock.c - the game's time and its random numbers (clock.h).
 */

#include "clock.h"
#include "save.h"

#define RANDOM_SEED 0x27F81EC1u     /* 0x00559988, never seeded */
#define RANDOM_MUL 0xFFFFFFFBu
#define RANDOM_ADD 0x8FC71626u

u32 g_tick_count;
float g_clock;
static u32 s_random = RANDOM_SEED;

void clock_reset(void)
{
    g_tick_count = 0;
    g_clock = 0.0f;
}

/* From state_in_game (0x00444FD9). */
void clock_tick(void)
{
    g_tick_count++;
    g_clock += CLOCK_STEP;
}

/* silver.exe 0x00406AF6 */
u32 clock_random(void)
{
    s_random = s_random * RANDOM_MUL + RANDOM_ADD + (g_tick_count & 1u);
    return s_random;
}

/* silver.exe 0x00406B20 */
s32 clock_random_range(s32 lo, s32 hi)
{
    u32 span;

    if (hi <= lo) {
        return lo;
    }
    span = (u32)(hi - lo);
    return lo + (s32)(((u64)clock_random() * span) >> 32);
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_CLOCK "CLOK"

void clock_save(struct save_out *out)
{
    save_chunk_begin(out, SAVE_CLOCK);
    save_u32(out, g_tick_count);
    save_f32(out, g_clock);
    save_u32(out, s_random);
    save_chunk_end(out);
}

int clock_load_saved(struct save_in *in)
{
    if (!save_chunk(in, SAVE_CLOCK)) {
        return 0;
    }
    g_tick_count = load_u32(in);
    g_clock = load_f32(in);
    s_random = load_u32(in);
    return !in->failed;
}
