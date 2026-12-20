/*
 * scenedepth.h - what of a scene's picture is in front of a character:
 * chunk 3 of its .PAK (silver.exe 0x00477E80 scene_depth_load, the
 * "Bitmap Line Table").
 *
 * The picture is cut into tiles of 32 x 32 pixels. Each tile has a list
 * of layers, the farthest first (but for a few behind the eye, negative,
 * in 4 scenes, which the unsigned compare never picks): a depth (the camera space's z in 16.16
 * fixed point) and a mask of the tile's pixels nearer than it. A
 * character at depth d is covered again, in each tile it touches, by the
 * mask of the first layer nearer than d (0x004786E8 scene_depth_cover,
 * 0x00409880 mask_copy_clipped).
 *
 * The chunk:
 *   +0x00 u32  tiles across
 *   +0x04 u32  tiles down
 *   +0x08 u32  a tile's size (32)
 *   +0x0C u32  256 (not used here)
 *   +0x10      the loader's three pointers
 *   +0x1C u32  extra blocks that follow, 0x14 bytes each (9 scenes have
 *              some): u32 the offset of their first tile's layers in
 *              layers, then x, y, width and height in tiles; the
 *              tiles' layer lists follow each other there
 *   then three counted lists (a u32 byte count, the bytes):
 *     tiles   a u32 a tile, row by row: its layers' offset in layers
 *     layers  for each tile: u32 n, then n x (u32 depth, u32 mask offset)
 *     masks   a mask: u16 x, u16 y (the tile's corner), then for each of
 *             its rows bytes until 32 pixels are counted: n >= 0 skips
 *             n pixels, n < 0 copies -n pixels of the picture
 */

#ifndef SLV_SCENEDEPTH_H
#define SLV_SCENEDEPTH_H

#include "silver.h"

/* The tiles at most (ours). */
#define SCENEDEPTH_TILES_MAX 4096

struct scenedepth {
    int tiles_x, tiles_y, tile;
    const u8 *tiles, *layers, *masks;
    u32 tiles_size, layers_size, masks_size;
    int layer_count, mask_count;    /* all the tiles' (the check's) */
    u32 grid[SCENEDEPTH_TILES_MAX]; /* each tile's layers in layers, as now */
    const u8 *extra;                /* the extra blocks */
    u32 extra_count;
};

/* Reads chunk 3 and checks every list and mask in it. */
int scenedepth_read(struct scenedepth *d, const u8 *data, u32 size);

/* silver.exe 0x00478080 scene_depth_use_extra (engine function 78):
 * the tiles of extra block n take its layer lists. 0 when the scene has
 * no such block. */
int scenedepth_use_extra(struct scenedepth *d, int n);

/* Copies the picture's pixels nearer than `depth` (camera z) over the
 * frame, inside the frame's box x0 y0 x1 y1 (x1 y1 excluded). The
 * picture's (0, 0) is at the frame's origin_x origin_y. */
void scenedepth_cover(const struct scenedepth *d, float depth, const u8 *picture, int picture_width,
                      int picture_height, u8 *frame, int pitch, int origin_x, int origin_y, int x0, int y0,
                      int x1, int y1);

#endif
