/*
 * menu.h - the menu pages: the main menu and its options, as silver.exe
 * lays them out (0x00531E14), draws them (0x005322A8) and runs them
 * (0x00533C9C).
 *
 * A page is a list of items. Text items are centred (flag 4) or at
 * x = 32; they stack from a y that centres the page on line 240, one
 * line every font line height + 8. Layout items move the y or change
 * the text style. The page tables are transcribed from silver.exe
 * (0x0056ADC0 and the pages it reaches) in menu.c.
 *
 * The original is played with the mouse: the item under the pointer is
 * highlighted, a click chooses it. Here a gamepad or the keyboard moves
 * a focus between the items too (docs/controls.md); the pointer moves
 * the same focus when it is used.
 */

#ifndef SLV_MENU_H
#define SLV_MENU_H

#include "silver.h"

struct font;
struct text_file;

/* Item types: the original's numbers. */
enum menu_item_type {
    MENU_ITEM_BUTTON_1 = 1,     /* text with an action (unused so far) */
    MENU_ITEM_CHOICE = 2,       /* text and a value to cycle (PREFS) */
    MENU_ITEM_SLIDER = 3,       /* text and a slider (BRIGHT, volumes) */
    MENU_ITEM_BUTTON = 4,       /* text; its action opens a page */
    MENU_ITEM_SAVE_NAME = 5,    /* LOAD page: not done yet */
    MENU_ITEM_SAVE_LIST = 6,    /* LOAD page: not done yet */
    MENU_ITEM_BUTTON_7 = 7,     /* (unused so far) */
    MENU_ITEM_BACK = 8,         /* text; action 2, back */
    MENU_ITEM_HEADING = 9,      /* text at y = 80, not chosen */
    MENU_ITEM_FLAG = 10,        /* text; sets a variable to 1 */
    MENU_ITEM_SAVE_SLOT = 11,   /* LOAD page: not done yet */
    MENU_ITEM_SET_Y = 12,       /* the next item's y */
    MENU_ITEM_STYLE = 13,       /* the text shades */
    MENU_ITEM_QUESTION = 14,    /* "question (yes/no)" on one line */
    MENU_ITEM_15 = 15,          /* (unused so far) */
    MENU_ITEM_LINE = 16         /* a line of literal text, small font */
};

/* Item flags: the original's high 16 bits of the type word. */
#define MENU_FLAG_CENTRED 4
/* Not the original's: the item's page callbacks are 0x00530E50 (open:
 * the parchment, levels/MENU.RAW, and its palette) and 0x00530E80
 * (close: back to the video). */
#define MENU_FLAG_PARCHMENT 0x10000

/* Actions (0x00692FE8). */
enum menu_action {
    MENU_ACTION_NONE = 0,
    MENU_ACTION_QUIT = 1,
    MENU_ACTION_BACK = 2,
    MENU_ACTION_START = 3,      /* a flag item: START */
    MENU_ACTION_RESUME = 4,     /* a flag item: back to the game */
    MENU_ACTION_OPEN_FIRST = 5, /* 5 .. 11 open the item's page */
    MENU_ACTION_OPEN_LAST = 11
};

/* What a page wants of the game. */
enum menu_result {
    MENU_RESULT_NONE,
    MENU_RESULT_NEW_GAME,       /* START */
    MENU_RESULT_QUIT,           /* QUIT, then YES */
    MENU_RESULT_IDLE_MOVIE,     /* no input for a while: the intro (main_menu_tick's) */
    MENU_RESULT_RESUME          /* the in-game menu's BACK: menu_run's 4 */
};

struct menu_item;

struct menu_question {
    const char *question, *yes, *no;    /* text keys */
};

struct menu_item {
    enum menu_item_type type;
    int flags;
    const char *key;            /* text key, or NULL */
    int action;
    const struct menu_item *page;           /* MENU_ITEM_BUTTON */
    int value;                              /* MENU_ITEM_SET_Y: the y */
    const int *style;                       /* MENU_ITEM_STYLE */
    const char *literal;                    /* MENU_ITEM_LINE */
    const struct menu_question *question;   /* MENU_ITEM_QUESTION */
};

/* The main menu's page (0x0056ADC0). */
extern const struct menu_item g_menu_main[];

/* The page Escape opens in the game, game state 6 (0x0056ACD0). */
extern const struct menu_item g_menu_in_game[];

/* Opens a menu at `page`. silver.exe 0x0053183C */
void menu_open(const struct menu_item *page, const struct font *font,
               const struct font *small_font, const struct text_file *text);

/* Every page on the parchment, as the in-game menu has them
 * (menu_parchment_enter(1), 0x0053111C). Call after menu_open. */
void menu_keep_parchment(void);

/* Runs the menu one frame with the input of this frame. */
enum menu_result menu_step(void);

/* Draws the page into the screen at g_screen.fixed_x. */
void menu_draw(void);

/* 1 while the page shown is over the parchment, 0 over the video. */
int menu_on_parchment(void);

#endif /* SLV_MENU_H */
