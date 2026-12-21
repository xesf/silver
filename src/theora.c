/*
 * theora.c - Theora video (theora.h). Section numbers are the Theora I
 * specification's.
 */

#include <stdlib.h>
#include <string.h>

#include "theora.h"

#define PACKET_ID 0x80
#define PACKET_SETUP 0x82
#define PIXELS_420 0
#define QI_COUNT 64
#define BASE_MATRICES_MAX 384
#define HUFF_TABLES 80
#define HUFF_NODES 64           /* 32 tokens at most: 63 nodes */
#define HUFF_DEPTH_MAX 32
#define TOKENS 32
#define LONG_RUN_MAX 4129       /* a run this long keeps the bit (7.2.1) */
#define BLOCK 8
#define COEFFS 64
#define PLANES 3

/* Macroblock coding modes (7.4). */
enum {
    MODE_INTER_NOMV, MODE_INTRA, MODE_INTER_MV, MODE_INTER_MV_LAST, MODE_INTER_MV_LAST2,
    MODE_GOLDEN_NOMV, MODE_GOLDEN_MV, MODE_INTER_MV_FOUR, MODES
};
#define SCHEME_LISTED 0         /* the alphabet comes in the frame */
#define SCHEME_FIXED 7          /* 3 bits a mode */

/* Table 7.19: the mode alphabets of schemes 1 to 6. */
static const u8 MODE_ALPHABETS[6][MODES] = {
    { 3, 4, 2, 0, 1, 5, 6, 7 },
    { 3, 4, 0, 2, 1, 5, 6, 7 },
    { 3, 2, 4, 0, 1, 5, 6, 7 },
    { 3, 2, 0, 4, 1, 5, 6, 7 },
    { 0, 3, 4, 2, 1, 5, 6, 7 },
    { 0, 5, 3, 4, 2, 1, 6, 7 },
};

/* The reference frame a mode predicts from (7.8 rfi). */
enum { REF_NONE, REF_LAST, REF_GOLDEN };

/* 2.4: the blocks of a superblock and the macroblocks of a superblock,
 * in coded order (a Hilbert curve), x right and y up. */
static const u8 SB_BLOCK_X[16] = { 0, 1, 1, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 2, 2, 3 };
static const u8 SB_BLOCK_Y[16] = { 0, 0, 1, 1, 2, 3, 3, 2, 2, 3, 3, 2, 1, 1, 0, 0 };
static const u8 SB_MB_X[4] = { 0, 0, 1, 1 };
static const u8 SB_MB_Y[4] = { 0, 1, 1, 0 };

/* The zig-zag order: coefficient zzi is at raster index ZIG[zzi]. */
static const u8 ZIG[COEFFS] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

/* 7.9.3: the inverse DCT's constants, cos(n pi / 16) * 65536. */
#define C1S7 64277
#define C2S6 60547
#define C3S5 54491
#define C4S4 46341
#define C5S3 36410
#define C6S2 25080
#define C7S1 12785

struct huff {
    s8 token[HUFF_NODES];       /* -1: an inner node */
    u8 next[HUFF_NODES][2];
    int count;
};

struct mb {
    int luma[4];                /* raster order: bottom left, bottom right, top left, top right */
    int chroma[2];
};

struct theora {
    int mbw, mbh;
    int pic_w, pic_h, pic_x, pic_y;
    int fps_num, fps_den;

    /* setup (6.4) */
    u8 lf_limits[QI_COUNT];
    u16 dequant[2][PLANES][QI_COUNT][COEFFS];  /* [qti][pli][qi][raster index] */
    struct huff huff[HUFF_TABLES];

    /* the planes */
    int width[PLANES], height[PLANES];         /* pixels */
    int bw[PLANES], bh[PLANES];                /* blocks */
    int block_start[PLANES];
    int blocks;
    u8 *frame[3][PLANES];                      /* current, last, golden; bottom-up */
    int have_reference;

    /* coded order */
    int *order;                                /* every block, by superblock */
    int sbs;
    int *sb_first, *sb_count;                  /* a superblock's run of order */
    struct mb *mbs;                            /* the macroblocks in coded order */
    int mb_count;

    /* the frame being decoded, per block */
    u8 *coded, *qii, *mode;
    s8 (*mv)[2];
    s16 (*coeffs)[COEFFS];
    u8 *ncoeffs;
    int *coded_list, coded_count;
    u8 *sb_partial, *sb_full;
};

/* ---- bits, most significant first ------------------------------------- */

struct bits {
    const u8 *p;
    size_t size, at;            /* at: in bits */
};

static u32 get(struct bits *b, int count)
{
    u32 v = 0;

    while (count-- > 0) {
        u32 bit = 0;

        if (b->at < b->size * 8) {
            bit = (u32)(b->p[b->at >> 3] >> (7 - (b->at & 7))) & 1;
        }
        b->at++;
        v = v << 1 | bit;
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

/* ---- the setup header (6.4) -------------------------------------------- */

static int read_tree(struct huff *h, struct bits *b, int depth, int *leaves)
{
    int n = h->count++;

    if (n >= HUFF_NODES || depth > HUFF_DEPTH_MAX) {
        return -1;
    }
    if (get(b, 1)) {
        if (++*leaves > TOKENS) {
            return -1;
        }
        h->token[n] = (s8)get(b, 5);
        return n;
    }
    h->token[n] = -1;
    {
        int zero = read_tree(h, b, depth + 1, leaves), one;

        if (zero < 0) {
            return -1;
        }
        one = read_tree(h, b, depth + 1, leaves);
        if (one < 0) {
            return -1;
        }
        h->next[n][0] = (u8)zero;
        h->next[n][1] = (u8)one;
    }
    return n;
}

static int huff_decode(const struct huff *h, struct bits *b)
{
    int n = 0;

    while (h->token[n] < 0) {
        n = h->next[n][get(b, 1)];
    }
    return h->token[n];
}

static int read_setup(struct theora *t, struct bits *b)
{
    int ac_scale[QI_COUNT], dc_scale[QI_COUNT];
    static u8 bms[BASE_MATRICES_MAX][COEFFS];
    int nqrs[2][PLANES], qr_sizes[2][PLANES][QI_COUNT], qr_bmi[2][PLANES][QI_COUNT + 1];
    int bits, i, nbms, qti, pli, qi, ci;

    /* 6.4.1 the loop filter limits */
    bits = (int)get(b, 3);
    for (i = 0; i < QI_COUNT; i++) {
        t->lf_limits[i] = (u8)get(b, bits);
    }
    /* 6.4.2 the quantization parameters */
    bits = (int)get(b, 4) + 1;
    for (i = 0; i < QI_COUNT; i++) {
        ac_scale[i] = (int)get(b, bits);
    }
    bits = (int)get(b, 4) + 1;
    for (i = 0; i < QI_COUNT; i++) {
        dc_scale[i] = (int)get(b, bits);
    }
    nbms = (int)get(b, 9) + 1;
    if (nbms > BASE_MATRICES_MAX) {
        return 0;
    }
    for (i = 0; i < nbms; i++) {
        for (ci = 0; ci < COEFFS; ci++) {
            bms[i][ci] = (u8)get(b, 8);
        }
    }
    for (qti = 0; qti < 2; qti++) {
        for (pli = 0; pli < PLANES; pli++) {
            int newqr = 1;

            if (qti > 0 || pli > 0) {
                newqr = (int)get(b, 1);
            }
            if (!newqr) {
                int qtj, plj;

                if (qti > 0 && get(b, 1)) {
                    qtj = qti - 1;
                    plj = pli;
                } else {
                    qtj = (3 * qti + pli - 1) / 3;
                    plj = (pli + 2) % 3;
                }
                nqrs[qti][pli] = nqrs[qtj][plj];
                memcpy(qr_sizes[qti][pli], qr_sizes[qtj][plj], sizeof(qr_sizes[0][0]));
                memcpy(qr_bmi[qti][pli], qr_bmi[qtj][plj], sizeof(qr_bmi[0][0]));
            } else {
                int qri = 0;

                qi = 0;
                qr_bmi[qti][pli][0] = (int)get(b, ilog((u32)nbms - 1));
                while (qi < QI_COUNT - 1) {
                    if (qri >= QI_COUNT) {
                        return 0;
                    }
                    qr_sizes[qti][pli][qri] = (int)get(b, ilog((u32)(QI_COUNT - 2 - qi))) + 1;
                    qi += qr_sizes[qti][pli][qri];
                    qri++;
                    qr_bmi[qti][pli][qri] = (int)get(b, ilog((u32)nbms - 1));
                }
                if (qi > QI_COUNT - 1) {
                    return 0;
                }
                nqrs[qti][pli] = qri;
            }
            for (i = 0; i <= nqrs[qti][pli]; i++) {
                if (qr_bmi[qti][pli][i] >= nbms) {
                    return 0;
                }
            }
        }
    }
    /* 6.4.3 the quantization matrices */
    for (qti = 0; qti < 2; qti++) {
        for (pli = 0; pli < PLANES; pli++) {
            for (qi = 0; qi < QI_COUNT; qi++) {
                int qri = 0, start = 0;

                while (qri < nqrs[qti][pli] - 1 && qi > start + qr_sizes[qti][pli][qri]) {
                    start += qr_sizes[qti][pli][qri];
                    qri++;
                }
                for (ci = 0; ci < COEFFS; ci++) {
                    int size = qr_sizes[qti][pli][qri];
                    int bm = (2 * (start + size - qi) * bms[qr_bmi[qti][pli][qri]][ci]
                              + 2 * (qi - start) * bms[qr_bmi[qti][pli][qri + 1]][ci] + size)
                             / (2 * size);
                    int scale = ci == 0 ? dc_scale[qi] : ac_scale[qi];
                    int qmin = ci == 0 ? (qti == 0 ? 16 : 32) : (qti == 0 ? 8 : 16);
                    int q = scale * bm / 100 * 4;

                    t->dequant[qti][pli][qi][ci] = (u16)SLV_MAX(qmin, SLV_MIN(q, 4096));
                }
            }
        }
    }
    /* 6.4.4 the Huffman tables */
    for (i = 0; i < HUFF_TABLES; i++) {
        int leaves = 0;

        t->huff[i].count = 0;
        if (read_tree(&t->huff[i], b, 0, &leaves) < 0) {
            return 0;
        }
    }
    return 1;
}

/* ---- the layout ------------------------------------------------------- */

static int alloc_layout(struct theora *t)
{
    int p, i, n = 0, sb = 0;

    t->width[0] = t->mbw * 16;
    t->height[0] = t->mbh * 16;
    t->width[1] = t->width[2] = t->mbw * 8;
    t->height[1] = t->height[2] = t->mbh * 8;
    t->blocks = 0;
    t->sbs = 0;
    for (p = 0; p < PLANES; p++) {
        t->bw[p] = t->width[p] / BLOCK;
        t->bh[p] = t->height[p] / BLOCK;
        t->block_start[p] = t->blocks;
        t->blocks += t->bw[p] * t->bh[p];
        t->sbs += (t->bw[p] + 3) / 4 * ((t->bh[p] + 3) / 4);
    }
    t->order = malloc(sizeof(int) * (size_t)t->blocks);
    t->sb_first = malloc(sizeof(int) * (size_t)t->sbs);
    t->sb_count = malloc(sizeof(int) * (size_t)t->sbs);
    t->mbs = malloc(sizeof(struct mb) * (size_t)t->mbw * (size_t)t->mbh);
    t->coded = malloc((size_t)t->blocks);
    t->qii = malloc((size_t)t->blocks);
    t->mode = malloc((size_t)t->blocks);
    t->mv = malloc(sizeof(*t->mv) * (size_t)t->blocks);
    t->coeffs = malloc(sizeof(*t->coeffs) * (size_t)t->blocks);
    t->ncoeffs = malloc((size_t)t->blocks);
    t->coded_list = malloc(sizeof(int) * (size_t)t->blocks);
    t->sb_partial = malloc((size_t)t->sbs);
    t->sb_full = malloc((size_t)t->sbs);
    if (t->order == NULL || t->sb_first == NULL || t->sb_count == NULL || t->mbs == NULL
        || t->coded == NULL || t->qii == NULL || t->mode == NULL || t->mv == NULL || t->coeffs == NULL
        || t->ncoeffs == NULL || t->coded_list == NULL || t->sb_partial == NULL || t->sb_full == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        for (p = 0; p < PLANES; p++) {
            t->frame[i][p] = calloc((size_t)t->width[p] * (size_t)t->height[p], 1);
            if (t->frame[i][p] == NULL) {
                return 0;
            }
        }
    }
    for (p = 0; p < PLANES; p++) {
        int sbw = (t->bw[p] + 3) / 4, sbh = (t->bh[p] + 3) / 4, sx, sy;

        for (sy = 0; sy < sbh; sy++) {
            for (sx = 0; sx < sbw; sx++) {
                t->sb_first[sb] = n;
                for (i = 0; i < 16; i++) {
                    int bx = sx * 4 + SB_BLOCK_X[i], by = sy * 4 + SB_BLOCK_Y[i];

                    if (bx < t->bw[p] && by < t->bh[p]) {
                        t->order[n++] = t->block_start[p] + by * t->bw[p] + bx;
                    }
                }
                t->sb_count[sb] = n - t->sb_first[sb];
                sb++;
            }
        }
    }
    t->mb_count = 0;
    {
        int sbw = (t->mbw + 1) / 2, sbh = (t->mbh + 1) / 2, sx, sy;

        for (sy = 0; sy < sbh; sy++) {
            for (sx = 0; sx < sbw; sx++) {
                for (i = 0; i < 4; i++) {
                    int mx = sx * 2 + SB_MB_X[i], my = sy * 2 + SB_MB_Y[i];
                    struct mb *m;

                    if (mx >= t->mbw || my >= t->mbh) {
                        continue;
                    }
                    m = &t->mbs[t->mb_count++];
                    m->luma[0] = (2 * my) * t->bw[0] + 2 * mx;
                    m->luma[1] = m->luma[0] + 1;
                    m->luma[2] = m->luma[0] + t->bw[0];
                    m->luma[3] = m->luma[2] + 1;
                    m->chroma[0] = t->block_start[1] + my * t->bw[1] + mx;
                    m->chroma[1] = t->block_start[2] + my * t->bw[2] + mx;
                }
            }
        }
    }
    return 1;
}

struct theora *theora_open(const u8 *const header[3], const size_t header_size[3])
{
    struct theora *t;
    struct bits b;

    b.p = header[0];
    b.size = header_size[0];
    b.at = 0;
    if (header_size[0] < 42 || get(&b, 8) != PACKET_ID || memcmp(header[0] + 1, "theora", 6) != 0) {
        return NULL;
    }
    b.at = 7 * 8;
    if (get(&b, 8) != 3 || get(&b, 8) != 2) {          /* version 3.2.x */
        return NULL;
    }
    get(&b, 8);
    t = calloc(1, sizeof(*t));
    if (t == NULL) {
        return NULL;
    }
    t->mbw = (int)get(&b, 16);
    t->mbh = (int)get(&b, 16);
    t->pic_w = (int)get(&b, 24);
    t->pic_h = (int)get(&b, 24);
    t->pic_x = (int)get(&b, 8);
    t->pic_y = (int)get(&b, 8);
    t->fps_num = (int)get(&b, 32);
    t->fps_den = (int)get(&b, 32);
    get(&b, 24);                                    /* the pixel aspect */
    get(&b, 24);
    get(&b, 8);                                     /* the colour space */
    get(&b, 24);                                    /* the bit rate */
    get(&b, 6);                                     /* the quality */
    get(&b, 5);                                     /* the key frame shift */
    if (get(&b, 2) != PIXELS_420 || t->mbw <= 0 || t->mbh <= 0 || t->pic_w <= 0 || t->pic_h <= 0
        || t->pic_x + t->pic_w > t->mbw * 16 || t->pic_y + t->pic_h > t->mbh * 16) {
        free(t);
        return NULL;
    }
    b.p = header[2];
    b.size = header_size[2];
    b.at = 0;
    if (header_size[2] < 7 || get(&b, 8) != PACKET_SETUP || memcmp(header[2] + 1, "theora", 6) != 0) {
        free(t);
        return NULL;
    }
    b.at = 7 * 8;
    if (!read_setup(t, &b) || !alloc_layout(t)) {
        theora_close(t);
        return NULL;
    }
    return t;
}

void theora_info(const struct theora *t, int *width, int *height, int *fps_num, int *fps_den)
{
    *width = t->pic_w;
    *height = t->pic_h;
    *fps_num = t->fps_num;
    *fps_den = t->fps_den;
}

void theora_close(struct theora *t)
{
    int i, p;

    if (t == NULL) {
        return;
    }
    for (i = 0; i < 3; i++) {
        for (p = 0; p < PLANES; p++) {
            free(t->frame[i][p]);
        }
    }
    free(t->order);
    free(t->sb_first);
    free(t->sb_count);
    free(t->mbs);
    free(t->coded);
    free(t->qii);
    free(t->mode);
    free(t->mv);
    free(t->coeffs);
    free(t->ncoeffs);
    free(t->coded_list);
    free(t->sb_partial);
    free(t->sb_full);
    free(t);
}

/* ---- run-length bit strings (7.2) -------------------------------------- */

static int long_run_bits(struct bits *b, u8 *out, int count)
{
    int len = 0, bit;

    if (count == 0) {
        return 1;
    }
    bit = (int)get(b, 1);
    for (;;) {
        int rlen, i;

        if (!get(b, 1)) {
            rlen = 1;
        } else if (!get(b, 1)) {
            rlen = 2 + (int)get(b, 1);
        } else if (!get(b, 1)) {
            rlen = 4 + (int)get(b, 1);
        } else if (!get(b, 1)) {
            rlen = 6 + (int)get(b, 2);
        } else if (!get(b, 1)) {
            rlen = 10 + (int)get(b, 3);
        } else if (!get(b, 1)) {
            rlen = 18 + (int)get(b, 4);
        } else {
            rlen = 34 + (int)get(b, 12);
        }
        if (len + rlen > count) {
            return 0;
        }
        for (i = 0; i < rlen; i++) {
            out[len++] = (u8)bit;
        }
        if (len == count) {
            return 1;
        }
        bit = rlen == LONG_RUN_MAX ? (int)get(b, 1) : !bit;
    }
}

static int short_run_bits(struct bits *b, u8 *out, int count)
{
    int len = 0, bit;

    if (count == 0) {
        return 1;
    }
    bit = (int)get(b, 1);
    for (;;) {
        int rlen, i;

        if (!get(b, 1)) {
            rlen = 1 + (int)get(b, 1);
        } else if (!get(b, 1)) {
            rlen = 3 + (int)get(b, 1);
        } else if (!get(b, 1)) {
            rlen = 5 + (int)get(b, 1);
        } else if (!get(b, 1)) {
            rlen = 7 + (int)get(b, 2);
        } else if (!get(b, 1)) {
            rlen = 11 + (int)get(b, 2);
        } else {
            rlen = 15 + (int)get(b, 4);
        }
        if (len + rlen > count) {
            return 0;
        }
        for (i = 0; i < rlen; i++) {
            out[len++] = (u8)bit;
        }
        if (len == count) {
            return 1;
        }
        bit = !bit;
    }
}

/* ---- the frame's parts (7.3 .. 7.7) ------------------------------------ */

static int read_coded_blocks(struct theora *t, struct bits *b, int intra)
{
    static u8 *bits;
    static int bits_size;
    int sb, i, n;

    if (bits_size < t->blocks + t->sbs) {
        free(bits);
        bits_size = t->blocks + t->sbs;
        bits = malloc((size_t)bits_size);
        if (bits == NULL) {
            bits_size = 0;
            return 0;
        }
    }
    if (intra) {
        memset(t->coded, 1, (size_t)t->blocks);
        return 1;
    }
    if (!long_run_bits(b, t->sb_partial, t->sbs)) {
        return 0;
    }
    for (sb = n = 0; sb < t->sbs; sb++) {
        n += !t->sb_partial[sb];
    }
    if (!long_run_bits(b, bits, n)) {
        return 0;
    }
    for (sb = n = 0; sb < t->sbs; sb++) {
        t->sb_full[sb] = t->sb_partial[sb] ? 0 : bits[n++];
    }
    for (sb = n = 0; sb < t->sbs; sb++) {
        if (t->sb_partial[sb]) {
            n += t->sb_count[sb];
        }
    }
    if (!short_run_bits(b, bits, n)) {
        return 0;
    }
    for (sb = n = 0; sb < t->sbs; sb++) {
        for (i = 0; i < t->sb_count[sb]; i++) {
            int bi = t->order[t->sb_first[sb] + i];

            t->coded[bi] = t->sb_partial[sb] ? bits[n++] : t->sb_full[sb];
        }
    }
    return 1;
}

static int read_mv_component(struct bits *b, int fixed)
{
    int v;

    if (fixed) {
        v = (int)get(b, 5);
        return get(b, 1) ? -v : v;
    }
    switch (get(b, 3)) {
    case 0:
        return 0;
    case 1:
        return 1;
    case 2:
        return -1;
    case 3:
        return get(b, 1) ? -2 : 2;
    case 4:
        return get(b, 1) ? -3 : 3;
    case 5:
        v = (int)get(b, 3);
        return v & 1 ? -(4 + (v >> 1)) : 4 + (v >> 1);
    case 6:
        v = (int)get(b, 4);
        return v & 1 ? -(8 + (v >> 1)) : 8 + (v >> 1);
    default:
        v = (int)get(b, 5);
        return v & 1 ? -(16 + (v >> 1)) : 16 + (v >> 1);
    }
}

/* The chroma vector of a four vector macroblock: the luma vectors'
 * average, ties away from zero. */
static int average4(int sum)
{
    return (sum + 2 - (sum < 0)) >> 2;
}

static void read_modes_and_vectors(struct theora *t, struct bits *b, int intra)
{
    u8 alphabet[MODES];
    int scheme, m, i, fixed, last[2][2] = { { 0, 0 }, { 0, 0 } };

    if (intra) {
        for (m = 0; m < t->mb_count; m++) {
            const struct mb *mb = &t->mbs[m];

            for (i = 0; i < 4; i++) {
                t->mode[mb->luma[i]] = MODE_INTRA;
                t->mv[mb->luma[i]][0] = t->mv[mb->luma[i]][1] = 0;
            }
            for (i = 0; i < 2; i++) {
                t->mode[mb->chroma[i]] = MODE_INTRA;
                t->mv[mb->chroma[i]][0] = t->mv[mb->chroma[i]][1] = 0;
            }
        }
        return;
    }
    /* 7.4 the modes */
    scheme = (int)get(b, 3);
    if (scheme == SCHEME_LISTED) {
        memset(alphabet, 0, sizeof(alphabet));
        for (m = 0; m < MODES; m++) {
            alphabet[get(b, 3)] = (u8)m;
        }
    } else if (scheme != SCHEME_FIXED) {
        memcpy(alphabet, MODE_ALPHABETS[scheme - 1], MODES);
    }
    for (m = 0; m < t->mb_count; m++) {
        const struct mb *mb = &t->mbs[m];
        int mode = MODE_INTER_NOMV;

        if (t->coded[mb->luma[0]] || t->coded[mb->luma[1]] || t->coded[mb->luma[2]] || t->coded[mb->luma[3]]) {
            if (scheme == SCHEME_FIXED) {
                mode = (int)get(b, 3);
            } else {
                int index = 0;

                while (index < MODES - 1 && get(b, 1)) {
                    index++;
                }
                mode = alphabet[index];
            }
        }
        for (i = 0; i < 4; i++) {
            t->mode[mb->luma[i]] = (u8)mode;
        }
        t->mode[mb->chroma[0]] = t->mode[mb->chroma[1]] = (u8)mode;
    }
    /* 7.5 the motion vectors */
    fixed = (int)get(b, 1);
    for (m = 0; m < t->mb_count; m++) {
        const struct mb *mb = &t->mbs[m];
        int mode = t->mode[mb->luma[0]], mv[2] = { 0, 0 };

        if (mode == MODE_INTER_MV_FOUR) {
            int sum[2] = { 0, 0 }, lastcoded = -1;

            for (i = 0; i < 4; i++) {
                int bi = mb->luma[i];

                t->mv[bi][0] = t->mv[bi][1] = 0;
                if (t->coded[bi]) {
                    t->mv[bi][0] = (s8)read_mv_component(b, fixed);
                    t->mv[bi][1] = (s8)read_mv_component(b, fixed);
                    lastcoded = bi;
                }
                sum[0] += t->mv[bi][0];
                sum[1] += t->mv[bi][1];
            }
            if (lastcoded >= 0) {
                last[1][0] = last[0][0];
                last[1][1] = last[0][1];
                last[0][0] = t->mv[lastcoded][0];
                last[0][1] = t->mv[lastcoded][1];
            }
            for (i = 0; i < 2; i++) {
                t->mv[mb->chroma[i]][0] = (s8)average4(sum[0]);
                t->mv[mb->chroma[i]][1] = (s8)average4(sum[1]);
            }
            continue;
        }
        switch (mode) {
        case MODE_GOLDEN_MV:
            mv[0] = read_mv_component(b, fixed);
            mv[1] = read_mv_component(b, fixed);
            break;
        case MODE_INTER_MV:
            mv[0] = read_mv_component(b, fixed);
            mv[1] = read_mv_component(b, fixed);
            last[1][0] = last[0][0];
            last[1][1] = last[0][1];
            last[0][0] = mv[0];
            last[0][1] = mv[1];
            break;
        case MODE_INTER_MV_LAST:
            mv[0] = last[0][0];
            mv[1] = last[0][1];
            break;
        case MODE_INTER_MV_LAST2:
            mv[0] = last[1][0];
            mv[1] = last[1][1];
            last[1][0] = last[0][0];
            last[1][1] = last[0][1];
            last[0][0] = mv[0];
            last[0][1] = mv[1];
            break;
        default:
            break;
        }
        for (i = 0; i < 4; i++) {
            t->mv[mb->luma[i]][0] = (s8)mv[0];
            t->mv[mb->luma[i]][1] = (s8)mv[1];
        }
        for (i = 0; i < 2; i++) {
            t->mv[mb->chroma[i]][0] = (s8)mv[0];
            t->mv[mb->chroma[i]][1] = (s8)mv[1];
        }
    }
}

static int read_block_qis(struct theora *t, struct bits *b, int nqis)
{
    static u8 *bits;
    static int bits_size;
    int i, n;

    memset(t->qii, 0, (size_t)t->blocks);
    if (nqis == 1) {
        return 1;
    }
    if (bits_size < t->blocks) {
        free(bits);
        bits_size = t->blocks;
        bits = malloc((size_t)bits_size);
        if (bits == NULL) {
            bits_size = 0;
            return 0;
        }
    }
    if (!long_run_bits(b, bits, t->coded_count)) {
        return 0;
    }
    for (i = 0; i < t->coded_count; i++) {
        t->qii[t->coded_list[i]] = bits[i];
    }
    if (nqis == 3) {
        for (i = n = 0; i < t->coded_count; i++) {
            n += t->qii[t->coded_list[i]] == 1;
        }
        if (!long_run_bits(b, bits, n)) {
            return 0;
        }
        for (i = n = 0; i < t->coded_count; i++) {
            int bi = t->coded_list[i];

            if (t->qii[bi] == 1) {
                t->qii[bi] = (u8)(t->qii[bi] + bits[n++]);
            }
        }
    }
    return 1;
}

/* 7.7.3: the Huffman table group of a coefficient. */
static int token_group(int zzi)
{
    return zzi == 0 ? 0 : zzi <= 5 ? 1 : zzi <= 14 ? 2 : zzi <= 27 ? 3 : 4;
}

static int read_tokens(struct theora *t, struct bits *b)
{
    static u8 *tis;
    static int tis_size;
    int hti[2] = { 0, 0 }, ti, i, eobs = 0;

    if (tis_size < t->blocks) {
        free(tis);
        tis_size = t->blocks;
        tis = malloc((size_t)tis_size);
        if (tis == NULL) {
            tis_size = 0;
            return 0;
        }
    }
    for (i = 0; i < t->coded_count; i++) {
        int bi = t->coded_list[i];

        tis[bi] = 0;
        t->ncoeffs[bi] = COEFFS;
        memset(t->coeffs[bi], 0, sizeof(t->coeffs[0]));
    }
    for (ti = 0; ti < COEFFS; ti++) {
        if (ti <= 1) {
            hti[0] = (int)get(b, 4);
            hti[1] = (int)get(b, 4);
        }
        for (i = 0; i < t->coded_count; i++) {
            int bi = t->coded_list[i], token, at, sign, mag, rlen, extra;

            if (tis[bi] != ti) {
                continue;
            }
            if (eobs > 0) {
                t->ncoeffs[bi] = (u8)ti;
                tis[bi] = COEFFS;
                eobs--;
                continue;
            }
            token = huff_decode(&t->huff[token_group(ti) * 16 + hti[bi >= t->block_start[1]]], b);
            at = tis[bi];
            switch (token) {
            case 0: case 1: case 2:
                eobs = token + 1;
                break;
            case 3:
                eobs = 4 + (int)get(b, 2);
                break;
            case 4:
                eobs = 8 + (int)get(b, 3);
                break;
            case 5:
                eobs = 16 + (int)get(b, 4);
                break;
            case 6:
                eobs = (int)get(b, 12);
                if (eobs == 0) {
                    eobs = t->blocks * COEFFS;      /* to the end of the frame */
                }
                break;
            case 7:
                tis[bi] = (u8)(at + 1 + (int)get(b, 3));
                break;
            case 8:
                tis[bi] = (u8)(at + 1 + (int)get(b, 6));
                break;
            case 9: case 10: case 11: case 12:
                mag = (token - 9) / 2 + 1;
                t->coeffs[bi][at] = (s16)(token & 1 ? mag : -mag);
                tis[bi] = (u8)(at + 1);
                break;
            case 13: case 14: case 15: case 16:
                sign = (int)get(b, 1);
                mag = token - 10;
                t->coeffs[bi][at] = (s16)(sign ? -mag : mag);
                tis[bi] = (u8)(at + 1);
                break;
            case 17: case 18: case 19: case 20: case 21: case 22: {
                static const u8 bits_of[6] = { 1, 2, 3, 4, 5, 9 };
                static const u8 base[6] = { 7, 9, 13, 21, 37, 69 };

                sign = (int)get(b, 1);
                mag = base[token - 17] + (int)get(b, bits_of[token - 17]);
                t->coeffs[bi][at] = (s16)(sign ? -mag : mag);
                tis[bi] = (u8)(at + 1);
                break;
            }
            case 23: case 24: case 25: case 26: case 27:
                sign = (int)get(b, 1);
                rlen = token - 22;
                if (at + rlen < COEFFS) {
                    t->coeffs[bi][at + rlen] = (s16)(sign ? -1 : 1);
                }
                tis[bi] = (u8)(at + rlen + 1);
                break;
            case 28:
            case 29:
                sign = (int)get(b, 1);
                rlen = token == 28 ? 6 + (int)get(b, 2) : 10 + (int)get(b, 3);
                if (at + rlen < COEFFS) {
                    t->coeffs[bi][at + rlen] = (s16)(sign ? -1 : 1);
                }
                tis[bi] = (u8)(at + rlen + 1);
                break;
            case 30:
                sign = (int)get(b, 1);
                mag = 2 + (int)get(b, 1);
                if (at + 1 < COEFFS) {
                    t->coeffs[bi][at + 1] = (s16)(sign ? -mag : mag);
                }
                tis[bi] = (u8)(at + 2);
                break;
            default:
                sign = (int)get(b, 1);
                mag = 2 + (int)get(b, 1);
                extra = 2 + (int)get(b, 1);
                if (at + extra < COEFFS) {
                    t->coeffs[bi][at + extra] = (s16)(sign ? -mag : mag);
                }
                tis[bi] = (u8)(at + extra + 1);
                break;
            }
            if (token <= 6) {                       /* an end of block run starts here */
                t->ncoeffs[bi] = (u8)ti;
                tis[bi] = COEFFS;
                eobs--;
            } else if (tis[bi] > COEFFS) {
                return 0;
            }
        }
    }
    return 1;
}

/* ---- DC prediction (7.8) ----------------------------------------------- */

static int ref_of(int mode)
{
    return mode == MODE_INTRA ? REF_NONE : mode == MODE_GOLDEN_NOMV || mode == MODE_GOLDEN_MV ? REF_GOLDEN : REF_LAST;
}

static void undo_dc_prediction(struct theora *t)
{
    int p;

    for (p = 0; p < PLANES; p++) {
        int last_dc[3] = { 0, 0, 0 }, bx, by;

        for (by = 0; by < t->bh[p]; by++) {
            for (bx = 0; bx < t->bw[p]; bx++) {
                int bi = t->block_start[p] + by * t->bw[p] + bx, rfi, flags = 0, pred;
                int l = 0, dl = 0, d = 0, dr = 0;

                if (!t->coded[bi]) {
                    continue;
                }
                rfi = ref_of(t->mode[bi]);
#define AVAILABLE(n) (t->coded[n] && ref_of(t->mode[n]) == rfi)
                if (bx > 0 && AVAILABLE(bi - 1)) {
                    flags |= 1;
                    l = t->coeffs[bi - 1][0];
                }
                if (by > 0) {
                    int below = bi - t->bw[p];

                    if (bx > 0 && AVAILABLE(below - 1)) {
                        flags |= 2;
                        dl = t->coeffs[below - 1][0];
                    }
                    if (AVAILABLE(below)) {
                        flags |= 4;
                        d = t->coeffs[below][0];
                    }
                    if (bx + 1 < t->bw[p] && AVAILABLE(below + 1)) {
                        flags |= 8;
                        dr = t->coeffs[below + 1][0];
                    }
                }
#undef AVAILABLE
                switch (flags) {
                case 0:
                    pred = last_dc[rfi];
                    break;
                case 1: case 3:
                    pred = l;
                    break;
                case 2:
                    pred = dl;
                    break;
                case 4: case 6: case 12:
                    pred = d;
                    break;
                case 5:
                    pred = (l + d) / 2;
                    break;
                case 8:
                    pred = dr;
                    break;
                case 9: case 11: case 13:
                    pred = (75 * l + 53 * dr) / 128;
                    break;
                case 10:
                    pred = (dl + dr) / 2;
                    break;
                case 14:
                    pred = (3 * (dl + dr) + 10 * d) / 16;
                    break;
                default:                            /* 7, 15 */
                    pred = (29 * (l + d) - 26 * dl) / 32;
                    if (abs(pred - d) > 128) {
                        pred = d;
                    } else if (abs(pred - l) > 128) {
                        pred = l;
                    } else if (abs(pred - dl) > 128) {
                        pred = dl;
                    }
                    break;
                }
                t->coeffs[bi][0] = (s16)(t->coeffs[bi][0] + pred);
                last_dc[rfi] = t->coeffs[bi][0];
            }
        }
    }
}

/* ---- reconstruction (7.9) ---------------------------------------------- */

static void idct8(const int *x, int *y, int stride)
{
    int t[8], r;

    t[0] = (int)((long long)C4S4 * (x[0] + x[4]) >> 16);
    t[1] = (int)((long long)C4S4 * (x[0] - x[4]) >> 16);
    t[2] = (int)(((long long)C6S2 * x[2] >> 16) - ((long long)C2S6 * x[6] >> 16));
    t[3] = (int)(((long long)C2S6 * x[2] >> 16) + ((long long)C6S2 * x[6] >> 16));
    t[4] = (int)(((long long)C7S1 * x[1] >> 16) - ((long long)C1S7 * x[7] >> 16));
    t[5] = (int)(((long long)C3S5 * x[5] >> 16) - ((long long)C5S3 * x[3] >> 16));
    t[6] = (int)(((long long)C5S3 * x[5] >> 16) + ((long long)C3S5 * x[3] >> 16));
    t[7] = (int)(((long long)C1S7 * x[1] >> 16) + ((long long)C7S1 * x[7] >> 16));
    r = t[4] + t[5];
    t[5] = (int)((long long)C4S4 * (t[4] - t[5]) >> 16);
    t[4] = r;
    r = t[7] + t[6];
    t[6] = (int)((long long)C4S4 * (t[7] - t[6]) >> 16);
    t[7] = r;
    r = t[0] + t[3];
    t[3] = t[0] - t[3];
    t[0] = r;
    r = t[1] + t[2];
    t[2] = t[1] - t[2];
    t[1] = r;
    r = t[6] + t[5];
    t[5] = t[6] - t[5];
    t[6] = r;
    y[0 * stride] = (s16)(t[0] + t[7]);
    y[1 * stride] = (s16)(t[1] + t[6]);
    y[2 * stride] = (s16)(t[2] + t[5]);
    y[3 * stride] = (s16)(t[3] + t[4]);
    y[4 * stride] = (s16)(t[3] - t[4]);
    y[5 * stride] = (s16)(t[2] - t[5]);
    y[6 * stride] = (s16)(t[1] - t[6]);
    y[7 * stride] = (s16)(t[0] - t[7]);
}

/* The block's residual: dequantized, then the inverse DCT. */
static void residual(const struct theora *t, int bi, int plane, const int *qis, int *out)
{
    int dqc[COEFFS], tmp[COEFFS], i;
    int qti = t->mode[bi] == MODE_INTRA ? 0 : 1;
    const u16 *dc = t->dequant[qti][plane][qis[0]], *ac = t->dequant[qti][plane][qis[t->qii[bi]]];

    if (t->ncoeffs[bi] < 2) {
        /* Only the DC: the transform gives one value. */
        int v = ((s16)(t->coeffs[bi][0] * dc[0]) + 15) >> 5;

        for (i = 0; i < COEFFS; i++) {
            out[i] = v;
        }
        return;
    }
    memset(dqc, 0, sizeof(dqc));
    dqc[0] = (s16)(t->coeffs[bi][0] * dc[0]);
    for (i = 1; i < COEFFS; i++) {
        dqc[ZIG[i]] = (s16)(t->coeffs[bi][i] * ac[ZIG[i]]);
    }
    for (i = 0; i < BLOCK; i++) {
        idct8(dqc + i * BLOCK, tmp + i, BLOCK);      /* rows, written transposed */
    }
    for (i = 0; i < BLOCK; i++) {
        idct8(tmp + i * BLOCK, dqc + i, BLOCK);
    }
    for (i = 0; i < COEFFS; i++) {
        out[i] = (dqc[i] + 8) >> 4;
    }
}

static int clamp255(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static int ref_pixel(const u8 *plane, int w, int h, int x, int y)
{
    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    return plane[y * w + x];
}

/* The two whole pixel offsets of a vector component: truncated toward
 * zero, and one more the vector's way when it has a fraction. */
static void offsets(int mv, int unit, int *o1, int *o2)
{
    *o1 = mv / unit;
    *o2 = *o1 + (mv % unit != 0 ? (mv < 0 ? -1 : 1) : 0);
}

static void reconstruct(struct theora *t, const int *qis)
{
    int p;

    for (p = 0; p < PLANES; p++) {
        int w = t->width[p], h = t->height[p], unit = p == 0 ? 2 : 4, bx, by;
        u8 *cur = t->frame[0][p];

        for (by = 0; by < t->bh[p]; by++) {
            for (bx = 0; bx < t->bw[p]; bx++) {
                int bi = t->block_start[p] + by * t->bw[p] + bx, x0 = bx * BLOCK, y0 = by * BLOCK, x, y;
                int res[COEFFS];

                if (!t->coded[bi]) {
                    const u8 *last = t->frame[1][p];

                    for (y = 0; y < BLOCK; y++) {
                        memcpy(cur + (y0 + y) * w + x0, last + (y0 + y) * w + x0, BLOCK);
                    }
                    continue;
                }
                residual(t, bi, p, qis, res);
                if (t->mode[bi] == MODE_INTRA) {
                    for (y = 0; y < BLOCK; y++) {
                        for (x = 0; x < BLOCK; x++) {
                            cur[(y0 + y) * w + x0 + x] = (u8)clamp255(128 + res[y * BLOCK + x]);
                        }
                    }
                } else {
                    const u8 *ref = t->frame[ref_of(t->mode[bi]) == REF_GOLDEN ? 2 : 1][p];
                    int ox1, ox2, oy1, oy2;

                    offsets(t->mv[bi][0], unit, &ox1, &ox2);
                    offsets(t->mv[bi][1], unit, &oy1, &oy2);
                    for (y = 0; y < BLOCK; y++) {
                        for (x = 0; x < BLOCK; x++) {
                            int pred = ref_pixel(ref, w, h, x0 + x + ox1, y0 + y + oy1);

                            if (ox1 != ox2 || oy1 != oy2) {
                                pred = (pred + ref_pixel(ref, w, h, x0 + x + ox2, y0 + y + oy2)) >> 1;
                            }
                            cur[(y0 + y) * w + x0 + x] = (u8)clamp255(pred + res[y * BLOCK + x]);
                        }
                    }
                }
            }
        }
    }
}

/* ---- the loop filter (7.10) -------------------------------------------- */

static int lflim(int r, int l)
{
    if (r <= -2 * l || r >= 2 * l) {
        return 0;
    }
    if (r <= -l) {
        return -r - 2 * l;
    }
    if (r >= l) {
        return 2 * l - r;
    }
    return r;
}

/* Four pixels across an edge, `step` apart, the edge between the second
 * and the third. */
static void filter_edge(u8 *p, int step, int l)
{
    int r = (p[0] - 3 * p[step] + 3 * p[2 * step] - p[3 * step] + 4) >> 3, f = lflim(r, l);

    p[step] = (u8)clamp255(p[step] + f);
    p[2 * step] = (u8)clamp255(p[2 * step] - f);
}

static void loop_filter(struct theora *t, int l)
{
    int p;

    if (l == 0) {
        return;
    }
    for (p = 0; p < PLANES; p++) {
        int w = t->width[p], bx, by, i;
        u8 *f = t->frame[0][p];

        for (by = 0; by < t->bh[p]; by++) {
            for (bx = 0; bx < t->bw[p]; bx++) {
                int bi = t->block_start[p] + by * t->bw[p] + bx, x0 = bx * BLOCK, y0 = by * BLOCK;

                if (!t->coded[bi]) {
                    continue;
                }
                if (bx > 0) {
                    for (i = 0; i < BLOCK; i++) {
                        filter_edge(f + (y0 + i) * w + x0 - 2, 1, l);
                    }
                }
                if (by > 0) {
                    for (i = 0; i < BLOCK; i++) {
                        filter_edge(f + (y0 - 2) * w + x0 + i, w, l);
                    }
                }
                if (bx + 1 < t->bw[p] && !t->coded[bi + 1]) {
                    for (i = 0; i < BLOCK; i++) {
                        filter_edge(f + (y0 + i) * w + x0 + BLOCK - 2, 1, l);
                    }
                }
                if (by + 1 < t->bh[p] && !t->coded[bi + t->bw[p]]) {
                    for (i = 0; i < BLOCK; i++) {
                        filter_edge(f + (y0 + BLOCK - 2) * w + x0 + i, w, l);
                    }
                }
            }
        }
    }
}

/* ---- a frame (7.1) ----------------------------------------------------- */

int theora_frame(struct theora *t, const u8 *data, size_t size)
{
    struct bits b;
    int intra, qis[3], nqis = 1, i, p;

    if (size == 0) {
        return 1;                                   /* the last frame again */
    }
    b.p = data;
    b.size = size;
    b.at = 0;
    if (get(&b, 1) != 0) {
        return 1;                                   /* a header: nothing to show */
    }
    intra = get(&b, 1) == 0;
    qis[0] = (int)get(&b, 6);
    if (get(&b, 1)) {
        qis[1] = (int)get(&b, 6);
        nqis = 2;
        if (get(&b, 1)) {
            qis[2] = (int)get(&b, 6);
            nqis = 3;
        }
    }
    if (intra) {
        get(&b, 3);
    } else if (!t->have_reference) {
        return 0;
    }
    if (!read_coded_blocks(t, &b, intra)) {
        return 0;
    }
    t->coded_count = 0;
    for (i = 0; i < t->blocks; i++) {
        if (t->coded[t->order[i]]) {
            t->coded_list[t->coded_count++] = t->order[i];
        }
    }
    read_modes_and_vectors(t, &b, intra);
    if (!read_block_qis(t, &b, nqis) || !read_tokens(t, &b)) {
        return 0;
    }
    undo_dc_prediction(t);
    reconstruct(t, qis);
    loop_filter(t, t->lf_limits[qis[0]]);
    for (p = 0; p < PLANES; p++) {
        size_t n = (size_t)t->width[p] * (size_t)t->height[p];

        memcpy(t->frame[1][p], t->frame[0][p], n);
        if (intra) {
            memcpy(t->frame[2][p], t->frame[0][p], n);
        }
    }
    t->have_reference = 1;
    return 1;
}

/* ---- out --------------------------------------------------------------- */

void theora_rgbx(const struct theora *t, u8 *out, int pitch)
{
    int x, y;

    for (y = 0; y < t->pic_h; y++) {
        int fy = t->pic_y + t->pic_h - 1 - y;        /* frames are bottom-up */
        const u8 *py = t->frame[1][0] + fy * t->width[0] + t->pic_x;
        const u8 *pu = t->frame[1][1] + (fy / 2) * t->width[1];
        const u8 *pv = t->frame[1][2] + (fy / 2) * t->width[2];
        u8 *o = out + (size_t)y * (size_t)pitch;

        for (x = 0; x < t->pic_w; x++) {
            /* Rec. 601, studio range. */
            int c = 298 * (py[x] - 16), cx = (t->pic_x + x) / 2;
            int d = pu[cx] - 128, e = pv[cx] - 128;

            o[4 * x + 0] = (u8)clamp255((c + 409 * e + 128) >> 8);
            o[4 * x + 1] = (u8)clamp255((c - 100 * d - 208 * e + 128) >> 8);
            o[4 * x + 2] = (u8)clamp255((c + 516 * d + 128) >> 8);
            o[4 * x + 3] = 0;
        }
    }
}
