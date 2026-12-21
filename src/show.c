/*
 * show.c - the item panel at the top right (silver.exe's show.c).
 */

#include <string.h>

#include "items.h"
#include "piemenu.h"
#include "screen.h"
#include "script.h"
#include "show.h"
#include "sprite.h"

#define NATIVE_SHOW_ITEM_INDEX 248      /* 0x0053D4F8 */
#define NATIVE_SHOW_ITEM_OBJECT 249     /* 0x0053D46C */

#define QUEUE_SIZE 16                   /* 0x006936B8, 16 bytes each */
#define PANEL_RIGHT 32                  /* 0x0053CB53: x 0x260 of 640, from the view's right */
#define PANEL_Y 32                      /* 0x0053CB03 */
#define NAME_BELOW 26                   /* 0x0053D892 */
#define BANK_ITEMS 10                   /* C_ITEMS (piemenu.c) */
#define FRAME_BACKDROP 4                /* C_ITEMS: the ring's lit octant (0x0053D825) */
#define ITEM_OBJECT_ENTRY 0xE4          /* an item object's entry in the item table */

struct shown {
    int index;
    int ticks;
};

/* The panel (silver.exe 0x006937C0) and the queue whose head it shows
 * (0x006936B8, its count 0x0056B8FC). */
static struct {
    int open;
    struct shown panel;
    struct shown queue[QUEUE_SIZE];
    int count;
} s;

/* silver.exe 0x0053D040, kind 2: the panel shows the item. */
static void open_panel(const struct shown *item)
{
    s.panel = *item;
    s.open = 1;
}

/* silver.exe 0x0053CD14 show_start, kind 2: queued; the first at
 * once. */
void show_item(int index, int ticks)
{
    if (index < 0 || index >= items_count() || s.count >= QUEUE_SIZE) {
        return;
    }
    slv_log("show: %s for %d ticks\n", items_shown(index), ticks);
    s.queue[s.count].index = index;
    s.queue[s.count].ticks = ticks;
    if (s.count == 0) {
        open_panel(&s.queue[0]);
    }
    s.count++;
}

/* silver.exe 0x0053CFD0 (from input_dispatch, 0x004B25ED): the head's
 * time, then the next (0x0053CC48). The panel's own time counts down as
 * it draws (0x0053D7EF); ours, here. */
void show_tick(void)
{
    if (s.open && --s.panel.ticks <= 0) {
        s.open = 0;
    }
    if (s.count == 0) {
        return;
    }
    if (s.queue[0].ticks > 1) {
        s.queue[0].ticks--;
        return;
    }
    memmove(&s.queue[0], &s.queue[1], (size_t)(s.count - 1) * sizeof(s.queue[0]));
    s.count--;
    if (s.count > 0) {
        open_panel(&s.queue[0]);
    }
}

void show_close(int all)
{
    s.open = 0;
    if (all) {
        s.count = 0;
    }
}

/* silver.exe 0x0053D7C4: the backdrop, the icon (none for 0x20000),
 * the name in the small font. */
void show_draw(void)
{
    const struct sprite_bank *b;
    const u8 *p;
    int x, y = PANEL_Y;

    if (!s.open) {
        return;
    }
    x = g_screen.origin_x + g_screen.view_width - PANEL_RIGHT;
    b = piemenu_bank(BANK_ITEMS);
    if (b != NULL && FRAME_BACKDROP < b->frame_count) {
        sprite_draw(b, FRAME_BACKDROP, x, y, g_screen.pixels, g_screen.width, g_screen.origin_x, 0,
                    g_screen.view_width, g_screen.height);
    }
    p = script_memory(items_entry(s.panel.index) + ITEM_ICON, 4);
    if (p != NULL) {
        piemenu_draw_icon(rd_u32(p), x, y);
    }
    piemenu_small_text(items_shown(s.panel.index), x, y + NAME_BELOW, 1);
}

/* silver.exe 0x0053D4F8: f248(index, ticks). */
static s32 native_show_index(s32 index, s32 ticks, s32 c, s32 d)
{
    (void)c;
    (void)d;
    show_item(index, ticks);
    return 0;
}

/* silver.exe 0x0053D46C: f249(item object, ticks). */
static s32 native_show_object(s32 item, s32 ticks, s32 c, s32 d)
{
    const u8 *p = item != 0 ? script_memory((u32)item + ITEM_OBJECT_ENTRY, 4) : NULL;

    (void)c;
    (void)d;
    if (p != NULL) {
        show_item(items_index(rd_u32(p)), ticks);
    }
    return 0;
}

void show_init_natives(void)
{
    memset(&s, 0, sizeof(s));
    script_set_native(NATIVE_SHOW_ITEM_INDEX, native_show_index);
    script_set_native(NATIVE_SHOW_ITEM_OBJECT, native_show_object);
}
