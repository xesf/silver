/*
 * scale.c - the frame scaled into a window by area (see scale.h).
 *
 * Not in the original. Each window pixel is the average of the frame's
 * pixels it covers. A nearest scale by a factor that is not whole
 * (768 x 480 or 1536 x 960 on the Steam Deck's 1280 x 800) makes some
 * pixels one wide and some two, and the pattern moves with the camera, so
 * the picture wobbles as it scrolls. By area, pixels stay sharp (only the
 * edges between them are blended) and stay the same as they move.
 */

#include <stdlib.h>
#include <string.h>

#include "platforms/scale.h"

enum { SCALE_TAPS = 8, SCALE_ONE = 1 << 12 };

struct scale_taps {
    int first, count;
    int w[SCALE_TAPS];
};

struct scale_axis {
    struct scale_taps *taps;
    int out, src;
};

static struct scale_axis s_cols, s_rows;
static struct scale_frame s_frame;
static u32 *s_line;                 /* one source row, 0x00RRGGBB */
static int *s_acc;                  /* one window row's sums, 3 a pixel */
static int *s_across;               /* source row s_across_row, scaled across */
static int s_across_row;
static int s_line_n, s_acc_n;

void scale_fit(int win_w, int win_h, int width, int height, int *x, int *y, int *w, int *h)
{
    int out_h = win_h;
    int out_w = out_h * width / height;

    if (out_w > win_w) {
        out_w = win_w;
        out_h = out_w * height / width;
    }
    *x = (win_w - out_w) / 2;
    *y = (win_h - out_h) / 2;
    *w = SLV_MAX(out_w, 1);
    *h = SLV_MAX(out_h, 1);
}

/* The taps of `out` pixels over `src` ones: each the share of a source
 * pixel in it, in SCALE_ONE parts that add up to SCALE_ONE. */
static int taps_make(struct scale_axis *axis, int out, int src)
{
    int o;

    if (axis->taps != NULL && axis->out == out && axis->src == src) {
        return 1;
    }
    free(axis->taps);
    axis->taps = (struct scale_taps *)calloc((size_t)out, sizeof(*axis->taps));
    if (axis->taps == NULL) {
        return 0;
    }
    for (o = 0; o < out; o++) {
        struct scale_taps *t = &axis->taps[o];
        long a = (long)o * src, b = (long)(o + 1) * src;     /* in 1/out units */
        long first = a / out, last = (b - 1) / out, k;
        int sum = 0, big = 0;

        if (last - first + 1 > SCALE_TAPS) {
            /* Far smaller than the frame: the middle pixel only. */
            t->first = (int)((a + b) / 2 / out);
            t->count = 1;
            t->w[0] = SCALE_ONE;
            continue;
        }
        t->first = (int)first;
        t->count = (int)(last - first + 1);
        for (k = first; k <= last; k++) {
            long lo = SLV_MAX(a, k * out), hi = SLV_MIN(b, (k + 1) * out);
            int w = (int)((hi - lo) * SCALE_ONE / (b - a));

            t->w[k - first] = w;
            sum += w;
            if (w > t->w[big]) {
                big = (int)(k - first);
            }
        }
        t->w[big] += SCALE_ONE - sum;
    }
    axis->out = out;
    axis->src = src;
    return 1;
}

int scale_begin(const struct scale_frame *frame, int out_w, int out_h)
{
    if (!taps_make(&s_cols, out_w, frame->width) || !taps_make(&s_rows, out_h, frame->height)) {
        return 0;
    }
    if (s_line_n < frame->width) {
        free(s_line);
        s_line = (u32 *)malloc(sizeof(u32) * (size_t)frame->width);
        s_line_n = s_line != NULL ? frame->width : 0;
    }
    if (s_acc_n < out_w) {
        free(s_acc);
        free(s_across);
        s_acc = (int *)malloc(sizeof(int) * 3 * (size_t)out_w);
        s_across = (int *)malloc(sizeof(int) * 3 * (size_t)out_w);
        s_acc_n = s_acc != NULL && s_across != NULL ? out_w : 0;
    }
    s_frame = *frame;
    s_across_row = -1;
    return s_line_n >= frame->width && s_acc_n >= out_w;
}

/* Source row `sy` scaled across, into s_across: the window's pixel before
 * the average down, 4 fraction bits kept. */
static void scale_across(int sy)
{
    int x, last = s_frame.width - 1;

    if (sy == s_across_row) {
        return;
    }
    s_across_row = sy;
    if (s_frame.indexed != NULL) {
        const u8 *in = s_frame.indexed + (size_t)sy * (size_t)s_frame.pitch;

        for (x = 0; x < s_frame.width; x++) {
            s_line[x] = s_frame.palette[in[x]];
        }
    } else {
        const u8 *in = s_frame.rgbx + (size_t)sy * (size_t)s_frame.pitch;

        for (x = 0; x < s_frame.width; x++, in += 4) {
            s_line[x] = (u32)in[0] << 16 | (u32)in[1] << 8 | in[2];
        }
    }
    for (x = 0; x < s_cols.out; x++) {
        const struct scale_taps *tx = &s_cols.taps[x];
        int j, r = 0, g = 0, b = 0;

        for (j = 0; j < tx->count; j++) {
            u32 c = s_line[SLV_MIN(tx->first + j, last)];
            int w = tx->w[j];

            r += (int)((c >> 16) & 0xff) * w;
            g += (int)((c >> 8) & 0xff) * w;
            b += (int)(c & 0xff) * w;
        }
        s_across[3 * x] = r >> 8;
        s_across[3 * x + 1] = g >> 8;
        s_across[3 * x + 2] = b >> 8;
    }
}

void scale_row(int y, u32 *out)
{
    const struct scale_taps *ty = &s_rows.taps[y];
    int x, k, n = 3 * s_cols.out;

    memset(s_acc, 0, sizeof(int) * (size_t)n);
    for (k = 0; k < ty->count; k++) {
        int wy = ty->w[k];

        if (wy == 0) {
            continue;
        }
        scale_across(SLV_MIN(ty->first + k, s_frame.height - 1));
        for (x = 0; x < n; x++) {
            s_acc[x] += s_across[x] * wy;
        }
    }
    for (x = 0; x < s_cols.out; x++) {
        int half = 1 << 15;
        u32 r = (u32)SLV_MIN((s_acc[3 * x] + half) >> 16, 255);
        u32 g = (u32)SLV_MIN((s_acc[3 * x + 1] + half) >> 16, 255);
        u32 b = (u32)SLV_MIN((s_acc[3 * x + 2] + half) >> 16, 255);

        out[x] = r << 16 | g << 8 | b;
    }
}
