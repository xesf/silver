/*
 * background.c - scene backgrounds (.PAK) and full screen images (.RAW).
 * The layouts are in background.h.
 */

#include <stdlib.h>
#include <string.h>

#include "background.h"
#include "util.h"

/* Reads the image header; 0 if it does not describe an 8 bit picture of
 * `pixels_size` bytes. */
static int read_header(struct background *bg, const u8 *h, u32 pixels_size)
{
    u32 width = rd_u32(h + IMAGE_HEADER_WIDTH);
    u32 height = rd_u32(h + IMAGE_HEADER_HEIGHT);

    if (width == 0 || height == 0 || width > 4096 || height > 4096
        || rd_u32(h + IMAGE_HEADER_DEPTH) != 1
        || rd_u32(h + IMAGE_HEADER_PITCH) != width
        || rd_u32(h + IMAGE_HEADER_SIZE) != width * height
        || width * height != pixels_size) {
        return 0;
    }
    bg->width = (int)width;
    bg->height = (int)height;
    return 1;
}

int background_load_pak(struct background *bg, const char *name)
{
    size_t size, pos = 0;
    int i;

    memset(bg, 0, sizeof(*bg));
    bg->data = slv_load_file(name, &size);
    if (bg->data == NULL) {
        return 0;
    }
    for (i = 0; i < BACKGROUND_CHUNKS; i++) {
        u32 length;

        if (pos + 4 > size || (length = rd_u32(bg->data + pos)) > size - pos - 4) {
            goto bad;
        }
        bg->chunk[i] = bg->data + pos + 4;
        bg->chunk_size[i] = length;
        pos += 4 + (size_t)length;
    }
    if (pos != size || bg->chunk_size[BACKGROUND_CHUNK_HEADER] != BACKGROUND_HEADER_SIZE
        || bg->chunk_size[BACKGROUND_CHUNK_PALETTE] != BACKGROUND_PALETTE_SIZE
        || !read_header(bg, bg->chunk[BACKGROUND_CHUNK_HEADER],
                        bg->chunk_size[BACKGROUND_CHUNK_PIXELS])) {
        goto bad;
    }
    memcpy(bg->palette, bg->chunk[BACKGROUND_CHUNK_PALETTE], BACKGROUND_PALETTE_SIZE);
    bg->pixels = bg->data + (bg->chunk[BACKGROUND_CHUNK_PIXELS] - bg->data);
    return 1;

bad:
    slv_log("%s: not a scene background\n", name);
    background_free(bg);
    return 0;
}

int background_load_raw(struct background *bg, const char *name)
{
    size_t size;
    u32 pixels_size;

    memset(bg, 0, sizeof(*bg));
    bg->data = slv_load_file(name, &size);
    if (bg->data == NULL) {
        return 0;
    }
    if (size < BACKGROUND_HEADER_SIZE + BACKGROUND_PALETTE_SIZE) {
        goto bad;
    }
    pixels_size = (u32)(size - BACKGROUND_HEADER_SIZE - BACKGROUND_PALETTE_SIZE);
    if (!read_header(bg, bg->data, pixels_size)) {
        goto bad;
    }
    memcpy(bg->palette, bg->data + BACKGROUND_HEADER_SIZE, BACKGROUND_PALETTE_SIZE);
    bg->pixels = bg->data + BACKGROUND_HEADER_SIZE + BACKGROUND_PALETTE_SIZE;
    return 1;

bad:
    slv_log("%s: not a .RAW image\n", name);
    background_free(bg);
    return 0;
}

void background_free(struct background *bg)
{
    free(bg->data);
    memset(bg, 0, sizeof(*bg));
}
