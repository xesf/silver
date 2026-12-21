/*
 * ogg.h - the Ogg container read page by page from a file (the Steam
 * release's movies, intro/<name>.ogv: a Theora stream and a Vorbis
 * stream side by side). Ours, from RFC 3533. The whole-file reader of
 * the sounds stays in vorbis.c.
 */

#ifndef SLV_OGG_H
#define SLV_OGG_H

#include <stddef.h>
#include <stdio.h>

#include "silver.h"

#define OGG_STREAMS 4           /* logical streams followed in one file */

struct ogg_packet_buffer {
    u32 serial;
    int used;
    u8 *data;
    size_t size, cap;
    int done;                   /* the packet in data is whole */
};

struct ogg_reader {
    FILE *file;
    u8 page[27 + 255 + 255 * 255];
    int segments, segment;      /* the page's lacing values, the next one */
    size_t body;                /* the next segment's offset in page */
    u32 serial;
    struct ogg_packet_buffer stream[OGG_STREAMS];
};

/* Opens a file of the data folder, e.g. "intro/intro.ogv". */
int ogg_open(struct ogg_reader *r, const char *name);

/* The next whole packet of any stream: its serial number and its bytes,
 * which stay until the next call. 0 at the end of the file. */
int ogg_next(struct ogg_reader *r, u32 *serial, const u8 **data, size_t *size);

/* Back to the start of the file. */
void ogg_rewind(struct ogg_reader *r);

void ogg_close(struct ogg_reader *r);

#endif /* SLV_OGG_H */
