/*
 * ogg.c - the Ogg container read page by page (ogg.h).
 */

#include <stdlib.h>
#include <string.h>

#include "ogg.h"
#include "platform.h"

#define OGG_HEADER 27
#define OGG_SERIAL 14
#define OGG_SEGMENTS 26
#define OGG_LACE_MORE 255       /* a lacing value that continues the packet */

int ogg_open(struct ogg_reader *r, const char *name)
{
    char path[1024];

    memset(r, 0, sizeof(*r));
    if (!platform_find_data_file(name, path, sizeof(path))) {
        return 0;
    }
    r->file = fopen(path, "rb");
    return r->file != NULL;
}

static int read_page(struct ogg_reader *r)
{
    size_t body = 0;
    int i;

    if (fread(r->page, 1, OGG_HEADER, r->file) != OGG_HEADER || memcmp(r->page, "OggS", 4) != 0) {
        return 0;
    }
    r->segments = r->page[OGG_SEGMENTS];
    if (fread(r->page + OGG_HEADER, 1, (size_t)r->segments, r->file) != (size_t)r->segments) {
        return 0;
    }
    for (i = 0; i < r->segments; i++) {
        body += r->page[OGG_HEADER + i];
    }
    if (fread(r->page + OGG_HEADER + r->segments, 1, body, r->file) != body) {
        return 0;
    }
    r->segment = 0;
    r->body = OGG_HEADER + (size_t)r->segments;
    r->serial = rd_u32(r->page + OGG_SERIAL);
    return 1;
}

static struct ogg_packet_buffer *buffer_for(struct ogg_reader *r, u32 serial)
{
    int i;

    for (i = 0; i < OGG_STREAMS; i++) {
        if (r->stream[i].used && r->stream[i].serial == serial) {
            return &r->stream[i];
        }
    }
    for (i = 0; i < OGG_STREAMS; i++) {
        if (!r->stream[i].used) {
            r->stream[i].used = 1;
            r->stream[i].serial = serial;
            r->stream[i].size = 0;
            r->stream[i].done = 0;
            return &r->stream[i];
        }
    }
    return NULL;
}

int ogg_next(struct ogg_reader *r, u32 *serial, const u8 **data, size_t *size)
{
    for (;;) {
        struct ogg_packet_buffer *b;
        int lace;

        while (r->segment >= r->segments) {
            if (!read_page(r)) {
                return 0;
            }
        }
        b = buffer_for(r, r->serial);
        lace = r->page[OGG_HEADER + r->segment++];
        if (b == NULL) {                    /* too many streams: skipped */
            r->body += (size_t)lace;
            continue;
        }
        if (b->done) {
            b->size = 0;
            b->done = 0;
        }
        if (b->size + (size_t)lace > b->cap) {
            size_t cap = b->cap ? b->cap : 4096;
            u8 *p;

            while (cap < b->size + (size_t)lace) {
                cap *= 2;
            }
            p = realloc(b->data, cap);
            if (p == NULL) {
                return 0;
            }
            b->data = p;
            b->cap = cap;
        }
        memcpy(b->data + b->size, r->page + r->body, (size_t)lace);
        b->size += (size_t)lace;
        r->body += (size_t)lace;
        if (lace < OGG_LACE_MORE) {
            b->done = 1;
            *serial = b->serial;
            *data = b->data;
            *size = b->size;
            return 1;
        }
    }
}

void ogg_rewind(struct ogg_reader *r)
{
    int i;

    if (r->file != NULL) {
        fseek(r->file, 0, SEEK_SET);
    }
    r->segments = r->segment = 0;
    for (i = 0; i < OGG_STREAMS; i++) {
        r->stream[i].size = 0;
        r->stream[i].done = 0;
    }
}

void ogg_close(struct ogg_reader *r)
{
    int i;

    if (r->file != NULL) {
        fclose(r->file);
    }
    for (i = 0; i < OGG_STREAMS; i++) {
        free(r->stream[i].data);
    }
    memset(r, 0, sizeof(*r));
}
