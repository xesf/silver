/*
 * textbox.c - the conversation's text box (textbox.h).
 */

#include <string.h>

#include "actors.h"
#include "dialog.h"
#include "font.h"
#include "object.h"
#include "party.h"
#include "piemenu.h"
#include "script.h"
#include "screen.h"
#include "sprite.h"
#include "text.h"
#include "textbox.h"

#define BOX_WIDTH 515               /* 0x00592940 */
#define BOX_HEIGHT 104              /* 0x00592944 */
#define TEXT_X 68                   /* 0x00592948 */
#define TEXT_Y 26                   /* 0x0059294C */
#define TEXT_WIDTH 432              /* 0x00592950 */
#define TEXT_HEIGHT 66              /* 0x00592954 */
#define BORDER_COLOUR 0x0F          /* 0x00592960 */
#define TEXT_FONT "FONT"            /* bank 22, 0x005D7740 */

#define SIDE 8                      /* 0x0042BF43: from the view's sides */
#define TOP 68                      /* 0x0042BF6A */
#define BOTTOM 472                  /* 0x0042BF71 */
#define GAP 12                      /* 0x0042C13E: between the speaker and the box */
#define VIEW_WIDTH 640              /* 0x0042BFAF: the original's view */

#define PAGE_BREAK '\f'
#define LINE_BREAK '\r'             /* 0x0042A769: a line ends there */
#define LINES_MAX 16

/* 0x0055FD60 and the ranges 0x0042CC84 gives each name. */
static const struct {
    const char *name;
    float lo, hi;
} COLOURS[] = {
    { "RED", 17, 31 },     { "GREY", 1, 15 },     { "BROWN", 38, 47 },    { "GREEN", 65, 73 },
    { "BLUE1", 75, 86 },   { "BLUE2", 88, 96 },   { "PURPLE1", 98, 109 }, { "PURPLE2", 111, 119 },
};

/* Ours: the box's corners, how far each of the top rows (and the bottom
 * ones, mirrored) starts in; the original's are drawn by 0x004031A5. */
static const int CORNER[] = { 6, 4, 3, 2, 1 };
#define CORNER_ROWS ((int)(sizeof(CORNER) / sizeof(CORNER[0])))

static struct font s_font;
static struct text_file s_global;   /* GLOBAL.eng: the answers' words */
static int s_global_loaded;

/* Ours: a question's answers, on the line after its text. */
#define ANSWER_NO_KEY "NO"
#define ANSWER_YES_KEY "YES"
#define ANSWER_GAP 32               /* between the two */
#define SHADE_ANSWER (-7)           /* the other answer: as the menu's lines (MENU_LINE_SHADE) */
#define SHADE_FOCUS 0               /* the one the action gives: under the pointer */
static int s_loaded;

/* The speaker's portrait, left in the box (0x00403373). */
#define PORTRAITS_BANK "BIGPORTS"   /* bank 3: dialog setup 0x0042AA7C keeps it in 0x00592A58 */
#define PORTRAIT_BORDER 0           /* FRAME: drawn over every portrait */
#define PORTRAIT_X 32               /* 0x00592A68: the portrait's middle from the box's left */
#define PORTRAIT_Y (48 - 4)         /* 0x00592A64, less 4 (0x00403380): from the box's top */
#define PORTRAIT_NAME_MAX 32

/* silver.exe 0x0055FC3C: the portraits' names; a name's index is its
 * frame of the bank. */
static const char *const PORTRAITS[] = {
    "FRAME", "DAVID", "JUG", "SILVER", "FUGE", "CAGEN", "JENNIFER", "PROF_VEL", "PEDRO", "YELIMP",
    "MANNY", "SEKUNE", "TYRONIS", "IMPNERD", "GRANDAD", "PROFESS", "REBELA", "IMP", "WHITTLE",
    "JANITOR", "VILLAGER", "BUZUKI", "REBEL", "DEMONB", "DUKE", "OLDVILL", "OLDWOMAN", "FRINK",
    "OLDBEARD", "CLAY", "RICHARD", "WILLIAM", "SGRUNT", "FATBOB", "JOHN", "BEN", "TERRY", "VILOWFAT",
    "VILLOW", "VILLAGER", "VILLAGRB", "CHIARO", "ICE", "GUARD", "VILLBOY", "VIVIENNE", "DRUNKWIZ",
    "MAYOR", "FLATNOSE", "OTHIAS", "ORACLE", "JAG", "GLASS", "CAPTAIN", "BOATMAN", "GANITOS", "KHAN",
    "NEMESIS", "THADDEUS", "PRIEST", "MOSS", "MEDMONK", "STIPE", "TAVMAN", "CHRONICL", "SCRUTTOC",
    "DEADJOHN", "VILLOLD", "APOCALYP", "JEREMIAH", "WEREWOLF", "ALBERT",
};
#define PORTRAIT_COUNT ((int)(sizeof(PORTRAITS) / sizeof(PORTRAITS[0])))

static int s_placed;                /* the box's place, for the line s_placed_line */
static unsigned s_placed_line;
static int s_place_x, s_place_y;    /* x in the picture, y in the frame */

static struct sprite_bank s_portraits;
static int s_portraits_loaded;

/* silver.exe 0x0042A908 dialog_portrait: the frame for a name, or -1.
 * dialog_load (0x0042C7C2) drops one digit at the speaker's end first. */
static int portrait_frame(const char *speaker)
{
    char name[PORTRAIT_NAME_MAX];
    size_t n = strlen(speaker);
    int i;

    if (n == 0 || n >= sizeof(name)) {
        return -1;
    }
    memcpy(name, speaker, n + 1);
    if (name[n - 1] >= '0' && name[n - 1] <= '9') {
        name[n - 1] = 0;
    }
    for (i = 0; i < PORTRAIT_COUNT; i++) {
        if (strcmp(name, PORTRAITS[i]) == 0) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x00403373: the portrait, then its border, about one point,
 * and under it the speaker's name (object +0x68: the character table's
 * shown name, or engine function 265's) in the small font. Not done: the right hand side (the box's +0x84) and
 * the gate 0x00592A9C. */
#define NAME_DY 0x2E                /* 0x004033C8 */
static void draw_portrait(const char *speaker, int bx, int by)
{
    int frame = portrait_frame(speaker);
    int x = bx + PORTRAIT_X, y = by + PORTRAIT_Y;
    u32 object = object_find_speaker(speaker), handle;
    const u8 *p;

    if (frame >= 0 && s_portraits_loaded && frame < s_portraits.frame_count) {
        sprite_draw(&s_portraits, frame, x, y, g_screen.pixels, g_screen.width, 0, 0, g_screen.width,
                    g_screen.height);
    }
    if (s_portraits_loaded) {
        sprite_draw(&s_portraits, PORTRAIT_BORDER, x, y, g_screen.pixels, g_screen.width, 0, 0, g_screen.width,
                    g_screen.height);
    }
    p = object != 0 ? script_memory(object + OBJECT_HANDLE, 4) : NULL;
    if (p != NULL && (handle = rd_u32(p)) != 0) {
        piemenu_small_text(script_string(handle), x, y + NAME_DY, 1);
    }
}

int textbox_portrait_frame(const char *name)
{
    return portrait_frame(name);
}

int textbox_init(void)
{
    if (!s_loaded) {
        s_loaded = font_load(&s_font, TEXT_FONT);
        s_font.kerning = 1;
    }
    if (!s_global_loaded) {
        s_global_loaded = text_load(&s_global, TEXT_GLOBAL);
    }
    if (!s_portraits_loaded) {
        s_portraits_loaded = sprite_bank_load(&s_portraits, PORTRAITS_BANK);
    }
    return s_loaded;
}

void textbox_free(void)
{
    if (s_loaded) {
        font_free(&s_font);
        s_loaded = 0;
    }
    if (s_global_loaded) {
        text_free(&s_global);
        s_global_loaded = 0;
    }
    if (s_portraits_loaded) {
        sprite_bank_free(&s_portraits);
        s_portraits_loaded = 0;
    }
}

/* silver.exe 0x0042B420 dialog_colour_table */
static void colour_table(float lo, float hi, const u8 *palette, u8 table[256])
{
    float low = 16777216.0f, high = 0, range = hi - lo + 1;
    int i;

    for (i = 0; i < 256; i++) {
        float s = (float)(palette[3 * i] + palette[3 * i + 1] + palette[3 * i + 2]);

        low = s < low ? s : low;
        high = s > high ? s : high;
    }
    high = high - low + 1;
    for (i = 0; i < 256; i++) {
        float s = (float)(palette[3 * i] + palette[3 * i + 1] + palette[3 * i + 2]);

        table[i] = (u8)(int)(s / high * range + lo);
    }
}

/* One line of a page: from `text`, as many words as fit; its length in
 * *length, the start of the next in the return (NULL at the page's end). */
static const char *take_line(const char *text, int *length)
{
    char line[512];
    int end = 0, n = 0;

    while (text[n] != 0 && text[n] != PAGE_BREAK && text[n] != LINE_BREAK && n < (int)sizeof(line) - 1) {
        int word = n;

        while (text[word] == ' ') {
            word++;
        }
        while (text[word] != 0 && text[word] != ' ' && text[word] != PAGE_BREAK && text[word] != LINE_BREAK
               && word < (int)sizeof(line) - 1) {
            word++;
        }
        memcpy(line, text, (size_t)word);
        line[word] = 0;
        if (end > 0 && font_width(&s_font, line) > TEXT_WIDTH) {
            break;
        }
        end = n = word;
    }
    if (end == 0) {
        end = n;
    }
    *length = end;
    text += end;
    while (*text == ' ') {
        text++;
    }
    if (*text == LINE_BREAK) {
        text++;
    }
    return *text == 0 || *text == PAGE_BREAK ? NULL : text;
}

int textbox_colour_known(const char *name)
{
    int i;

    for (i = 0; name != NULL && i < (int)(sizeof(COLOURS) / sizeof(COLOURS[0])); i++) {
        if (strcmp(name, COLOURS[i].name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int lines_fit(void)
{
    int h = s_font.line_height > 0 ? s_font.line_height : 1;

    return TEXT_HEIGHT / h;
}

const char *textbox_page_end(const char *page)
{
    const char *at = page, *next;
    int line, length;

    if (!textbox_init()) {
        next = strchr(page, PAGE_BREAK);
        return next != NULL ? next : page + strlen(page);
    }
    for (line = 0; line < lines_fit(); line++) {
        next = take_line(at, &length);
        if (next == NULL) {
            at += length;
            while (*at != 0 && *at != PAGE_BREAK) {
                at++;
            }
            return at;
        }
        at = next;
    }
    return at;
}

int textbox_overflows(const char *text)
{
    int over = 0;

    if (!textbox_init()) {
        return 0;
    }
    while (text != NULL && *text != 0) {
        const char *at = text;
        int lines = 0, length;

        while (at != NULL) {
            at = take_line(at, &length);
            lines++;
        }
        over += lines > lines_fit();
        text = strchr(text, PAGE_BREAK);
        if (text != NULL) {
            text++;
        }
    }
    return over;
}

/* silver.exe 0x0042BEB4 dialog_box_place: the box's top left, in the
 * frame. */
static void place(const struct camera *camera, int origin_x, int origin_y, int picture_width, const char *speaker,
                  int *bx, int *by)
{
    struct object_view v;
    int index = object_index(object_find_speaker(speaker));
    int view_x = SLV_MAX(g_screen.origin_x, origin_x);
    int view_end = SLV_MIN(g_screen.origin_x + g_screen.view_width, origin_x + picture_width);
    float px = VIEW_WIDTH / 2.0f, py = (TOP + BOTTOM) / 2.0f, depth;
    int x, x0, y0, x1, y1, above, below, room_above, room_below;

    if (index >= 0 && object_view(index, &v) && camera != NULL
        && camera_project(camera, v.position, &px, &py, &depth)) {
        px += (float)origin_x;
        py += (float)origin_y;
    } else {
        px += (float)view_x;
    }
    if (!actors_drawn(index, &x0, &y0, &x1, &y1)) {
        x0 = x1 = (int)px;
        y0 = y1 = SLV_CLAMP((int)py, TOP, BOTTOM);
    }
    y0 = SLV_CLAMP(y0, TOP, BOTTOM);
    y1 = SLV_CLAMP(y1, TOP, BOTTOM);

    x = (int)px - BOX_WIDTH / 2;
    x = SLV_MAX(x, view_x + SIDE);
    if (x + SIDE + BOX_WIDTH > view_end) {
        x -= x + SIDE + BOX_WIDTH - view_end;
    }
    *bx = x;

    above = SLV_MIN(y0 - GAP, BOTTOM);
    if (above <= TOP) {
        above = TOP + 1;
    }
    room_above = above - TOP;
    below = SLV_MAX(y1 + GAP, TOP);
    if (below >= BOTTOM) {
        below = BOTTOM - 1;
    }
    room_below = BOTTOM - below;
    if (room_above >= BOX_HEIGHT) {
        *by = above - BOX_HEIGHT;
    } else if (room_below >= BOX_HEIGHT) {
        *by = below;
    } else if (room_above > room_below) {
        *by = TOP;
    } else {
        *by = BOTTOM - BOX_HEIGHT;
    }
}

static void put(int x, int y, u8 c)
{
    if (x >= 0 && x < g_screen.width && y >= 0 && y < g_screen.height) {
        g_screen.pixels[y * g_screen.width + x] = c;
    }
}

/* The box: the picture under it through the table, a border round it. */
static void draw_panel(int bx, int by, int width, int height, const u8 *table)
{
    int row, x;

    for (row = 0; row < height; row++) {
        int edge = row < CORNER_ROWS ? row : height - 1 - row;
        int in = edge < CORNER_ROWS ? CORNER[edge] : 0;
        int y = by + row;

        for (x = bx + in; x < bx + width - in; x++) {
            int at = y * g_screen.width + x;

            if (row == 0 || row == height - 1 || x == bx + in || x == bx + width - in - 1) {
                put(x, y, BORDER_COLOUR);
            } else if (table != NULL && x >= 0 && x < g_screen.width && y >= 0 && y < g_screen.height) {
                g_screen.pixels[at] = table[g_screen.pixels[at]];
            }
        }
    }
}

static void outline(int x, int y, int width, int height)
{
    int i;

    for (i = 0; i < width; i++) {
        put(x + i, y, BORDER_COLOUR);
        put(x + i, y + height - 1, BORDER_COLOUR);
    }
    for (i = 0; i < height; i++) {
        put(x, y + i, BORDER_COLOUR);
        put(x + width - 1, y + i, BORDER_COLOUR);
    }
}

static void draw_box(int bx, int by, const u8 *table)
{
    draw_panel(bx, by, BOX_WIDTH, BOX_HEIGHT, table);
}

/* The heroes' choice of a '+' line (party.h), ours: the original draws
 * it in a box of its own (0x0042AFD8: 352 x 136, the portraits spaced
 * by their width + 6), not found yet. Here a panel by the text box:
 * the candidates' portraits in a row with their names, each chosen one
 * marked, the one in focus outlined, then "Continue". */
#define CHOICE_GAP 6                /* 0x0042B0EF: between portraits */
#define CHOICE_MARGIN 12
#define CHOICE_OUTLINE 3            /* the focus outline, out from the portrait */
#define CHOICE_MARK "+"
#define CHOICE_DONE_KEY "CONTINUE"
/* What the pointer can take, where it was drawn. */
#define OFFERS_MAX 9
static struct offer { int x, y, w, h; } s_answers[2], s_heads[OFFERS_MAX];
static int s_answer_count, s_head_count;

static void offer(struct offer *o, int x, int y, int w, int h)
{
    o->x = x;
    o->y = y;
    o->w = w;
    o->h = h;
}

static int offer_at(const struct offer *o, int count, int x, int y)
{
    int i;

    for (i = 0; i < count; i++) {
        if (x >= o[i].x && x < o[i].x + o[i].w && y >= o[i].y && y < o[i].y + o[i].h) {
            return i;
        }
    }
    return -1;
}

int textbox_answer_at(int x, int y)
{
    return offer_at(s_answers, s_answer_count, x, y);
}

int textbox_choice_at(int x, int y)
{
    return offer_at(s_heads, s_head_count, x, y);
}

static void draw_choice(int bx, int by, const u8 *table)
{
    int focus, i, w = 0, h = 0, width, height, x, y;
    const struct party_choice *c = dialog_heroes(&focus);
    const char *done = s_global_loaded ? text_get(&s_global, CHOICE_DONE_KEY) : NULL;

    if (c == NULL || !s_portraits_loaded || s_portraits.frame_count <= PORTRAIT_BORDER) {
        return;
    }
    w = s_portraits.frames[PORTRAIT_BORDER].width;
    h = s_portraits.frames[PORTRAIT_BORDER].height;
    width = CHOICE_MARGIN * 2 + c->count * (w + CHOICE_GAP) + (done != NULL ? font_width(&s_font, done) : 0);
    height = CHOICE_MARGIN * 2 + h + NAME_DY - h / 2 + s_font.line_height;
    x = bx + (BOX_WIDTH - width) / 2;
    y = by + BOX_HEIGHT + CHOICE_GAP + height <= g_screen.height ? by + BOX_HEIGHT + CHOICE_GAP : by - CHOICE_GAP - height;
    draw_panel(x, y, width, height, table);
    for (i = 0; i < c->count; i++) {
        const u8 *p = script_memory(c->who[i] + OBJECT_PORTRAIT, 4);
        int frame = p != NULL ? (int)rd_u32(p) - 1 : -1;
        int px = x + CHOICE_MARGIN + i * (w + CHOICE_GAP) + w / 2, py = y + CHOICE_MARGIN + h / 2;
        const u8 *handle = script_memory(c->who[i] + OBJECT_HANDLE, 4);

        if (i < OFFERS_MAX - 1) {
            offer(&s_heads[i], px - w / 2, py - h / 2, w, h);
            s_head_count = i + 1;
        }
        if (frame >= 0 && frame < s_portraits.frame_count) {
            sprite_draw(&s_portraits, frame, px, py, g_screen.pixels, g_screen.width, 0, 0, g_screen.width,
                        g_screen.height);
        }
        sprite_draw(&s_portraits, PORTRAIT_BORDER, px, py, g_screen.pixels, g_screen.width, 0, 0, g_screen.width,
                    g_screen.height);
        if (i == focus) {
            outline(px - w / 2 - CHOICE_OUTLINE, py - h / 2 - CHOICE_OUTLINE, w + 2 * CHOICE_OUTLINE,
                    h + 2 * CHOICE_OUTLINE);
        }
        if (handle != NULL && rd_u32(handle) != 0) {
            piemenu_small_text(script_string(rd_u32(handle)), px, py + NAME_DY, 1);
        }
        if (c->chosen & (1u << i)) {
            font_draw(&s_font, CHOICE_MARK, px - font_width(&s_font, CHOICE_MARK) / 2,
                      py + NAME_DY + CHOICE_GAP, 0, g_screen.pixels, g_screen.width, 0, 0,
                      g_screen.width, g_screen.height);
        }
    }
    if (done != NULL) {
        if (s_head_count == c->count) {
            offer(&s_heads[s_head_count++], x + CHOICE_MARGIN + c->count * (w + CHOICE_GAP) - CHOICE_GAP / 2, y,
                  font_width(&s_font, done) + CHOICE_MARGIN + CHOICE_GAP / 2, height);
        }
        font_draw(&s_font, done, x + CHOICE_MARGIN + c->count * (w + CHOICE_GAP),
                  y + CHOICE_MARGIN + h / 2 - s_font.top, focus == c->count ? SHADE_FOCUS : SHADE_ANSWER,
                  g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
    }
}

void textbox_draw(const struct camera *camera, int origin_x, int origin_y, int picture_width)
{
    const char *speaker, *colour, *text = dialog_subtitle(&speaker, &colour);
    u8 table[256];
    int bx, by, i, line, yes = 0, have_table = 0;

    s_answer_count = s_head_count = 0;
    if (text == NULL || !textbox_init()) {
        return;
    }
    for (i = 0; colour != NULL && i < (int)(sizeof(COLOURS) / sizeof(COLOURS[0])); i++) {
        if (strcmp(colour, COLOURS[i].name) == 0) {
            colour_table(COLOURS[i].lo, COLOURS[i].hi, g_screen.palette, table);
            have_table = 1;
        }
    }
    /* 0x0042BDD0: the box is placed as the line starts and stays. Ours
     * keeps its place in the picture, so it moves with the view. */
    if (!s_placed || s_placed_line != dialog_line_serial()) {
        place(camera, origin_x, origin_y, picture_width, speaker != NULL ? speaker : "", &bx, &by);
        s_placed = 1;
        s_placed_line = dialog_line_serial();
        s_place_x = bx - origin_x;
        s_place_y = by;
    }
    bx = s_place_x + origin_x;
    by = s_place_y;
    draw_box(bx, by, have_table ? table : NULL);
    draw_portrait(speaker != NULL ? speaker : "", bx, by);
    for (line = 0; text != NULL && line < lines_fit() && line < LINES_MAX; line++) {
        char buffer[512];
        int length;
        const char *next = take_line(text, &length);

        memcpy(buffer, text, (size_t)length);
        buffer[length] = 0;
        font_draw(&s_font, buffer, bx + TEXT_X, by + TEXT_Y + line * s_font.line_height - s_font.top, 0,
                  g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
        text = next;
    }
    draw_choice(bx, by, have_table ? table : NULL);
    if (dialog_question(&yes) && s_global_loaded) {
        const char *no_word = text_get(&s_global, ANSWER_NO_KEY), *yes_word = text_get(&s_global, ANSWER_YES_KEY);
        int x = bx + TEXT_X, y;

        if (line >= lines_fit()) {
            line = lines_fit() - 1;
        }
        y = by + TEXT_Y + line * s_font.line_height - s_font.top;
        if (no_word != NULL && yes_word != NULL) {
            offer(&s_answers[0], x - ANSWER_GAP / 2, y - ANSWER_GAP / 2, font_width(&s_font, no_word) + ANSWER_GAP,
                  s_font.line_height + ANSWER_GAP);
            offer(&s_answers[1], x + font_width(&s_font, no_word) + ANSWER_GAP / 2, y - ANSWER_GAP / 2,
                  font_width(&s_font, yes_word) + ANSWER_GAP, s_font.line_height + ANSWER_GAP);
            s_answer_count = 2;
            font_draw(&s_font, no_word, x, y, yes ? SHADE_ANSWER : SHADE_FOCUS, g_screen.pixels, g_screen.width,
                      0, 0, g_screen.width, g_screen.height);
            x += font_width(&s_font, no_word) + ANSWER_GAP;
            font_draw(&s_font, yes_word, x, y, yes ? SHADE_FOCUS : SHADE_ANSWER, g_screen.pixels, g_screen.width,
                      0, 0, g_screen.width, g_screen.height);
        }
    }
}
