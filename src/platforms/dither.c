/*
 * dither.c - true colour on 256 colours (dither.h): 6 reds, 7 greens and
 * 6 blues, and a 4 x 4 ordered dither between them.
 */

#include "platforms/dither.h"

enum { REDS = 6, GREENS = 7, BLUES = 6, CELLS = 16 };

void dither_palette(u8 *rgb)
{
    int i;

    memset(rgb, 0, 256 * 3);
    for (i = 0; i < REDS * GREENS * BLUES; i++) {
        rgb[i * 3] = (u8)(i / (GREENS * BLUES) * 255 / (REDS - 1));
        rgb[i * 3 + 1] = (u8)(i / BLUES % GREENS * 255 / (GREENS - 1));
        rgb[i * 3 + 2] = (u8)(i % BLUES * 255 / (BLUES - 1));
    }
}

void dither_frame(const u8 *rgbx, int pitch, int width, int height, u8 *out)
{
    static const u8 ORDER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    static u8 red[CELLS][256], green[CELLS][256], blue[CELLS][256];
    static int made;
    int x, y, c, v;

    for (c = 0; !made && c < CELLS; c++) {
        for (v = 0; v < 256; v++) {     /* rounded up past the cell's share of a step */
            red[c][v] = (u8)((v * (REDS - 1) * CELLS + (c * 2 + 1) * 255 / 2) / (255 * CELLS) * GREENS * BLUES);
            green[c][v] = (u8)((v * (GREENS - 1) * CELLS + (c * 2 + 1) * 255 / 2) / (255 * CELLS) * BLUES);
            blue[c][v] = (u8)((v * (BLUES - 1) * CELLS + (c * 2 + 1) * 255 / 2) / (255 * CELLS));
        }
    }
    made = 1;
    for (y = 0; y < height; y++) {
        const u8 *in = rgbx + (size_t)y * (size_t)pitch;

        for (x = 0; x < width; x++, in += 4) {
            c = ORDER[y & 3][x & 3];
            *out++ = (u8)(red[c][in[0]] + green[c][in[1]] + blue[c][in[2]]);
        }
    }
}
