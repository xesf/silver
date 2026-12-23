/*
 * test_core.c - checks the Vita backend's own code (vita_core.c) on the
 * host, without a Vita: `make vita-test`. The scaler is compared with
 * scale.c, the one the other systems use.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "platforms/scale.h"
#include "platforms/vita_core.h"

static int s_failed;

#define CHECK(cond) check((cond) != 0, #cond, __LINE__)

static void check(int ok, const char *what, int line)
{
    if (!ok) {
        printf("FAILED, line %d: %s\n", line, what);
        s_failed++;
    }
}

/* ---- the scaler --------------------------------------------------------- */

static u8 s_pixels[960 * 544];
static u32 s_palette[256], s_out[VITA_SCREEN_W * VITA_SCREEN_H], s_area[VITA_SCREEN_W];
static struct vita_scaler s_scaler;

static u32 fnv(const void *data, size_t n)
{
    const u8 *p = data;
    u32 h = 2166136261u;

    while (n-- > 0) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

/* The largest difference of a channel from scale.c's area average. */
static int scale_error(int w, int h, int pitch, int *out_h)
{
    struct scale_frame frame;
    int ox, oy, ow, oh, x, y, c, worst = 0;

    scale_fit(VITA_SCREEN_W, VITA_SCREEN_H, w, h, &ox, &oy, &ow, &oh);
    *out_h = oh;
    if (!vita_scaler_set(&s_scaler, w, h, ow, oh)) {
        return 999;
    }
    memset(s_out, 0x55, sizeof(s_out));
    vita_scaler_run(&s_scaler, s_pixels, pitch, s_palette, s_out, VITA_SCREEN_W);
    memset(&frame, 0, sizeof(frame));
    frame.indexed = s_pixels;
    frame.palette = s_palette;
    frame.width = w;
    frame.height = h;
    frame.pitch = pitch;
    if (!scale_begin(&frame, ow, oh)) {
        return 999;
    }
    for (y = 0; y < oh; y++) {
        const u32 *row = s_out + (size_t)y * VITA_SCREEN_W;

        scale_row(y, s_area);
        for (x = 0; x < ow; x++) {
            for (c = 0; c < 24; c += 8) {
                int d = abs((int)((row[x] >> c) & 0xFF) - (int)((s_area[x] >> c) & 0xFF));

                worst = SLV_MAX(worst, d);
            }
        }
        for (x = ow; x < VITA_SCREEN_W; x++) {
            if (row[x] != 0x55555555u) {
                return 998;     /* written past the row */
            }
        }
    }
    return worst;
}

static void test_scaler(void)
{
    static const int sizes[][2] = { { 854, 480 }, { 768, 480 }, { 640, 480 } };
    size_t i;
    int k, oh, error;
    clock_t start;

    srand(1);
    for (i = 0; i < SLV_ARRAY_SIZE(s_pixels); i++) {
        s_pixels[i] = (u8)(rand() >> 7);
    }
    for (i = 0; i < 256; i++) {
        s_palette[i] = (u32)(rand() & 0xFFF) << 12 | (u32)(rand() & 0xFFF);
    }
    s_palette[7] = 0xFFFFFF;
    for (i = 0; i < SLV_ARRAY_SIZE(sizes); i++) {
        error = scale_error(sizes[i][0], sizes[i][1], 854, &oh);
        printf("scaler: %d x %d to %d x %d, off by %d at most, hash %08x\n", sizes[i][0], sizes[i][1],
               s_scaler.out_w, oh, error, (unsigned)fnv(s_out, sizeof(s_out)));
        CHECK(error <= 2);
    }
    /* A flat frame stays flat to the last row and column. */
    memset(s_pixels, 7, sizeof(s_pixels));
    CHECK(scale_error(854, 480, 854, &oh) == 0);
    CHECK(s_out[0] == 0xFFFFFF && s_out[(size_t)(oh - 1) * VITA_SCREEN_W + 959] == 0xFFFFFF);
    /* The size it cannot take. */
    CHECK(!vita_scaler_set(&s_scaler, 1708, 960, 960, 539));
    CHECK(vita_scaler_set(&s_scaler, 854, 480, 960, 539));
    start = clock();
    for (k = 0; k < 200; k++) {
        s_pixels[k] ^= 1;
        vita_scaler_run(&s_scaler, s_pixels, 854, s_palette, s_out, VITA_SCREEN_W);
    }
    printf("scaler: %.3f ms a frame here\n", (double)(clock() - start) * 1000.0 / CLOCKS_PER_SEC / k);
}

/* ---- the rest ------------------------------------------------------------ */

static void test_rate(void)
{
    enum { BLOCK = 1024, RATE = 44100, OUT = 48000 };
    static s16 in[2 * BLOCK], out[2 * BLOCK];
    struct vita_rate r;
    long taken = 0, made = 0;
    double worst = 0.0;
    int block, i;

    vita_rate_set(&r, RATE, OUT);
    for (block = 0; block < 400; block++) {
        int n = vita_rate_needs(&r, BLOCK);

        CHECK(n <= BLOCK);
        for (i = 0; i < n; i++) {
            /* 440 Hz left, a level right. */
            in[2 * i] = (s16)(20000.0 * sin((double)(taken + i) * 6.283185307 * 440.0 / RATE));
            in[2 * i + 1] = -32768;
        }
        vita_rate_run(&r, in, out, BLOCK);
        for (i = 0; i < BLOCK; i++) {
            /* Two source frames late (from, to). */
            double at = (double)(made + i) * r.step / 65536.0 - 2.0;

            if (at > 1.0) {
                double want = 20000.0 * sin(at * 6.283185307 * 440.0 / RATE);

                worst = SLV_MAX(worst, fabs(want - out[2 * i]));
                CHECK(out[2 * i + 1] == -32768);
            }
        }
        taken += n;
        made += BLOCK;
    }
    printf("rate: %ld frames from %ld, off by %.1f of 20000 at most\n", made, taken, worst);
    CHECK(worst < 25.0);
    CHECK(labs(taken - made * RATE / OUT) <= 4);
}

static u32 press(u32 buttons, int lx)
{
    struct vita_pad in;
    struct pad_state out;

    memset(&in, 0, sizeof(in));
    in.buttons = buttons;
    in.lx = (u8)lx;
    in.ly = in.rx = in.ry = 128;
    vita_pad_map(&in, &out);
    return out.buttons;
}

#define BIT(b) (1u << (b))

static void test_pad(void)
{
    struct vita_pad in;
    struct pad_state out;

    CHECK(press(0, 128) == 0);
    CHECK(press(VITA_CROSS, 128) == BIT(PAD_A));
    CHECK(press(VITA_SQUARE | VITA_UP, 128) == (BIT(PAD_X) | BIT(PAD_UP)));
    CHECK(press(VITA_L, 128) == BIT(PAD_L1));
    CHECK(press(0, 128) == 0);
    CHECK(press(VITA_R, 255) == BIT(PAD_R1));
    CHECK(press(VITA_L | VITA_R, 128) == (BIT(PAD_L1) | BIT(PAD_R1)));

    memset(&in, 0, sizeof(in));
    in.lx = 0;
    in.ly = 255;
    in.rx = in.ry = 128;
    in.buttons = VITA_CROSS | VITA_L;
    in.circle_confirms = 1;
    vita_pad_map(&in, &out);
    CHECK(out.connected && out.buttons == (BIT(PAD_B) | BIT(PAD_L1)));
    CHECK(out.axes[PAD_AXIS_LX] == -32768 && out.axes[PAD_AXIS_LY] == 32767 && out.axes[PAD_AXIS_RX] == 0);
    in.circle_confirms = 0;
    in.dualshock = 1;
    in.r2 = 255;
    in.buttons = VITA_L | VITA_R1 | VITA_R3 | VITA_CIRCLE;
    vita_pad_map(&in, &out);
    CHECK(out.buttons == (BIT(PAD_L2) | BIT(PAD_R1) | BIT(PAD_R3) | BIT(PAD_B)));
    CHECK(out.axes[PAD_AXIS_R2] > 32000 && out.axes[PAD_AXIS_L2] == 0);
}

static void test_touch(void)
{
    struct vita_view view = { 0, 2, 960, 539, 854, 480 };
    struct vita_touch last, now;
    struct platform_event ev[2 * VITA_TOUCHES];

    memset(&last, 0, sizeof(last));
    memset(&now, 0, sizeof(now));
    CHECK(vita_touch_events(&last, &now, &view, ev) == 0);
    now.count = 1;
    now.fingers[0].id = 5;
    now.fingers[0].x = 960;
    now.fingers[0].y = 544;
    CHECK(vita_touch_events(&last, &now, &view, ev) == 1);
    CHECK(ev[0].kind == PLATFORM_EVENT_TOUCH_DOWN && ev[0].code == 5 && ev[0].x == 427);
    CHECK(ev[0].y >= 239 && ev[0].y <= 241);
    CHECK(vita_touch_events(&last, &now, &view, ev) == 0);
    now.count = 2;
    now.fingers[1] = now.fingers[0];
    now.fingers[1].id = 6;
    now.fingers[0].x = 0;
    CHECK(vita_touch_events(&last, &now, &view, ev) == 2);
    CHECK(ev[0].kind == PLATFORM_EVENT_TOUCH_MOVE && ev[0].x == 0 && ev[1].kind == PLATFORM_EVENT_TOUCH_DOWN);
    now.count = 1;
    now.fingers[0].id = 6;
    now.fingers[0].x = 1918;
    CHECK(vita_touch_events(&last, &now, &view, ev) == 2);
    CHECK(ev[0].kind == PLATFORM_EVENT_TOUCH_UP && ev[0].code == 5);
    CHECK(ev[1].kind == PLATFORM_EVENT_TOUCH_MOVE && ev[1].x == 853);
}

static void test_clock(void)
{
    struct vita_clock c;
    int woke = 0;

    memset(&c, 0, sizeof(c));
    CHECK(vita_clock_ms(&c, 7000000, &woke) == 0);
    CHECK(vita_clock_ms(&c, 7016000, &woke) == 16);
    CHECK(vita_clock_ms(&c, 9000000, &woke) == 2000 && !woke);
    /* An hour asleep. */
    CHECK(vita_clock_ms(&c, (u64)3609 * 1000000, &woke) == 2000 && woke);
    CHECK(vita_clock_ms(&c, (u64)3609 * 1000000 + 16000, NULL) == 2016);
}

static void test_text(void)
{
    const char *at = "The files are in ux0:data/silver/saves\nor not", *next;
    char line[64], all[128] = "";

    while (at != NULL) {
        int n = vita_text_line(at, 16, &next);

        CHECK(n <= 16);
        snprintf(line, sizeof(line), "%.*s|", n, at);
        strcat(all, line);
        at = next;
    }
    CHECK(strcmp(all, "The files are in|ux0:data/silver/|saves|or not|") == 0);
    CHECK(vita_text_line("", 16, &next) == 0 && next == NULL);
}

int main(void)
{
    test_scaler();
    test_rate();
    test_pad();
    test_touch();
    test_clock();
    test_text();
    printf("%s\n", s_failed == 0 ? "all passed" : "FAILED");
    return s_failed != 0;
}
