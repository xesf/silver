/*
 * credits.c - the credits at the game's end (credits.h).
 */

#include <stdio.h>
#include <string.h>

#include "background.h"
#include "credits.h"
#include "screen.h"
#include "stream.h"

#define CREDITS_MUSIC "CREDITS"         /* 0x00540CD4's music_play */
#define CREDITS_SPEED 0.3f              /* 0x00589FD0: pixels a frame; ours, a tick */
#define CREDITS_LINE_GAP 12             /* 0x00540CD4: a line is the font's height and this */
#define CREDITS_FONT_HEIGHT 16          /* ours: FONT.SPR's line, for the timing alone */
#define CREDITS_SCREEN_HEIGHT 480
#define CREDITS_FADE_TICKS 64           /* ours: as the cut scenes' fade */
#define CREDITS_END_LINE 194            /* the script's fade to black and its end */
#define NO_PICTURE (-1)

/* 0x0056BEA0: the pictures, seven words each: the name, where it is drawn
 * in the 640 x 480 screen; the line of the script that brings it is
 * ours, counted from the script's line breaks (op 0) to its op 4. */
static const struct {
    const char *name;
    int x, y;
    int line;
} PICTURES[] = {
    { "david", 0, 0, 19 }, { "jug", 0, 171, 29 }, { "jennifer", 200, 0, 41 },
    { "draco", 0, 0, 69 }, { "fuge", 160, 148, 81 }, { "silver", 100, 10, 88 },
    { "vivienne", 0, 0, 108 }, { "tarasque", 136, 0, 120 }, { "silver2", 0, 0, 157 }
};
#define PICTURE_COUNT ((int)(sizeof(PICTURES) / sizeof(PICTURES[0])))

/* 0x0069389C's steps: none, the old one fading out, the new fading in. */
enum { FADE_NONE, FADE_OUT, FADE_IN };

static struct {
    int running;
    float scroll;                       /* 0x00693888 */
    int shown;                          /* 0x00693880: the picture on screen */
    int next;                           /* the next to come */
    int fade, fade_ticks;
    struct background picture;
    int loaded;
} c;

static int line_y(int line)
{
    return line * (CREDITS_FONT_HEIGHT + CREDITS_LINE_GAP) - CREDITS_SCREEN_HEIGHT;
}

static void load(int index)
{
    char path[64];

    if (c.loaded) {
        background_free(&c.picture);
        c.loaded = 0;
    }
    if (index == NO_PICTURE) {
        return;
    }
    snprintf(path, sizeof(path), "levels/credit/%s", PICTURES[index].name);
    c.loaded = background_load_raw(&c.picture, path);
}

static void set_palette(int level)
{
    u8 out[768];
    int i;

    for (i = 0; i < 768; i++) {
        out[i] = c.loaded ? (u8)(c.picture.palette[i] * level / CREDITS_FADE_TICKS) : 0;
    }
    screen_set_palette(out);
}

void credits_start(void)
{
    credits_free();
    memset(&c, 0, sizeof(c));
    c.running = 1;
    c.shown = NO_PICTURE;
    c.fade = FADE_NONE;
    stream_play_music(CREDITS_MUSIC);
    set_palette(0);
}

static void draw(void)
{
    int y;

    screen_clear(0);
    if (!c.loaded) {
        return;
    }
    for (y = 0; y < c.picture.height && PICTURES[c.shown].y + y < SCREEN_HEIGHT; y++) {
        int w = c.picture.width;

        if (PICTURES[c.shown].x + w > 640) {
            w = 640 - PICTURES[c.shown].x;
        }
        memcpy(g_screen.pixels + (size_t)(PICTURES[c.shown].y + y) * g_screen.width + g_screen.fixed_x
               + PICTURES[c.shown].x, c.picture.pixels + (size_t)y * c.picture.width, (size_t)w);
    }
}

/* silver.exe 0x00541790 and 0x005412A8: the scroll, and a picture's
 * line bringing it: the old one fades out (with the music at the last
 * line), the new one fades in. */
int credits_tick(int skip)
{
    if (!c.running) {
        return 0;
    }
    if (skip) {
        credits_free();
        return 0;
    }
    c.scroll += CREDITS_SPEED;
    if (c.fade == FADE_NONE) {
        if (c.next < PICTURE_COUNT && c.scroll >= (float)line_y(PICTURES[c.next].line)) {
            c.fade = FADE_OUT;
            c.fade_ticks = c.shown == NO_PICTURE ? 0 : CREDITS_FADE_TICKS;
        } else if (c.next == PICTURE_COUNT && c.scroll >= (float)line_y(CREDITS_END_LINE)) {
            c.fade = FADE_OUT;
            c.fade_ticks = CREDITS_FADE_TICKS;
            c.next++;
        } else if (c.next > PICTURE_COUNT && c.shown == NO_PICTURE) {
            credits_free();
            return 0;
        }
    }
    if (c.fade == FADE_OUT) {
        if (c.fade_ticks > 0) {
            set_palette(--c.fade_ticks);
        } else {
            c.shown = c.next < PICTURE_COUNT ? c.next++ : NO_PICTURE;
            load(c.shown);
            c.fade = c.shown == NO_PICTURE ? FADE_NONE : FADE_IN;
        }
    } else if (c.fade == FADE_IN) {
        set_palette(++c.fade_ticks);
        if (c.fade_ticks >= CREDITS_FADE_TICKS) {
            c.fade = FADE_NONE;
        }
    }
    draw();
    return 1;
}

int credits_check(void)
{
    struct background bg;
    int i, bad = 0;

    for (i = 0; i < PICTURE_COUNT; i++) {
        char path[64];

        snprintf(path, sizeof(path), "levels/credit/%s", PICTURES[i].name);
        memset(&bg, 0, sizeof(bg));
        if (!background_load_raw(&bg, path) || PICTURES[i].x + bg.width > 640 || PICTURES[i].y + bg.height > 480) {
            printf("%-40s damaged\n", path);
            bad++;
        }
        background_free(&bg);
    }
    printf("%d credits pictures, %d not loaded or off the screen\n", PICTURE_COUNT, bad);
    return bad;
}

void credits_free(void)
{
    if (c.loaded) {
        background_free(&c.picture);
    }
    c.loaded = 0;
    c.running = 0;
}
