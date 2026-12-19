/*
 * rnc.h - Rob Northen's ProPack compression ("RNC"), method 1.
 *
 * Every scene background (levels/<area>/<scene>/<scene>.PAK) is packed with
 * it; silver.exe unpacks them when it loads a scene. The format: an 18 byte
 * big endian header, then Huffman coded literals and LZ77 matches read
 * from a stream of 16 bit little endian words, with the literal bytes
 * themselves stored between the words.
 */

#ifndef SLV_RNC_H
#define SLV_RNC_H

#include "silver.h"

#define RNC_HEADER_SIZE 18

/* 1 when `data` starts with an RNC method 1 header. */
int rnc_is_packed(const u8 *data, size_t size);

/* The unpacked size the header gives, or 0 if `data` is not RNC. */
u32 rnc_unpacked_size(const u8 *data, size_t size);

/* Unpacks `data` into `out` (rnc_unpacked_size bytes). Checks both CRCs.
 * Returns 1 on success, 0 when the data is damaged. */
int rnc_unpack(const u8 *data, size_t size, u8 *out);

#endif /* SLV_RNC_H */
