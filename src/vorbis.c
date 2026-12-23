/*
 * vorbis.c - Ogg Vorbis (vorbis.h), after the Vorbis I specification.
 * The section numbers below are the specification's.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "vorbis.h"

#define PI 3.14159265358979323846

#define CHANNELS_MAX 8
#define FLOOR1_VALUES_MAX 65        /* 7.2.2: at most 65 X values */
#define BLOCK_MAX 8192              /* 4.2.2: blocksize_1 at most 8192 */
#define CODEBOOK_SYNC 0x564342u     /* "BCV" */

enum { PACKET_ID = 1, PACKET_COMMENT = 3, PACKET_SETUP = 5 };

/* ---- the Ogg layer: the packets of the first logical stream ---------- */

struct packets {
    u8 *data;                       /* every packet, one after the other */
    size_t size, cap;
    size_t *start;                  /* packet i: data + start[i], start[i + 1] - start[i] bytes */
    int count, cap_packets;
    u64 last_granule;
};

#define OGG_HEADER 27
#define OGG_CONTINUED 0x01

static int grow(void **p, size_t *cap, size_t need, size_t item)
{
    if (need > *cap) {
        size_t c = *cap ? *cap * 2 : 64;
        void *q;

        while (c < need) {
            c *= 2;
        }
        q = realloc(*p, c * item);
        if (q == NULL) {
            return 0;
        }
        *p = q;
        *cap = c;
    }
    return 1;
}

static int read_packets(const u8 *d, size_t size, struct packets *out)
{
    size_t at = 0, cap_packets = 0;
    u32 serial = 0;
    int first = 1, open = 0;

    memset(out, 0, sizeof(*out));
    while (at + OGG_HEADER <= size) {
        int segments, i;
        size_t body;

        if (memcmp(d + at, "OggS", 4) != 0 || d[at + 4] != 0) {
            return 0;
        }
        segments = d[at + 26];
        if (at + OGG_HEADER + (size_t)segments > size) {
            return 0;
        }
        body = at + OGG_HEADER + (size_t)segments;
        if (first) {
            serial = rd_u32(d + at + 14);
            first = 0;
        }
        if (rd_u32(d + at + 14) != serial) {        /* another stream: skipped */
            for (i = 0; i < segments; i++) {
                body += d[at + OGG_HEADER + i];
            }
            at = body;
            continue;
        }
        if (!(d[at + 5] & OGG_CONTINUED) && open) {
            open = 0;                               /* a packet left unfinished */
        }
        out->last_granule = (u64)rd_u32(d + at + 6) | (u64)rd_u32(d + at + 10) << 32;
        for (i = 0; i < segments; i++) {
            int lace = d[at + OGG_HEADER + i];

            if (body + (size_t)lace > size) {
                return 0;
            }
            if (!open) {
                if (!grow((void **)&out->start, &cap_packets, (size_t)out->count + 2, sizeof(size_t))) {
                    return 0;
                }
                out->start[out->count] = out->size;
                open = 1;
            }
            if (!grow((void **)&out->data, &out->cap, out->size + (size_t)lace, 1)) {
                return 0;
            }
            memcpy(out->data + out->size, d + body, (size_t)lace);
            out->size += (size_t)lace;
            body += (size_t)lace;
            if (lace < 255) {
                out->count++;
                out->start[out->count] = out->size;
                open = 0;
            }
        }
        at = body;
    }
    return out->count > 0;
}

static void free_packets(struct packets *p)
{
    free(p->data);
    free(p->start);
}

/* ---- bits, least significant first (2.1) ----------------------------- */

struct bits {
    const u8 *p;
    size_t size;
    size_t at;                      /* in bits */
    int over;                       /* read past the end */
};

static u32 get(struct bits *b, int count)
{
    u32 v = 0;
    int done = 0;

    if (b->at + (size_t)count > b->size * 8) {
        b->over = 1;
        b->at = b->size * 8;
        return 0;
    }
    while (done < count) {
        int from = (int)(b->at & 7), n = SLV_MIN(8 - from, count - done);

        v |= ((u32)b->p[b->at >> 3] >> from & ((1u << n) - 1)) << done;
        b->at += (size_t)n;
        done += n;
    }
    return v;
}

static int ilog(u32 v)
{
    int n = 0;

    while (v != 0) {
        n++;
        v >>= 1;
    }
    return n;
}

/* 9.2.2 float32_unpack */
static float unpack_float(u32 x)
{
    double m = (double)(x & 0x1FFFFF);
    int e = (int)((x & 0x7FE00000) >> 21);

    if (x & 0x80000000u) {
        m = -m;
    }
    return (float)ldexp(m, e - 788);
}

/* ---- codebooks (3) ---------------------------------------------------- */

struct codebook {
    int dims, entries;
    int *tree;                      /* node i: children tree[2i], tree[2i+1]; < 0: entry -1 - v; 0: none */
    int nodes;
    float *vectors;                 /* entries * dims, or NULL */
};

static int tree_add(struct codebook *c, u32 code, int length, int entry)
{
    int node = 0, i;

    for (i = length - 1; i >= 0; i--) {
        int bit = (int)(code >> i & 1), *child = &c->tree[2 * node + bit];

        if (i == 0) {
            if (*child != 0) {
                return 0;
            }
            *child = -1 - entry;
        } else {
            if (*child < 0) {
                return 0;
            }
            if (*child == 0) {
                *child = c->nodes++;
            }
            node = *child;
        }
    }
    return 1;
}

/* 3.2.1: codewords handed out in entry order, each the lowest still
 * free at its length. */
static int build_tree(struct codebook *c, const u8 *lengths)
{
    u32 free_at[33];
    int i, j, first = 1;

    c->tree = calloc((size_t)(2 * c->entries + 2), sizeof(int));
    if (c->tree == NULL) {
        return 0;
    }
    c->nodes = 1;
    memset(free_at, 0, sizeof(free_at));
    for (i = 0; i < c->entries; i++) {
        int length = lengths[i], z;
        u32 code;

        if (length == 0) {
            continue;
        }
        if (first) {
            for (j = 1; j <= length; j++) {
                free_at[j] = 1u << (32 - j);
            }
            first = 0;
            if (!tree_add(c, 0, length, i)) {
                return 0;
            }
            continue;
        }
        for (z = length; z > 0 && free_at[z] == 0; z--) {
        }
        if (z == 0) {
            return 0;                               /* over-full */
        }
        code = free_at[z];
        free_at[z] = 0;
        for (j = length; j > z; j--) {
            free_at[j] = code + (1u << (32 - j));
        }
        if (!tree_add(c, code >> (32 - length), length, i)) {
            return 0;
        }
    }
    return 1;
}

static int decode_entry(const struct codebook *c, struct bits *b)
{
    size_t at = b->at, end = b->size * 8;
    int node = 0;

    for (;; at++) {
        int v;

        if (at >= end) {
            b->at = end;
            b->over = 1;
            return -1;
        }
        v = c->tree[2 * node + (b->p[at >> 3] >> (at & 7) & 1)];
        if (v == 0) {
            b->at = at + 1;
            return -1;
        }
        if (v < 0) {
            b->at = at + 1;
            return -1 - v;
        }
        node = v;
    }
}

/* 9.2.3 lookup1_values */
static int lookup1_values(int entries, int dims)
{
    int r = (int)floor(exp(log((double)entries) / dims));

    while (pow(r + 1, dims) <= entries) {
        r++;
    }
    while (r > 0 && pow(r, dims) > entries) {
        r--;
    }
    return r;
}

static int read_codebook(struct codebook *c, struct bits *b)
{
    u8 *lengths;
    int i, lookup;

    if (get(b, 24) != CODEBOOK_SYNC) {
        return 0;
    }
    c->dims = (int)get(b, 16);
    c->entries = (int)get(b, 24);
    if (c->dims == 0 || c->entries == 0 || b->over) {
        return 0;
    }
    lengths = calloc((size_t)c->entries, 1);
    if (lengths == NULL) {
        return 0;
    }
    if (get(b, 1)) {                                /* ordered */
        int length = (int)get(b, 5) + 1;

        for (i = 0; i < c->entries && length <= 32;) {
            int n = (int)get(b, ilog((u32)(c->entries - i))), k;

            for (k = 0; k < n && i < c->entries; k++) {
                lengths[i++] = (u8)length;
            }
            length++;
            if (b->over) {
                break;
            }
        }
    } else {
        int sparse = (int)get(b, 1);

        for (i = 0; i < c->entries; i++) {
            if (!sparse || get(b, 1)) {
                lengths[i] = (u8)(get(b, 5) + 1);
            }
        }
    }
    if (b->over || !build_tree(c, lengths)) {
        free(lengths);
        return 0;
    }
    free(lengths);
    lookup = (int)get(b, 4);
    if (lookup == 1 || lookup == 2) {
        float min = unpack_float(get(b, 32)), delta = unpack_float(get(b, 32));
        int bits = (int)get(b, 4) + 1, sequence = (int)get(b, 1), values, e, k;
        u32 *mult;

        values = lookup == 1 ? lookup1_values(c->entries, c->dims) : c->entries * c->dims;
        mult = malloc(sizeof(u32) * (size_t)(values > 0 ? values : 1));
        c->vectors = malloc(sizeof(float) * (size_t)c->entries * (size_t)c->dims);
        if (mult == NULL || c->vectors == NULL || values <= 0) {
            free(mult);
            return 0;
        }
        for (i = 0; i < values; i++) {
            mult[i] = get(b, bits);
        }
        for (e = 0; e < c->entries; e++) {
            float last = 0;
            int divisor = 1;

            for (k = 0; k < c->dims; k++) {
                int at = lookup == 1 ? e / divisor % values : e * c->dims + k;
                float v = (float)mult[at] * delta + min + last;

                if (sequence) {
                    last = v;
                }
                c->vectors[e * c->dims + k] = v;
                divisor *= values;
            }
        }
        free(mult);
    } else if (lookup != 0) {
        return 0;
    }
    return !b->over;
}

/* ---- the setup ------------------------------------------------------ */

struct floor1 {
    int partitions, partition_class[32];
    int class_dims[16], class_subclasses[16], class_masterbook[16], subclass_books[16][8];
    int multiplier, values;
    int x[FLOOR1_VALUES_MAX];
    int sorted[FLOOR1_VALUES_MAX];  /* the values' order by x */
    int low[FLOOR1_VALUES_MAX], high[FLOOR1_VALUES_MAX];
};

struct residue {
    int type, begin, end, partition_size, classifications, classbook;
    int books[64][8];
};

struct mapping {
    int submaps, steps;
    int magnitude[256], angle[256];
    int mux[CHANNELS_MAX];
    int floor[16], residue[16];
};

struct mode {
    int blockflag, mapping;
};

struct decoder {
    int channels, rate, block[2];
    int codebook_count, floor_count, residue_count, mapping_count, mode_count;
    struct codebook *codebooks;
    struct floor1 *floors;
    struct residue *residues;
    struct mapping *mappings;
    struct mode modes[64];
    const float *window[2];               /* the slopes: block[i] / 2 values */
    float *previous[CHANNELS_MAX];  /* the last block's output, windowed */
    int previous_size;
    float *cos_table;
};

static int read_floor1(struct floor1 *f, struct bits *b, int codebooks)
{
    int i, j, max_class = -1, bits;

    f->partitions = (int)get(b, 5);
    for (i = 0; i < f->partitions; i++) {
        f->partition_class[i] = (int)get(b, 4);
        max_class = SLV_MAX(max_class, f->partition_class[i]);
    }
    for (i = 0; i <= max_class; i++) {
        f->class_dims[i] = (int)get(b, 3) + 1;
        f->class_subclasses[i] = (int)get(b, 2);
        f->class_masterbook[i] = f->class_subclasses[i] ? (int)get(b, 8) : -1;
        if (f->class_masterbook[i] >= codebooks) {
            return 0;
        }
        for (j = 0; j < 1 << f->class_subclasses[i]; j++) {
            f->subclass_books[i][j] = (int)get(b, 8) - 1;
            if (f->subclass_books[i][j] >= codebooks) {
                return 0;
            }
        }
    }
    f->multiplier = (int)get(b, 2) + 1;
    bits = (int)get(b, 4);
    f->x[0] = 0;
    f->x[1] = 1 << bits;
    f->values = 2;
    for (i = 0; i < f->partitions; i++) {
        int c = f->partition_class[i];

        for (j = 0; j < f->class_dims[c]; j++) {
            if (f->values == FLOOR1_VALUES_MAX) {
                return 0;
            }
            f->x[f->values++] = (int)get(b, bits);
        }
    }
    for (i = 0; i < f->values; i++) {
        f->sorted[i] = i;
    }
    for (i = 1; i < f->values; i++) {       /* insertion sort by x */
        for (j = i; j > 0 && f->x[f->sorted[j - 1]] > f->x[f->sorted[j]]; j--) {
            int t = f->sorted[j];

            f->sorted[j] = f->sorted[j - 1];
            f->sorted[j - 1] = t;
        }
    }
    for (i = 2; i < f->values; i++) {       /* 9.2.4, 9.2.5 low_neighbor, high_neighbor */
        int lo = -1, hi = -1;

        for (j = 0; j < i; j++) {
            if (f->x[j] < f->x[i] && (lo < 0 || f->x[j] > f->x[lo])) {
                lo = j;
            }
            if (f->x[j] > f->x[i] && (hi < 0 || f->x[j] < f->x[hi])) {
                hi = j;
            }
        }
        if (lo < 0 || hi < 0) {
            return 0;
        }
        f->low[i] = lo;
        f->high[i] = hi;
    }
    return !b->over;
}

static int read_setup(struct decoder *v, struct bits *b)
{
    int i, j, count;

    v->codebook_count = (int)get(b, 8) + 1;
    v->codebooks = calloc((size_t)v->codebook_count, sizeof(struct codebook));
    if (v->codebooks == NULL) {
        return 0;
    }
    for (i = 0; i < v->codebook_count; i++) {
        if (!read_codebook(&v->codebooks[i], b)) {
            return 0;
        }
    }
    count = (int)get(b, 6) + 1;                     /* time domain transforms: unused */
    for (i = 0; i < count; i++) {
        if (get(b, 16) != 0) {
            return 0;
        }
    }
    v->floor_count = (int)get(b, 6) + 1;
    v->floors = calloc((size_t)v->floor_count, sizeof(struct floor1));
    if (v->floors == NULL) {
        return 0;
    }
    for (i = 0; i < v->floor_count; i++) {
        if (get(b, 16) != 1 || !read_floor1(&v->floors[i], b, v->codebook_count)) {
            return 0;                               /* floor 0: not done */
        }
    }
    v->residue_count = (int)get(b, 6) + 1;
    v->residues = calloc((size_t)v->residue_count, sizeof(struct residue));
    if (v->residues == NULL) {
        return 0;
    }
    for (i = 0; i < v->residue_count; i++) {
        struct residue *r = &v->residues[i];
        int cascade[64];

        r->type = (int)get(b, 16);
        r->begin = (int)get(b, 24);
        r->end = (int)get(b, 24);
        r->partition_size = (int)get(b, 24) + 1;
        r->classifications = (int)get(b, 6) + 1;
        r->classbook = (int)get(b, 8);
        if (r->type > 2 || r->classbook >= v->codebook_count) {
            return 0;
        }
        for (j = 0; j < r->classifications; j++) {
            int low = (int)get(b, 3), high = get(b, 1) ? (int)get(b, 5) : 0;

            cascade[j] = high * 8 + low;
        }
        for (j = 0; j < r->classifications; j++) {
            int k;

            for (k = 0; k < 8; k++) {
                r->books[j][k] = cascade[j] >> k & 1 ? (int)get(b, 8) : -1;
                if (r->books[j][k] >= v->codebook_count) {
                    return 0;
                }
            }
        }
    }
    v->mapping_count = (int)get(b, 6) + 1;
    v->mappings = calloc((size_t)v->mapping_count, sizeof(struct mapping));
    if (v->mappings == NULL) {
        return 0;
    }
    for (i = 0; i < v->mapping_count; i++) {
        struct mapping *m = &v->mappings[i];

        if (get(b, 16) != 0) {
            return 0;
        }
        m->submaps = get(b, 1) ? (int)get(b, 4) + 1 : 1;
        m->steps = get(b, 1) ? (int)get(b, 8) + 1 : 0;
        for (j = 0; j < m->steps; j++) {
            m->magnitude[j] = (int)get(b, ilog((u32)(v->channels - 1)));
            m->angle[j] = (int)get(b, ilog((u32)(v->channels - 1)));
            if (m->magnitude[j] >= v->channels || m->angle[j] >= v->channels || m->magnitude[j] == m->angle[j]) {
                return 0;
            }
        }
        if (get(b, 2) != 0) {
            return 0;
        }
        for (j = 0; j < v->channels; j++) {
            m->mux[j] = m->submaps > 1 ? (int)get(b, 4) : 0;
            if (m->mux[j] >= m->submaps) {
                return 0;
            }
        }
        for (j = 0; j < m->submaps; j++) {
            get(b, 8);
            m->floor[j] = (int)get(b, 8);
            m->residue[j] = (int)get(b, 8);
            if (m->floor[j] >= v->floor_count || m->residue[j] >= v->residue_count) {
                return 0;
            }
        }
    }
    v->mode_count = (int)get(b, 6) + 1;
    if (v->mode_count > 64) {
        return 0;
    }
    for (i = 0; i < v->mode_count; i++) {
        v->modes[i].blockflag = (int)get(b, 1);
        if (get(b, 16) != 0 || get(b, 16) != 0) {
            return 0;
        }
        v->modes[i].mapping = (int)get(b, 8);
        if (v->modes[i].mapping >= v->mapping_count) {
            return 0;
        }
    }
    return get(b, 1) == 1 && !b->over;
}

static void free_decoder(struct decoder *v)
{
    int i;

    for (i = 0; v->codebooks != NULL && i < v->codebook_count; i++) {
        free(v->codebooks[i].tree);
        free(v->codebooks[i].vectors);
    }
    free(v->codebooks);
    free(v->floors);
    free(v->residues);
    free(v->mappings);
    for (i = 0; i < CHANNELS_MAX; i++) {
        free(v->previous[i]);
    }
}

/* ---- floor 1 (7.2.3, 7.2.4) ------------------------------------------- */

/* 9.2.6 render_point */
static int render_point(int x0, int y0, int x1, int y1, int x)
{
    int dy = y1 - y0, adx = x1 - x0, ady = abs(dy), off = ady * (x - x0) / adx;

    return dy < 0 ? y0 - off : y0 + off;
}

/* 9.2.7 render_line, into floor[x0 .. x1) and below n */
static void render_line(int x0, int y0, int x1, int y1, int *floor, int n)
{
    int dy = y1 - y0, adx = x1 - x0, ady = abs(dy), base = dy / adx, x = x0, y = y0, err = 0;
    int sy = dy < 0 ? base - 1 : base + 1;

    ady -= abs(base) * adx;
    if (x < n) {
        floor[x] = y;
    }
    for (x = x0 + 1; x < x1 && x < n; x++) {
        err += ady;
        if (err >= adx) {
            err -= adx;
            y += sy;
        } else {
            y += base;
        }
        floor[x] = y;
    }
}

static const int FLOOR1_RANGE[4] = { 256, 128, 86, 64 };

/* 7.2.3: the floor's values from the packet; 0 when the channel is unused. */
static int floor1_read(const struct decoder *v, const struct floor1 *f, struct bits *b, int *y)
{
    int range = FLOOR1_RANGE[f->multiplier - 1], i, j, at = 2;

    if (!get(b, 1)) {
        return 0;
    }
    y[0] = (int)get(b, ilog((u32)(range - 1)));
    y[1] = (int)get(b, ilog((u32)(range - 1)));
    for (i = 0; i < f->partitions; i++) {
        int c = f->partition_class[i], cdim = f->class_dims[c], cbits = f->class_subclasses[c];
        int csub = (1 << cbits) - 1, cval = 0;

        if (cbits) {
            cval = decode_entry(&v->codebooks[f->class_masterbook[c]], b);
            if (cval < 0) {
                return 0;
            }
        }
        for (j = 0; j < cdim; j++) {
            int book = f->subclass_books[c][cval & csub];

            cval >>= cbits;
            if (book >= 0) {
                y[at] = decode_entry(&v->codebooks[book], b);
                if (y[at] < 0) {
                    return 0;
                }
            } else {
                y[at] = 0;
            }
            at++;
        }
    }
    return !b->over;
}

static float inverse_db(int i)
{
    /* 10.1 floor1_inverse_dB_table: from 1.0649863e-07 to 1, evenly in dB */
    static float table[256];
    int k;

    if (table[255] == 0) {
        for (k = 0; k < 256; k++) {
            table[k] = (float)pow(1.0649863e-07, (255 - k) / 255.0);
        }
    }
    return table[SLV_CLAMP(i, 0, 255)];
}

/* 7.2.4: the curve, n values, into out */
static void floor1_curve(const struct floor1 *f, const int *y, float *out, int n)
{
    int range = FLOOR1_RANGE[f->multiplier - 1], final[FLOOR1_VALUES_MAX], used[FLOOR1_VALUES_MAX];
    static int line[BLOCK_MAX / 2];
    int i, lx, ly, hx = 0, hy = 0;

    final[0] = y[0];
    final[1] = y[1];
    used[0] = used[1] = 1;
    for (i = 2; i < f->values; i++) {
        int lo = f->low[i], hi = f->high[i];
        int predicted = render_point(f->x[lo], final[lo], f->x[hi], final[hi], f->x[i]);
        int val = y[i], high_room = range - predicted, low_room = predicted;
        int room = (high_room < low_room ? high_room : low_room) * 2;

        if (val != 0) {
            used[lo] = used[hi] = used[i] = 1;
            if (val >= room) {
                final[i] = high_room > low_room ? val - low_room + predicted : predicted - val + high_room - 1;
            } else {
                final[i] = val & 1 ? predicted - (val + 1) / 2 : predicted + val / 2;
            }
        } else {
            used[i] = 0;
            final[i] = predicted;
        }
    }
    lx = 0;
    ly = final[f->sorted[0]] * f->multiplier;
    for (i = 1; i < f->values; i++) {
        int k = f->sorted[i];

        if (used[k]) {
            hy = final[k] * f->multiplier;
            hx = f->x[k];
            render_line(lx, ly, hx, hy, line, n);
            lx = hx;
            ly = hy;
        }
    }
    for (i = hx; i < n; i++) {
        line[i] = hy;
    }
    for (i = 0; i < n; i++) {
        out[i] = inverse_db(line[i]);
    }
}

/* ---- residues (8.6) --------------------------------------------------- */

static int residue_partition(const struct decoder *v, const struct codebook *c, int type, struct bits *b,
                             float *vec, int offset, int size)
{
    int i, j;

    if (c->vectors == NULL) {
        return 0;
    }
    if (type == 0) {
        int step = size / c->dims;

        for (i = 0; i < step; i++) {
            int e = decode_entry(c, b);

            if (e < 0) {
                return 0;
            }
            for (j = 0; j < c->dims; j++) {
                vec[offset + i + j * step] += c->vectors[e * c->dims + j];
            }
        }
    } else {
        for (i = 0; i < size;) {
            int e = decode_entry(c, b);

            if (e < 0) {
                return 0;
            }
            for (j = 0; j < c->dims && i < size; j++, i++) {
                vec[offset + i] += c->vectors[e * c->dims + j];
            }
        }
    }
    (void)v;
    return 1;
}

/* Decodes into vectors[0 .. count), each `size` long (type 2: one
 * vector, the channels interleaved). */
static int residue_read(const struct decoder *v, const struct residue *r, struct bits *b, float **vectors,
                        const int *skip, int count, int size)
{
    const struct codebook *classbook = &v->codebooks[r->classbook];
    int begin, end, partitions, per_word = classbook->dims, pass, i, j;
    static int classes[CHANNELS_MAX][BLOCK_MAX];

    begin = SLV_MIN(r->begin, size);
    end = SLV_MIN(r->end, size);
    if (end <= begin) {
        return 1;
    }
    partitions = SLV_MIN((end - begin) / r->partition_size, BLOCK_MAX);
    for (pass = 0; pass < 8; pass++) {
        int p = 0;

        while (p < partitions) {
            if (pass == 0) {
                for (j = 0; j < count; j++) {
                    int word, k;

                    if (skip[j]) {
                        continue;
                    }
                    word = decode_entry(classbook, b);
                    if (word < 0) {
                        return !b->over ? 0 : 1;
                    }
                    for (k = per_word - 1; k >= 0; k--) {
                        if (p + k < BLOCK_MAX) {
                            classes[j][p + k] = word % r->classifications;
                        }
                        word /= r->classifications;
                    }
                }
            }
            for (i = 0; i < per_word && p < partitions; i++, p++) {
                for (j = 0; j < count; j++) {
                    int book;

                    if (skip[j]) {
                        continue;
                    }
                    book = r->books[classes[j][p]][pass];
                    if (book >= 0 && !residue_partition(v, &v->codebooks[book], r->type, b, vectors[j],
                                                        begin + p * r->partition_size, r->partition_size)) {
                        return 1;               /* 8.6.2: the packet ends early: what is read stands */
                    }
                }
            }
        }
    }
    return 1;
}

/* ---- the inverse MDCT (4.3.5, 1.3.2) ---------------------------------- */

#define SIZES 14                    /* a block is 2 to the 6 .. 13 */

static int log_of(int n)
{
    int e = 0;

    while (n > 1) {
        n >>= 1;
        e++;
    }
    return e;
}

/* The turns of a block of n, n/4 pairs (cosine, sine): sines are too slow
 * to take again for each block on a machine without hardware doubles. */
static const float *turns(int n)
{
    static float *table[SIZES];
    int e = log_of(n), k;

    if (table[e] == NULL && (table[e] = malloc(sizeof(float) * (size_t)(n / 2))) != NULL) {
        for (k = 0; k < n / 4; k++) {
            double a = -PI * (k + 0.125) / (n / 2);

            table[e][2 * k] = (float)cos(a);
            table[e][2 * k + 1] = (float)sin(a);
        }
    }
    return table[e];
}

static void fft(float *re, float *im, int n)
{
    int i, j, len;

    for (i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;

        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            float t = re[i];

            re[i] = re[j];
            re[j] = t;
            t = im[i];
            im[i] = im[j];
            im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1) {
        static float step[SIZES][2];
        float *w = step[log_of(len)], wr0, wi0;

        if (w[0] == 0 && w[1] == 0) {
            w[0] = (float)cos(-2 * PI / len);
            w[1] = (float)sin(-2 * PI / len);
        }
        wr0 = w[0];
        wi0 = w[1];

        for (i = 0; i < n; i += len) {
            float wr = 1, wi = 0;
            int k;

            for (k = 0; k < len / 2; k++) {
                float *ar = &re[i + k], *ai = &im[i + k], *br = &re[i + k + len / 2], *bi = &im[i + k + len / 2];
                float xr = *br * wr - *bi * wi, xi = *br * wi + *bi * wr, t;

                *br = *ar - xr;
                *bi = *ai - xi;
                *ar += xr;
                *ai += xi;
                t = wr * wr0 - wi * wi0;
                wi = wr * wi0 + wi * wr0;
                wr = t;
            }
        }
    }
}

/* y[0 .. n) from x[0 .. n/2): y[i] = sum x[k] cos(2 pi / n (i + 1/2 + n/4)(k + 1/2)),
 * through a DCT-IV of n/2 done with an n/4 complex FFT (ours). */
static void imdct(const float *x, float *y, int n)
{
    static float re[BLOCK_MAX / 4], im[BLOCK_MAX / 4], u[BLOCK_MAX / 2];
    int m = n / 2, h = n / 4, k, i;
    const float *w = turns(n);

    if (w == NULL) {
        memset(y, 0, sizeof(float) * (size_t)n);
        return;
    }
    for (k = 0; k < h; k++) {
        float c = w[2 * k], s = w[2 * k + 1], r = x[2 * k], q = x[m - 1 - 2 * k];

        re[k] = r * c - q * s;
        im[k] = r * s + q * c;
    }
    fft(re, im, h);
    for (k = 0; k < h; k++) {
        float c = w[2 * k], s = w[2 * k + 1];

        u[2 * k] = re[k] * c - im[k] * s;
        u[m - 1 - 2 * k] = -(re[k] * s + im[k] * c);
    }
    for (i = 0; i < n; i++) {
        int j = i + m / 2;

        y[i] = j < m ? u[j] : j < 2 * m ? -u[2 * m - 1 - j] : -u[j - 2 * m];
    }
}

/* 4.3.1: the slope of a window over `size` samples (half a block), kept
 * for every stream. */
static const float *window_slope(int size)
{
    static float *table[SIZES];
    int e = log_of(size), i;

    if (table[e] == NULL && (table[e] = malloc(sizeof(float) * (size_t)size)) != NULL) {
        for (i = 0; i < size; i++) {
            double s = sin((i + 0.5) / size * PI / 2);

            table[e][i] = (float)sin(PI / 2 * s * s);
        }
    }
    return table[e];
}

/* ---- audio packets (4.3) ---------------------------------------------- */

struct output {
    s16 *samples;
    size_t frames, cap;
};

static int emit(struct output *o, int channels, float **chan, int count)
{
    size_t i;
    int c;

    if (!grow((void **)&o->samples, &o->cap, (o->frames + (size_t)count) * (size_t)channels, sizeof(s16))) {
        return 0;
    }
    for (i = 0; i < (size_t)count; i++) {
        for (c = 0; c < channels; c++) {
            float s = chan[c][i] * 32768.0f;

            o->samples[(o->frames + i) * (size_t)channels + (size_t)c] =
                (s16)(s > 32767.0f ? 32767 : s < -32768.0f ? -32768 : (int)s);
        }
    }
    o->frames += (size_t)count;
    return 1;
}

static int audio_packet(struct decoder *v, struct bits *b, struct output *o)
{
    static float spectrum[CHANNELS_MAX][BLOCK_MAX / 2], curve[BLOCK_MAX / 2], block[BLOCK_MAX];
    static float out[CHANNELS_MAX][BLOCK_MAX];
    float *vec[CHANNELS_MAX], *outs[CHANNELS_MAX];
    int floor_y[CHANNELS_MAX][FLOOR1_VALUES_MAX], used[CHANNELS_MAX], skip[CHANNELS_MAX];
    const struct mode *mode;
    const struct mapping *map;
    int n, half, c, i, s, prev_long = 0, next_long = 0, count;

    if (get(b, 1) != 0) {
        return 1;                                   /* not audio: skipped */
    }
    mode = &v->modes[get(b, ilog((u32)(v->mode_count - 1)))];
    if (b->over || mode >= v->modes + v->mode_count) {
        return 1;
    }
    map = &v->mappings[mode->mapping];
    n = v->block[mode->blockflag];
    half = n / 2;
    if (mode->blockflag) {
        prev_long = (int)get(b, 1);
        next_long = (int)get(b, 1);
    }
    for (c = 0; c < v->channels; c++) {
        const struct floor1 *f = &v->floors[map->floor[map->mux[c]]];

        used[c] = floor1_read(v, f, b, floor_y[c]);
        memset(spectrum[c], 0, sizeof(float) * (size_t)half);
    }
    for (s = 0; s < map->steps; s++) {
        if (used[map->magnitude[s]] || used[map->angle[s]]) {
            used[map->magnitude[s]] = used[map->angle[s]] = 2 | used[map->magnitude[s]] | used[map->angle[s]];
        }
    }
    for (s = 0; s < map->submaps; s++) {
        count = 0;
        for (c = 0; c < v->channels; c++) {
            if (map->mux[c] == s) {
                skip[count] = !used[c];
                vec[count] = spectrum[c];
                count++;
            }
        }
        if (v->residues[map->residue[s]].type == 2) {
            static float joined[CHANNELS_MAX * BLOCK_MAX / 2];
            int any = 0, k;

            for (k = 0; k < count; k++) {
                any |= !skip[k];
            }
            if (any) {
                float *one[1];
                int no_skip[1] = { 0 };

                memset(joined, 0, sizeof(float) * (size_t)(half * count));
                one[0] = joined;
                residue_read(v, &v->residues[map->residue[s]], b, one, no_skip, 1, half * count);
                for (i = 0; i < half * count; i++) {
                    vec[i % count][i / count] = joined[i];
                }
            }
        } else {
            residue_read(v, &v->residues[map->residue[s]], b, vec, skip, count, half);
        }
    }
    for (s = map->steps - 1; s >= 0; s--) {         /* 4.3.6 inverse coupling */
        float *mag = spectrum[map->magnitude[s]], *ang = spectrum[map->angle[s]];

        for (i = 0; i < half; i++) {
            float m = mag[i], a = ang[i];

            if (m > 0) {
                if (a > 0) {
                    ang[i] = m - a;
                } else {
                    ang[i] = m;
                    mag[i] = m + a;
                }
            } else if (a > 0) {
                ang[i] = m + a;
            } else {
                ang[i] = m;
                mag[i] = m - a;
            }
        }
    }
    for (c = 0; c < v->channels; c++) {
        int left = mode->blockflag && !prev_long ? v->block[0] : n;
        int right = mode->blockflag && !next_long ? v->block[0] : n;
        int ls = n / 4 - left / 4, rs = n * 3 / 4 - right / 4;
        const float *lw = v->window[left == v->block[1]], *rw = v->window[right == v->block[1]];

        if (used[c] & 1) {
            floor1_curve(&v->floors[map->floor[map->mux[c]]], floor_y[c], curve, half);
            for (i = 0; i < half; i++) {
                spectrum[c][i] *= curve[i];
            }
        } else {
            memset(spectrum[c], 0, sizeof(float) * (size_t)half);
        }
        imdct(spectrum[c], block, n);
        for (i = 0; i < n; i++) {                   /* 4.3.1 the window */
            float w;

            if (i < ls) {
                w = 0;
            } else if (i < ls + left / 2) {
                w = lw[i - ls];
            } else if (i < rs) {
                w = 1;
            } else if (i < rs + right / 2) {
                w = rw[right / 2 - 1 - (i - rs)];
            } else {
                w = 0;
            }
            block[i] *= w;
        }
        /* 4.3.8: from the last block's middle to this one's: its right
         * half over this one's left, their middles at 3/4 and 1/4. */
        if (v->previous_size > 0) {
            int pn = v->previous_size, length = pn / 4 + n / 4;

            for (i = 0; i < length; i++) {
                int p = pn / 2 + i, k = i - pn / 4 + n / 4;
                float sum = 0;

                if (p < pn) {
                    sum += v->previous[c][p];
                }
                if (k >= 0 && k < half) {
                    sum += block[k];
                }
                out[c][i] = sum;
            }
        }
        memcpy(v->previous[c], block, sizeof(float) * (size_t)n);
        outs[c] = out[c];
    }
    if (v->previous_size > 0) {
        count = v->previous_size / 4 + n / 4;
        if (!emit(o, v->channels, outs, count)) {
            return 0;
        }
    }
    v->previous_size = n;
    return 1;
}

/* The identification and setup headers (4.2.2, 4.2.4) into `v`. */
static int open_decoder(struct decoder *v, const u8 *id, size_t id_size, const u8 *setup, size_t setup_size)
{
    struct bits b;
    int i;

    memset(v, 0, sizeof(*v));
    b.p = id;
    b.size = id_size;
    b.at = 0;
    b.over = 0;
    if (get(&b, 8) != PACKET_ID || b.size < 30 || memcmp(b.p + 1, "vorbis", 6) != 0) {
        return 0;
    }
    b.at = 7 * 8;
    if (get(&b, 32) != 0) {
        return 0;
    }
    v->channels = (int)get(&b, 8);
    v->rate = (int)get(&b, 32);
    get(&b, 32);
    get(&b, 32);
    get(&b, 32);
    v->block[0] = 1 << get(&b, 4);
    v->block[1] = 1 << get(&b, 4);
    if (v->channels < 1 || v->channels > CHANNELS_MAX || v->rate <= 0 || v->block[0] < 64
        || v->block[1] > BLOCK_MAX || v->block[0] > v->block[1]) {
        return 0;
    }
    b.p = setup;
    b.size = setup_size;
    b.at = 0;
    b.over = 0;
    if (get(&b, 8) != PACKET_SETUP || b.size < 7 || memcmp(b.p + 1, "vorbis", 6) != 0) {
        return 0;
    }
    b.at = 7 * 8;
    if (!read_setup(v, &b)) {
        return 0;
    }
    v->window[0] = window_slope(v->block[0] / 2);
    v->window[1] = window_slope(v->block[1] / 2);
    for (i = 0; i < v->channels; i++) {
        v->previous[i] = malloc(sizeof(float) * BLOCK_MAX);
        if (v->previous[i] == NULL) {
            return 0;
        }
    }
    return v->window[0] != NULL && v->window[1] != NULL;
}

int vorbis_decode(const u8 *data, size_t size, s16 **samples, int *channels, int *rate, int *frames)
{
    struct packets p;
    struct decoder v;
    struct output o;
    struct bits b;
    int i, ok = 0;

    memset(&v, 0, sizeof(v));
    memset(&o, 0, sizeof(o));
    if (!read_packets(data, size, &p) || p.count < 3) {
        free_packets(&p);
        return 0;
    }
    if (!open_decoder(&v, p.data + p.start[0], p.start[1] - p.start[0], p.data + p.start[2],
                      p.start[3] - p.start[2])) {
        goto done;
    }
    for (i = 3; i < p.count; i++) {
        b.p = p.data + p.start[i];
        b.size = p.start[i + 1] - p.start[i];
        b.at = 0;
        b.over = 0;
        if (b.size > 0 && !audio_packet(&v, &b, &o)) {
            goto done;
        }
    }
    /* The last page's granule position: the stream's length. */
    if (p.last_granule > 0 && p.last_granule < (u64)o.frames) {
        o.frames = (size_t)p.last_granule;
    }
    *samples = o.samples;
    *channels = v.channels;
    *rate = v.rate;
    *frames = (int)o.frames;
    o.samples = NULL;
    ok = 1;
done:
    free(o.samples);
    free_decoder(&v);
    free_packets(&p);
    return ok;
}

/* ---- packet by packet (a movie's sound) -------------------------------- */

struct vorbis_stream {
    struct decoder v;
    struct output o;
};

struct vorbis_stream *vorbis_stream_open(const u8 *id, size_t id_size, const u8 *setup, size_t setup_size)
{
    struct vorbis_stream *vs = calloc(1, sizeof(*vs));

    if (vs != NULL && !open_decoder(&vs->v, id, id_size, setup, setup_size)) {
        vorbis_stream_close(vs);
        vs = NULL;
    }
    return vs;
}

int vorbis_stream_channels(const struct vorbis_stream *vs)
{
    return vs->v.channels;
}

int vorbis_stream_rate(const struct vorbis_stream *vs)
{
    return vs->v.rate;
}

int vorbis_stream_packet(struct vorbis_stream *vs, const u8 *data, size_t size, const s16 **samples, int *frames)
{
    struct bits b;

    vs->o.frames = 0;
    b.p = data;
    b.size = size;
    b.at = 0;
    b.over = 0;
    if (size > 0 && !audio_packet(&vs->v, &b, &vs->o)) {
        return 0;
    }
    *samples = vs->o.samples;
    *frames = (int)vs->o.frames;
    return 1;
}

void vorbis_stream_close(struct vorbis_stream *vs)
{
    if (vs != NULL) {
        free(vs->o.samples);
        free_decoder(&vs->v);
        free(vs);
    }
}
