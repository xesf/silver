/*
 * menu.c - the menu pages (menu.h).
 *
 * Each frame the page is laid out (0x00531E14), the input picks the
 * focused item and what is chosen, and the page is drawn. The original
 * does all three in one pass, with the mouse only; here the focus also
 * follows the gamepad and the keyboard, and the pointer when it moves.
 *
 * Not done yet: the LOAD page (save slots), the hover sound (0x0053437C plays effect
 * 1), the letter hotkeys (0x00533C30), and the page callbacks of LOAD
 * and OPTIONS (0x00530E50 on opening, 0x00530E80 on closing).
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font.h"
#include "input.h"
#include "menu.h"
#include "platform.h"
#include "options.h"
#include "save.h"
#include "sfx.h"
#include "screen.h"
#include "sprite.h"
#include "text.h"

#define MENU_CENTRE_X 320       /* centred items: 320 - width / 2 */
#define MENU_CENTRE_Y 240
#define MENU_LEFT_X 32          /* other items (0x00692FE4) */
#define MENU_TOP_MIN 32         /* the page never starts higher */
#define MENU_LINE_GAP 8         /* line height: font + 8 */
#define MENU_HEADING_Y 80
#define MENU_VALUE_X 466        /* choices' and sliders' values */
#define MENU_LINE_ADVANCE 6     /* MENU_ITEM_LINE: y after it, and x a character */
#define MENU_LINE_SHADE (-7)
#define MENU_MAX_DEPTH 16       /* the original keeps 16 pages (0x006927F0) */
#define MENU_MAX_TARGETS 32

/* Sliders (0x0053286C): sprites/SLIDER.SPR's track and knob. */
#define SLIDER_TRACK 0
#define SLIDER_KNOB 1
#define SLIDER_REACH 16         /* the pointer moves it this far either side of the track */
#define SLIDER_LABEL_Y 12       /* MIN and MAX under the track */
#define SLIDER_LABEL_ADVANCE 6  /* 0x00405C7A: 6 pixels a character */
#define SLIDER_LABEL_RIGHT 3    /* MAX ends 3 pixels after the track's reach */
#define SLIDER_KNOB_DIM (-16)   /* MENU_SLIDER_DIM_AT_MIN's shade */
#define SLIDER_SOUND_MOVE 8     /* the pointer moves this far between two sounds */
#define SLIDER_PAD_STEPS 16     /* ours: a press of left or right moves 1/16 of the range */

/* Sounds (sfx_play). */
#define SFX_CHOICE 0x60         /* 0x00532587: a choice changes, in the game */
#define SFX_CHOICE_MAIN 2       /* 0x00532575: the same in the main menu, of the race */
#define SFX_CHOICE_MAIN_RACE 0x52
#define SFX_SLIDER 0x62         /* 0x00532B30: a slider moves */

/* The saved games' list (0x00532E70) and the name's box (0x0053352C). */
#define SAVE_LIST_ROWS 8        /* 0x00532F8B */
#define SAVE_LIST_UP 0x34       /* the list's top: 240 - its height / 2 - 0x34 */
#define SAVE_BOX_X 100          /* 0x005320E3, 0x00532103 */
#define SAVE_BOX_W 0x1B7        /* 0x00532FA0 */
#define SAVE_BOX_GAP 7          /* a row's box: the font's height + 7 */
#define SAVE_NAME_Y 32          /* 0x005320FE */
#define SAVE_NAME_CHARS 0x15    /* 0x0056A504: the longest name */
#define EMPTY_KEY "EMPTY"       /* 0x005885B0, in the MENU text */
#define SAVE_NAME_STYLE 5       /* 0x0053388A: the style's +0x14 */
#define SAVE_TYPED_X 32         /* 0x005338BE: the name typed in, from the box's left */
#define SAVE_CARET_BLINK 0x10   /* 0x005338D2: the caret shows while this bit of the count is set */
#define SAVE_CARET "_"          /* ours: the original draws its glyph 0x0058D4DC, not read */

/* Text shades (style[0] normal, style[1] under the pointer). */
static const int STYLE_MAIN[8] = { -3, 0, 144, 144, 128, 160, 144, 176 };    /* 0x00569EFC */
static const int STYLE_PAGE[8] = { 144, 160, 144, 144, 128, 160, 144, 176 }; /* 0x00569F1C */

/* ---- the pages, transcribed from silver.exe ---------------------------- */

/* Each page is defined before the pages that open it. */

/* 0x0056A38C: "SURE (YES/NO)". The answer goes to 0x00692FA0: YES is
 * the quit action, NO the back action. */
static const struct menu_question QUESTION_QUIT = { "SURE", "YES", "NO" };

/* 0x0056A1BC REPLACE: asked before a save goes over another (ours: the
 * original's use of it is not read yet). YES saves. */
static const struct menu_question QUESTION_REPLACE = { "REPLACE", "YES", "NO" };

#define END { (enum menu_item_type)0, 0, NULL, 0, NULL, 0, NULL, NULL, NULL, NULL, NULL }

/* 0x0056A0BC .. 0x0056A2AC: the choices' answers. */
static const struct menu_option OPTIONS_NO_YES[] = {   /* 0x0056A40C, 0x0056A438, 0x0056A490 */
    { "NO", 0 }, { "YES", 1 }, { NULL, 0 }
};
static const struct menu_option OPTIONS_DIALOG[] = {   /* 0x0056A464 */
    { "COM_TEXT", OPTIONS_DIALOG_TEXT }, { "COM_SPE", OPTIONS_DIALOG_SPEECH }, { NULL, 0 }
};
static const struct menu_option OPTIONS_ENERGY[] = {   /* 0x0056A4BC */
    { "ALWAYS", 0 }, { "BATTLES", 1 }, { NULL, 0 }
};

static const struct menu_choice CHOICE_MENU_SET = { &g_options.menu_set, NULL, OPTIONS_NO_YES, 0 };  /* 0x0056A424 */
static const struct menu_choice CHOICE_ENERGY = { &g_options.energy, NULL, OPTIONS_ENERGY, 0 };      /* 0x0056A4D4 */
static const struct menu_choice CHOICE_AUTO_RAN = { &g_options.auto_ran, NULL, OPTIONS_NO_YES, 0 };  /* 0x0056A450 */
static const struct menu_choice CHOICE_DIALOG = { &g_options.dialog, NULL, OPTIONS_DIALOG, 0 };      /* 0x0056A47C */
/* 0x0056A4A8: YES swaps the mouse's buttons (0x004B5180), and its
 * callback 0x00531A68 (0x005356D8) copies one of two 0x70 byte tables
 * (0x0056AF3C, 0x0056AECC). Ours keeps the value only: the buttons are
 * mapped to actions apart (input.h). */
static const struct menu_choice CHOICE_LEFT_MOUSE = { &g_options.left_mouse, NULL, OPTIONS_NO_YES, 0 };
/* Ours: the languages there are (platform_language_count), by the
 * names their language files give, in capitals; filled by menu_open. */
static struct menu_option s_language_options[PLATFORM_LANGUAGES_MAX + 1];
static char s_language_names[PLATFORM_LANGUAGES_MAX][PLATFORM_LANGUAGE_NAME_MAX];
/* Ours: the text with the speech (options.h). */
static const struct menu_choice CHOICE_SUBTITLES = {
    &g_options.subtitles, options_set_subtitles, OPTIONS_NO_YES, 0
};
static const struct menu_choice CHOICE_LANGUAGE = {
    &g_options.language, options_set_language, s_language_options, 1
};

#define SLIDER_VOLUME_FLAGS (MENU_SLIDER_SOUND | MENU_SLIDER_SFX)          /* 0x28 */
static const struct menu_slider SLIDER_SFX = {          /* 0x0056A39C */
    &g_options.sfx_volume, options_set_sfx_volume, 0, OPTIONS_VOLUME_MAX, "MIN", "MAX",
    SLIDER_VOLUME_FLAGS
};
static const struct menu_slider SLIDER_MUSIC = {        /* 0x0056A3B8 */
    &g_options.music_volume, options_set_music_volume, 0, OPTIONS_VOLUME_MAX, "MIN", "MAX",
    SLIDER_VOLUME_FLAGS
};
static const struct menu_slider SLIDER_SPEECH = {       /* 0x0056A3D4 */
    &g_options.speech_volume, options_set_speech_volume, 0, OPTIONS_VOLUME_MAX, "MIN", "MAX",
    SLIDER_VOLUME_FLAGS
};
static const struct menu_slider SLIDER_BRIGHT = {       /* 0x0056A3F0 */
    &g_options.brightness, options_set_brightness, 0, OPTIONS_BRIGHTNESS_MAX, NULL, NULL,
    MENU_SLIDER_SOUND | MENU_SLIDER_NO_WAIT             /* 0x18 */
};

/* 0x0056A878 */
static const struct menu_item PAGE_PREFS[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    { MENU_ITEM_HEADING, MENU_FLAG_CENTRED, "PREFS", 0, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SLIDER, 0, "BRIGHT", 0, NULL, 0, NULL, NULL, NULL, NULL, &SLIDER_BRIGHT },
    { MENU_ITEM_CHOICE, 0, "MENU_SET", 0, NULL, 0, NULL, NULL, NULL, &CHOICE_MENU_SET, NULL },
    { MENU_ITEM_CHOICE, 0, "ENERGY", 0, NULL, 0, NULL, NULL, NULL, &CHOICE_ENERGY, NULL },
    { MENU_ITEM_CHOICE, 0, "AUTO_RAN", 0, NULL, 0, NULL, NULL, NULL, &CHOICE_AUTO_RAN, NULL },
    { MENU_ITEM_CHOICE, 0, "COM_DIA", 0, NULL, 0, NULL, NULL, NULL, &CHOICE_DIALOG, NULL },
    { MENU_ITEM_CHOICE, 0, "LFTMOUSE", 0, NULL, 0, NULL, NULL, NULL, &CHOICE_LEFT_MOUSE, NULL },
    /* Ours: the texts have no word for it. */
    { MENU_ITEM_CHOICE, 0, NULL, 0, NULL, 0, NULL, "SUBTITLES", NULL, &CHOICE_SUBTITLES, NULL },
    /* Ours: the texts have no word for it either. Hidden with one language. In
     * capitals, as the names: the Russian fonts draw some small Latin
     * letters as Cyrillic ones. */
    { MENU_ITEM_CHOICE, MENU_FLAG_MAIN_MENU_ONLY, NULL, 0, NULL, 0, NULL, "LANGUAGE", NULL, &CHOICE_LANGUAGE, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BACK, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_BACK, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* 0x0056A7B8 */
static const struct menu_item PAGE_SOUND[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    { MENU_ITEM_HEADING, MENU_FLAG_CENTRED, "SOUND", 0, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SLIDER, 0, "SFX_VOL", 0, NULL, 0, NULL, NULL, NULL, NULL, &SLIDER_SFX },
    { MENU_ITEM_SLIDER, 0, "MUS_VOL", 0, NULL, 0, NULL, NULL, NULL, NULL, &SLIDER_MUSIC },
    { MENU_ITEM_SLIDER, 0, "SPEC_VOL", 0, NULL, 0, NULL, NULL, NULL, NULL, &SLIDER_SPEECH },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BACK, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_BACK, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* The list's arrows, MENU_ITEM_SCROLL's records (0x0056A520, 0x14
 * bytes each): the key each presses (DirectInput up 0xC8, down 0xD0),
 * a glyph of FONT, where. The value of a SCROLL item is its index. */
static const struct scroll_arrow {
    int step;                   /* -1 up (key 0xC8), 1 down (key 0xD0) */
    int glyph;
    int x, y;
} SCROLL_ARROWS[] = {
    { -1, 7, 88, 86 },          /* 0x0056A520 */
    { 1, 8, 88, 289 },          /* 0x0056A534 */
    { -1, 7, 550, 86 },         /* 0x0056A548 */
    { 1, 8, 550, 289 }          /* 0x0056A55C */
};
#define SCROLL_ITEMS \
    { MENU_ITEM_SCROLL, 0, NULL, 0, NULL, 0, NULL, NULL, NULL, NULL, NULL }, \
    { MENU_ITEM_SCROLL, 0, NULL, 0, NULL, 1, NULL, NULL, NULL, NULL, NULL }, \
    { MENU_ITEM_SCROLL, 0, NULL, 0, NULL, 2, NULL, NULL, NULL, NULL, NULL }, \
    { MENU_ITEM_SCROLL, 0, NULL, 0, NULL, 3, NULL, NULL, NULL, NULL, NULL }

/* 0x0056A6B0: the name shown only (its +0x16 bit 0), the list loads. */
static const struct menu_item PAGE_LOAD[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    SCROLL_ITEMS,
    { MENU_ITEM_SAVE_NAME, MENU_FLAG_CENTRED | MENU_FLAG_SHOW_ONLY, "LOAD", 0, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SAVE_LIST, MENU_FLAG_CENTRED, "LOAD", 0, NULL, MENU_SAVE_LIST_LOAD, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BACK, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_BACK, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* Ours: the save over another, asked. */
static const struct menu_item PAGE_REPLACE[] = {
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 350, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_QUESTION, MENU_FLAG_CENTRED, NULL, MENU_ACTION_SAVE, NULL, 0, NULL, NULL, &QUESTION_REPLACE, NULL, NULL },
    END
};

/* 0x0056A570: game state 8's page. */
const struct menu_item g_menu_save[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    SCROLL_ITEMS,
    { MENU_ITEM_SAVE_NAME, MENU_FLAG_CENTRED, "SAVE", 0, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SAVE_LIST, MENU_FLAG_CENTRED, "SAVE", 0, NULL, MENU_SAVE_LIST_SAVE, NULL, NULL, NULL, NULL, NULL },
    /* Ours: the flag above BACK; at its place in the layout it is drawn
     * over the list's rows. */
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 420, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_FLAG, MENU_FLAG_CENTRED, "SAVE", MENU_ACTION_SAVE, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BACK, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_BACK, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* 0x0056AC28 */
static const struct menu_item PAGE_OPTIONS[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    { MENU_ITEM_HEADING, MENU_FLAG_CENTRED, "OPTIONS", 0, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "PREFS", 8, PAGE_PREFS, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "SOUND", 9, PAGE_SOUND, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BACK, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_BACK, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* 0x0056AD78 */
static const struct menu_item PAGE_QUIT[] = {
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 432, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_QUESTION, MENU_FLAG_CENTRED, NULL, 1, NULL, 0, NULL, NULL, &QUESTION_QUIT, NULL, NULL },
    END
};

/* 0x0056A988: the in-game QUIT's question. */
static const struct menu_item PAGE_QUIT_IN_GAME[] = {
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 350, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_QUESTION, MENU_FLAG_CENTRED, NULL, 1, NULL, 0, NULL, NULL, &QUESTION_QUIT, NULL, NULL },
    END
};

/* 0x0056ACD0, and SAVE (ours) */
const struct menu_item g_menu_in_game[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_PAGE, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "LOAD", 5, PAGE_LOAD, 0, NULL, NULL, NULL, NULL, NULL },
    /* Ours: the original saves only where a script opens the save page
     * (engine function 0, game state 8). */
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "SAVE", 6, g_menu_save, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "OPTIONS", 7, PAGE_OPTIONS, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "QUIT", 11, PAGE_QUIT_IN_GAME, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 456, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_FLAG, MENU_FLAG_CENTRED, "BACK", MENU_ACTION_RESUME, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    END
};

/* 0x0056ADC0 */
const struct menu_item g_menu_main[] = {
    { MENU_ITEM_STYLE, 0, NULL, 0, NULL, 0, STYLE_MAIN, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 368, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_FLAG, MENU_FLAG_CENTRED, "START", MENU_ACTION_START, NULL, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED | MENU_FLAG_PARCHMENT, "LOAD", 5, PAGE_LOAD, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED | MENU_FLAG_PARCHMENT, "OPTIONS", 7, PAGE_OPTIONS, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_BUTTON, MENU_FLAG_CENTRED, "QUIT", 11, PAGE_QUIT, 0, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_SET_Y, 0, NULL, 0, NULL, 474, NULL, NULL, NULL, NULL, NULL },
    { MENU_ITEM_LINE, MENU_FLAG_CENTRED, NULL, 0, NULL, 0, NULL,
      "(C)Copyright Infogrames United Kingdom Ltd 1999.", NULL, NULL, NULL },
    END
};

/* ---- state ------------------------------------------------------------ */

/* Something the player can choose: a text item, or one answer of a
 * question. */
struct target {
    const struct menu_item *item;
    int answer;                 /* questions: 1 yes, 0 no; else -1 */
    int x, y, w, h;             /* the pointer's rectangle */
    int line_y;                 /* the item's line */
};

static struct {
    const struct font *font, *small_font;
    const struct sprite_bank *slider;
    const struct text_file *text;
    const struct menu_item *page;
    const struct menu_item *stack[MENU_MAX_DEPTH];
    int depth;
    int parchment_depth;        /* the depth the parchment was opened at; 0 none */
    int all_parchment;          /* every page is on the parchment */
    const int *style;
    int focus;                  /* index into targets, -1 none */
    int new_game;               /* 0x00692FA4, set by START */
    struct target targets[MENU_MAX_TARGETS];
    int target_count;
    int main_menu;              /* the page tree is the main menu's (game state 2) */
    int list_top;               /* 0x00692FC8: the first row shown */
    int slot;                   /* 0x00692FB4: the game chosen, -1 none */
    int names_read;             /* the slots' names are read for this page */
    char names[MENU_SAVE_SLOTS][MENU_SAVE_NAME_MAX];   /* "" for an empty slot */
    char save_name[MENU_SAVE_NAME_MAX];
    char default_name[MENU_SAVE_NAME_MAX];
    int editing;                /* 0x00692FCC: the name is typed in */
    char edit_from[MENU_SAVE_NAME_MAX]; /* 0x0056AEA4: the name before it, for a cancel */
    unsigned blink;             /* 0x0056AEA8: counts the box's frames */
    int slider_sound_x;         /* 0x00569DC0: the pointer's x at the last slider sound */
} s;

static const char *text_of(const char *key)
{
    return text_get(s.text, key);
}

static int line_height(void)
{
    return s.font->line_height + MENU_LINE_GAP;
}

static int is_target(const struct menu_item *item)
{
    switch (item->type) {
    case MENU_ITEM_BUTTON_1:
    case MENU_ITEM_BUTTON:
    case MENU_ITEM_BUTTON_7:
    case MENU_ITEM_BACK:
    case MENU_ITEM_FLAG:
        return 1;
    default:
        return 0;
    }
}

static int text_x(const struct menu_item *item, int width)
{
    return item->flags & MENU_FLAG_CENTRED ? MENU_CENTRE_X - slv_sar(width, 1) : MENU_LEFT_X;
}

static void add_target(const struct menu_item *item, int answer, const char *text, int x, int y)
{
    struct target *t;

    if (s.target_count == MENU_MAX_TARGETS) {
        return;
    }
    t = &s.targets[s.target_count++];
    t->item = item;
    t->answer = answer;
    /* 0x005322A8: from the first glyph's offset, at the font's top. */
    t->x = x + s.font->bank.frames[(u8)text[0]].x_offset;
    t->y = y + s.font->top;
    t->w = font_width(s.font, text);
    t->h = s.font->line_height;
    t->line_y = y;
}

/* silver.exe 0x00531E14 menu_layout (its first part): the first y of the
 * page, its text lines centred on line 240. */
static int first_y(const struct menu_item *page)
{
    const struct menu_item *item;
    int total = 0, y;

    for (item = page; item->type != 0; item++) {
        if (item->key != NULL && item->type != MENU_ITEM_BACK
            && item->type != MENU_ITEM_HEADING) {
            total += line_height();
        }
    }
    total -= line_height() - s.font->line_height;
    y = MENU_CENTRE_Y - slv_sar(total, 1);
    return y < MENU_TOP_MIN ? MENU_TOP_MIN : y;
}

/* ---- drawing ---------------------------------------------------------- */

static void draw_text(const char *text, int x, int y, int shade)
{
    font_draw(s.font, text, g_screen.fixed_x + x, y, shade, g_screen.pixels, g_screen.width, 0, 0,
              g_screen.width, g_screen.height);
}

/* silver.exe 0x005321BC menu_line
 * MENU_ITEM_LINE: small font, 6 pixels a character.
 * SMALFONT has capitals only: the original upper-cases the text first
 * (its call at 0x00546B59 is in the encrypted runtime; the effect is
 * read from the font, whose small letters are empty). */
static void draw_line(const char *text, int y)
{
    int x = MENU_CENTRE_X - slv_sar((int)strlen(text) * MENU_LINE_ADVANCE, 1);

    for (; *text != 0; text++, x += MENU_LINE_ADVANCE) {
        int c = (u8)*text;

        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        if (c != ' ') {
            sprite_draw_shaded(&s.small_font->bank, c, g_screen.fixed_x + x, y,
                               MENU_LINE_SHADE, g_screen.pixels, g_screen.width, 0, 0,
                               g_screen.width, g_screen.height);
        }
    }
}

static int focused(const struct menu_item *item, int answer)
{
    return s.focus >= 0 && s.targets[s.focus].item == item && s.targets[s.focus].answer == answer;
}

/* silver.exe 0x0053391C menu_question
 * One line "question (yes/no)", centred. */
static void question(const struct menu_item *item, int y, int draw)
{
    const struct menu_question *q = item->question;
    const char *parts[6];
    int widths[6], x, total = 0, i;

    parts[0] = text_of(q->question);
    parts[1] = " (";
    parts[2] = text_of(q->yes);
    parts[3] = "/";
    parts[4] = text_of(q->no);
    parts[5] = ")";
    for (i = 0; i < 6; i++) {
        widths[i] = font_width(s.font, parts[i]);
        total += widths[i];
    }
    x = MENU_CENTRE_X - slv_sar(total, 1);
    for (i = 0; i < 6; i++) {
        int answer = i == 2 ? 1 : i == 4 ? 0 : -1;

        if (!draw && answer >= 0) {
            add_target(item, answer, parts[i], x, y);
        } else if (draw) {
            draw_text(parts[i], x, y, s.style[answer >= 0 && focused(item, answer)]);
        }
        x += widths[i];
    }
}

/* ---- choices and sliders ---------------------------------------------- */

/* silver.exe 0x005324A0 menu_choice (its value): the option the
 * variable holds, the first when it holds none. */
static int choice_index(const struct menu_choice *c)
{
    int i;

    for (i = 0; c->options[i].key != NULL; i++) {
        if (c->options[i].value == *c->value) {
            return i;
        }
    }
    return 0;
}

static const char *choice_text(const struct menu_choice *c)
{
    const char *key = c->options[choice_index(c)].key;

    return c->literal ? key : text_of(key);
}

static int choice_count(const struct menu_choice *c)
{
    int n = 0;

    while (c->options[n].key != NULL) {
        n++;
    }
    return n;
}

/* silver.exe 0x005324A0 menu_choice (chosen): the next option, after
 * the last the first; `step` -1 the one before (ours, for the left
 * action). */
static void choice_step(const struct menu_choice *c, int step)
{
    int n = choice_count(c), old = *c->value, i;

    if (n == 0) {
        return;
    }
    if (s.main_menu) {
        sfx_play_race(SFX_CHOICE_MAIN, 0, SFX_CHOICE_MAIN_RACE);
    } else {
        sfx_play(SFX_CHOICE);
    }
    i = (choice_index(c) + step + n) % n;
    *c->value = c->options[i].value;
    if (c->changed != NULL && *c->value != old) {
        c->changed(*c->value);
    }
}

/* The track's place: its top left is (x, *top), the knob moves *reach
 * pixels. 0 without the bank. */
static int slider_place(int y, int *top, int *reach)
{
    const struct sprite_frame *track, *knob;

    if (s.slider == NULL || s.slider->frame_count <= SLIDER_KNOB) {
        return 0;
    }
    track = &s.slider->frames[SLIDER_TRACK];
    knob = &s.slider->frames[SLIDER_KNOB];
    /* 0x005328C1: y moves by the track's y offset, and the track is drawn
     * there with its offsets: its top is two offsets up. */
    *top = y + 2 * track->y_offset;
    *reach = track->width - knob->width;
    return 1;
}

/* silver.exe 0x0053286C menu_slider (its move): the value set, its
 * callback, and the sound. `pointer` 1 when the pointer moved it. */
static void slider_set(const struct menu_slider *sl, int value, int pointer)
{
    int old = *sl->value;

    if (value < sl->min) {
        value = sl->min;
    }
    if (value > sl->max) {
        value = sl->max;
    }
    *sl->value = value;
    if (sl->changed != NULL && value != old) {
        sl->changed(value);
    }
    if (!(sl->flags & MENU_SLIDER_SOUND) || value == old) {
        return;
    }
    /* 0x00532AF4: the pointer far enough from where it last sounded. */
    if (pointer && !(sl->flags & MENU_SLIDER_NO_WAIT)
        && abs(g_input.pointer_x - s.slider_sound_x) < SLIDER_SOUND_MOVE) {
        return;
    }
    /* MENU_SLIDER_SFX: the effects' callback has already set the new volume. */
    sfx_play(SFX_SLIDER);
    s.slider_sound_x = g_input.pointer_x;
}

/* The pointer on a slider at line y, held: the value under it. */
static void slider_follow(const struct menu_slider *sl, int y)
{
    int top, reach, px = g_input.pointer_x - g_screen.fixed_x;
    float per_pixel;

    if (!slider_place(y, &top, &reach) || reach <= 0) {
        return;
    }
    per_pixel = (float)(sl->max - sl->min) / (float)reach;
    slider_set(sl, (int)((float)(px - MENU_VALUE_X) * per_pixel) + sl->min, 1);
}

/* silver.exe 0x00405C7A: a slider's label, small font, upper case, not
 * shaded (the original's bank there, 0x005D774C, taken as SMALFONT). */
static void draw_label(const char *text, int x, int y)
{
    for (; *text != 0; text++, x += SLIDER_LABEL_ADVANCE) {
        int c = (u8)*text;

        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        if (c != ' ') {
            sprite_draw(&s.small_font->bank, c, g_screen.fixed_x + x, y, g_screen.pixels,
                        g_screen.width, 0, 0, g_screen.width, g_screen.height);
        }
    }
}

/* silver.exe 0x0053286C menu_slider (its drawing): the track, the knob
 * at the value, MIN under its left end, MAX under its right. */
static void draw_slider(const struct menu_slider *sl, int y)
{
    const struct sprite_frame *track, *knob;
    int top, reach, at, range = sl->max - sl->min;

    if (!slider_place(y, &top, &reach)) {
        return;
    }
    track = &s.slider->frames[SLIDER_TRACK];
    knob = &s.slider->frames[SLIDER_KNOB];
    at = range > 0 ? (int)((float)reach * ((float)(*sl->value - sl->min) / (float)range)) : 0;
    sprite_draw(s.slider, SLIDER_TRACK, g_screen.fixed_x + MENU_VALUE_X - track->x_offset,
                y + track->y_offset, g_screen.pixels, g_screen.width, 0, 0, g_screen.width,
                g_screen.height);
    sprite_draw_shaded(s.slider, SLIDER_KNOB,
                       g_screen.fixed_x + MENU_VALUE_X + at + slv_sar(knob->width, 1),
                       y + track->y_offset,
                       (sl->flags & MENU_SLIDER_DIM_AT_MIN) && *sl->value == sl->min
                           ? SLIDER_KNOB_DIM : 0,
                       g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
    if (sl->min_key != NULL) {
        draw_label(text_of(sl->min_key), MENU_VALUE_X, y + track->y_offset + SLIDER_LABEL_Y);
    }
    if (sl->max_key != NULL) {
        const char *max = text_of(sl->max_key);
        int w = ((int)strlen(max) - 1) * SLIDER_LABEL_ADVANCE - SLIDER_LABEL_RIGHT;

        draw_label(max, MENU_VALUE_X + reach - w, y + track->y_offset + SLIDER_LABEL_Y);
    }
}

/* A slider's target: its track and SLIDER_REACH either side. */
static void add_slider_target(const struct menu_item *item, int y)
{
    struct target *t;
    int top, reach;

    if (s.target_count == MENU_MAX_TARGETS || !slider_place(y, &top, &reach)) {
        return;
    }
    t = &s.targets[s.target_count++];
    t->item = item;
    t->answer = -1;
    t->x = MENU_VALUE_X - SLIDER_REACH;
    t->y = top;
    t->w = s.slider->frames[SLIDER_TRACK].width + 2 * SLIDER_REACH;
    t->h = s.slider->frames[SLIDER_TRACK].height;
    t->line_y = y;
}

/* ---- the saved games' list --------------------------------------------- */

/* silver.exe 0x0052874C: every slot's name, "" when it is empty. */
static void read_names(void)
{
    int i;

    for (i = 0; i < MENU_SAVE_SLOTS; i++) {
        if (!save_peek(i, s.names[i], sizeof(s.names[i]))) {
            s.names[i][0] = 0;
        }
    }
    s.names_read = 1;
}

/* 0x005320D9: the list's first row. */
static int list_y(void)
{
    return MENU_CENTRE_Y - slv_sar(line_height() * SAVE_LIST_ROWS, 1) - SAVE_LIST_UP;
}

static const char *slot_text(int slot)
{
    return s.names[slot][0] != 0 ? s.names[slot] : text_of(EMPTY_KEY);
}

static void add_rect_target(const struct menu_item *item, int answer, int x, int y, int w, int h)
{
    struct target *t;

    if (s.target_count == MENU_MAX_TARGETS) {
        return;
    }
    t = &s.targets[s.target_count++];
    t->item = item;
    t->answer = answer;
    t->x = x;
    t->y = y;
    t->w = w;
    t->h = h;
    t->line_y = y;
}

/* silver.exe 0x00532E70 menu_save_list: 8 rows of the 64 slots, each a
 * box SAVE_BOX_W wide with the game's name, or EMPTY, centred. The
 * chosen game is drawn as under the pointer. Not done: the box itself
 * (0x005284DC). */
static void save_list(const struct menu_item *item, int draw)
{
    int r, y = list_y(), fh = s.font->line_height;

    for (r = 0; r < SAVE_LIST_ROWS; r++, y += line_height()) {
        int slot = s.list_top + r;

        if (slot >= MENU_SAVE_SLOTS) {
            break;
        }
        if (!draw) {
            add_rect_target(item, slot, SAVE_BOX_X, y, SAVE_BOX_W, fh + SAVE_BOX_GAP);
        } else {
            const char *text = slot_text(slot);

            draw_text(text, MENU_CENTRE_X - slv_sar(font_width(s.font, text), 1), y + fh,
                      s.style[focused(item, slot) || slot == s.slot]);
        }
    }
}

/* silver.exe 0x0053352C menu_save_name (draw_input_box): the name in a
 * box at the top, centred; on the LOAD page the chosen game's. While it
 * is typed in (edit_name), from the box's left with a blinking caret. */
static void save_name(const struct menu_item *item, int draw)
{
    const char *text;

    if (!draw) {
        return;
    }
    s.blink++;
    if (item->flags & MENU_FLAG_SHOW_ONLY) {
        text = s.slot >= 0 && s.names[s.slot][0] != 0 ? s.names[s.slot] : "";
    } else {
        text = s.slot >= 0 ? s.save_name : "";
    }
    if (s.editing && !(item->flags & MENU_FLAG_SHOW_ONLY)) {
        int x = SAVE_BOX_X + SAVE_TYPED_X;

        draw_text(text, x, SAVE_NAME_Y + s.font->line_height, s.style[SAVE_NAME_STYLE]);
        if (s.blink & SAVE_CARET_BLINK) {
            draw_text(SAVE_CARET, x + font_width(s.font, text), SAVE_NAME_Y + s.font->line_height,
                      s.style[SAVE_NAME_STYLE]);
        }
    } else if (text[0] != 0) {
        draw_text(text, MENU_CENTRE_X - slv_sar(font_width(s.font, text), 1),
                  SAVE_NAME_Y + s.font->line_height, s.style[SAVE_NAME_STYLE]);
    }
}

/* silver.exe 0x00534CC4 menu_scroll_arrow: a glyph that presses up or
 * down for the list while it is under the pointer. */
static void scroll_arrow(const struct menu_item *item, int draw)
{
    const struct scroll_arrow *a = &SCROLL_ARROWS[item->value];
    const struct sprite_frame *f;

    if (a->glyph >= s.font->bank.frame_count) {
        return;
    }
    f = &s.font->bank.frames[a->glyph];
    if (!draw) {
        add_rect_target(item, -1, a->x + f->x_offset, a->y + f->y_offset, f->width, f->height);
    } else {
        sprite_draw_shaded(&s.font->bank, a->glyph, g_screen.fixed_x + a->x, a->y,
                           s.style[focused(item, -1)], g_screen.pixels, g_screen.width, 0, 0,
                           g_screen.width, g_screen.height);
    }
}

/* The list moved by `step` rows, kept to the slots. */
static void scroll_list(int step)
{
    s.list_top += step;
    if (s.list_top > MENU_SAVE_SLOTS - SAVE_LIST_ROWS) {
        s.list_top = MENU_SAVE_SLOTS - SAVE_LIST_ROWS;
    }
    if (s.list_top < 0) {
        s.list_top = 0;
    }
}

/* silver.exe 0x00531E14 menu_layout, with 0x005322A8 menu_button
 * Lays the page out (draw 0: finds the targets) or draws it (draw 1). */
static void walk_page(int draw)
{
    const struct menu_item *item;
    int y = first_y(s.page);

    if (!draw) {
        s.target_count = 0;
    }
    for (item = s.page; item->type != 0; item++) {
        const char *text = item->key != NULL ? text_of(item->key) : NULL;
        int x;

        if (((item->flags & MENU_FLAG_MAIN_MENU_ONLY) && !s.main_menu)
            || (item->type == MENU_ITEM_CHOICE && choice_count(item->choice) < 2)) {
            continue;                   /* ours: nothing to choose here */
        }
        if (text == NULL && item->type == MENU_ITEM_CHOICE) {
            text = item->literal;       /* ours: a label the texts lack */
        }
        x = text != NULL ? text_x(item, font_width(s.font, text)) : 0;

        switch (item->type) {
        case MENU_ITEM_STYLE:
            s.style = item->style;
            break;
        case MENU_ITEM_SET_Y:
            y = item->value;
            break;
        case MENU_ITEM_HEADING:
            if (draw) {
                draw_text(text, x, MENU_HEADING_Y, s.style[0]);
            }
            break;
        case MENU_ITEM_CHOICE:
            /* 0x00531FBC: the label, the option at MENU_VALUE_X. The
             * label shows the focus too (ours, for the pad). */
            if (draw) {
                draw_text(text, x, y, s.style[focused(item, -1)]);
                draw_text(choice_text(item->choice), MENU_VALUE_X, y, s.style[focused(item, -1)]);
            } else {
                add_target(item, -1, choice_text(item->choice), MENU_VALUE_X, y);
            }
            y += line_height();
            break;
        case MENU_ITEM_SLIDER:
            /* 0x00531F87: the label, the slider at MENU_VALUE_X. */
            if (draw) {
                draw_text(text, x, y, s.style[focused(item, -1)]);
                draw_slider(item->slider, y);
            } else {
                add_slider_target(item, y);
            }
            y += line_height();
            break;
        case MENU_ITEM_QUESTION:
            question(item, y, draw);
            break;
        case MENU_ITEM_LINE:
            if (draw) {
                draw_line(item->literal, y);
            }
            y += MENU_LINE_ADVANCE;
            break;
        case MENU_ITEM_SAVE_LIST:
            save_list(item, draw);
            y += line_height();         /* 0x005320F3 */
            break;
        case MENU_ITEM_SAVE_NAME:
            save_name(item, draw);
            break;
        case MENU_ITEM_SCROLL:
            scroll_arrow(item, draw);
            break;
        case MENU_ITEM_15:
            break;
        default:
            if (is_target(item)) {
                if (draw) {
                    draw_text(text, x, y, s.style[focused(item, -1)]);
                } else {
                    add_target(item, -1, text, x, y);
                }
                y += line_height();
            }
            break;
        }
    }
}

/* ---- running ---------------------------------------------------------- */

static int pointer_target(void)
{
    int px = g_input.pointer_x - g_screen.fixed_x, py = g_input.pointer_y, i;

    for (i = 0; i < s.target_count; i++) {
        const struct target *t = &s.targets[i];

        if (px >= t->x && px < t->x + t->w && py >= t->y && py < t->y + t->h) {
            return i;
        }
    }
    return -1;
}

static int pointer_device(void)
{
    return g_input.last_device == INPUT_DEVICE_MOUSE || g_input.last_device == INPUT_DEVICE_TOUCH;
}

static int page_has(const struct menu_item *page, enum menu_item_type type)
{
    for (; page->type != 0; page++) {
        if (page->type == type) {
            return 1;
        }
    }
    return 0;
}

static void set_page(const struct menu_item *page)
{
    int i;

    s.page = page;
    s.focus = -1;
    s.editing = 0;
    if (page_has(page, MENU_ITEM_SAVE_LIST)) {
        read_names();
        s.list_top = 0;
        s.slot = -1;
    }
    walk_page(0);
    if (!pointer_device() && s.target_count > 0) {
        /* A question starts on its safe answer: NO; a list on its first
         * row, not on an arrow (the arrows are the pointer's). */
        for (i = 0; i < s.target_count - 1 && s.targets[i].item->type == MENU_ITEM_SCROLL; i++) {
        }
        s.focus = s.targets[i].item->type == MENU_ITEM_QUESTION && i + 1 < s.target_count ? i + 1 : i;
    }
}

/* Ours: the page laid out again (new texts or fonts), the focus kept. */
void menu_refresh(void)
{
    int focus = s.focus;

    walk_page(0);
    s.focus = focus < s.target_count ? focus : s.target_count - 1;
}

/* silver.exe 0x0053183C menu_open */
void menu_open(const struct menu_item *page, const struct font *font,
               const struct font *small_font, const struct sprite_bank *slider,
               const struct text_file *text)
{
    int i;

    memset(&s, 0, sizeof(s));
    for (i = 0; i < platform_language_count() && i < PLATFORM_LANGUAGES_MAX; i++) {
        size_t c;

        snprintf(s_language_names[i], sizeof(s_language_names[i]), "%s", platform_language_name(i));
        for (c = 0; s_language_names[i][c] != 0; c++) {
            s_language_names[i][c] = (char)toupper((unsigned char)s_language_names[i][c]);
        }
        s_language_options[i].key = s_language_names[i];
        s_language_options[i].value = i;
    }
    s_language_options[i].key = NULL;
    g_options.language = platform_language();
    s.font = font;
    s.small_font = small_font;
    s.slider = slider;
    s.slot = -1;
    s.main_menu = page == g_menu_main;
    s.text = text;
    s.style = STYLE_MAIN;
    set_page(page);
}

/* silver.exe 0x00533C9C menu_run (its actions)
 * The action of a target, as menu_button sets it and menu_run does it. */
static enum menu_result choose(const struct target *t)
{
    const struct menu_item *item = t->item;
    int action = item->action;

    if (item->type == MENU_ITEM_CHOICE) {
        choice_step(item->choice, 1);
        return MENU_RESULT_NONE;
    }
    if (item->type == MENU_ITEM_SCROLL) {
        scroll_list(SCROLL_ARROWS[item->value].step);
        return MENU_RESULT_NONE;
    }
    if (item->type == MENU_ITEM_SAVE_LIST) {
        /* 0x005330A8: a game is chosen by choosing it twice (the
         * original's double click, 25 ticks). */
        int again = t->answer == s.slot;

        s.slot = t->answer;
        if (item->value == MENU_SAVE_LIST_LOAD) {
            return again && s.names[s.slot][0] != 0 ? MENU_RESULT_LOAD : MENU_RESULT_NONE;
        }
        if (!again) {
            snprintf(s.save_name, sizeof(s.save_name), "%s",
                     s.names[s.slot][0] != 0 ? s.names[s.slot] : s.default_name);
            snprintf(s.edit_from, sizeof(s.edit_from), "%s", s.save_name);
            s.editing = 1;
            return MENU_RESULT_NONE;
        }
        s.editing = 0;
        action = MENU_ACTION_SAVE;
    }
    if (action == MENU_ACTION_SAVE) {
        if (s.slot < 0) {
            return MENU_RESULT_NONE;
        }
        if (item->type != MENU_ITEM_QUESTION && s.names[s.slot][0] != 0 && s.depth < MENU_MAX_DEPTH) {
            s.stack[s.depth++] = s.page;
            set_page(PAGE_REPLACE);
            return MENU_RESULT_NONE;
        }
        if (item->type != MENU_ITEM_QUESTION || t->answer == 1) {
            return MENU_RESULT_SAVE;
        }
    }
    if (item->type == MENU_ITEM_SLIDER) {
        return MENU_RESULT_NONE;
    }
    if (item->type == MENU_ITEM_FLAG) {
        if (action == MENU_ACTION_RESUME) {
            return MENU_RESULT_RESUME;
        }
        s.new_game = 1;
        return MENU_RESULT_NEW_GAME;
    }
    if (item->type == MENU_ITEM_QUESTION) {
        action = t->answer == 1 ? item->action : MENU_ACTION_BACK;
    }
    if (action == MENU_ACTION_QUIT) {
        return MENU_RESULT_QUIT;
    }
    if (action == MENU_ACTION_BACK) {
        if (s.depth == 0) {
            return MENU_RESULT_RESUME;  /* the save page's BACK: back to the game */
        }
        if (s.depth > 0) {
            set_page(s.stack[--s.depth]);
            if (s.depth < s.parchment_depth) {
                s.parchment_depth = 0;
            }
        }
        return MENU_RESULT_NONE;
    }
    if (action >= MENU_ACTION_OPEN_FIRST && action <= MENU_ACTION_OPEN_LAST) {
        const struct menu_item *page = item->page;

        if (page != NULL && s.depth < MENU_MAX_DEPTH) {
            s.stack[s.depth++] = s.page;
            if ((item->flags & MENU_FLAG_PARCHMENT) && s.parchment_depth == 0) {
                s.parchment_depth = s.depth;
            }
            set_page(page);
        }
    }
    return MENU_RESULT_NONE;
}

/* Cancel: the page's BACK, or NO to a question. */
static enum menu_result cancel(void)
{
    int i;

    for (i = 0; i < s.target_count; i++) {
        const struct target *t = &s.targets[i];

        /* Ours: the in-game menu's BACK is a flag that resumes. */
        if (t->item->type == MENU_ITEM_BACK || (t->item->type == MENU_ITEM_QUESTION && t->answer == 0)
            || (t->item->type == MENU_ITEM_FLAG && t->item->action == MENU_ACTION_RESUME)) {
            return choose(t);
        }
    }
    return MENU_RESULT_NONE;
}

int menu_slot(void)
{
    return s.slot;
}

const char *menu_save_name(void)
{
    return s.save_name;
}

void menu_set_default_save_name(const char *name)
{
    snprintf(s.default_name, sizeof(s.default_name), "%.*s", SAVE_NAME_CHARS, name);
}

int menu_on_parchment(void)
{
    return s.all_parchment || s.parchment_depth != 0;
}

void menu_keep_parchment(void)
{
    s.all_parchment = 1;
}

/* silver.exe 0x00533C9C menu_run */
/* silver.exe 0x005336CF .. 0x00533847, the name typed in: a letter
 * goes on its end (but a space first, and past SAVE_NAME_CHARS - 1),
 * Backspace takes the last off, Enter keeps it and saves (its +0 set),
 * Escape puts it back. Ours: A keeps it too and B puts it back, and
 * Space, which is also a confirm, types a space. */
static enum menu_result edit_name(void)
{
    size_t n = strlen(s.save_name);
    const char *c;
    int i;

    for (c = g_input.typed; *c != 0; c++) {
        if ((*c == ' ' && n == 0) || n >= SAVE_NAME_CHARS - 1) {
            continue;
        }
        s.save_name[n++] = *c;
        s.save_name[n] = 0;
    }
    if (input_pressed(INPUT_ERASE) && n > 0) {
        s.save_name[--n] = 0;
    }
    if (input_pressed(INPUT_CANCEL)) {
        snprintf(s.save_name, sizeof(s.save_name), "%s", s.edit_from);
        s.editing = 0;
        return MENU_RESULT_NONE;
    }
    if (input_pressed(INPUT_CONFIRM) && strchr(g_input.typed, ' ') == NULL && n > 0) {
        for (i = 0; i < s.target_count; i++) {
            if (s.targets[i].item->type == MENU_ITEM_SAVE_LIST && s.targets[i].answer == s.slot) {
                return choose(&s.targets[i]);
            }
        }
    }
    return MENU_RESULT_NONE;
}

enum menu_result menu_step(void)
{
    enum menu_result result = MENU_RESULT_NONE;

    if (s.editing && !page_has(s.page, MENU_ITEM_SAVE_LIST)) {
        s.editing = 0;
    }
    if (s.editing) {
        walk_page(0);
        if (pointer_device() && (g_input.released >> INPUT_POINTER_PRIMARY & 1)) {
            int t = pointer_target();

            if (t >= 0) {
                return choose(&s.targets[t]);
            }
            return MENU_RESULT_NONE;
        }
        return edit_name();
    }

    walk_page(0);
    if (s.focus >= s.target_count) {
        s.focus = -1;
    }

    /* The pointer: the item under it has the focus while it is used. */
    if (pointer_device()) {
        s.focus = pointer_target();
        if (s.focus >= 0 && s.targets[s.focus].item->type == MENU_ITEM_SLIDER) {
            /* 0x00532A97: the slider follows the pointer while it is held. */
            if (g_input.down >> INPUT_POINTER_PRIMARY & 1) {
                slider_follow(s.targets[s.focus].item->slider, s.targets[s.focus].line_y);
            }
        } else if (s.focus >= 0 && (g_input.released >> INPUT_POINTER_PRIMARY & 1)) {
            result = choose(&s.targets[s.focus]);
        }
    }

    /* The gamepad and the keyboard: steps between the targets; left and
     * right move a slider or a choice that has the focus. */
    if (s.target_count > 0) {
        const struct menu_item *at = s.focus >= 0 ? s.targets[s.focus].item : NULL;
        int step = 0, change = 0;

        if (input_pressed(INPUT_LEFT)) change = -1;
        if (input_pressed(INPUT_RIGHT)) change = 1;
        if (change != 0 && at != NULL && at->type == MENU_ITEM_SLIDER) {
            const struct menu_slider *sl = at->slider;
            int per = (sl->max - sl->min + SLIDER_PAD_STEPS - 1) / SLIDER_PAD_STEPS;

            slider_set(sl, *sl->value + change * (per > 0 ? per : 1), 0);
            change = 0;
        } else if (change != 0 && at != NULL && at->type == MENU_ITEM_CHOICE) {
            choice_step(at->choice, change);
            change = 0;
        }
        if (input_pressed(INPUT_UP)) step = -1;
        if (input_pressed(INPUT_DOWN)) step = 1;
        if (step == 0) step = change;
        /* A list's first or last row shown: the list scrolls (as its
         * arrows, 0x005331BC) while there are rows past it. */
        if (step != 0 && at != NULL && at->type == MENU_ITEM_SAVE_LIST) {
            int row = s.targets[s.focus].answer - s.list_top;

            if ((step < 0 && row == 0 && s.list_top > 0)
                || (step > 0 && row == SAVE_LIST_ROWS - 1
                    && s.list_top + SAVE_LIST_ROWS < MENU_SAVE_SLOTS)) {
                scroll_list(step);
                step = 0;
            }
        }
        if (step != 0) {
            int tries = s.target_count;

            do {
                s.focus = s.focus < 0 ? 0 : (s.focus + step + s.target_count) % s.target_count;
            } while (--tries > 0 && s.targets[s.focus].item->type == MENU_ITEM_SCROLL);
        }
        if (input_pressed(INPUT_CONFIRM) && s.focus >= 0 && result == MENU_RESULT_NONE) {
            result = choose(&s.targets[s.focus]);
        }
    }
    if (input_pressed(INPUT_CANCEL) && result == MENU_RESULT_NONE) {
        result = cancel();
    }

    return result;
}

void menu_draw(void)
{
    walk_page(1);
}
