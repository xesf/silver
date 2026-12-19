/*
 * rnc.c - Rob Northen's ProPack compression, method 1.
 *
 * Header (big endian):
 *   0  "RNC" 0x01
 *   4  u32 unpacked size
 *   8  u32 packed size (after the header)
 *  12  u16 CRC of the unpacked data
 *  14  u16 CRC of the packed data
 *  16  u8  leeway (for unpacking in place; unused here)
 *  17  u8  number of blocks
 *
 * The bit stream is read 16 bits at a time, little endian, low bit first.
 * The reader keeps 32 bits: `lo` holds the next bits, `hi` the following
 * word; `count` is how many bits of `hi` are left. A literal run is copied
 * from the bytes at `pos`, where `hi`'s word was read from, and the bit
 * buffer is then refilled behind it.
 *
 * Checked: all 308 scene backgrounds of the CD and Steam releases unpack to
 * the size and CRC their headers give (NOTES.md).
 */

#include <string.h>

#include "rnc.h"

struct huff {
    int count;
    u16 mask[16];
    u16 code[16];
    u8 length[16];
    u8 symbol[16];
};

struct reader {
    const u8 *data;
    size_t size;
    size_t pos; /* the word `hi` came from */
    u16 lo;
    u16 hi;
    int count;  /* bits left in `hi` */
    int error;
};

static u16 crc_table[256];

static void crc_init(void)
{
    int i, j;

    if (crc_table[1] != 0) {
        return;
    }
    for (i = 0; i < 256; i++) {
        u16 c = (u16)i;

        for (j = 0; j < 8; j++) {
            c = (c & 1) ? (u16)((c >> 1) ^ 0xA001) : (u16)(c >> 1);
        }
        crc_table[i] = c;
    }
}

static u16 crc16(const u8 *p, size_t n)
{
    u16 crc = 0;

    crc_init();
    while (n-- > 0) {
        crc = (u16)(crc_table[(crc ^ *p++) & 0xFF] ^ (crc >> 8));
    }
    return crc;
}

static u16 be16(const u8 *p)
{
    return (u16)((p[0] << 8) | p[1]);
}

static u32 be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

/* A word of the stream; past the end it reads zeros, as the original's
 * over-read of its input buffer did. */
static u16 word_at(const struct reader *r, size_t pos)
{
    u16 v = 0;

    if (pos < r->size) {
        v = r->data[pos];
    }
    if (pos + 1 < r->size) {
        v |= (u16)(r->data[pos + 1] << 8);
    }
    return v;
}

static u16 read_bits(struct reader *r, int n)
{
    u16 value = (u16)(r->lo & ((1u << n) - 1));
    int count = r->count - n;
    u16 hi = r->hi;
    u16 lo = r->lo;

    if (count < 0) {
        int have = r->count;

        if (have > 0) {
            lo = (u16)((lo >> have) | (u16)(hi << (16 - have)));
        }
        r->pos += 2;
        hi = word_at(r, r->pos);
        n -= have;
        count = 16 - n;
    }
    if (n > 0) {
        r->lo = (u16)((lo >> n) | (u16)(hi << (16 - n)));
        r->hi = (u16)(hi >> n);
    } else {
        r->lo = lo;
        r->hi = hi;
    }
    r->count = count;
    return value;
}

static void read_table(struct reader *r, struct huff *t)
{
    u8 lengths[16];
    int count = read_bits(r, 5);
    int i, length;
    u32 code = 0;

    t->count = 0;
    if (count > 16) {
        r->error = 1;
        return;
    }
    for (i = 0; i < count; i++) {
        lengths[i] = (u8)read_bits(r, 4);
    }
    /* Canonical codes, shortest first, stored bit reversed because the
     * stream is read low bit first. */
    for (length = 1; length <= 16; length++) {
        for (i = 0; i < count; i++) {
            u16 b, rev = 0;
            int j;

            if (lengths[i] != length) {
                continue;
            }
            b = (u16)(code >> (16 - length));
            for (j = 0; j < length; j++) {
                rev |= (u16)(((b >> j) & 1) << (length - j - 1));
            }
            t->mask[t->count] = (u16)((1u << length) - 1);
            t->code[t->count] = rev;
            t->length[t->count] = (u8)length;
            t->symbol[t->count] = (u8)i;
            t->count++;
            code += 1u << (16 - length);
        }
    }
}

/* A value: a Huffman symbol `s`; 0 and 1 stand for themselves, a larger
 * one is followed by s - 1 bits under a leading 1. */
static u32 read_value(struct reader *r, const struct huff *t)
{
    int i;

    for (i = 0; i < t->count; i++) {
        if ((r->lo & t->mask[i]) == t->code[i]) {
            u32 s = t->symbol[i];

            read_bits(r, t->length[i]);
            if (s >= 2) {
                s--;
                s = read_bits(r, (int)s) | (1u << s);
            }
            return s;
        }
    }
    r->error = 1;
    return 0;
}

int rnc_is_packed(const u8 *data, size_t size)
{
    return size >= RNC_HEADER_SIZE && memcmp(data, "RNC\001", 4) == 0;
}

u32 rnc_unpacked_size(const u8 *data, size_t size)
{
    return rnc_is_packed(data, size) ? be32(data + 4) : 0;
}

int rnc_unpack(const u8 *data, size_t size, u8 *out)
{
    struct reader r;
    struct huff raw, dist, len;
    u32 out_size, packed;
    u8 *dst, *end;
    int blocks;

    if (!rnc_is_packed(data, size)) {
        return 0;
    }
    out_size = be32(data + 4);
    packed = be32(data + 8);
    blocks = data[17];
    if ((size_t)packed + RNC_HEADER_SIZE > size
        || crc16(data + RNC_HEADER_SIZE, packed) != be16(data + 14)) {
        return 0;
    }

    memset(&r, 0, sizeof(r));
    r.data = data;
    r.size = RNC_HEADER_SIZE + (size_t)packed;
    r.pos = RNC_HEADER_SIZE;
    r.lo = word_at(&r, r.pos);
    dst = out;
    end = out + out_size;

    read_bits(&r, 2); /* lock and key flags: unused */
    while (blocks-- > 0 && !r.error) {
        u32 commands;

        read_table(&r, &raw);
        read_table(&r, &dist);
        read_table(&r, &len);
        commands = read_bits(&r, 16);
        while (!r.error) {
            u32 n = read_value(&r, &raw);

            if (n > 0) {
                u16 a, b;

                if (n > (u32)(end - dst) || r.pos + n > r.size) {
                    return 0;
                }
                memcpy(dst, data + r.pos, n);
                dst += n;
                r.pos += n;
                /* Refill behind the literals: keep the bits of `lo` that
                 * were still unread, then two fresh words. */
                a = word_at(&r, r.pos);
                b = word_at(&r, r.pos + 2);
                r.lo = (u16)((r.lo & ((1u << r.count) - 1)) | (u16)(a << r.count));
                r.hi = (u16)((r.count ? a >> (16 - r.count) : 0) | (u16)(b << r.count));
            }
            if (--commands == 0) {
                break;
            }
            {
                u32 offset = read_value(&r, &dist) + 1;
                u32 count = read_value(&r, &len) + 2;

                if (offset > (u32)(dst - out) || count > (u32)(end - dst)) {
                    return 0;
                }
                while (count-- > 0) {
                    *dst = dst[-(ptrdiff_t)offset];
                    dst++;
                }
            }
        }
    }
    return !r.error && dst == end && crc16(out, out_size) == be16(data + 12);
}
