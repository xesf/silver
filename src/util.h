/*
 * util.h - memory, whole files and image dumps.
 */

#ifndef SLV_UTIL_H
#define SLV_UTIL_H

#include "silver.h"

/* calloc that ends the program when memory runs out. */
void *slv_alloc(size_t size);

/* 1 when two names are the same, case ignored (ASCII). */
int slv_same_name(const char *a, const char *b);

/* Reads `name` (a path in the data folder, any case) into a new buffer.
 * RNC packed files come back unpacked. NULL when missing or damaged. */
u8 *slv_load_file(const char *name, size_t *size);

/* A sound: `name` (a .wav path), else the same name in .ogg, as the
 * Steam release has its sounds (wave.h decodes either). */
u8 *slv_load_sound(const char *name, size_t *size);

/* Writes an 8 bit frame as a binary PPM through `palette` (256 x RGB). */
int slv_write_ppm(const char *path, const u8 *pixels, int width, int height, int pitch,
                  const u8 *palette);

#endif /* SLV_UTIL_H */
