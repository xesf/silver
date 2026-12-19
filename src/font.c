/*
 * font.c - text drawn with a font bank (font.h).
 */

#include <string.h>

#include "font.h"

#define FONT_GLYPHS 256
#define FONT_FIRST_PRINTABLE ' '
#define FONT_MIN_LINE_HEIGHT 4
#define KERNING_STEP 6

/* silver.exe 0x004033DF: the line height and top of a font's glyphs. */
static void measure(struct font *font)
{
    int c;

    font->line_height = FONT_MIN_LINE_HEIGHT;
    font->top = 0;
    for (c = FONT_FIRST_PRINTABLE; c < FONT_GLYPHS; c++) {
        const struct sprite_frame *g = &font->bank.frames[c];

        font->line_height = SLV_MAX(font->line_height, g->height);
        font->top = SLV_MIN(font->top, g->y_offset);
    }
}

int font_load(struct font *font, const char *name)
{
    memset(font, 0, sizeof(*font));
    if (!sprite_bank_load(&font->bank, name)) {
        return 0;
    }
    if (font->bank.frame_count < FONT_GLYPHS || font->bank.type != SPRITE_TYPE_RLE) {
        slv_log("sprites/%s.SPR: not a font\n", name);
        sprite_bank_free(&font->bank);
        return 0;
    }
    measure(font);
    return 1;
}

void font_free(struct font *font)
{
    sprite_bank_free(&font->bank);
    memset(font, 0, sizeof(*font));
}

int font_width(const struct font *font, const char *text)
{
    const u8 *p = (const u8 *)text;
    int width = 0;

    for (; *p != 0; p++) {
        if (*p != ' ') {
            width++;
        }
        width += font->bank.frames[*p].width;
    }
    return width;
}

void font_draw(const struct font *font, const char *text, int x, int y, int shade, u8 *pixels,
               int pitch, int clip_x, int clip_y, int clip_w, int clip_h)
{
    const u8 *p = (const u8 *)text;

    for (; *p != 0; p++) {
        int c = *p;

        if (c == ' ') {
            x += font->bank.frames[c].width;
            continue;
        }
        sprite_draw_shaded(&font->bank, c, x, y, shade, pixels, pitch, clip_x, clip_y, clip_w,
                           clip_h);
        x += font->bank.frames[c].width + 1;
        if (font->kerning && p[1] == ' ') {
            if (c == 'w' || c == 'W' || c == 'm' || c == 'M' || c == 'n' || c == 'N') {
                x -= KERNING_STEP;
            }
            if (c == ';' || c == '.' || c == '\'') {
                x += KERNING_STEP;
            }
        }
    }
}
