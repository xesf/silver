/*
 * util.h - memory, whole files and image dumps.
 */

#ifndef SLV_UTIL_H
#define SLV_UTIL_H

#include "silver.h"

/* calloc that ends the program when memory runs out. */
void *slv_alloc(size_t size);

/* Reads `name` (a path in the data folder, any case) into a new buffer.
 * RNC packed files come back unpacked. NULL when missing or damaged. */
u8 *slv_load_file(const char *name, size_t *size);

/* Writes an 8 bit frame as a binary PPM through `palette` (256 x RGB). */
int slv_write_ppm(const char *path, const u8 *pixels, int width, int height, int pitch,
                  const u8 *palette);

#endif /* SLV_UTIL_H */
