/*
 * background.h - the pre-rendered pictures: scene backgrounds (.PAK) and
 * full screen images (.RAW).
 *
 * A scene background, levels/<area>/<scene>/<scene>.PAK, is RNC packed.
 * Unpacked, it is seven chunks, each a u32 length and its bytes:
 *
 *   0   44 bytes  the image header (below)
 *   1  768 bytes  the palette, 256 x RGB, 8 bits a component
 *   2  w * h      the picture, 8 bits a pixel, rows top down
 *   3  varies     not known yet (starts with small counts: masks?)
 *   4  varies     not known yet (packed depth?)
 *   5  112 bytes  not known yet
 *   6  262144     not known yet (four 256 x 256 colour tables?)
 *
 * The image header, also the first 44 bytes of a .RAW file:
 *
 *   0  u32  0
 *   4  u32  width
 *   8  u32  height
 *  12  u32  1 (bytes a pixel?)
 *  16  u32  width * height
 *  20  u32  width (the row pitch)
 *  24  u32  two pointers the original filled in when it loaded the image;
 *  28  u32  meaningless on disk
 *  32  12 bytes of leftover memory
 *
 * A .RAW file (levels/MENU.RAW) is the header, the palette and the
 * picture, unpacked and without chunk lengths.
 *
 * Checked against every .PAK of the CD release (308): seven chunks, the
 * lengths above, the picture's length width * height (NOTES.md).
 */

#ifndef SLV_BACKGROUND_H
#define SLV_BACKGROUND_H

#include "silver.h"

#define BACKGROUND_CHUNKS 7
#define BACKGROUND_HEADER_SIZE 44
#define BACKGROUND_PALETTE_SIZE 768

enum background_chunk {
    BACKGROUND_CHUNK_HEADER,
    BACKGROUND_CHUNK_PALETTE,
    BACKGROUND_CHUNK_PIXELS,
    BACKGROUND_CHUNK_3,
    BACKGROUND_CHUNK_MAP,       /* the walk map and doors (scenemap.h) */
    BACKGROUND_CHUNK_5,
    BACKGROUND_CHUNK_6
};

/* Image header fields, as offsets into the 44 bytes. */
enum {
    IMAGE_HEADER_WIDTH = 4,
    IMAGE_HEADER_HEIGHT = 8,
    IMAGE_HEADER_DEPTH = 12,
    IMAGE_HEADER_SIZE = 16,
    IMAGE_HEADER_PITCH = 20
};

struct background {
    int width, height;
    u8 palette[BACKGROUND_PALETTE_SIZE];
    u8 *pixels;             /* width * height, inside `data`; scene animations draw into it */
    /* The chunks of a .PAK, for the parts not used yet. */
    const u8 *chunk[BACKGROUND_CHUNKS];
    u32 chunk_size[BACKGROUND_CHUNKS];
    u8 *data;               /* the unpacked file; owns the above */
};

/* Loads a scene background, e.g. "levels/haven/PATH/PATH.PAK". Returns 0
 * when the file is missing or not in the layout above. */
int background_load_pak(struct background *bg, const char *name);

/* Loads a full screen .RAW image, e.g. "levels/MENU.RAW". */
int background_load_raw(struct background *bg, const char *name);

void background_free(struct background *bg);

#endif /* SLV_BACKGROUND_H */
