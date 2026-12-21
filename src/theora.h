/*
 * theora.h - Theora video, the Steam release's movies (intro/<name>.ogv).
 *
 * Ours, written from the Theora I specification (xiph.org): the three
 * headers (the quantizers and the 80 Huffman tables come in the stream),
 * then each frame: the coded blocks, the macroblock modes and motion
 * vectors, the block quantizers, the DCT tokens, DC prediction, the
 * integer inverse DCT, motion compensation from the last and the golden
 * frame, and the loop filter. 4:2:0 pixels only, as the Steam release's
 * movies have.
 *
 * Frames are kept bottom-up, as the format codes them; theora_rgbx
 * gives the picture top-down.
 */

#ifndef SLV_THEORA_H
#define SLV_THEORA_H

#include <stddef.h>

#include "silver.h"

struct theora;

/* A decoder from the stream's three header packets. NULL when they are
 * not Theora, or not 4:2:0. */
struct theora *theora_open(const u8 *const header[3], const size_t header_size[3]);

/* The picture's size and the frame rate (numerator / denominator). */
void theora_info(const struct theora *t, int *width, int *height, int *fps_num, int *fps_den);

/* Decodes a frame packet. 0 when the packet is damaged. */
int theora_frame(struct theora *t, const u8 *data, size_t size);

/* The last frame's picture as 4 bytes a pixel (red, green, blue, 0),
 * top-down, `pitch` bytes between rows. */
void theora_rgbx(const struct theora *t, u8 *out, int pitch);

void theora_close(struct theora *t);

#endif /* SLV_THEORA_H */
