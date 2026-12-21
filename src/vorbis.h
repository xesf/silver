/*
 * vorbis.h - Ogg Vorbis, the Steam release's sounds (sound/<name>.ogg).
 *
 * Ours, written from the Vorbis I specification (xiph.org): the Ogg
 * pages and packets of one logical stream, the three headers, and the
 * audio packets: codebooks (Huffman and VQ lookups 1 and 2), floor 1,
 * residues 0, 1 and 2, channel coupling, the inverse MDCT and the
 * windows' overlap. Floor 0, which no encoder of the time of the Steam
 * release writes, is not done: such a file does not decode (`make
 * check` counts them).
 */

#ifndef SLV_VORBIS_H
#define SLV_VORBIS_H

#include <stddef.h>

#include "silver.h"

/* Decodes a whole file to 16-bit samples, the channels interleaved
 * (free them with free). 0 when it does not decode. */
int vorbis_decode(const u8 *data, size_t size, s16 **samples, int *channels, int *rate, int *frames);

/* A stream decoded packet by packet (a movie's sound): its first and
 * third headers (the comments are not needed), then each audio packet.
 * The samples a packet gives stay until the next call. */
struct vorbis_stream;

struct vorbis_stream *vorbis_stream_open(const u8 *id, size_t id_size, const u8 *setup, size_t setup_size);
int vorbis_stream_channels(const struct vorbis_stream *vs);
int vorbis_stream_rate(const struct vorbis_stream *vs);
int vorbis_stream_packet(struct vorbis_stream *vs, const u8 *data, size_t size, const s16 **samples, int *frames);
void vorbis_stream_close(struct vorbis_stream *vs);

#endif
