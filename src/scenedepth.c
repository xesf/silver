/*
 * scenedepth.c - a scene's depth layers (scenedepth.h).
 */

#include <string.h>

#include "scenedepth.h"

#define DEPTH_TILES_X 0x00
#define DEPTH_TILES_Y 0x04
#define DEPTH_TILE 0x08
#define DEPTH_RECORDS 0x1C
#define DEPTH_HEADER 0x20
#define DEPTH_RECORD_SIZE 0x14
#define LAYER_SIZE 8
#define MASK_X 0
#define MASK_Y 2
#define MASK_RUNS 4
#define TILES_MAX SCENEDEPTH_TILES_MAX
#define EXTRA_LAYERS 0x00
#define EXTRA_X 0x04
#define EXTRA_Y 0x08
#define EXTRA_WIDTH 0x0C
#define EXTRA_HEIGHT 0x10
#define DEPTH_ONE 65536.0f          /* 0x0057DF44 */

/* A counted list: its bytes and size. 0 when it runs past the end. */
static int list(const u8 *data, u32 size, u32 *p, const u8 **out, u32 *out_size)
{
    u32 n;

    if (*p + 4 > size) {
        return 0;
    }
    n = rd_u32(data + *p);
    if (n > size - *p - 4) {
        return 0;
    }
    *out = data + *p + 4;
    *out_size = n;
    *p += 4 + n;
    return 1;
}

/* A mask's length in bytes, its rows checked; 0 when it is damaged. */
static u32 mask_length(const u8 *m, u32 room, int tile)
{
    u32 p = MASK_RUNS;
    int row;

    for (row = 0; row < tile; row++) {
        int left = tile;

        while (left > 0) {
            int n;

            if (p >= room) {
                return 0;
            }
            n = (s8)m[p++];
            left -= n < 0 ? -n : n;
            if (n == 0 || left < 0) {
                return 0;
            }
        }
    }
    return p;
}

/* silver.exe 0x00477E80 scene_depth_load */
int scenedepth_read(struct scenedepth *d, const u8 *data, u32 size)
{
    u32 p, i, records;

    memset(d, 0, sizeof(*d));
    if (data == NULL || size < DEPTH_HEADER) {
        return 0;
    }
    d->tiles_x = (int)rd_u32(data + DEPTH_TILES_X);
    d->tiles_y = (int)rd_u32(data + DEPTH_TILES_Y);
    d->tile = (int)rd_u32(data + DEPTH_TILE);
    records = rd_u32(data + DEPTH_RECORDS);
    if (d->tiles_x <= 0 || d->tiles_y <= 0 || d->tiles_x * d->tiles_y > TILES_MAX || d->tile <= 0
        || d->tile > 0x7F || records > (size - DEPTH_HEADER) / DEPTH_RECORD_SIZE) {
        return 0;
    }
    d->extra = data + DEPTH_HEADER;
    d->extra_count = records;
    p = DEPTH_HEADER + records * DEPTH_RECORD_SIZE;
    if (!list(data, size, &p, &d->tiles, &d->tiles_size) || !list(data, size, &p, &d->layers, &d->layers_size)
        || !list(data, size, &p, &d->masks, &d->masks_size) || p != size
        || d->tiles_size < 4u * (u32)(d->tiles_x * d->tiles_y) || d->tiles_size % 4 != 0) {
        return 0;
    }
    /* Every entry, the extra ones after the tiles too (the records'
     * regions; the loader fixes them all up). */
    for (i = 0; i < d->tiles_size / 4; i++) {
        u32 at = rd_u32(d->tiles + 4 * i), n, k;
        int in_grid = i < (u32)(d->tiles_x * d->tiles_y);
        int tx = (int)i % d->tiles_x, ty = (int)i / d->tiles_x;

        if (at > d->layers_size - 4 || d->layers_size < 4) {
            return 0;
        }
        n = rd_u32(d->layers + at);
        if (n > (d->layers_size - at - 4) / LAYER_SIZE) {
            return 0;
        }
        for (k = 0; k < n; k++) {
            const u8 *layer = d->layers + at + 4 + LAYER_SIZE * k;
            u32 mask = rd_u32(layer + 4);

            if (mask >= d->masks_size || mask_length(d->masks + mask, d->masks_size - mask, d->tile) == 0
                || (in_grid && (rd_u16(d->masks + mask + MASK_X) != tx * d->tile
                                || rd_u16(d->masks + mask + MASK_Y) != ty * d->tile))) {
                return 0;
            }
            d->layer_count++;
        }
        if (in_grid) {
            d->grid[i] = at;
        }
    }
    /* Each extra block inside the grid, its layer lists inside layers. */
    for (i = 0; i < records; i++) {
        const u8 *e = d->extra + DEPTH_RECORD_SIZE * i;
        u32 x = rd_u32(e + EXTRA_X), y = rd_u32(e + EXTRA_Y), w = rd_u32(e + EXTRA_WIDTH), h = rd_u32(e + EXTRA_HEIGHT);
        u32 at = rd_u32(e + EXTRA_LAYERS), k;

        if (x > (u32)d->tiles_x || w > (u32)d->tiles_x - x || y > (u32)d->tiles_y || h > (u32)d->tiles_y - y) {
            return 0;
        }
        for (k = 0; k < w * h; k++) {
            if (d->layers_size < 4 || at > d->layers_size - 4
                || rd_u32(d->layers + at) > (d->layers_size - at - 4) / LAYER_SIZE) {
                return 0;
            }
            at += 4 + LAYER_SIZE * rd_u32(d->layers + at);
        }
    }
    return 1;
}

int scenedepth_use_extra(struct scenedepth *d, int n)
{
    const u8 *e;
    u32 x, y, w, h, at, row, col;

    if (d->extra_count == 0) {
        slv_log("No Extra Mask Block Info For This Scene.\n");
        return 0;
    }
    if (n < 0 || (u32)n >= d->extra_count) {
        slv_log("Exceeded Max Number Of Extra Mask Block Info For This Scene.\n");
        return 0;
    }
    e = d->extra + DEPTH_RECORD_SIZE * (u32)n;
    at = rd_u32(e + EXTRA_LAYERS);
    x = rd_u32(e + EXTRA_X);
    y = rd_u32(e + EXTRA_Y);
    w = rd_u32(e + EXTRA_WIDTH);
    h = rd_u32(e + EXTRA_HEIGHT);
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            d->grid[(y + row) * (u32)d->tiles_x + x + col] = at;
            at += 4 + LAYER_SIZE * rd_u32(d->layers + at);
        }
    }
    return 1;
}

/* silver.exe 0x00409880 mask_copy_clipped */
static void copy_mask(const struct scenedepth *d, const u8 *m, const u8 *picture, int picture_width,
                      int picture_height, u8 *frame, int pitch, int origin_x, int origin_y, int x0, int y0, int x1,
                      int y1)
{
    int mx = rd_u16(m + MASK_X), my = rd_u16(m + MASK_Y);
    const u8 *runs = m + MASK_RUNS;
    int row;

    for (row = 0; row < d->tile; row++) {
        int y = my + row, x = mx, left = d->tile;

        while (left > 0) {
            int n = (s8)*runs++;

            if (n >= 0) {
                x += n;
                left -= n;
                continue;
            }
            n = -n;
            left -= n;
            for (; n > 0; n--, x++) {
                int fx = origin_x + x, fy = origin_y + y;

                if (fx >= x0 && fx < x1 && fy >= y0 && fy < y1 && x < picture_width && y < picture_height) {
                    frame[(size_t)fy * (size_t)pitch + (size_t)fx] = picture[(size_t)y * (size_t)picture_width + (size_t)x];
                }
            }
        }
    }
}

/* silver.exe 0x004786E8 scene_depth_cover */
void scenedepth_cover(const struct scenedepth *d, float depth, const u8 *picture, int picture_width,
                      int picture_height, u8 *frame, int pitch, int origin_x, int origin_y, int x0, int y0,
                      int x1, int y1)
{
    float scaled = depth * DEPTH_ONE;
    u32 z = scaled <= 0 ? 0 : scaled >= 4294967040.0f ? 0xFFFFFF00u : (u32)scaled;
    int tx0, ty0, tx1, ty1, tx, ty;

    if (d->tiles == NULL || x1 <= x0 || y1 <= y0) {
        return;
    }
    /* The box in the picture's tiles. */
    tx0 = SLV_MAX(0, (x0 - origin_x) / d->tile);
    ty0 = SLV_MAX(0, (y0 - origin_y) / d->tile);
    tx1 = SLV_MIN(d->tiles_x - 1, (x1 - 1 - origin_x) / d->tile);
    ty1 = SLV_MIN(d->tiles_y - 1, (y1 - 1 - origin_y) / d->tile);
    for (ty = ty0; ty <= ty1; ty++) {
        for (tx = tx0; tx <= tx1; tx++) {
            u32 at = d->grid[ty * d->tiles_x + tx], n = rd_u32(d->layers + at), k;

            for (k = 0; k < n; k++) {
                const u8 *layer = d->layers + at + 4 + LAYER_SIZE * k;

                /* Unsigned, as the original: the few layers behind the
                 * eye (negative, in 4 scenes) are never nearer. */
                if (rd_u32(layer) < z) {
                    copy_mask(d, d->masks + rd_u32(layer + 4), picture, picture_width, picture_height, frame,
                              pitch, origin_x, origin_y, x0, y0, x1, y1);
                    break;
                }
            }
        }
    }
}
