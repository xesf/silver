/* invpage.c - the inventory page (invpage.h) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "combat.h"
#include "input.h"
#include "invpage.h"
#include "items.h"
#include "mapscreen.h"
#include "object.h"
#include "pie.h"
#include "piemenu.h"
#include "screen.h"
#include "script.h"
#include "sfx.h"
#include "sprite.h"
#include "text.h"

/* Sprite banks by id (0x005D6FA8). */
#define BANK_PORTRAITS 3                    /* BIGPORTS (0x00592A58) */
#define BANK_CARDS 7                        /* C_CARDS */
#define BANK_ITEMS 10                       /* C_ITEMS */
#define BANK_TEXT 41                        /* 0x005D774C, taken as SMALFONT (as menu.c) */
#define FRAME_NO_PORTRAIT 5                 /* C_CARDS: no portrait (0x00450A78) */
#define FRAME_PORTRAIT_BORDER 0             /* C_CARDS: drawn over it */
#define FRAME_MAP 10                        /* C_ITEMS: the map's button (+0xC8) */
#define FRAME_MAP_ON 11                     /* and under the pointer (+0xDC) */
#define FRAME_MONEY 2                       /* C_ITEMS (+0x28) */
#define FRAME_COUNTER_1 0                   /* C_ITEMS: the first watched item */
#define FRAME_COUNTER_2 9                   /* C_ITEMS (+0xB4) */
#define FRAME_ITEM_ON 4                     /* C_ITEMS: behind the item under the pointer (+0x50) */
#define FRAME_TIMES 1                       /* SMALFONT: before a count (0x0045118C) */

/* The layout, 640 x 480 (0x00450990 ..). */
#define BOX_COLOUR 0x0F
#define BOX_CORNER 8
#define STATS_X 0
#define STATS_W 0x218
#define STATS_H 0x60
#define PORTRAIT_X 0x2C
#define PORTRAIT_Y 0x20
#define HANDLE_Y 0x42
#define LINES_X 0x5E
#define LINES_X2 (0x5E + 0xF6)              /* the second column */
#define LINES_Y 8
#define LINE_H 0xB
#define VALUE_DX 0xA8
#define ITEM_NAME_DY 0x3C                   /* the item under the pointer: its name */
#define ITEM_TEXT_DY 0x46                   /* and what it does */
#define PANEL_X 0x219
#define PANEL_W 0x67
#define BUTTON_X1 0x235
#define BUTTON_X2 0x261
#define BUTTON_Y1 0x17
#define BUTTON_Y2 0x47
#define COLUMN_X 0x25
#define COLUMN_DX 0x3F
#define COLUMN_Y 0x6A
#define COLUMN_FIRST_DY 0x2A
#define COLUMN_DY 0x2B
#define COUNT_DX 8
#define COUNT_DIGIT_DX 14
#define COUNT_DY 12
#define GLYPH_W 6                           /* the page's text, a letter every 6 pixels (0x00405C7A) */
#define HEROES_BAND_W 0x218                 /* a click above y 0x60 left of it: the next hero (0x0045137C) */

#define SHOWING_MAP_TICKS 0x32              /* 0x00451502 */
#define BLINK_MASK 7                        /* 0x00450DAB */

/* The page's words, the global text's MENU tokens (0x0045235C). */
#define TEXT_SECTION "MENU"
enum word { W_LEVEL, W_HIT_POINTS, W_MAGIC, W_STRENGTH, W_DEXTERITY, W_RANGED, W_CONSTITUTION, W_WISDOM,
            W_ARMOUR, W_DEFENCE, W_DAMAGE, WORDS };
static const char *const WORD_TOKENS[WORDS] = {
    "LEVEL", "H_POINTS", "MAGIC", "STRENGTH", "DEXT", "R_SKILL", "CONST", "WISDOM", "A_CLASS", "DEFENCE", "DAMAGE"
};

/* The statistics (+0x6C) shown: a word, the value's offset, and the
 * offset of its most (0 none), in two columns (0x00450A10). */
#define STATS_LEVEL 0x04
#define STATS_STRENGTH 0x08
#define STATS_DEXTERITY 0x0C
#define STATS_RANGED 0x10
#define STATS_WISDOM 0x14
#define STATS_CONSTITUTION 0x18
#define STATS_HIT_POINTS 0x1C
#define STATS_MAGIC 0x20
#define STATS_HIT_POINTS_MOST 0x24
#define STATS_MAGIC_MOST 0x28
#define STATS_ARMOUR 0x2C
static const struct { int word; u32 at, most; int column; } LINES[] = {
    { W_LEVEL, STATS_LEVEL, 0, 0 },
    { W_HIT_POINTS, STATS_HIT_POINTS, STATS_HIT_POINTS_MOST, 0 },
    { W_MAGIC, STATS_MAGIC, STATS_MAGIC_MOST, 0 },
    { W_STRENGTH, STATS_STRENGTH, 0, 0 },
    { W_DEXTERITY, STATS_DEXTERITY, 0, 0 },
    { W_RANGED, STATS_RANGED, 0, 1 },
    { W_CONSTITUTION, STATS_CONSTITUTION, 0, 1 },
    { W_WISDOM, STATS_WISDOM, 0, 1 },
    { W_ARMOUR, STATS_ARMOUR, 0, 1 },
};

/* The item table entry's and the item object's. */
#define ITEM_OBJECT_ENTRY 0xE4
#define ITEM_OBJECT_LEVEL 0x154             /* a spell's level (pie.c's ITEM_OBJECT_154, 0x0045217F) */
#define ENTRY_AMOUNT 0x50                   /* food's hit points */
#define ENTRY_LEVEL 0x54                    /* a weapon's level, 0 none */
#define KIND_WEAPON 1
#define KIND_MAGIC 6
#define KIND_WEAPON_7 7
#define KIND_11 11

#define COUNTER_NOW 4                       /* pie.c's */
#define COUNTER_ENTRY_SIZE 8
#define COUNTER_ENTRY_POINTER 4
#define COUNTER_MONEY 0                     /* the watched counters shown (0x00450E74) */
#define COUNTER_1 1
#define COUNTER_2 5

#define SFX_OPEN 0x60                       /* 0x0045123B */
#define SFX_CLOSE 0x61                      /* 0x0045162B */
#define SFX_FOCUS 0x62                      /* 0x0053437C */
#define SFX_REFUSED 0x66                    /* 0x004514E4 */

#define CELLS_MAX (PIE_NODES * PIE_OCTANTS + 1)

struct cell {                               /* a place the pad can choose: an item, or the map's button */
    int x, y;
    u32 item;                               /* 0: the map's button */
};

static u8 s_backdrop[SCREEN_MAX_WIDTH * SCREEN_HEIGHT];  /* the scene as it was (0x0055CF50) */
static int s_backdrop_width;

static struct {
    int asked, open;
    u32 hero;
    int showing_map;                        /* 0x0056B7AC */
    int ticks;
    int hero_count;                         /* 0x005D76F0 */
    struct text_file text;
    int text_ok;
    const char *words[WORDS];
    struct cell cells[CELLS_MAX];
    int cell_count;
    int chosen;                             /* the pad's cell, -1 none */
    int hovered;                            /* the cell under the pointer or chosen */
    int was_hovered;
    u32 hovered_item;                       /* 0x005D75C4 (its name) */
    int map_on;                             /* 0x005D75C0 */
} s;

static u32 word_at(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

void invpage_ask(u32 hero, int showing_map)
{
    s.asked = 1;
    s.hero = hero;
    s.showing_map = showing_map;
}

int invpage_asked(void)
{
    int asked = s.asked;

    s.asked = 0;
    return asked;
}

/* ---- drawing ------------------------------------------------------------ */

static int fx(int x)
{
    return g_screen.fixed_x + x;
}

static void plot(int x, int y)
{
    x = fx(x);
    if (x >= 0 && x < g_screen.width && y >= 0 && y < g_screen.height) {
        g_screen.pixels[y * g_screen.width + x] = BOX_COLOUR;
    }
}

/* silver.exe 0x00403599: a box's outline, its corners rounded over 8
 * pixels. */
static void draw_box(int x, int y, int w, int h)
{
    static const int CORNER[BOX_CORNER] = { 6, 4, 3, 2, 1, 1, 0, 0 };
    int i, r;

    for (i = BOX_CORNER; i < w - BOX_CORNER; i++) {
        plot(x + i, y);
        plot(x + i, y + h - 1);
    }
    for (i = BOX_CORNER; i < h - BOX_CORNER; i++) {
        plot(x, y + i);
        plot(x + w - 1, y + i);
    }
    for (r = 0; r < BOX_CORNER; r++) {
        int c = CORNER[r], wide = r < 2 ? 2 : 1;

        for (i = 0; i < wide; i++) {
            plot(x + c + i, y + r);
            plot(x + w - 1 - c - i, y + r);
            plot(x + c + i, y + h - 1 - r);
            plot(x + w - 1 - c - i, y + h - 1 - r);
        }
    }
}

static void draw_frame(int bank, int frame, int x, int y)
{
    const struct sprite_bank *b = piemenu_bank(bank);

    if (b != NULL && frame >= 0 && frame < b->frame_count) {
        sprite_draw(b, frame, fx(x), y, g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
    }
}

static int frame_hit(int bank, int frame, int x, int y)
{
    const struct sprite_bank *b = piemenu_bank(bank);
    const struct sprite_frame *f;
    int px = g_input.pointer_x - fx(x), py = g_input.pointer_y - y;

    if (b == NULL || frame < 0 || frame >= b->frame_count) {
        return 0;
    }
    f = &b->frames[frame];
    return px >= f->x_offset && px < f->x_offset + f->width && py >= f->y_offset && py < f->y_offset + f->height;
}

/* silver.exe 0x00405C7A: text in capitals, a letter every 6 pixels. */
static void draw_text(const char *text, int x, int y)
{
    const struct sprite_bank *b = piemenu_bank(BANK_TEXT);

    for (; b != NULL && text != NULL && *text != '\0'; text++, x += GLYPH_W) {
        int c = (unsigned char)*text;

        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        if (c != ' ' && c < b->frame_count) {
            sprite_draw(b, c, fx(x), y, g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
        }
    }
}

/* silver.exe 0x0053D6E0: centred on x. */
static void draw_text_centred(const char *text, int x, int y)
{
    draw_text(text, x - (int)strlen(text) * GLYPH_W / 2, y);
}

static const char *word(int w)
{
    return s.words[w] != NULL ? s.words[w] : WORD_TOKENS[w];
}

/* silver.exe 0x00452148: what the item under the pointer does. */
static void item_text(u32 item, char *out, size_t size)
{
    u32 entry = word_at(item + ITEM_OBJECT_ENTRY);
    s32 level = (s32)word_at(entry + ENTRY_LEVEL);

    out[0] = '\0';
    switch (word_at(entry + ITEM_KIND)) {
    case KIND_WEAPON:
    case KIND_WEAPON_7:
        if (level != 0) {
            snprintf(out, size, "%s %d  %s %d", word(W_LEVEL), (int)level, word(W_DAMAGE),
                     combat_item_stat(s.hero, item));
        } else {
            snprintf(out, size, "%s %d", word(W_DAMAGE), combat_item_stat(s.hero, item));
        }
        break;
    case ITEM_KIND_BOW:
    case KIND_11:
        if (level != 0) {
            snprintf(out, size, "%s %d", word(W_LEVEL), (int)level);
        }
        break;
    case ITEM_KIND_SHIELD:
        snprintf(out, size, "%s %d", word(W_DEFENCE), combat_item_stat(s.hero, item));
        break;
    case KIND_MAGIC:
        snprintf(out, size, "%s %d", word(W_LEVEL), (int)(s32)word_at(item + ITEM_OBJECT_LEVEL));
        break;
    case ITEM_KIND_FOOD:
        snprintf(out, size, "+%d", (int)(s32)word_at(entry + ENTRY_AMOUNT));
        break;
    default:
        break;
    }
}

/* silver.exe 0x00450A10: the hero's statistics. */
static void draw_stats(void)
{
    u32 st = word_at(s.hero + OBJECT_STATS), portrait = word_at(s.hero + OBJECT_PORTRAIT);
    u32 handle = word_at(s.hero + OBJECT_HANDLE);
    char value[32];
    size_t i;
    int y = LINES_Y;

    draw_box(STATS_X, 0, STATS_W, STATS_H);
    if (portrait != 0) {
        draw_frame(BANK_PORTRAITS, (int)portrait - 1, PORTRAIT_X, PORTRAIT_Y);
    } else {
        draw_frame(BANK_CARDS, FRAME_NO_PORTRAIT, PORTRAIT_X, PORTRAIT_Y);
        draw_frame(BANK_CARDS, FRAME_PORTRAIT_BORDER, PORTRAIT_X, PORTRAIT_Y);
    }
    if (handle != 0 && script_string(handle) != NULL) {
        draw_text_centred(script_string(handle), PORTRAIT_X, HANDLE_Y);
    }
    for (i = 0; st != 0 && i < sizeof(LINES) / sizeof(LINES[0]); i++) {
        int x = LINES[i].column == 0 ? LINES_X : LINES_X2;

        if (i > 0 && LINES[i].column != LINES[i - 1].column) {
            y = LINES_Y;
        }
        if (LINES[i].most != 0) {
            snprintf(value, sizeof(value), "%d/%d", (int)(s32)word_at(st + LINES[i].at),
                     (int)(s32)word_at(st + LINES[i].most));
        } else {
            snprintf(value, sizeof(value), "%d", (int)(s32)word_at(st + LINES[i].at));
        }
        draw_text(word(LINES[i].word), x, y);
        draw_text(value, x + VALUE_DX, y);
        y += LINE_H;
    }
    if (s.hovered_item != 0) {
        char text[64];

        item_text(s.hovered_item, text, sizeof(text));
        draw_text((const char *)script_memory(s.hovered_item + OBJECT_NAME, 1), LINES_X, LINES_Y + ITEM_NAME_DY);
        draw_text(text, LINES_X, LINES_Y + ITEM_TEXT_DY);
    }
}

static s32 counter_now(int index)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_WATCHED_COUNTERS);
    u32 counter = table != 0 ? word_at(table + (u32)index * COUNTER_ENTRY_SIZE + COUNTER_ENTRY_POINTER) : 0;

    return counter != 0 ? (s32)word_at(counter + COUNTER_NOW) : 0;
}

static void draw_counter(int frame, int index, int x, int y)
{
    char text[16];

    draw_frame(BANK_ITEMS, frame, x, y);
    snprintf(text, sizeof(text), "%d", (int)counter_now(index));
    draw_text_centred(text, x, y);
}

/* silver.exe 0x00450D70: the map's button, the money and the counters. */
static void draw_panel(void)
{
    draw_box(PANEL_X, 0, PANEL_W, STATS_H);
    if (mapscreen_allowed()) {
        draw_frame(BANK_ITEMS, s.map_on ? FRAME_MAP_ON : FRAME_MAP, BUTTON_X1, BUTTON_Y1);
    }
    draw_counter(FRAME_MONEY, COUNTER_MONEY, BUTTON_X2, BUTTON_Y1);
    if (word_at((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_1)) != 0) {
        draw_counter(FRAME_COUNTER_1, COUNTER_1, BUTTON_X1, BUTTON_Y2);
    }
    if (word_at((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_2)) != 0) {
        draw_counter(FRAME_COUNTER_2, COUNTER_2, BUTTON_X2, BUTTON_Y2);
    }
}

/* silver.exe 0x00450F58: a node's column, its octants' items. The
 * cells are laid out with it. Not done: a spell's level mark (0x004510BD,
 * C_ITEMS frame 12). */
static void draw_column(int node, int x)
{
    const struct text_record *r = s.text_ok ? text_token(&s.text, TEXT_SECTION, pie_node_token(node)) : NULL;
    int y = COLUMN_Y + COLUMN_FIRST_DY, o;

    draw_text_centred(r != NULL ? r->text : pie_node_token(node), x, COLUMN_Y);
    for (o = 0; o < PIE_OCTANTS; o++) {
        u32 items[PIE_OCTANT_ITEMS], icon, item = 0;
        int child, count, k, cell;

        if (!pie_octant_view(s.hero, node, o, &child, &icon, &count) || child >= 0 || count == 0
            || !pie_octant(s.hero, node, o, items)) {
            continue;
        }
        for (k = 0; k < PIE_OCTANT_ITEMS && item == 0; k++) {
            item = items[k];
        }
        if (item == 0) {
            continue;
        }
        cell = s.cell_count;
        if (s.cell_count < CELLS_MAX) {
            s.cells[s.cell_count].x = x;
            s.cells[s.cell_count].y = y;
            s.cells[s.cell_count].item = item;
            s.cell_count++;
        }
        if (cell == s.hovered && !s.showing_map) {
            draw_frame(BANK_ITEMS, FRAME_ITEM_ON, x, y);
            s.hovered_item = item;
        }
        piemenu_draw_icon(pie_item_icon(item), fx(x), y);
        if (count > 1) {
            draw_frame(BANK_TEXT, FRAME_TIMES, x + COUNT_DX, y + COUNT_DY);
            draw_frame(BANK_TEXT, '0' + (count > 9 ? 9 : count), x + COUNT_DIGIT_DX, y + COUNT_DY);
        }
        y += COLUMN_DY;
    }
}

static void draw_page(void)
{
    int node;

    s.cell_count = 0;
    if (mapscreen_allowed() && s.cell_count < CELLS_MAX) {
        s.cells[s.cell_count].x = BUTTON_X1;
        s.cells[s.cell_count].y = BUTTON_Y1;
        s.cells[s.cell_count].item = 0;
        s.cell_count++;
    }
    s.map_on = s.showing_map ? (s.ticks & BLINK_MASK) == 0
                             : mapscreen_allowed() && s.hovered == 0;
    draw_panel();
    for (node = PIE_INV_ORBS; node < PIE_NODES; node++) {
        draw_column(node, COLUMN_X + COLUMN_DX * (node - PIE_INV_ORBS));
    }
    draw_stats();
    s.hovered_item = 0;
}

/* ---- input -------------------------------------------------------------- */

static int pointing(void)
{
    return g_input.last_device == INPUT_DEVICE_MOUSE || g_input.last_device == INPUT_DEVICE_TOUCH;
}

static int cell_under_pointer(void)
{
    int i;

    for (i = 0; i < s.cell_count; i++) {
        if (s.cells[i].item == 0 ? frame_hit(BANK_ITEMS, FRAME_MAP, BUTTON_X1, BUTTON_Y1)
                                 : frame_hit(BANK_ITEMS, FRAME_ITEM_ON, s.cells[i].x, s.cells[i].y)) {
            return i;
        }
    }
    return -1;
}

/* Ours, for a pad: the cell nearest in a direction. */
static int cell_toward(int from, int dx, int dy)
{
    int i, best = -1;
    long best_d = 0;

    for (i = 0; i < s.cell_count; i++) {
        long vx = s.cells[i].x - s.cells[from].x, vy = s.cells[i].y - s.cells[from].y;
        long along = vx * dx + vy * dy, d;

        if (i == from || along <= 0 || 2 * along < labs(vx * dy) + labs(vy * dx)) {
            continue;
        }
        d = vx * vx + vy * vy + 4 * (labs(vx * dy) + labs(vy * dx)) * (labs(vx * dy) + labs(vy * dx));
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

/* 0x0044F944: the next hero (the others but those +0x22 bit 2 marks:
 * not done, all heroes count). */
static void next_hero(void)
{
    int i, index = object_index(s.hero), n = 0, first = -1, next = -1, seen = 0;

    for (i = 0; object_hero(i) >= 0; i++) {
        int h = object_hero(i);

        n++;
        if (first < 0) {
            first = h;
        }
        if (seen && next < 0) {
            next = h;
        }
        seen = seen || h == index;
    }
    s.hero_count = n;
    if (n > 1) {
        sfx_play(SFX_OPEN);
        s.hero = object_address(next >= 0 ? next : first);
        s.chosen = s.chosen >= s.cell_count ? -1 : s.chosen;
    }
}

static enum invpage_result use_cell(int cell)
{
    if (cell >= 0 && cell < s.cell_count && s.cells[cell].item == 0) {
        if (mapscreen_allowed()) {
            return INVPAGE_MAP;     /* 0x004514D7: map_open_from_ring */
        }
        sfx_play(SFX_REFUSED);
    }
    return INVPAGE_OPEN;
}

enum invpage_result invpage_tick(void)
{
    enum invpage_result r = INVPAGE_OPEN;
    static const struct { int action, dx, dy; } MOVES[] = {
        { INPUT_UP, 0, -1 }, { INPUT_DOWN, 0, 1 }, { INPUT_LEFT, -1, 0 }, { INPUT_RIGHT, 1, 0 }
    };
    size_t i;

    if (!s.open) {
        return INVPAGE_CLOSED;
    }
    s.ticks++;
    if (s_backdrop_width == g_screen.width) {
        memcpy(g_screen.pixels, s_backdrop, (size_t)g_screen.width * SCREEN_HEIGHT);
    } else {
        memset(g_screen.pixels, 0, (size_t)g_screen.width * SCREEN_HEIGHT);
    }
    if (s.showing_map) {
        draw_page();
        if (s.ticks > SHOWING_MAP_TICKS) {
            return INVPAGE_CLOSED;
        }
        return INVPAGE_OPEN;
    }
    /* 0x0045151F: Escape or the right button (and ours: the ring's key). */
    if (input_pressed(INPUT_CANCEL) || input_pressed(INPUT_POINTER_SECONDARY) || input_pressed(INPUT_INVENTORY)) {
        sfx_play(SFX_CLOSE);
        return INVPAGE_CLOSED;
    }
    if (pointing()) {
        s.hovered = cell_under_pointer();
        if (input_pressed(INPUT_POINTER_PRIMARY)) {
            if (s.hovered >= 0) {
                r = use_cell(s.hovered);
            } else if (g_input.pointer_x > fx(0) && g_input.pointer_x < fx(HEROES_BAND_W) && g_input.pointer_y > 0
                       && g_input.pointer_y < STATS_H) {
                next_hero();
            }
        }
    } else {
        if (s.chosen < 0 && s.cell_count > 0) {
            s.chosen = 0;
        }
        for (i = 0; s.chosen >= 0 && i < sizeof(MOVES) / sizeof(MOVES[0]); i++) {
            int next;

            if (input_pressed((enum input_action)MOVES[i].action)
                && (next = cell_toward(s.chosen, MOVES[i].dx, MOVES[i].dy)) >= 0) {
                s.chosen = next;
            }
        }
        if (input_pressed(INPUT_PAGE_NEXT)) {
            next_hero();
        }
        s.hovered = s.chosen;
        if (input_pressed(INPUT_CONFIRM)) {
            r = use_cell(s.chosen);
        }
    }
    if (s.hovered >= 0 && s.hovered != s.was_hovered) {
        sfx_play(SFX_FOCUS);
    }
    s.was_hovered = s.hovered;
    draw_page();
    return r;
}

void invpage_open(void)
{
    u32 hero = s.hero;
    int w;

    invpage_close();
    s.hero = hero;
    memcpy(s_backdrop, g_screen.pixels, (size_t)g_screen.width * SCREEN_HEIGHT);
    s_backdrop_width = g_screen.width;
    s.open = 1;
    s.ticks = 0;
    s.chosen = -1;
    s.hovered = -1;
    s.was_hovered = -1;
    if (s.hero == 0) {
        int first = object_first_selected();

        s.hero = first >= 0 ? object_address(first) : 0;
    }
    s.text_ok = text_load(&s.text, TEXT_GLOBAL);
    for (w = 0; w < WORDS; w++) {
        const struct text_record *r = s.text_ok ? text_token(&s.text, TEXT_SECTION, WORD_TOKENS[w]) : NULL;

        s.words[w] = r != NULL ? r->text : NULL;
    }
    if (!s.showing_map) {
        sfx_play(SFX_OPEN);
    }
    slv_log("inventory page: open%s\n", s.showing_map ? ", showing the map's button" : "");
}

void invpage_close(void)
{
    if (s.open) {
        slv_log("inventory page: closed\n");
    }
    if (s.open && s.text_ok) {
        text_free(&s.text);
    }
    s.text_ok = 0;
    s.open = 0;
    s.hero = 0;
}
