/*
 * font.h - text drawn with a font bank: a sprite bank of 256 glyphs, one
 * a character code (FONT, SMALFONT, SYSTFONT, MAPFONT).
 *
 * silver.exe keeps the current font's frame table in 0x0058D4DC and lays
 * text out as below. The glyphs are shades of one ramp, so text is drawn
 * with a shade added to each pixel (sprite_draw_shaded): the menus draw
 * their items at -3 and the item under the pointer at 0.
 */

#ifndef SLV_FONT_H
#define SLV_FONT_H

#include "sprite.h"

struct font {
    struct sprite_bank bank;
    int line_height;    /* the tallest glyph from ' ' up, at least 4 */
    int top;            /* the lowest y offset of those glyphs, at most 0 */
    int kerning;        /* the original's spacing fix (font_draw) */
};

/* Loads sprites/<name>.SPR as a font. 0 if it is not one. */
int font_load(struct font *font, const char *name);

void font_free(struct font *font);

/* The width of a line of text: each glyph's width and a pixel between
 * glyphs, a space its width alone. silver.exe 0x00413AEC */
int font_width(const struct font *font, const char *text);

/* Draws a line with its first glyph's origin at (x, y). A space moves on
 * by its width, any other glyph by its width and a pixel. With
 * `kerning`, the original takes 6 pixels off after w, m or n before a
 * space, and adds 6 after ; . or ' before a space; font_width does not
 * count them (as the original). It applies this to one font only, the
 * one in 0x005D7740: FONT, bank 22 (fonts_set 0x00455BB0), the
 * conversations' font.
 * silver.exe 0x00413BE4 */
void font_draw(const struct font *font, const char *text, int x, int y, int shade, u8 *pixels,
               int pitch, int clip_x, int clip_y, int clip_w, int clip_h);

#endif /* SLV_FONT_H */
