/*
 * blend.h - the blend tables (silver.exe 0x00467B90, 0x005D7D90 ..
 * 0x005D7DDC): what a texture's value makes of the colour under it, for
 * what is drawn see-through. A table is 128 values by 256 colours, made
 * from the picture's palette.
 */
#ifndef SLV_BLEND_H
#define SLV_BLEND_H

#include "silver.h"

#define BLEND_VALUES 128
#define BLEND_LIGHTS 8                  /* 0 the brightest .. 7 */
#define BLEND_ALPHA BLEND_LIGHTS        /* the table of sprites/alphamap.SCT's ramps */
#define BLEND_MIXES (BLEND_ALPHA + 1)   /* then eight that mix the colours, more of the texture's first */
#define BLEND_COUNT (BLEND_MIXES + BLEND_LIGHTS)

/* The palette in use (768 bytes): the tables are made again, as they
 * are asked for, when it is not the last. */
void blend_set_palette(const u8 *palette);

/* A table: `value` * 256 + the colour under it gives the colour. */
const u8 *blend_table(int table);

#endif
