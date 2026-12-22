/*
 * credits.c - the credits at the game's end (credits.h).
 */

#include <stdio.h>
#include <string.h>

#include "background.h"
#include "credits.h"
#include "font.h"
#include "screen.h"
#include "stream.h"

#define CREDITS_MUSIC "CREDITS"         /* 0x00540CD4's music_play */
#define CREDITS_FONT "FONT"             /* 0x00540CD4: bank 22 */
#define CREDITS_SPEED 0.3f              /* 0x00589FD0: pixels a frame; ours, a tick */
#define CREDITS_LINE_GAP 12             /* 0x00540CD4: a line is the font's height and this */
#define CREDITS_TEXT_COLOURS 32         /* the pictures' first colours, fixed.pal's: the text's */
#define CREDITS_FADE_TICKS 64           /* ours: as the cut scenes' fade */
#define TITLE_X 80                      /* 0x0056BFC4: op 3 */
#define NAME_X 390
#define TITLE_SHADE 16                  /* op 2: fixed.pal's red ramp */
#define NAME_SHADE 0                    /* its grey ramp */
#define CENTRE_X 320                    /* 0x005419F9: op 1 */
#define FIXED_WIDTH 640
#define FIXED_HEIGHT 480

/* 0x0056BEA0: the pictures, seven words each: the name and where it is
 * drawn in the 640 x 480 screen (0x005415E4); +0x18 marks it shown. */
enum picture {
    PIC_DAVID, PIC_JUG, PIC_JENNIFER, PIC_DRACO, PIC_FUGE, PIC_SILVER, PIC_VIVIENNE, PIC_TARASQUE,
    PIC_SILVER2, PICTURE_COUNT,
    PIC_NONE = -1,                      /* the last: the music and the picture fade out */
    SAME = -2                           /* ours: the line brings no picture */
};
static const struct {
    const char *name;
    int x, y;
} PICTURES[PICTURE_COUNT] = {
    { "david", 0, 0 }, { "jug", 0, 171 }, { "jennifer", 200, 0 }, { "draco", 0, 0 },
    { "fuge", 160, 148 }, { "silver", 100, 10 }, { "vivienne", 0, 0 }, { "tarasque", 136, 0 },
    { "silver2", 0, 0 }
};

/* 0x0056BFC4, the credits script (op 0 ends a line; 1 centres; 2 sets
 * the shade; 3 the left; 4 a picture; 5 the end), a line each: its
 * picture, the title (red, at TITLE_X), the name (grey, at NAME_X), a
 * centred line (grey). The text is the original's, the program's own. */
static const struct {
    int picture;
    const char *title, *name, *centred;
} LINES[] = {
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, "Credits" },
    { PIC_DAVID, NULL, NULL, NULL },
    { SAME, "Lead Programmer", "Bobby Earl", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Programmers", "Robbie Tinman", NULL },
    { SAME, NULL, "Scott Ashton", NULL },
    { SAME, NULL, "Matthew Brooks", NULL },
    { SAME, NULL, "Marc Littlemore", NULL },
    { SAME, NULL, "Ron Oulton", NULL },
    { SAME, NULL, "Mike Ferenduros", NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_JUG, "Scene Artists", "Adrian Page", NULL },
    { SAME, NULL, "Ray Coffey", NULL },
    { SAME, NULL, "Roy Fielding", NULL },
    { SAME, NULL, "Jack Wikeley", NULL },
    { SAME, NULL, "Colin Rushby", NULL },
    { SAME, NULL, "John Hackleton", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Character Modellers", "Christian Johnson", NULL },
    { SAME, "& Animators", "Adrian Page", NULL },
    { SAME, NULL, "Roy Fielding", NULL },
    { SAME, NULL, "Warren Lancashire", NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_JENNIFER, "2D Artwork", "Ray Coffey", NULL },
    { SAME, NULL, "Adrian Page", NULL },
    { SAME, NULL, "Roy Fielding", NULL },
    { SAME, NULL, "Christian Johnson", NULL },
    { SAME, NULL, "Jack Wikeley", NULL },
    { SAME, NULL, "Colin Rushby", NULL },
    { SAME, NULL, "John Hackleton", NULL },
    { SAME, NULL, "Dylan Bourne", NULL },
    { SAME, NULL, "Warren Lancashire", NULL },
    { SAME, NULL, "Matthew Brooks", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Intro/Outro Artwork", "John Hackleton", NULL },
    { SAME, NULL, "Roy Fielding", NULL },
    { SAME, NULL, "Dylan Bourne", NULL },
    { SAME, NULL, "John Lomax", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Lead Scene Scripter", "Marc Littlemore", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Scene Scripters", "Roy Fielding", NULL },
    { SAME, NULL, "Dylan Bourne", NULL },
    { SAME, NULL, "Mike Ferenduros", NULL },
    { SAME, NULL, "Bobby Earl", NULL },
    { SAME, NULL, "Matthew Brooks", NULL },
    { SAME, NULL, "Robbie Tinman", NULL },
    { SAME, NULL, "Scott Ashton", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Music Score", "Dean Evans", NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_DRACO, "Sound Effects", "Keith Tinman", NULL },
    { SAME, NULL, "Dean Evans", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Speech and Script", "Sam Evans", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Intro Speech", "Tom Baker", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "David", "Quint Boa", NULL },
    { SAME, "Vivienne", "Laurel Leftav", NULL },
    { SAME, "Cagen", "David Yip", NULL },
    { PIC_FUGE, "Sekune", "Linda", NULL },
    { SAME, "Jug", "Aaron Shwartz", NULL },
    { SAME, "Chiaro", "Mark Silk", NULL },
    { SAME, "The Duke", "Ian Burford", NULL },
    { SAME, "Grandad", "Ben Stevens", NULL },
    { SAME, "Silver", "James Taylor", NULL },
    { SAME, "Fuge", "Richard Ridings", NULL },
    { PIC_SILVER, "Dr Buzuki", "Colin Mcfarlane", NULL },
    { SAME, "Teronus", "Michael Roberts", NULL },
    { SAME, "Village Boy", "Daniel Fenton", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Special Thanks To", "Paul Dale", NULL },
    { SAME, NULL, "Daniel Moran", NULL },
    { SAME, NULL, "Aidan Walker", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Producer", "Lee Clare", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "PR", "Infogrames PR", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Studio Marketing", "Joe Chetcuti", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Localisation", "Sandrine Thierry", NULL },
    { SAME, NULL, "Christiane Hesse", NULL },
    { SAME, NULL, "Jim Murdoch", NULL },
    { SAME, NULL, "Lee Clare", NULL },
    { SAME, NULL, "Sam Evans", NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_VIVIENNE, "QA Team Leader", "Kelvin James Cannon", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "QA", "Lee Fallon", NULL },
    { SAME, NULL, "Andy Shaw", NULL },
    { SAME, NULL, "Danny Bourne", NULL },
    { SAME, NULL, "Graeme Ankers", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Additional QA", "John Brooks", NULL },
    { SAME, NULL, "Anthony McGarry", NULL },
    { SAME, NULL, "Stuart Arrowsmith", NULL },
    { SAME, NULL, "Ryan Wooldridge", NULL },
    { SAME, NULL, "Marc Bowden", NULL },
    { PIC_TARASQUE, NULL, "Steve Almond", NULL },
    { SAME, NULL, "John Jennings", NULL },
    { SAME, NULL, "Lee Cummins", NULL },
    { SAME, NULL, "James Hacking", NULL },
    { SAME, NULL, "Steve Aspinwall", NULL },
    { SAME, NULL, "Richard Brooks", NULL },
    { SAME, NULL, "Tim Marrett", NULL },
    { SAME, NULL, "Jon Dale", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, "Philippe Louvet", NULL },
    { SAME, NULL, "Emmanuel Thevenet", NULL },
    { SAME, NULL, "Olivier Jamin", NULL },
    { SAME, NULL, "Vincent Laloy", NULL },
    { SAME, NULL, "Olivier Robin", NULL },
    { SAME, NULL, "Dominique Morel", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, "Heike Bruckner", NULL },
    { SAME, NULL, "Paula Junqueira Azevdo", NULL },
    { SAME, NULL, "Carine Mawart", NULL },
    { SAME, NULL, "David Ojardias", NULL },
    { SAME, NULL, "Cristina Pensato", NULL },
    { SAME, NULL, "Mercedes Sanchez", NULL },
    { SAME, NULL, "               Garcia", NULL },
    { SAME, NULL, "Dani\xEBlle Van Keulen", NULL },
    { SAME, NULL, "              - Claes", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Configuration Testing", "Simon Crawford", NULL },
    { SAME, NULL, "Steve Aspinwall", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "QA Administration", "Mike Taylor", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Silver Web page", "I-dea", NULL },
    { SAME, "& additional marketing", NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Box Artwork provided by", "Matt Wood", NULL },
    { SAME, NULL, "John Lomax", NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_SILVER2, "Additional Script Ideas", "Kelvin Cannon", NULL },
    { SAME, NULL, "Andy Shaw", NULL },
    { SAME, NULL, "Lee Fallon", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Special Thanks to", "Supergrass", NULL },
    { SAME, NULL, "Judith Wheeler", NULL },
    { SAME, NULL, "Diane Bailey", NULL },
    { SAME, NULL, "Paul Noel", NULL },
    { SAME, NULL, "Tim Welch", NULL },
    { SAME, NULL, "Marc Novak", NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, "Based on an original", "Warren Lancashire", NULL },
    { SAME, "concept by", NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, "Miles Sound System" },
    { SAME, NULL, NULL, "Copyright (C) 1991-1998 by RAD Game Tools, Inc." },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, "Smacker Video Technology" },
    { SAME, NULL, NULL, "Copyright (C) 1994-1998 by RAD Game Tools, Inc." },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, "Silver is a trademark of Infogrames United Kingdom Ltd." },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, "(C) Copyright Infogrames United Kingdom Ltd 1999" },
    { SAME, NULL, NULL, "All rights reserved." },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { SAME, NULL, NULL, NULL },
    { PIC_NONE, NULL, NULL, NULL },
};
#define LINE_COUNT ((int)(sizeof(LINES) / sizeof(LINES[0])))

/* 0x0069389C's steps: none, the old one fading out, the new fading in. */
enum { FADE_NONE, FADE_OUT, FADE_IN };

static struct {
    int running;
    float scroll;                       /* 0x00693888 */
    int line_height;                    /* 0x00692FF8 */
    int shown;                          /* 0x00693880: the picture on screen */
    int coming;                         /* the one to fade in */
    int done[PICTURE_COUNT + 1];        /* +0x18 of each; the last for PIC_NONE */
    int fade, fade_ticks;
    u8 fixed[CREDITS_TEXT_COLOURS * 3];
    struct background picture;
    int loaded;
    struct font font;
    int font_loaded;
} c;

static void load(int index)
{
    char path[64];

    if (c.loaded) {
        background_free(&c.picture);
        c.loaded = 0;
    }
    if (index == PIC_NONE) {
        return;
    }
    snprintf(path, sizeof(path), "levels/credit/%s", PICTURES[index].name);
    c.loaded = background_load_raw(&c.picture, path);
}

/* The picture's colours at `level`; the text's stay (ours: the
 * original fades the whole palette with 0x0050A7AC, which is not read). */
static void set_palette(int level)
{
    u8 out[768];
    int i;

    memcpy(out, c.fixed, sizeof(c.fixed));
    for (i = (int)sizeof(c.fixed); i < 768; i++) {
        out[i] = c.loaded ? (u8)(c.picture.palette[i] * level / CREDITS_FADE_TICKS) : 0;
    }
    screen_set_palette(out);
}

void credits_start(const u8 *fixed)
{
    credits_free();
    memset(&c, 0, sizeof(c));
    memcpy(c.fixed, fixed, sizeof(c.fixed));
    memset(c.fixed, 0, 3);              /* colour 0 black, as in every picture (fixed.pal's is not) */
    c.running = 1;
    c.shown = PIC_NONE;
    c.font_loaded = font_load(&c.font, CREDITS_FONT);
    c.line_height = (c.font_loaded ? c.font.line_height : 0) + CREDITS_LINE_GAP;
    stream_play_music(CREDITS_MUSIC);
    set_palette(0);
}

static void draw_picture(void)
{
    int y, x = PICTURES[c.shown].x, top = PICTURES[c.shown].y;
    int w = SLV_MIN(c.picture.width, FIXED_WIDTH - x);

    for (y = 0; y < c.picture.height && top + y < FIXED_HEIGHT; y++) {
        memcpy(g_screen.pixels + (size_t)(top + y) * g_screen.width + g_screen.fixed_x + x,
               c.picture.pixels + (size_t)y * c.picture.width, (size_t)w);
    }
}

static void text(const char *s, int x, int y, int shade)
{
    font_draw(&c.font, s, g_screen.fixed_x + x, y, shade, g_screen.pixels, g_screen.width, 0, 0,
              g_screen.width, g_screen.height);
}

/* silver.exe 0x00541790: the lines on screen, from the one at the top;
 * the first picture among them not yet shown starts its fades, when
 * none is under way. */
static void draw_lines(void)
{
    int scroll = (int)c.scroll;
    int line = scroll / c.line_height;
    int y = -(scroll % c.line_height);
    int seen_picture = 0;

    for (; line < LINE_COUNT && y < FIXED_HEIGHT + c.line_height; line++, y += c.line_height) {
        int pic = LINES[line].picture;

        if (pic != SAME && !seen_picture) {
            int slot = pic == PIC_NONE ? PICTURE_COUNT : pic;

            if (c.fade == FADE_NONE && !c.done[slot]) {
                c.done[slot] = 1;
                c.coming = pic;
                c.fade = FADE_OUT;
                c.fade_ticks = c.shown == PIC_NONE ? 0 : CREDITS_FADE_TICKS;
            }
            seen_picture = 1;
        }
        if (!c.font_loaded) {
            continue;
        }
        if (LINES[line].centred != NULL) {
            text(LINES[line].centred, CENTRE_X - font_width(&c.font, LINES[line].centred) / 2, y, NAME_SHADE);
        }
        if (LINES[line].title != NULL) {
            text(LINES[line].title, TITLE_X, y, TITLE_SHADE);
        }
        if (LINES[line].name != NULL) {
            text(LINES[line].name, NAME_X, y, NAME_SHADE);
        }
    }
}

/* silver.exe 0x00540CD4's tick, 0x00541790 and 0x005412A8: the scroll,
 * the fades, and the end once the last line has gone off the top. */
int credits_tick(int skip)
{
    if (!c.running) {
        return 0;
    }
    if (skip || c.scroll >= (float)((LINE_COUNT - 1) * c.line_height)) {
        credits_free();
        return 0;
    }
    screen_clear(0);
    if (c.loaded && c.shown != PIC_NONE) {
        draw_picture();
    }
    draw_lines();
    if (c.fade == FADE_OUT) {
        if (c.fade_ticks > 0) {
            set_palette(--c.fade_ticks);
        } else {
            c.shown = c.coming;
            load(c.shown);
            c.fade = c.shown == PIC_NONE ? FADE_NONE : FADE_IN;
        }
    } else if (c.fade == FADE_IN) {
        set_palette(++c.fade_ticks);
        if (c.fade_ticks >= CREDITS_FADE_TICKS) {
            c.fade = FADE_NONE;
        }
    }
    c.scroll += CREDITS_SPEED;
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
        if (!background_load_raw(&bg, path) || PICTURES[i].x + bg.width > FIXED_WIDTH
            || PICTURES[i].y + bg.height > FIXED_HEIGHT) {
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
    if (c.font_loaded) {
        font_free(&c.font);
    }
    c.loaded = 0;
    c.font_loaded = 0;
    c.running = 0;
}
