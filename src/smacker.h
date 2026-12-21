/*
 * smacker.h - Smacker videos (.smk): the main menu's background, the
 * intro and the cut scenes. silver.exe plays them through smackw32.dll
 * (SmackOpen, SmackDoFrame, SmackToBufferRect, SmackNextFrame); this is
 * our own decoder, written from the format's public description.
 *
 * Video only for now; the sound tracks are skipped (docs/roadmap.md,
 * step 5).
 *
 * The file, little endian:
 *
 *     0  "SMK2" or "SMK4"
 *     4  u32 width, u32 height, u32 frame count
 *    16  s32 frame rate: > 0 ms a frame, < 0 hundredths of ms, 0: 100 ms
 *    20  u32 flags: 1 a ring frame follows the last (for looping),
 *        2 lines interlaced, 4 lines doubled
 *    24  u32 sound sizes [7]
 *    52  u32 size of the Huffman tables
 *    56  u32 unpacked sizes of the tables [4]
 *    72  u32 sound rates [7], then u32 0
 *   104  u32 frame sizes [frames + ring], the low 2 bits are flags
 *        u8 frame types [frames + ring]: bit 0 a palette, bits 1 .. 7 a
 *        chunk for each sound track
 *        the Huffman tables, then the frames
 */

#ifndef SLV_SMACKER_H
#define SLV_SMACKER_H

#include "silver.h"

struct smk_tree;

struct smacker {
    int width, height;
    int frame_count;        /* without the ring frame */
    int frame_ms;           /* time a frame stays on screen */
    int flags;
    int version;            /* 2 or 4 */

    int frame;              /* the next frame to decode, 0 .. frame_count */
    int ring_counted;       /* a .smg that had a ring frame: after its last
                             * frame, frame is frame_count (as the .smk's
                             * numbering, which scripts read) while frame 0
                             * is shown again in its place */
    u8 *pixels;             /* width * height, the last decoded frame */
    u8 palette[768];        /* 256 x RGB, 8 bits a component */
    int palette_changed;    /* set by smacker_next when the palette moved */

    u8 *data;               /* the file */
    size_t size;
    const u8 *frame_size;   /* u32 each */
    const u8 *frame_type;
    size_t first_frame;     /* offset of frame 0 */
    size_t frame_offset;    /* offset of the next frame */
    struct smk_tree *tree[4];

    /* The Steam release's .smg (see smacker.c): */
    int smg;
    u8 *delta;              /* a frame's chunk, unpacked */
};

/* Opens a video, e.g. "intro/silver2.smk". 0 when missing or damaged.
 * When there is no .smk but a .smg of the same name (the Steam
 * release's), that is opened instead. */
int smacker_open(struct smacker *smk, const char *name);

/* Decodes the next frame into `pixels`. When the last frame has been
 * shown, a video with a ring frame loops (the ring frame gives frame 0
 * again); one without starts over from frame 0. 0 if the data is bad. */
int smacker_next(struct smacker *smk);

void smacker_close(struct smacker *smk);

#endif /* SLV_SMACKER_H */
