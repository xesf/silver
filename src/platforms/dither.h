/*
 * dither.h - a true colour frame (a movie) on a screen that takes 256
 * colours, for the backends whose video goes through a palette (the Vita,
 * the PSP, MS-DOS). Ours.
 */
#ifndef SLV_DITHER_H
#define SLV_DITHER_H

#include "silver.h"

/* The palette the frames below use: 256 colours, 3 bytes each. */
void dither_palette(u8 *rgb);

/* `rgbx` (4 bytes a pixel, `pitch` bytes a row) as that palette's
 * colours, with an ordered dither, to `out` (width bytes a row). */
void dither_frame(const u8 *rgbx, int pitch, int width, int height, u8 *out);

#endif
