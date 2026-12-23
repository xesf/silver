/*
 * vita_core.c - the parts of the Vita backend that need no Vita (see
 * vita_core.h). Not in the original.
 */

#include "platforms/vita_core.h"

#include <string.h>

/* The Vita's Cortex-A9 has NEON. VITA_PLAIN_C asks for the plain loops,
 * which give the same bytes (the test compares them). */
#if defined(__ARM_NEON) && !defined(VITA_PLAIN_C)
#include <arm_neon.h>
#define USE_NEON 1
#else
#define USE_NEON 0
#endif

/* ---- the scaler --------------------------------------------------------- */

/* Shares are 7 bits: 128, all of it, still fits a byte. */
enum { SCALE_SHIFT = 7, VITA_SCALE_ONE = 1 << SCALE_SHIFT, SCALE_HALF = VITA_SCALE_ONE / 2 };

/* Output pixel `o` of `out` over `src` pixels: the first one it covers,
 * and the share of the next. */
static int cover(int o, int out, int src, u16 *first)
{
    int a = o * src, b = a + src;       /* in 1/out of a source pixel */
    int edge;

    *first = (u16)(a / out);
    edge = (*first + 1) * out;
    return b > edge ? ((b - edge) * VITA_SCALE_ONE + src / 2) / src : 0;
}

int vita_scaler_set(struct vita_scaler *s, int src_w, int src_h, int out_w, int out_h)
{
    int i;

    if (src_w <= 0 || src_h <= 0 || src_w > out_w || src_h > out_h || out_w > VITA_SCREEN_W
        || out_h > VITA_SCREEN_H || src_w > VITA_SOURCE_MAX) {
        return 0;
    }
    s->src_w = src_w;
    s->src_h = src_h;
    s->out_w = out_w;
    s->out_h = out_h;
    for (i = 0; i < out_w; i++) {
        int next = cover(i, out_w, src_w, &s->first[i]);

        memset(s->right + 4 * i, next, 4);
        memset(s->left + 4 * i, VITA_SCALE_ONE - next, 4);
    }
    for (i = 0; i < out_h; i++) {
        s->below[i] = (u8)cover(i, out_h, src_h, &s->first_row[i]);
    }
    return 1;
}

/* A plain blend of two colours, a byte at a time in pairs. */
static u32 blend(u32 a, u32 b, u32 wa, u32 wb)
{
    const u32 pair = 0x00FF00FFu, half = (u32)SCALE_HALF * 0x00010001u;
    u32 even = (a & pair) * wa + (b & pair) * wb + half;
    u32 odd = ((a >> 8) & pair) * wa + ((b >> 8) & pair) * wb + half;

    return ((even >> SCALE_SHIFT) & pair) | (((odd >> SCALE_SHIFT) & pair) << 8);
}

/* A source row, through the palette, to the output's width. */
static void scale_across(struct vita_scaler *s, const u8 *in, const u32 *palette, u32 *out)
{
    u32 *line = s->line;
    int x;

    for (x = 0; x < s->src_w; x++) {
        line[x] = palette[in[x]];
    }
    line[x] = line[x - 1];      /* read, but never seen, past the last one */
    x = 0;
#if USE_NEON
    for (; x + 2 <= s->out_w; x += 2) {
        uint32x2_t p = vld1_u32(line + s->first[x]), q = vld1_u32(line + s->first[x + 1]);
        uint32x2x2_t t = vtrn_u32(p, q);
        uint16x8_t sum = vmull_u8(vreinterpret_u8_u32(t.val[0]), vld1_u8(s->left + 4 * x));

        sum = vmlal_u8(sum, vreinterpret_u8_u32(t.val[1]), vld1_u8(s->right + 4 * x));
        vst1_u32(out + x, vreinterpret_u32_u8(vrshrn_n_u16(sum, SCALE_SHIFT)));
    }
#endif
    for (; x < s->out_w; x++) {
        const u32 *p = line + s->first[x];

        out[x] = blend(p[0], p[1], s->left[4 * x], s->right[4 * x]);
    }
}

/* Two rows into one, `wb` of the second. */
static void blend_rows(const u32 *a, const u32 *b, int wb, u32 *out, int n)
{
    int x = 0;

#if USE_NEON
    uint8x8_t va = vdup_n_u8((u8)(VITA_SCALE_ONE - wb)), vb = vdup_n_u8((u8)wb);

    for (; x + 4 <= n; x += 4) {
        uint8x16_t p = vreinterpretq_u8_u32(vld1q_u32(a + x));
        uint8x16_t q = vreinterpretq_u8_u32(vld1q_u32(b + x));
        uint16x8_t lo = vmlal_u8(vmull_u8(vget_low_u8(p), va), vget_low_u8(q), vb);
        uint16x8_t hi = vmlal_u8(vmull_u8(vget_high_u8(p), va), vget_high_u8(q), vb);

        vst1q_u32(out + x, vreinterpretq_u32_u8(vcombine_u8(vrshrn_n_u16(lo, SCALE_SHIFT),
                                                            vrshrn_n_u16(hi, SCALE_SHIFT))));
    }
#endif
    for (; x < n; x++) {
        out[x] = blend(a[x], b[x], (u32)(VITA_SCALE_ONE - wb), (u32)wb);
    }
}

void vita_scaler_run(struct vita_scaler *s, const u8 *pixels, int pitch, const u32 *palette,
                     u32 *out, int out_pitch)
{
    int y;

    s->row_of[0] = s->row_of[1] = -1;
    for (y = 0; y < s->out_h; y++, out += out_pitch) {
        int row = s->first_row[y], k;

        /* An even source row is kept in rows[0], an odd one in rows[1]. */
        for (k = row; k <= row + (s->below[y] != 0); k++) {
            if (s->row_of[k & 1] != k) {
                scale_across(s, pixels + (size_t)k * (size_t)pitch, palette, s->rows[k & 1]);
                s->row_of[k & 1] = k;
            }
        }
        if (s->below[y] == 0) {
            memcpy(out, s->rows[row & 1], sizeof(u32) * (size_t)s->out_w);
        } else {
            blend_rows(s->rows[row & 1], s->rows[(row + 1) & 1], s->below[y], out, s->out_w);
        }
    }
}

/* ---- the sound's rate ---------------------------------------------------- */

void vita_rate_set(struct vita_rate *r, int source_rate, int out_rate)
{
    memset(r, 0, sizeof(*r));
    r->step = (u32)(((u64)(u32)source_rate << 16) / (u32)out_rate);
}

int vita_rate_needs(const struct vita_rate *r, int frames)
{
    return (int)((r->at + (u64)r->step * (u32)frames) >> 16);
}

void vita_rate_run(struct vita_rate *r, const s16 *in, s16 *out, int frames)
{
    int i, c;

    for (i = 0; i < frames; i++) {
        for (c = 0; c < 2; c++) {
            /* 15 bits of the place between the two: the product fits. */
            out[2 * i + c] = (s16)(r->from[c] + ((r->to[c] - r->from[c]) * (s32)(r->at >> 1)) / 32768);
        }
        for (r->at += r->step; r->at >= 0x10000u; r->at -= 0x10000u) {
            r->from[0] = r->to[0];
            r->from[1] = r->to[1];
            r->to[0] = in[0];
            r->to[1] = in[1];
            in += 2;
        }
    }
}

/* ---- the buttons --------------------------------------------------------- */

#define PAD_BIT(b) (1u << (b))

static s16 axis(u8 v)
{
    int a = ((int)v - 128) * 256;

    return (s16)(a + (a > 0 ? 255 : 0));    /* 255 is all the way */
}

void vita_pad_map(const struct vita_pad *in, struct pad_state *out)
{
    static const struct {
        u32 vita;
        enum pad_button pad;
    } map[] = {
        { VITA_UP, PAD_UP }, { VITA_DOWN, PAD_DOWN }, { VITA_LEFT, PAD_LEFT }, { VITA_RIGHT, PAD_RIGHT },
        { VITA_CROSS, PAD_A }, { VITA_CIRCLE, PAD_B }, { VITA_SQUARE, PAD_X }, { VITA_TRIANGLE, PAD_Y },
        { VITA_START, PAD_START }, { VITA_SELECT, PAD_SELECT }
    };
    static const struct {
        u32 vita;
        enum pad_button pad;
    } dualshock[] = {
        { VITA_L1, PAD_L1 }, { VITA_R1, PAD_R1 }, { VITA_L, PAD_L2 }, { VITA_R, PAD_R2 },
        { VITA_L3, PAD_L3 }, { VITA_R3, PAD_R3 }
    };
    u32 b = in->buttons, pad = 0;
    size_t i;

    memset(out, 0, sizeof(*out));
    if (in->circle_confirms) {
        b &= ~(u32)(VITA_CROSS | VITA_CIRCLE);
        b |= (in->buttons & VITA_CROSS ? VITA_CIRCLE : 0u) | (in->buttons & VITA_CIRCLE ? VITA_CROSS : 0u);
    }
    for (i = 0; i < SLV_ARRAY_SIZE(map); i++) {
        if (b & map[i].vita) {
            pad |= PAD_BIT(map[i].pad);
        }
    }
    if (in->dualshock) {
        for (i = 0; i < SLV_ARRAY_SIZE(dualshock); i++) {
            if (b & dualshock[i].vita) {
                pad |= PAD_BIT(dualshock[i].pad);
            }
        }
        out->axes[PAD_AXIS_L2] = (s16)(in->l2 * 128);
        out->axes[PAD_AXIS_R2] = (s16)(in->r2 * 128);
    } else {
        /* Two shoulders only: the stance and the shield (input.c). */
        pad |= (b & VITA_L ? PAD_BIT(PAD_L1) : 0) | (b & VITA_R ? PAD_BIT(PAD_R1) : 0);
    }
    out->connected = 1;
    out->buttons = pad;
    out->axes[PAD_AXIS_LX] = axis(in->lx);
    out->axes[PAD_AXIS_LY] = axis(in->ly);
    out->axes[PAD_AXIS_RX] = axis(in->rx);
    out->axes[PAD_AXIS_RY] = axis(in->ry);
}

/* ---- the touch panel ----------------------------------------------------- */

static void touch_event(struct platform_event *out, enum platform_event_kind kind,
                        const struct vita_finger *f, const struct vita_view *v)
{
    memset(out, 0, sizeof(*out));
    out->kind = kind;
    out->code = f->id;
    out->x = (f->x / 2 - v->x) * v->frame_w / v->w;
    out->y = (f->y / 2 - v->y) * v->frame_h / v->h;
}

static const struct vita_finger *finger(const struct vita_touch *t, int id)
{
    int i;

    for (i = 0; i < t->count; i++) {
        if (t->fingers[i].id == id) {
            return &t->fingers[i];
        }
    }
    return NULL;
}

int vita_touch_events(struct vita_touch *last, const struct vita_touch *now,
                      const struct vita_view *view, struct platform_event *out)
{
    int i, n = 0;

    for (i = 0; i < last->count; i++) {
        if (finger(now, last->fingers[i].id) == NULL) {
            touch_event(&out[n++], PLATFORM_EVENT_TOUCH_UP, &last->fingers[i], view);
        }
    }
    for (i = 0; i < now->count; i++) {
        const struct vita_finger *f = &now->fingers[i], *was = finger(last, f->id);

        if (was == NULL) {
            touch_event(&out[n++], PLATFORM_EVENT_TOUCH_DOWN, f, view);
        } else if (was->x != f->x || was->y != f->y) {
            touch_event(&out[n++], PLATFORM_EVENT_TOUCH_MOVE, f, view);
        }
    }
    *last = *now;
    return n;
}

/* ---- the clock ----------------------------------------------------------- */

u32 vita_clock_ms(struct vita_clock *c, u64 now, int *woke)
{
    if (!c->started) {
        c->started = 1;
        c->last = c->away = now;    /* the clock starts at 0 */
    }
    if (now - c->last > VITA_CLOCK_HOLE) {
        c->away += now - c->last;
        if (woke != NULL) {
            *woke = 1;
        }
    }
    c->last = now;
    return (u32)((now - c->away) / 1000u);
}

/* ---- the error screen ----------------------------------------------------- */

int vita_text_line(const char *text, int columns, const char **next)
{
    int n = 0, space = -1;

    while (text[n] != 0 && text[n] != '\n' && n < columns) {
        if (text[n] == ' ') {
            space = n;
        }
        n++;
    }
    if (text[n] != 0 && text[n] != '\n' && text[n] != ' ' && space > 0) {
        n = space;
    }
    *next = text + n;
    if (**next == ' ' || **next == '\n') {
        (*next)++;
    }
    if (**next == 0) {
        *next = NULL;
    }
    return n;
}

const u8 g_vita_font[VITA_FONT_LAST - VITA_FONT_FIRST + 1][VITA_FONT_H] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },   /* space */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 },   /* ! */
    { 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00 },   /* " */
    { 0x0A, 0x1F, 0x0A, 0x0A, 0x0A, 0x1F, 0x0A },   /* # */
    { 0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04 },   /* $ */
    { 0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13 },   /* % */
    { 0x08, 0x14, 0x14, 0x08, 0x15, 0x12, 0x0D },   /* & */
    { 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 },   /* ' */
    { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 },   /* ( */
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 },   /* ) */
    { 0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00 },   /* asterisk */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 },   /* + */
    { 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08 },   /* , */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 },   /* - */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C },   /* . */
    { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 },   /* slash */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E },   /* 0 */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E },   /* 1 */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F },   /* 2 */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E },   /* 3 */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 },   /* 4 */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E },   /* 5 */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E },   /* 6 */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 },   /* 7 */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E },   /* 8 */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C },   /* 9 */
    { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 },   /* : */
    { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08 },   /* ; */
    { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 },   /* < */
    { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00 },   /* = */
    { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 },   /* > */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 },   /* ? */
    { 0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E },   /* @ */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 },   /* A */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E },
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E },
    { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C },
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F },
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 },
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F },
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 },
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E },
    { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C },
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 },
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F },
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 },
    { 0x11, 0x19, 0x19, 0x15, 0x13, 0x13, 0x11 },
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E },
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 },
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D },
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 },
    { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E },
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 },
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E },
    { 0x11, 0x11, 0x11, 0x11, 0x0A, 0x0A, 0x04 },
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 },
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 },
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 },
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F },   /* Z */
    { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E },   /* [ */
    { 0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01 },   /* backslash */
    { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E },   /* ] */
    { 0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00 },   /* ^ */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F },   /* _ */
    { 0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 },   /* ` */
    { 0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F },   /* a */
    { 0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E },
    { 0x00, 0x00, 0x0F, 0x10, 0x10, 0x10, 0x0F },
    { 0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F },
    { 0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0F },
    { 0x06, 0x08, 0x1E, 0x08, 0x08, 0x08, 0x08 },
    { 0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E },
    { 0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11 },
    { 0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E },
    { 0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C },
    { 0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12 },
    { 0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E },
    { 0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15 },
    { 0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11 },
    { 0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E },
    { 0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10 },
    { 0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01 },
    { 0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10 },
    { 0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E },
    { 0x08, 0x08, 0x1E, 0x08, 0x08, 0x08, 0x06 },
    { 0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D },
    { 0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04 },
    { 0x00, 0x00, 0x11, 0x15, 0x15, 0x15, 0x0A },
    { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11 },
    { 0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E },
    { 0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F },   /* z */
    { 0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02 },   /* { */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 },   /* | */
    { 0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08 },   /* } */
    { 0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00 }    /* ~ */
};
