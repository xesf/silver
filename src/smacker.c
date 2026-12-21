/*
 * smacker.c - Smacker video decoder (smacker.h), our own, written from
 * the format's public description.
 *
 * A frame is coded in 4 x 4 blocks, in rows. Four Huffman tables, stored
 * once after the header, give 16 bit values:
 *
 *   TYPE  a block type (low 2 bits), a run length (next 6 bits, through
 *         RUNS) and, for solid blocks, a colour (high 8 bits)
 *   MCLR  the two colours of a mono block
 *   MMAP  which pixels of a mono block take the high colour, 4 bits a row
 *   FULL  two pixels of a full block
 *
 * Each 16 bit table is a tree whose leaves are coded with two 8 bit
 * trees (low byte, high byte). Three of its leaves are "escapes": they
 * hold the last three values decoded, in a cache emptied at each frame.
 */

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "smacker.h"
#include "util.h"

#define SMK_HEADER_SIZE 104
#define SMK_FLAG_RING 1
#define SMK_FLAG_INTERLACED 2
#define SMK_FLAG_DOUBLED 4
#define SMK_TRACKS 7
#define MAX_TREE_DEPTH 64

enum { TREE_MMAP, TREE_MCLR, TREE_FULL, TREE_TYPE };

enum { BLOCK_MONO, BLOCK_FULL, BLOCK_VOID, BLOCK_SOLID };

/* Run lengths of the TYPE values, by bits 2 .. 7. */
static const int RUNS[64] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
    33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 128, 256, 512, 1024, 2048
};

/* ---- bits ------------------------------------------------------------- */

/* Bits are read from the lowest of each byte up. */
struct bits {
    const u8 *p, *end;
    int bit;
    int overrun;
};

static void bits_init(struct bits *b, const u8 *p, const u8 *end)
{
    b->p = p;
    b->end = end;
    b->bit = 0;
    b->overrun = 0;
}

static int get_bit(struct bits *b)
{
    int v;

    if (b->p >= b->end) {
        b->overrun = 1;
        return 0;
    }
    v = (*b->p >> b->bit) & 1;
    if (++b->bit == 8) {
        b->bit = 0;
        b->p++;
    }
    return v;
}

static int get_bits(struct bits *b, int n)
{
    int v = 0, i;

    for (i = 0; i < n; i++) {
        v |= get_bit(b) << i;
    }
    return v;
}

/* ---- trees ------------------------------------------------------------ */

/* A tree in an array: node[i] >= 0 is an inner node whose left child is
 * i + 1 and right child node[i]; node[i] < 0 is a leaf holding value[i].
 * An empty tree (count 0) decodes to 0 without reading. */
struct tree8 {
    int count, cap;
    int *node;
    int *value;
};

struct smk_tree {
    struct tree8 t;         /* the 16 bit tree */
    struct tree8 low, high; /* the trees of its leaves' bytes */
    int escape[3];
    int last[3];            /* the escape leaves: the cache */
};

static int tree_add(struct tree8 *t)
{
    if (t->count == t->cap) {
        int cap = t->cap ? t->cap * 2 : 64;

        t->node = realloc(t->node, (size_t)cap * sizeof(int));
        t->value = realloc(t->value, (size_t)cap * sizeof(int));
        if (t->node == NULL || t->value == NULL) {
            slv_fatal("Out of memory");
        }
        t->cap = cap;
    }
    t->node[t->count] = -1;
    t->value[t->count] = 0;
    return t->count++;
}

static void tree_free(struct tree8 *t)
{
    free(t->node);
    free(t->value);
    memset(t, 0, sizeof(*t));
}

static int walk(const struct tree8 *t, struct bits *b)
{
    int i = 0;

    if (t->count == 0) {
        return -1;
    }
    while (t->node[i] >= 0) {
        i = get_bit(b) ? t->node[i] : i + 1;
    }
    return i;
}

static int decode8(const struct tree8 *t, struct bits *b)
{
    int i = walk(t, b);

    return i < 0 ? 0 : t->value[i];
}

/* An 8 bit tree: 1 an inner node, then its two children; 0 a leaf, then
 * its 8 bit value. */
static int read_tree8(struct tree8 *t, struct bits *b, int depth)
{
    int i;

    if (depth > MAX_TREE_DEPTH || b->overrun) {
        return 0;
    }
    i = tree_add(t);
    if (get_bit(b)) {
        if (!read_tree8(t, b, depth + 1)) {
            return 0;
        }
        t->node[i] = t->count;
        return read_tree8(t, b, depth + 1);
    }
    t->value[i] = get_bits(b, 8);
    return 1;
}

/* The 16 bit tree: as an 8 bit one, but a leaf's value is coded with the
 * low and high trees. A leaf whose value is an escape becomes a cache
 * slot. */
static int read_tree16(struct smk_tree *s, struct bits *b, int depth)
{
    int i, v, k;

    if (depth > MAX_TREE_DEPTH || b->overrun) {
        return 0;
    }
    i = tree_add(&s->t);
    if (get_bit(b)) {
        if (!read_tree16(s, b, depth + 1)) {
            return 0;
        }
        s->t.node[i] = s->t.count;
        return read_tree16(s, b, depth + 1);
    }
    v = decode8(&s->low, b) | (decode8(&s->high, b) << 8);
    for (k = 0; k < 3; k++) {
        if (v == s->escape[k]) {
            s->last[k] = i; /* a later leaf with the same escape wins */
            v = 0;
            break;
        }
    }
    s->t.value[i] = v;
    return 1;
}

static int read_table(struct smk_tree *s, struct bits *b)
{
    int k;

    memset(s, 0, sizeof(*s));
    if (!get_bit(b)) {
        return !b->overrun; /* empty: every value 0 */
    }
    if (get_bit(b)) {
        if (!read_tree8(&s->low, b, 0)) {
            return 0;
        }
        get_bit(b);
    }
    if (get_bit(b)) {
        if (!read_tree8(&s->high, b, 0)) {
            return 0;
        }
        get_bit(b);
    }
    for (k = 0; k < 3; k++) {
        s->escape[k] = get_bits(b, 16);
        s->last[k] = -1;
    }
    if (!read_tree16(s, b, 0)) {
        return 0;
    }
    get_bit(b);
    /* An escape that no leaf uses still needs a slot. */
    for (k = 0; k < 3; k++) {
        if (s->last[k] < 0) {
            s->last[k] = tree_add(&s->t);
        }
    }
    return !b->overrun;
}

static void table_reset(struct smk_tree *s)
{
    int k;

    if (s->t.count > 0) {
        for (k = 0; k < 3; k++) {
            s->t.value[s->last[k]] = 0;
        }
    }
}

static int decode16(struct smk_tree *s, struct bits *b)
{
    int i = walk(&s->t, b), v;
    int *val = s->t.value;

    if (i < 0) {
        return 0;
    }
    v = val[i];
    if (v != val[s->last[0]]) {
        val[s->last[2]] = val[s->last[1]];
        val[s->last[1]] = val[s->last[0]];
        val[s->last[0]] = v;
    }
    return v;
}

/* ---- palette ---------------------------------------------------------- */

/* 6 bit components to 8, by repeating the top bits. */
static u8 expand6(int v)
{
    v &= 0x3F;
    return (u8)((v << 2) | (v >> 4));
}

/* A palette chunk rebuilds the palette from the previous one: skip
 * entries (keep them), copy a run of old entries, or give one. */
static int read_palette(struct smacker *smk, const u8 *p, const u8 *end)
{
    u8 old[768];
    int n = 0;

    memcpy(old, smk->palette, sizeof(old));
    while (n < 256) {
        int t;

        if (p >= end) {
            return 0;
        }
        t = *p++;
        if (t & 0x80) {
            n += (t & 0x7F) + 1; /* these entries stay */
        } else if (t & 0x40) {
            int count = (t & 0x3F) + 1, from;

            if (p >= end) {
                return 0;
            }
            from = *p++;
            if (from + count > 256 || n + count > 256) {
                return 0;
            }
            memcpy(smk->palette + 3 * n, old + 3 * from, (size_t)(3 * count));
            n += count;
        } else {
            if (end - p < 2) {
                return 0;
            }
            smk->palette[3 * n] = expand6(t);
            smk->palette[3 * n + 1] = expand6(*p++);
            smk->palette[3 * n + 2] = expand6(*p++);
            n++;
        }
    }
    return n == 256;
}

/* ---- video ------------------------------------------------------------ */

static int decode_video(struct smacker *smk, const u8 *p, const u8 *end)
{
    struct bits b;
    int bw = smk->width / 4, bh = smk->height / 4;
    int blocks = bw * bh, blk = 0, k;
    int stride = smk->width;

    bits_init(&b, p, end);
    for (k = 0; k < 4; k++) {
        table_reset(smk->tree[k]);
    }
    while (blk < blocks) {
        int type = decode16(smk->tree[TREE_TYPE], &b);
        int run = RUNS[(type >> 2) & 0x3F];
        int mode = 0;

        if (b.overrun) {
            return 0;
        }
        if ((type & 3) == BLOCK_FULL && smk->version == 4) {
            if (get_bit(&b)) {
                mode = 1;       /* 2 x 2 pixels */
            } else if (get_bit(&b)) {
                mode = 2;       /* doubled lines */
            }
        }
        for (; run > 0 && blk < blocks; run--, blk++) {
            u8 *out = smk->pixels + (size_t)(blk / bw) * 4 * stride + (size_t)(blk % bw) * 4;
            int row, v, w;

            switch (type & 3) {
            case BLOCK_MONO: {
                int colours = decode16(smk->tree[TREE_MCLR], &b);
                int map = decode16(smk->tree[TREE_MMAP], &b);
                u8 hi = (u8)(colours >> 8), lo = (u8)colours;

                for (row = 0; row < 4; row++, out += stride, map >>= 4) {
                    out[0] = map & 1 ? hi : lo;
                    out[1] = map & 2 ? hi : lo;
                    out[2] = map & 4 ? hi : lo;
                    out[3] = map & 8 ? hi : lo;
                }
                break;
            }
            case BLOCK_FULL:
                if (mode == 0) {
                    /* Each row: the right pair, then the left. */
                    for (row = 0; row < 4; row++, out += stride) {
                        v = decode16(smk->tree[TREE_FULL], &b);
                        out[2] = (u8)v;
                        out[3] = (u8)(v >> 8);
                        v = decode16(smk->tree[TREE_FULL], &b);
                        out[0] = (u8)v;
                        out[1] = (u8)(v >> 8);
                    }
                } else if (mode == 1) {
                    for (row = 0; row < 2; row++) {
                        v = decode16(smk->tree[TREE_FULL], &b);
                        for (w = 0; w < 2; w++, out += stride) {
                            out[0] = out[1] = (u8)v;
                            out[2] = out[3] = (u8)(v >> 8);
                        }
                    }
                } else {
                    for (row = 0; row < 2; row++) {
                        int right = decode16(smk->tree[TREE_FULL], &b);
                        int left = decode16(smk->tree[TREE_FULL], &b);

                        for (w = 0; w < 2; w++, out += stride) {
                            out[0] = (u8)left;
                            out[1] = (u8)(left >> 8);
                            out[2] = (u8)right;
                            out[3] = (u8)(right >> 8);
                        }
                    }
                }
                break;
            case BLOCK_VOID:
                break; /* unchanged since the last frame */
            case BLOCK_SOLID:
                for (row = 0; row < 4; row++, out += stride) {
                    memset(out, type >> 8, 4);
                }
                break;
            }
        }
    }
    return !b.overrun;
}

/* ---- the file --------------------------------------------------------- */

static int frame_count_stored(const struct smacker *smk)
{
    return smk->frame_count + (smk->flags & SMK_FLAG_RING ? 1 : 0);
}

/* ---- the Steam release's .smg ------------------------------------------
 *
 * Ours, worked out from the files against the CD's .smk of the same
 * names (frames compared pixel for pixel; `--movies` decodes every
 * one): the same frames, without sound, little endian:
 *
 *     0  u32 width, u32 height, u32 frame count, u32 flags (1: a ring
 *        frame follows the last, as in a .smk)
 *    16  each frame: two chunks, u32 size then an LZ4 block: the 768
 *        byte palette, then the width * height pixels. Frame 0 is
 *        whole; every other frame adds itself to the one before, byte
 *        by byte (modulo 256), palette and pixels alike.
 *
 * The file has no frame rate: ours plays it at SMG_FRAME_MS.
 */

#define SMG_HEADER_SIZE 16
#define SMG_FRAME_MS 41         /* ours: 24 frames a second, the CD's .smk's commonest */
#define SMG_PALETTE_SIZE 768
#define LZ4_MIN_MATCH 4
#define LZ4_MORE 15
#define LZ4_MORE_BYTE 255

/* An LZ4 block into exactly `size` bytes. */
static int lz4_unpack(const u8 *p, const u8 *end, u8 *out, size_t size)
{
    size_t at = 0;

    while (p < end) {
        int token = *p++;
        size_t literals = (size_t)(token >> 4), match, offset;

        if (literals == LZ4_MORE) {
            int b;

            do {
                if (p >= end) {
                    return 0;
                }
                b = *p++;
                literals += (size_t)b;
            } while (b == LZ4_MORE_BYTE);
        }
        if (literals > (size_t)(end - p) || literals > size - at) {
            return 0;
        }
        memcpy(out + at, p, literals);
        p += literals;
        at += literals;
        if (p >= end) {
            break;                              /* the last sequence has no match */
        }
        if (end - p < 2) {
            return 0;
        }
        offset = (size_t)p[0] | (size_t)p[1] << 8;
        p += 2;
        match = (size_t)(token & 15);
        if (match == LZ4_MORE) {
            int b;

            do {
                if (p >= end) {
                    return 0;
                }
                b = *p++;
                match += (size_t)b;
            } while (b == LZ4_MORE_BYTE);
        }
        match += LZ4_MIN_MATCH;
        if (offset == 0 || offset > at || match > size - at) {
            return 0;
        }
        while (match-- > 0) {
            out[at] = out[at - offset];
            at++;
        }
    }
    return at == size;
}

static int smg_open(struct smacker *smk)
{
    size_t pos = SMG_HEADER_SIZE;
    int i, stored;

    if (smk->size < SMG_HEADER_SIZE) {
        return 0;
    }
    smk->smg = 1;
    smk->width = (int)rd_u32(smk->data);
    smk->height = (int)rd_u32(smk->data + 4);
    smk->frame_count = (int)rd_u32(smk->data + 8);
    smk->flags = (int)rd_u32(smk->data + 12) & SMK_FLAG_RING;
    smk->frame_ms = SMG_FRAME_MS;
    if (smk->width <= 0 || smk->height <= 0 || smk->width > 4096 || smk->height > 4096
        || smk->frame_count <= 0 || smk->frame_count > 100000) {
        return 0;
    }
    stored = frame_count_stored(smk);
    for (i = 0; i < 2 * stored; i++) {
        size_t size;

        if (pos == smk->size && i == 2 * smk->frame_count) {
            smk->flags &= ~SMK_FLAG_RING;       /* a ring frame named but not there */
            break;
        }
        if (smk->size - pos < 4 || (size = rd_u32(smk->data + pos)) > smk->size - pos - 4) {
            return 0;
        }
        pos += 4 + size;
    }
    /* Ours: a .smg loops from its frame 0, whole, not on from its ring
     * frame. The ring frame is the Smacker one: frame 0 again, to within
     * a palette index in some pixels (silver2: 24224 of 307200). The
     * .smk's frame 1 overwrites it in blocks; the .smg's is frame 0's
     * exact difference, and added to the ring frame it would keep those
     * pixels off, more each loop (specks of the wrong colour). A loop is
     * as long either way: the ring frame stands in for frame 0. */
    smk->ring_counted = (smk->flags & SMK_FLAG_RING) != 0;
    smk->flags &= ~SMK_FLAG_RING;
    smk->first_frame = smk->frame_offset = SMG_HEADER_SIZE;
    smk->pixels = slv_alloc((size_t)smk->width * (size_t)smk->height);
    /* A frame's palette goes through it too: a picture smaller than the
     * palette (Bak2Gate's, 640 bytes) needs the palette's size. */
    smk->delta = slv_alloc((size_t)smk->width * (size_t)smk->height > SMG_PALETTE_SIZE
                           ? (size_t)smk->width * (size_t)smk->height : SMG_PALETTE_SIZE);
    return 1;
}

/* One chunk into `out`: whole for frame 0, else added. */
static int smg_chunk(struct smacker *smk, u8 *out, size_t size, int whole)
{
    size_t length = rd_u32(smk->data + smk->frame_offset), i;
    const u8 *p = smk->data + smk->frame_offset + 4;

    smk->frame_offset += 4 + length;
    if (!lz4_unpack(p, p + length, whole ? out : smk->delta, size)) {
        return 0;
    }
    if (!whole) {
        for (i = 0; i < size; i++) {
            out[i] = (u8)(out[i] + smk->delta[i]);
        }
    }
    return 1;
}

static int smg_next(struct smacker *smk)
{
    int f = smk->frame, whole = smk->frame_offset == smk->first_frame;

    if (!smg_chunk(smk, smk->palette, SMG_PALETTE_SIZE, whole)
        || !smg_chunk(smk, smk->pixels, (size_t)smk->width * (size_t)smk->height, whole)) {
        return 0;
    }
    smk->palette_changed = 1;
    smk->frame = f + 1;
    if (f == smk->frame_count) {
        smk->frame = 1;             /* frame 0 shown as the ring frame */
    } else if (smk->frame == smk->frame_count) {
        smk->frame_offset = smk->first_frame;
        if (!smk->ring_counted) {
            smk->frame = 0;
        }
    }
    return 1;
}

int smacker_open(struct smacker *smk, const char *name)
{
    struct bits b;
    size_t pos, tables_size;
    int i, rate, stored;

    memset(smk, 0, sizeof(*smk));
    smk->data = slv_load_file(name, &smk->size);
    if (smk->data != NULL && strlen(name) > 4 && strcasecmp(name + strlen(name) - 4, ".smg") == 0) {
        if (!smg_open(smk)) {
            slv_log("%s: not a .smg video\n", name);
            smacker_close(smk);
            return 0;
        }
        return 1;
    }
    if (smk->data == NULL) {
        size_t n = strlen(name);
        char smg[256];

        if (n < 4 || n >= sizeof(smg) || strcasecmp(name + n - 4, ".smk") != 0) {
            return 0;
        }
        memcpy(smg, name, n - 4);
        memcpy(smg + n - 4, ".smg", 5);
        smk->data = slv_load_file(smg, &smk->size);
        if (smk->data == NULL) {
            return 0;
        }
        if (!smg_open(smk)) {
            slv_log("%s: not a .smg video\n", smg);
            smacker_close(smk);
            return 0;
        }
        return 1;
    }
    if (smk->size < SMK_HEADER_SIZE || memcmp(smk->data, "SMK", 3) != 0
        || (smk->data[3] != '2' && smk->data[3] != '4')) {
        goto bad;
    }
    smk->version = smk->data[3] - '0';
    smk->width = (int)rd_u32(smk->data + 4);
    smk->height = (int)rd_u32(smk->data + 8);
    smk->frame_count = (int)rd_u32(smk->data + 12);
    rate = rd_s32(smk->data + 16);
    smk->flags = (int)rd_u32(smk->data + 20);
    tables_size = rd_u32(smk->data + 52);
    smk->frame_ms = rate > 0 ? rate : rate < 0 ? -rate / 100 : 100;
    if (smk->width <= 0 || smk->height <= 0 || smk->width > 4096 || smk->height > 4096
        || smk->width % 4 != 0 || smk->height % 4 != 0
        || smk->frame_count <= 0 || smk->frame_count > 100000) {
        goto bad;
    }
    if (smk->flags & (SMK_FLAG_INTERLACED | SMK_FLAG_DOUBLED)) {
        slv_log("%s: interlaced or doubled lines are not supported yet\n", name);
        goto bad;
    }

    stored = frame_count_stored(smk);
    pos = SMK_HEADER_SIZE;
    if ((smk->size - pos) / 5 < (size_t)stored) {
        goto bad;
    }
    smk->frame_size = smk->data + pos;
    smk->frame_type = smk->data + pos + 4 * (size_t)stored;
    pos += 5 * (size_t)stored;
    if (smk->size - pos < tables_size) {
        goto bad;
    }

    bits_init(&b, smk->data + pos, smk->data + pos + tables_size);
    for (i = 0; i < 4; i++) {
        smk->tree[i] = slv_alloc(sizeof(struct smk_tree));
        if (!read_table(smk->tree[i], &b)) {
            slv_log("%s: Huffman table %d is damaged\n", name, i);
            goto bad;
        }
    }
    pos += tables_size;
    smk->first_frame = pos;
    smk->frame_offset = pos;

    /* Every frame must fit in the file. */
    for (i = 0; i < stored; i++) {
        size_t size = rd_u32(smk->frame_size + 4 * i) & ~3u;

        if (smk->size - pos < size) {
            goto bad;
        }
        pos += size;
    }

    smk->pixels = slv_alloc((size_t)smk->width * (size_t)smk->height);
    return 1;

bad:
    slv_log("%s: not a Smacker video\n", name);
    smacker_close(smk);
    return 0;
}

static int smk_next(struct smacker *smk)
{
    int f = smk->frame;
    size_t size = rd_u32(smk->frame_size + 4 * f) & ~3u;
    const u8 *p = smk->data + smk->frame_offset, *end = p + size;
    int type = smk->frame_type[f], track;

    smk->palette_changed = 0;
    if (type & 1) {
        size_t length;

        if (p >= end || (length = (size_t)*p * 4) == 0 || length > (size_t)(end - p)
            || !read_palette(smk, p + 1, p + length)) {
            return 0;
        }
        p += length;
        smk->palette_changed = 1;
    }
    for (track = 0; track < SMK_TRACKS; track++) {
        if (type & (2 << track)) {
            u32 length;

            if (end - p < 4 || (length = rd_u32(p)) < 4 || length > (size_t)(end - p)) {
                return 0;
            }
            p += length; /* sound: not played yet */
        }
    }
    if (!decode_video(smk, p, end)) {
        return 0;
    }

    /* The next frame. After the last, the ring frame gives frame 0 again
     * and playing goes on with frame 1. */
    smk->frame_offset += size;
    smk->frame = f + 1;
    if (f == smk->frame_count) {
        smk->frame = 1;
        smk->frame_offset = smk->first_frame + (rd_u32(smk->frame_size) & ~3u);
    } else if (smk->frame == smk->frame_count && !(smk->flags & SMK_FLAG_RING)) {
        smk->frame = 0;
        smk->frame_offset = smk->first_frame;
    }
    return 1;
}

int smacker_next(struct smacker *smk)
{
    return smk->smg ? smg_next(smk) : smk_next(smk);
}

void smacker_close(struct smacker *smk)
{
    int i;

    for (i = 0; i < 4; i++) {
        if (smk->tree[i] != NULL) {
            tree_free(&smk->tree[i]->t);
            tree_free(&smk->tree[i]->low);
            tree_free(&smk->tree[i]->high);
            free(smk->tree[i]);
        }
    }
    free(smk->pixels);
    free(smk->delta);
    free(smk->data);
    memset(smk, 0, sizeof(*smk));
}
