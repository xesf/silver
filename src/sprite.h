/*
 * sprite.h - sprite banks (sprites/<NAME>.SPR): the fonts, the cursors,
 * the interface, the effects.
 *
 * A bank, as silver.exe 0x0044AAAC sprbank_load_by_name reads it:
 *
 *   u32 size              the rest of the file
 *   header, 24 bytes:
 *      0 u32  bank id     its slot in the original's bank table (MOUSE 31,
 *                         FONT 22); the scripts name banks by this id
 *      4 u32  type        how the frames are coded (below)
 *      8 u32  frame count
 *     12 u32  (a pointer, filled in on load)
 *     16 u32  animation count
 *     20 u32  (a pointer, filled in on load)
 *   frame table, 20 bytes a frame:
 *      0 u32  size of the frame's data (on load, a pointer to it)
 *      4 s32  width
 *      8 s32  height
 *     12 s32  x offset    added to the position the frame is drawn at
 *     16 s32  y offset
 *   if there are animations: a u32 a animation (pointers, filled in on
 *   load), then each animation (0x0044A590):
 *      0 u32  ?           (MOUSE: 6)
 *      4 u32  ?           (MOUSE: 12)
 *      8 u32  entry count
 *     12 u32  frame number (on load, a pointer to that frame)
 *     16 u32  (on load: the widest frame of the animation)
 *     entries, s32 each: >= 0 a frame number; < 0 a command, some with
 *     an argument in the next entry: -1 n goes to entry n, -2 v, -5 v;
 *     -3, -4, -6, -7 alone. Any other is a fatal "Unknown anim command".
 *   each frame's data: a u32 size, then by the bank's type:
 *
 *   0 (fonts, cursors, the interface): u16 width, u16 height, then each
 *      row: u16 length of the row's codes, then the codes, signed bytes:
 *      c < 0 skips -c transparent pixels, c >= 0 copies the c pixels
 *      that follow. Blitter: silver.exe 0x00401A10 (clipped), 0x004019C0.
 *   1 (orbs, glass, explosions, the effects): u16 the length of the
 *      shape, the shape's rows (as type 0, but c >= 0 is a run of c
 *      pixels with no bytes), then the whole picture, width * height
 *      bytes, 0 outside the shape, then padding (leftover memory). Its
 *      values look like levels in a blend table rather than colours
 *      (alphamap.SCT?); the blitter is not found yet.
 *   2 (BIGTEX, SHADOW, SOLIDTEX): width * height bytes, raw.
 *
 * Checked against every bank of the CD release (50): docs/formats.md.
 */

#ifndef SLV_SPRITE_H
#define SLV_SPRITE_H

#include "silver.h"

/* Animation commands: entries below zero. */
enum {
    SPRITE_ANIM_GOTO = -1,  /* argument: the entry to go to */
    SPRITE_ANIM_CMD_2 = -2, /* argument: not known yet */
    SPRITE_ANIM_CMD_3 = -3,
    SPRITE_ANIM_CMD_4 = -4,
    SPRITE_ANIM_CMD_5 = -5, /* argument: not known yet */
    SPRITE_ANIM_CMD_6 = -6,
    SPRITE_ANIM_CMD_7 = -7
};

enum sprite_type {
    SPRITE_TYPE_RLE = 0,    /* pixels in the rows */
    SPRITE_TYPE_SHAPE = 1,  /* a shape in the rows, then a picture */
    SPRITE_TYPE_RAW = 2     /* a picture */
};

struct sprite_frame {
    int width, height;
    int x_offset, y_offset;
    const u8 *rows;     /* types 0, 1: the first row's u16 length */
    const u8 *pixels;   /* types 1, 2: width * height, a row after another */
};

struct sprite_anim {
    u32 field0, field4; /* not known yet */
    int first_frame;
    int count;
    const u8 *entries;  /* count s32 */
};

struct sprite_bank {
    int id;
    enum sprite_type type;
    int frame_count;
    struct sprite_frame *frames;
    int anim_count;
    struct sprite_anim *anims;
    u8 *data;           /* the file; owns the above's bytes */
};

/* Loads sprites/<name>.SPR, e.g. "MOUSE". Returns 0 when the file is
 * missing or not a bank: every row must decode to its frame's width. */
int sprite_bank_load(struct sprite_bank *bank, const char *name);

void sprite_bank_free(struct sprite_bank *bank);

/* Entry `i` of an animation. */
s32 sprite_anim_entry(const struct sprite_anim *anim, int i);

/* Draws a frame with its top left at (x + x offset, y + y offset) into an
 * 8 bit image, clipped to the rectangle (clip_x, clip_y, clip_w,
 * clip_h). Transparent pixels leave the image as it was. Type 1 frames
 * are drawn opaque inside their shape until their blending is known. */
void sprite_draw(const struct sprite_bank *bank, int frame, int x, int y,
                 u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h);

/* As sprite_draw, each pixel shaded: max(1, pixel + shade), kept to its
 * low 8 bits. The fonts' glyphs are ramps, so a negative shade darkens
 * them. silver.exe 0x00402360 (the draw command's field 0xA0). */
void sprite_draw_shaded(const struct sprite_bank *bank, int frame, int x, int y, int shade,
                        u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h);

#endif /* SLV_SPRITE_H */
