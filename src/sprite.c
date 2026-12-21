/*
 * sprite.c - sprite banks. The layout is in sprite.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sprite.h"
#include "util.h"

#define BANK_HEADER_SIZE 24
#define FRAME_ENTRY_SIZE 20
#define ANIM_HEADER_SIZE 20
#define MAX_FRAME_SIDE 2048

/* Walks `height` rows of codes from `p`, each `width` pixels wide. With
 * `literal`, a run's pixels follow it (type 0). Returns the end of the
 * rows, or NULL if they do not fit in `end` or miss the width. */
static const u8 *walk_rows(const u8 *p, const u8 *end, int width, int height, int literal)
{
    int y;

    for (y = 0; y < height; y++) {
        const u8 *row_end;
        int x = 0;

        if (end - p < 2 || (row_end = p + 2 + rd_u16(p)) > end) {
            return NULL;
        }
        p += 2;
        while (p < row_end) {
            int c = (s8)*p++;

            if (c < 0) {
                x -= c;
            } else {
                if (literal) {
                    if (row_end - p < c) {
                        return NULL;
                    }
                    p += c;
                }
                x += c;
            }
        }
        if (x != width) {
            return NULL;
        }
    }
    return p;
}

/* Finds the rows and picture of frame `f` in its `length` bytes at `p`.
 * 0 if they do not match the frame's size. */
static int read_frame(struct sprite_bank *bank, struct sprite_frame *f, const u8 *p, u32 length)
{
    const u8 *end = p + length;
    size_t area = (size_t)f->width * (size_t)f->height;

    switch (bank->type) {
    case SPRITE_TYPE_RLE:
        if (length < 4 || rd_u16(p) != f->width || rd_u16(p + 2) != f->height) {
            return 0;
        }
        f->rows = p + 4;
        return walk_rows(f->rows, end, f->width, f->height, 1) == end;
    case SPRITE_TYPE_SHAPE: {
        u32 shape;

        /* The picture can be followed by padding, never cut short. */
        if (length < 2 || (shape = rd_u16(p)) < 2 || shape > length
            || length - shape < area) {
            return 0;
        }
        f->rows = p + 2;
        f->pixels = p + shape;
        return walk_rows(f->rows, p + shape, f->width, f->height, 0) == p + shape;
    }
    case SPRITE_TYPE_RAW:
        f->pixels = p;
        return length == area;
    }
    return 0;
}

/* The animations, from `p`; their size in `used`. 0 if they do not fit
 * or use a command the original rejects. 0x0044A590 */
static int read_anims(struct sprite_bank *bank, const u8 *p, const u8 *end, size_t *used)
{
    const u8 *start = p;
    int a;

    bank->anims = slv_alloc((size_t)bank->anim_count * sizeof(*bank->anims));
    for (a = 0; a < bank->anim_count; a++) {
        struct sprite_anim *anim = &bank->anims[a];
        int i;

        if (end - p < ANIM_HEADER_SIZE) {
            return 0;
        }
        anim->field0 = rd_u32(p);
        anim->field4 = rd_u32(p + 4);
        anim->count = (int)rd_u32(p + 8);
        anim->first_frame = (int)rd_u32(p + 12);
        p += ANIM_HEADER_SIZE;
        if (anim->count < 0 || (end - p) / 4 < anim->count) {
            return 0;
        }
        /* The original checks only the commands. Frame numbers and goto
         * targets past the end occur (BIGGUNS starts an animation at its
         * frame 2 of 2; SPINALL's, of 30 frames, runs to frame 73): it
         * computes their pointers and never plays them. Playback checks
         * them here. */
        anim->entries = p;
        for (i = 0; i < anim->count; i++) {
            s32 e = rd_s32(p + 4 * i);

            if (e == SPRITE_ANIM_GOTO || e == SPRITE_ANIM_CMD_2 || e == SPRITE_ANIM_CMD_5) {
                i++; /* the argument */
            } else if (e < SPRITE_ANIM_CMD_7) {
                return 0;
            }
        }
        p += 4 * (size_t)anim->count;
    }
    *used = (size_t)(p - start);
    return 1;
}

/* silver.exe 0x0044AAAC sprbank_load_by_name */
int sprite_bank_load(struct sprite_bank *bank, const char *name)
{
    char path[64];
    size_t size;
    const u8 *p, *end, *frame_table;
    int i, stale_size;

    memset(bank, 0, sizeof(*bank));
    snprintf(path, sizeof(path), "sprites/%s.SPR", name);
    bank->data = slv_load_file(path, &size);
    if (bank->data == NULL) {
        return 0;
    }
    if (size < 4 + BANK_HEADER_SIZE) {
        goto bad;
    }
    /* The original reads the size its first word gives (0x0044AB5E).
     * Ours: the Steam release's Russian FONT (languages/russian, made
     * for its own port) gives a size its frames run past, and have
     * bytes after the last frame; such a bank is read to the file's end
     * and the bytes after are left. */
    stale_size = rd_u32(bank->data) != size - 4;
    p = bank->data + 4;
    end = bank->data + size;
    bank->id = (int)rd_u32(p);
    bank->type = (enum sprite_type)rd_u32(p + 4);
    bank->frame_count = (int)rd_u32(p + 8);
    bank->anim_count = (int)rd_u32(p + 16);
    p += BANK_HEADER_SIZE;
    if (bank->type > SPRITE_TYPE_RAW || bank->frame_count < 0 || bank->anim_count < 0
        || (size_t)(end - p) / FRAME_ENTRY_SIZE < (size_t)bank->frame_count) {
        goto bad;
    }

    frame_table = p;
    bank->frames = slv_alloc((size_t)bank->frame_count * sizeof(*bank->frames) + 1);
    for (i = 0; i < bank->frame_count; i++) {
        struct sprite_frame *f = &bank->frames[i];
        const u8 *e = p + (size_t)i * FRAME_ENTRY_SIZE;

        f->width = rd_s32(e + 4);
        f->height = rd_s32(e + 8);
        f->x_offset = rd_s32(e + 12);
        f->y_offset = rd_s32(e + 16);
        if (f->width < 0 || f->height < 0 || f->width > MAX_FRAME_SIDE
            || f->height > MAX_FRAME_SIDE) {
            goto bad;
        }
    }
    p += (size_t)bank->frame_count * FRAME_ENTRY_SIZE;

    if (bank->anim_count > 0) {
        size_t used;

        if ((size_t)(end - p) / 4 < (size_t)bank->anim_count) {
            goto bad;
        }
        p += 4 * (size_t)bank->anim_count;
        if (!read_anims(bank, p, end, &used)) {
            goto bad;
        }
        p += used;
    }

    /* Each frame's data: its size again, then its rows or picture. */
    for (i = 0; i < bank->frame_count; i++) {
        struct sprite_frame *f = &bank->frames[i];
        u32 length;

        if (end - p < 4 || (length = rd_u32(p)) != rd_u32(frame_table + (size_t)i * FRAME_ENTRY_SIZE)
            || (size_t)(end - p - 4) < length || !read_frame(bank, f, p + 4, length)) {
            slv_log("%s: frame %d is damaged\n", path, i);
            goto bad;
        }
        p += 4 + (size_t)length;
    }
    if (p != end && !stale_size) {
        slv_log("%s: %d bytes after the last frame\n", path, (int)(end - p));
        goto bad;
    }
    return 1;

bad:
    slv_log("%s: not a sprite bank\n", path);
    sprite_bank_free(bank);
    return 0;
}

void sprite_bank_free(struct sprite_bank *bank)
{
    free(bank->frames);
    free(bank->anims);
    free(bank->data);
    memset(bank, 0, sizeof(*bank));
}

s32 sprite_anim_entry(const struct sprite_anim *anim, int i)
{
    return rd_s32(anim->entries + 4 * i);
}

static void put(u8 *pixels, int pitch, int x, int y, u8 colour, int clip_x, int clip_y,
                int clip_w, int clip_h)
{
    if (x >= clip_x && x < clip_x + clip_w && y >= clip_y && y < clip_y + clip_h) {
        pixels[y * pitch + x] = colour;
    }
}

/* A shade below this is none: the pixels are copied. */
#define NO_SHADE (-100000)

static void draw(const struct sprite_bank *bank, int frame, int x, int y, int shade,
                 u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h);

/* silver.exe 0x00401A10 and 0x004019C0 for type 0: the original clips to
 * the 640 x 480 screen; here the caller gives the rectangle. */
void sprite_draw(const struct sprite_bank *bank, int frame, int x, int y,
                 u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h)
{
    draw(bank, frame, x, y, NO_SHADE, pixels, pitch, clip_x, clip_y, clip_w, clip_h);
}

/* silver.exe 0x00402360 and 0x00402300 */
void sprite_draw_shaded(const struct sprite_bank *bank, int frame, int x, int y, int shade,
                        u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h)
{
    draw(bank, frame, x, y, shade, pixels, pitch, clip_x, clip_y, clip_w, clip_h);
}

static u8 shaded(u8 colour, int shade)
{
    int v;

    if (shade == NO_SHADE) {
        return colour;
    }
    v = colour + shade;
    return (u8)(v < 1 ? 1 : v);
}

static void draw(const struct sprite_bank *bank, int frame, int x, int y, int shade,
                 u8 *pixels, int pitch, int clip_x, int clip_y, int clip_w, int clip_h)
{
    const struct sprite_frame *f;
    int row;

    if (frame < 0 || frame >= bank->frame_count) {
        return;
    }
    f = &bank->frames[frame];
    x += f->x_offset;
    y += f->y_offset;

    if (bank->type == SPRITE_TYPE_RAW) {
        for (row = 0; row < f->height; row++) {
            int col;

            for (col = 0; col < f->width; col++) {
                put(pixels, pitch, x + col, y + row,
                    shaded(f->pixels[row * f->width + col], shade), clip_x, clip_y, clip_w,
                    clip_h);
            }
        }
        return;
    }

    {
        const u8 *p = f->rows;

        for (row = 0; row < f->height; row++) {
            const u8 *row_end = p + 2 + rd_u16(p);
            int col = 0;

            p += 2;
            while (p < row_end) {
                int c = (s8)*p++;

                if (c < 0) {
                    col -= c;
                    continue;
                }
                for (; c > 0; c--, col++) {
                    u8 colour = bank->type == SPRITE_TYPE_RLE ? *p++
                                                             : f->pixels[row * f->width + col];

                    put(pixels, pitch, x + col, y + row, shaded(colour, shade), clip_x, clip_y,
                        clip_w, clip_h);
                }
            }
        }
    }
}
