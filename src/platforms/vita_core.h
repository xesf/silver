/*
 * vita_core.h - the parts of the Vita backend that need no Vita: the
 * scaler, the sound's rate, the buttons, the touch panel, the clock and
 * the error screen's text. Plain C, so that they are checked on any host
 * (platforms/vita/test_core.c, `make vita-test`). Not in the original.
 */

#ifndef SLV_VITA_CORE_H
#define SLV_VITA_CORE_H

#include "platform.h"

/* ---- the scaler --------------------------------------------------------- */

enum {
    VITA_SCREEN_W = 960,
    VITA_SCREEN_H = 544,
    VITA_SOURCE_MAX = 960       /* the widest frame it takes */
};

/* Enlarges the 8 bit frame by area, as scale.c does (each screen pixel is
 * the average of what it covers), which keeps the picture still when it
 * scrolls. From 854 x 480 to 960 x 539 a pixel covers at most two source
 * pixels each way, and so two rows of two are enough. */
struct vita_scaler {
    int src_w, src_h, out_w, out_h;
    u16 first[VITA_SCREEN_W];           /* the first source column */
    u8 left[4 * VITA_SCREEN_W];         /* its share, of VITA_SCALE_ONE, a byte per channel */
    u8 right[4 * VITA_SCREEN_W];        /* and the next column's */
    u16 first_row[VITA_SCREEN_H];
    u8 below[VITA_SCREEN_H];            /* the next row's share */
    u32 line[VITA_SOURCE_MAX + 2];      /* a source row in true colour */
    u32 rows[2][VITA_SCREEN_W];         /* two source rows, scaled across */
    int row_of[2];                      /* which they are, -1 for none */
};

/* Only enlarges, or keeps the size. Returns 0 for sizes it does not take. */
int vita_scaler_set(struct vita_scaler *s, int src_w, int src_h, int out_w, int out_h);

/* The frame into `out` (out_w x out_h, `out_pitch` pixels a row). The
 * bytes of the palette's colours may be in any order. */
void vita_scaler_run(struct vita_scaler *s, const u8 *pixels, int pitch, const u32 *palette,
                     u32 *out, int out_pitch);

/* ---- the sound's rate ---------------------------------------------------- */

/* From the mixer's rate to the port's, 16 bit stereo, with straight lines
 * between the samples. */
struct vita_rate {
    u32 step, at;           /* 16.16, source frames */
    s16 from[2], to[2];     /* the frames `at` lies between */
};

void vita_rate_set(struct vita_rate *r, int source_rate, int out_rate);
/* How many source frames the next `frames` frames take, and those frames. */
int vita_rate_needs(const struct vita_rate *r, int frames);
void vita_rate_run(struct vita_rate *r, const s16 *in, s16 *out, int frames);

/* ---- the buttons --------------------------------------------------------- */

/* SceCtrlButtons (checked against the header in vita.c). */
enum {
    VITA_SELECT = 0x0001,
    VITA_L3 = 0x0002,
    VITA_R3 = 0x0004,
    VITA_START = 0x0008,
    VITA_UP = 0x0010,
    VITA_RIGHT = 0x0020,
    VITA_DOWN = 0x0040,
    VITA_LEFT = 0x0080,
    VITA_L = 0x0100,        /* the Vita's L; a DualShock's L2 */
    VITA_R = 0x0200,
    VITA_L1 = 0x0400,       /* a DualShock's only */
    VITA_R1 = 0x0800,
    VITA_TRIANGLE = 0x1000,
    VITA_CIRCLE = 0x2000,
    VITA_CROSS = 0x4000,
    VITA_SQUARE = 0x8000
};

struct vita_pad {
    u32 buttons;            /* VITA_* */
    u8 lx, ly, rx, ry;      /* 0 .. 255, 128 in the middle */
    u8 l2, r2;              /* a DualShock's triggers */
    int dualshock;          /* has L1 to R3 of its own (PS TV) */
    int circle_confirms;    /* the system's setting, in Japan */
};

/* The pad for the engine. */
void vita_pad_map(const struct vita_pad *in, struct pad_state *out);

/* ---- the touch panel ----------------------------------------------------- */

enum { VITA_TOUCHES = 8 };

struct vita_finger {
    int id, x, y;
};

struct vita_touch {
    struct vita_finger fingers[VITA_TOUCHES];
    int count;
};

/* Where the frame is on the screen. */
struct vita_view {
    int x, y, w, h;             /* screen pixels */
    int frame_w, frame_h;
};

/* From the fingers of the last report to those of `now` (panel units,
 * twice the screen's pixels): the events between them, at most
 * 2 * VITA_TOUCHES. Returns how many. */
int vita_touch_events(struct vita_touch *last, const struct vita_touch *now,
                      const struct vita_view *view, struct platform_event *out);

/* ---- the clock ----------------------------------------------------------- */

struct vita_clock {
    u64 last, away;         /* microseconds */
    int started;
};

/* The game's milliseconds at `now` (microseconds that never go back). The
 * main loop asks many times a second: a hole of more than
 * VITA_CLOCK_HOLE means that the Vita slept or showed another app, and it
 * does not count. `woke` (may be NULL) is set to 1 then. */
#define VITA_CLOCK_HOLE 3000000u
u32 vita_clock_ms(struct vita_clock *c, u64 now, int *woke);

/* ---- the error screen ----------------------------------------------------- */

/* Our own 5 x 7 letters, for the message shown when the game's fonts are
 * not there. A row a byte, top first, bit 4 the left pixel. */
enum { VITA_FONT_W = 5, VITA_FONT_H = 7, VITA_FONT_FIRST = 32, VITA_FONT_LAST = 126 };
extern const u8 g_vita_font[VITA_FONT_LAST - VITA_FONT_FIRST + 1][VITA_FONT_H];

/* The next line of `text`, at most `columns` wide, broken at a space when
 * it can be: its length; `*next` is where the line after it starts, NULL
 * at the end. */
int vita_text_line(const char *text, int columns, const char **next);

#endif /* SLV_VITA_CORE_H */
