/*
 * piemenu.c - the item ring (piemenu.h).
 */

#include <math.h>
#include <string.h>

#include "banks.h"
#include "control.h"
#include "input.h"
#include "invpage.h"
#include "object.h"
#include "pie.h"
#include "piemenu.h"
#include "screen.h"
#include "script.h"
#include "sfx.h"
#include "show.h"

/* The ring's radii in pixels (silver.exe 0x0044D5D0 fills its point
 * tables with them, 45 degrees apart). */
#define RADIUS_OCTANT 60.0f         /* 0x005D7000: the octants */
#define RADIUS_CARD 82.0f           /* 0x005D7500: the cards of the octants that lead on */
#define RADIUS_CENTRE 24.0f         /* 0x0044EF97: within it the pointer is on the centre */
#define RADIUS_OUT 90.0f            /* 0x0044EFD4: a click beyond it closes the ring */
#define OCTANT_DEGREES 45.0f
#define DEGREES_RADIAN (3.14159265f / 180.0f)

/* Sprite banks by the id in their header (silver.exe's table
 * 0x005D6FA8). */
#define BANK_CARDS 7                /* C_CARDS */
#define BANK_ITEMS 10               /* C_ITEMS */
#define BANK_FONT_SMALL 41          /* SMALFONT */
#define FRAME_OCTANT 3              /* C_ITEMS: an octant */
#define FRAME_OCTANT_ON 4           /* C_ITEMS: the one the pointer is on */
#define FRAME_CARD_FIRST 6          /* C_CARDS: octant i's card is 6 + i */
#define ICON_SPECIAL 0x20000u       /* an item drawn as SMALFONT frame 48 (0x00452AEB) */
#define FRAME_SPECIAL 48

/* An icon is a byte offset in a table of {bank, frame} pairs
 * (0x00568004); the table is these runs, each a bank's frames from 0. */
static const struct {
    int first;                      /* the first icon / 2 of the run */
    int bank;
    const char *name;
} ICON_RUNS[] = {
    { 0, 35, "P_MAIN" },
    { 80, 37, "P_PACK" },
    { 180, BANK_ITEMS, "C_ITEMS" },
    { 200, 36, "P_MISC" },
    { 250, 6, "CRITICAL" },
};
#define ICON_END 280
#define ICON_RUN_COUNT ((int)(sizeof(ICON_RUNS) / sizeof(ICON_RUNS[0])))

/* Sound events of the engine's list (silver.exe 0x00410E74). */
#define SOUND_OPEN 0x60             /* also: a node is entered */
#define SOUND_CLOSE 0x61
#define SOUND_OCTANT 0x62           /* the pointer goes to another octant */
#define SOUND_READY 0x63
#define SOUND_REFUSED 0x66

#define FLAGS_18_ONLY_FOOD 0x10000000u  /* 0x0044F208: only BACKPACK and FOOD open; the flag is not known */
#define STICK_PICKS 0.5f            /* ours: the stick picks an octant past this */
#define OCTANT_TOP 0                /* octants go round clockwise from the top */
#define OCTANT_BOTTOM 4

static struct {
    int open;
    int hero;                       /* the hero's object index */
    u32 character;                  /* its address */
    int node;
    int octant;                     /* the one the pointer is on (+0x68) */
    int x, y;                       /* the centre, frame pixels */
    float distance;                 /* the pointer's from the centre */
} s;

static const char *const BANK_NAMES[] = { "C_CARDS", "C_ITEMS", "SMALFONT" };
static const int BANK_IDS[] = { BANK_CARDS, BANK_ITEMS, BANK_FONT_SMALL };

const struct sprite_bank *piemenu_bank(int id)
{
    const struct sprite_bank *b = banks_get(id);
    int i;

    if (b != NULL) {
        return b;
    }
    for (i = 0; i < ICON_RUN_COUNT; i++) {
        if (ICON_RUNS[i].bank == id) {
            banks_load(ICON_RUNS[i].name);
        }
    }
    for (i = 0; i < (int)(sizeof(BANK_IDS) / sizeof(BANK_IDS[0])); i++) {
        if (BANK_IDS[i] == id) {
            banks_load(BANK_NAMES[i]);
        }
    }
    return banks_get(id);
}

static void draw(int id, int frame, int x, int y)
{
    const struct sprite_bank *b = piemenu_bank(id);

    if (b == NULL || frame < 0 || frame >= b->frame_count) {
        return;
    }
    sprite_draw(b, frame, x, y, g_screen.pixels, g_screen.width, g_screen.origin_x, 0, g_screen.view_width,
                g_screen.height);
}

/* silver.exe 0x00405C7A: text in SMALFONT, capitals, a letter every 6
 * pixels; 0x0053D6E0 centres it on x. */
#define SMALL_GLYPH_W 6
void piemenu_small_text(const char *text, int x, int y, int centred)
{
    const struct sprite_bank *b = piemenu_bank(BANK_FONT_SMALL);

    if (text == NULL || b == NULL) {
        return;
    }
    if (centred) {
        x -= (int)strlen(text) * SMALL_GLYPH_W / 2;
    }
    for (; *text != '\0'; text++, x += SMALL_GLYPH_W) {
        int c = (unsigned char)*text;

        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        if (c != ' ' && c < b->frame_count) {
            sprite_draw(b, c, x, y, g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
        }
    }
}

void piemenu_draw_icon(u32 icon, int x, int y)
{
    int index = (int)(icon / 2), i;

    if (icon == ICON_SPECIAL) {
        draw(BANK_FONT_SMALL, FRAME_SPECIAL, x, y);
        return;
    }
    if (icon % 2 != 0 || index >= ICON_END) {
        return;
    }
    for (i = ICON_RUN_COUNT - 1; i >= 0; i--) {
        if (index >= ICON_RUNS[i].first) {
            draw(ICON_RUNS[i].bank, index - ICON_RUNS[i].first, x, y);
            return;
        }
    }
}

static void at(int octant, float radius, int *x, int *y)
{
    float a = (float)octant * OCTANT_DEGREES * DEGREES_RADIAN;

    *x = s.x + (int)(sinf(a) * radius);
    *y = s.y - (int)(cosf(a) * radius);
}

/* silver.exe 0x005D75EC: set, the player may not open the ring nor
 * the map (engine function 73, until 82). */
static int s_locked;

#define NATIVE_LOCK 73                  /* 0x004520A8 */
#define NATIVE_UNLOCK 82                /* 0x004520E4 */

/* silver.exe 0x004520A8: f73(), the first time the ring closes
 * (0x0044DED4) and the player has control (0x0044DF18). */
static s32 native_lock(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    if (!s_locked) {
        s_locked = 1;
        piemenu_close();
        control_set(CONTROL_USER);
    }
    return s_locked;
}

/* silver.exe 0x004520E4: f82(). */
static s32 native_unlock(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    s_locked = 0;
    return s_locked;
}

void piemenu_init_natives(void)
{
    s_locked = 0;
    script_set_native(NATIVE_LOCK, native_lock);
    script_set_native(NATIVE_UNLOCK, native_unlock);
}

void piemenu_unlock(void)
{
    s_locked = 0;
}

int piemenu_locked(void)
{
    return s_locked;
}

int piemenu_is_open(void)
{
    return s.open;
}

int piemenu_open(int index, int x, int y)
{
    u32 character = object_address(index);

    if (s.open || character == 0 || s_locked) {    /* 0x0044DAC1 */
        return 0;
    }
    show_close(0);                      /* 0x0044DBFC */
    memset(&s, 0, sizeof(s));
    s.open = 1;
    s.hero = index;
    s.character = character;
    s.node = PIE_MAIN;
    s.x = x;
    s.y = y;
    s.distance = 0;
    sfx_play(SOUND_OPEN);
    return 1;
}

void piemenu_close(void)
{
    if (s.open) {
        sfx_play(SOUND_CLOSE);
    }
    s.open = 0;
}

/* Back a node, or closed from the main one (0x0044F005). */
static void back(void)
{
    int parent = pie_node_parent(s.node);

    if (parent < 0) {
        piemenu_close();
        return;
    }
    s.node = parent;
    sfx_play(SOUND_CLOSE);
}

/* silver.exe 0x0044F15F: the octant is chosen. */
static void act(void)
{
    int child, count;
    u32 icon, item;

    if (!pie_octant_view(s.character, s.node, s.octant, &child, &icon, &count)) {
        return;
    }
    if (child == PIE_INVENT) {
        /* 0x0044E273: BACKPACK's octant 0 opens the inventory page
         * (0x004511DC), for the ring's hero (0x005D75CC). */
        invpage_ask(s.character, 0);
        piemenu_close();
        return;
    }
    if (child >= 0) {
        const u8 *o = script_memory(s.character, OBJECT_SIZE);

        if (o != NULL && (rd_u32(o + OBJECT_FLAGS_18) & FLAGS_18_ONLY_FOOD) && child != PIE_FOOD
            && child != PIE_BACKPACK) {
            sfx_play(SOUND_REFUSED);
            return;
        }
        s.node = child;
        sfx_play(SOUND_OPEN);
        slv_log("ring: octant %d opens node %d\n", s.octant, child);
        return;
    }
    item = pie_octant_choice(s.character, s.character, s.node, s.octant);
    if (item == 0 || !pie_can_ready(s.character, item)) {
        slv_log("ring: octant %d of node %d refused\n", s.octant, s.node);
        sfx_play(SOUND_REFUSED);
        return;
    }
    slv_log("ring: %s chosen\n", (const char *)script_memory(item + OBJECT_NAME, 1));
    if (!pie_ready(s.character, item)) {
        slv_log("ring: refused\n");
        sfx_play(SOUND_REFUSED);
        return;
    }
    /* 0x00569DD4, 1 in the game: the ring closes once an item is chosen. */
    piemenu_close();
    sfx_play(SOUND_READY);
}

static void pick(int octant)
{
    octant = ((octant % PIE_OCTANTS) + PIE_OCTANTS) % PIE_OCTANTS;
    if (octant != s.octant) {
        s.octant = octant;
        sfx_play(SOUND_OCTANT);
    }
}

static int octant_of_direction(float dx, float dy)
{
    float a = atan2f(dx, -dy) / DEGREES_RADIAN;

    return (int)floorf(a / OCTANT_DEGREES + 0.5f);
}

int piemenu_choose(int octant)
{
    if (!s.open || octant < 0 || octant >= PIE_OCTANTS) {
        return 0;
    }
    pick(octant);
    act();
    return 1;
}

void piemenu_frame(void)
{
    if (!s.open) {
        return;
    }
    if (input_pointing()) {
        float dx = (float)(g_input.pointer_x - s.x), dy = (float)(g_input.pointer_y - s.y);

        s.distance = sqrtf(dx * dx + dy * dy);
        if (s.distance >= RADIUS_CENTRE) {
            pick(octant_of_direction(dx, dy));
        }
    } else if (g_input.camera_x * g_input.camera_x + g_input.camera_y * g_input.camera_y > STICK_PICKS * STICK_PICKS) {
        /* Ours: the right stick, or on a pad with one the left. */
        pick(octant_of_direction(g_input.camera_x, g_input.camera_y));
        s.distance = RADIUS_OCTANT;
    } else if (g_input.move_analog) {
        if (g_input.move_x * g_input.move_x + g_input.move_y * g_input.move_y > STICK_PICKS * STICK_PICKS) {
            pick(octant_of_direction(g_input.move_x, g_input.move_y));
            s.distance = RADIUS_OCTANT;
        }
    } else {
        /* Ours: the arrows and d-pad have four directions and a diagonal
         * needs two at once, so they step instead: left and right turn
         * the choice an octant, up and down go to the top and bottom. */
        if (input_pressed(INPUT_LEFT)) {
            pick(s.octant - 1);
        } else if (input_pressed(INPUT_RIGHT)) {
            pick(s.octant + 1);
        } else if (input_pressed(INPUT_UP)) {
            pick(OCTANT_TOP);
        } else if (input_pressed(INPUT_DOWN)) {
            pick(OCTANT_BOTTOM);
        }
        s.distance = RADIUS_OCTANT;
    }
    if (input_pressed(INPUT_INVENTORY)) {
        piemenu_close();
    } else if (input_pressed(INPUT_CANCEL)) {
        back();
    } else if (input_pressed(INPUT_POINTER_PRIMARY) || input_pressed(INPUT_POINTER_SECONDARY)) {
        if (s.distance > RADIUS_OUT) {
            piemenu_close();
        } else if (input_pressed(INPUT_POINTER_SECONDARY)) {
            back();
        } else if (s.distance >= RADIUS_CENTRE) {
            act();
        } else if (g_input.last_device == INPUT_DEVICE_TOUCH) {
            back();                     /* ours: touch's way back */
        }
        /* A click on the centre takes the next hero's ring (0x0044F07B):
         * not done, there is one hero so far. */
    } else if (input_pressed(INPUT_CONFIRM)) {
        act();
    }
}

/* silver.exe 0x004526CC. Not done: the greyed drawing of what cannot be
 * chosen (0x0040153B, drawn as the rest), the counts and marks
 * (0x0044FCB8, 0x0044FAD8, 0x00453A70) and the other heroes around the
 * centre (0x00453387 on). */
void piemenu_draw(void)
{
    int i;

    if (!s.open) {
        return;
    }
    for (i = 0; i < PIE_OCTANTS; i++) {
        int x, y, child, count;
        u32 icon, item;

        if (!pie_octant_view(s.character, s.node, i, &child, &icon, &count)) {
            continue;
        }
        at(i, RADIUS_OCTANT, &x, &y);
        if (child >= 0) {
            int cx, cy;

            item = pie_child_equipped(s.character, s.character, s.node, i);
            draw(BANK_ITEMS, i == s.octant ? FRAME_OCTANT_ON : FRAME_OCTANT, x, y);
            at(i, RADIUS_CARD, &cx, &cy);
            draw(BANK_CARDS, FRAME_CARD_FIRST + i, cx, cy);
            piemenu_draw_icon(item != 0 ? pie_item_icon(item) : icon, x, y);
            continue;
        }
        item = pie_octant_choice(s.character, s.character, s.node, i);
        if (item == 0) {
            draw(BANK_ITEMS, FRAME_OCTANT, x, y);
            if (icon != 0xFFFFFFFFu && count != 0) {
                piemenu_draw_icon(icon, x, y);
            }
            continue;
        }
        draw(BANK_ITEMS, i == s.octant && pie_can_ready(s.character, item) ? FRAME_OCTANT_ON : FRAME_OCTANT, x, y);
        if (count != 0) {
            piemenu_draw_icon(pie_item_icon(item), x, y);
        }
    }
}
