/*
 * spriteview.c - checks and contact sheets of the sprite banks
 * (development). `--banks` loads every bank; `--bank=NAME --shot=x.ppm`
 * draws all the frames of one bank, in rows, under the main menu's
 * palette.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "background.h"
#include "platform.h"
#include "sprite.h"
#include "spriteview.h"
#include "util.h"

#define MAX_BANKS 128
#define NAME_SIZE 32
#define SHEET_WIDTH 1024
#define SHEET_GAP 4
#define SHEET_BACKGROUND 0

struct bank_list {
    int count;
    char name[MAX_BANKS][NAME_SIZE];
};

static void add_bank(const char *entry, int is_dir, void *user)
{
    struct bank_list *list = user;
    size_t n = strlen(entry);

    if (!is_dir && n > 4 && n - 4 < NAME_SIZE && strcasecmp(entry + n - 4, ".spr") == 0
        && list->count < MAX_BANKS) {
        memcpy(list->name[list->count], entry, n - 4);
        list->name[list->count][n - 4] = '\0';
        list->count++;
    }
}

static int compare_names(const void *a, const void *b)
{
    return strcasecmp(a, b);
}

int spriteview_list(void)
{
    static struct bank_list list;
    int i, bad = 0;

    list.count = 0;
    platform_list_data_dir("sprites", add_bank, &list);
    qsort(list.name, (size_t)list.count, NAME_SIZE, compare_names);
    for (i = 0; i < list.count; i++) {
        struct sprite_bank bank;

        if (sprite_bank_load(&bank, list.name[i])) {
            int widest = 0, tallest = 0, f;

            for (f = 0; f < bank.frame_count; f++) {
                widest = SLV_MAX(widest, bank.frames[f].width);
                tallest = SLV_MAX(tallest, bank.frames[f].height);
            }
            printf("%-12s id %3d  %4d frames  %3d anims  up to %3d x %-3d\n", list.name[i],
                   bank.id, bank.frame_count, bank.anim_count, widest, tallest);
            sprite_bank_free(&bank);
        } else {
            printf("%-12s damaged\n", list.name[i]);
            bad++;
        }
    }
    return list.count > 0 && bad == 0 ? 0 : 1;
}

int spriteview_sheet(const char *name, const char *path)
{
    struct sprite_bank bank;
    struct background menu;
    u8 palette[768];
    u8 *pixels;
    int x = 0, y = 0, row_height = 0, height = 0, f, ok;

    if (!sprite_bank_load(&bank, name)) {
        slv_fatal("Cannot read sprites/%s.SPR", name);
    }
    /* The interface banks use the menu's palette; other banks are drawn
     * under each scene's own, so their colours here can be wrong. */
    memset(palette, 0, sizeof(palette));
    if (background_load_raw(&menu, "levels/MENU.RAW")) {
        memcpy(palette, menu.palette, sizeof(palette));
        background_free(&menu);
    }

    /* Lay the frames out in rows, then draw them. */
    for (f = 0; f < bank.frame_count; f++) {
        const struct sprite_frame *fr = &bank.frames[f];

        if (x > 0 && x + fr->width > SHEET_WIDTH) {
            x = 0;
            y += row_height + SHEET_GAP;
            row_height = 0;
        }
        x += fr->width + SHEET_GAP;
        row_height = SLV_MAX(row_height, fr->height);
    }
    height = y + row_height;
    if (height <= 0) {
        height = 1;
    }
    pixels = slv_alloc((size_t)SHEET_WIDTH * (size_t)height);
    memset(pixels, SHEET_BACKGROUND, (size_t)SHEET_WIDTH * (size_t)height);
    x = y = row_height = 0;
    for (f = 0; f < bank.frame_count; f++) {
        const struct sprite_frame *fr = &bank.frames[f];

        if (x > 0 && x + fr->width > SHEET_WIDTH) {
            x = 0;
            y += row_height + SHEET_GAP;
            row_height = 0;
        }
        /* At the cell's corner, not at the frame's offsets. */
        sprite_draw(&bank, f, x - fr->x_offset, y - fr->y_offset, pixels, SHEET_WIDTH, 0, 0,
                    SHEET_WIDTH, height);
        x += fr->width + SHEET_GAP;
        row_height = SLV_MAX(row_height, fr->height);
    }
    ok = slv_write_ppm(path, pixels, SHEET_WIDTH, height, SHEET_WIDTH, palette);
    free(pixels);
    sprite_bank_free(&bank);
    if (!ok) {
        slv_fatal("Cannot write %s", path);
    }
    return 0;
}
