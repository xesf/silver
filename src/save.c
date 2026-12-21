/*
 * save.c - saved games (save.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "save.h"
#include "util.h"

#define SAVE_MAGIC "SLVSAVE1"           /* ours */
#define SAVE_MAGIC_SIZE 8
#define SAVE_FIRST_CAPACITY 0x10000
#define SAVE_FILE_MAX (64u << 20)       /* ours: larger is not a save */
#define SAVE_NAME_FORMAT "%s/%08d.slv"  /* the original's %8d with 0s, SAVEGAME\ (0x00529200) */
#define TAG_SIZE 4

static void grow(struct save_out *out, u32 more)
{
    if (out->failed) {
        return;
    }
    if (out->size + more > out->capacity) {
        u32 c = out->capacity != 0 ? out->capacity : SAVE_FIRST_CAPACITY;
        u8 *p;

        while (c < out->size + more) {
            c *= 2;
        }
        p = realloc(out->data, c);
        if (p == NULL) {
            out->failed = 1;
            return;
        }
        out->data = p;
        out->capacity = c;
    }
}

void save_bytes(struct save_out *out, const void *data, u32 size)
{
    grow(out, size);
    if (out->failed) {
        return;
    }
    memcpy(out->data + out->size, data, size);
    out->size += size;
}

void save_u32(struct save_out *out, u32 v)
{
    u8 b[4];

    wr_u32(b, v);
    save_bytes(out, b, 4);
}

void save_s32(struct save_out *out, s32 v)
{
    save_u32(out, (u32)v);
}

void save_f32(struct save_out *out, float v)
{
    u32 bits;

    memcpy(&bits, &v, 4);
    save_u32(out, bits);
}

void save_string(struct save_out *out, const char *s)
{
    u32 n = (u32)strlen(s);

    save_u32(out, n);
    save_bytes(out, s, n);
}

void save_out_begin(struct save_out *out)
{
    memset(out, 0, sizeof(*out));
    save_bytes(out, SAVE_MAGIC, SAVE_MAGIC_SIZE);
}

void save_out_free(struct save_out *out)
{
    free(out->data);
    memset(out, 0, sizeof(*out));
}

void save_chunk_begin(struct save_out *out, const char *tag)
{
    save_bytes(out, tag, TAG_SIZE);
    out->chunk = out->size;
    save_u32(out, 0);
}

void save_chunk_end(struct save_out *out)
{
    if (!out->failed) {
        wr_u32(out->data + out->chunk, out->size - out->chunk - 4);
    }
}

int save_chunk(struct save_in *in, const char *tag)
{
    u32 at = SAVE_MAGIC_SIZE;

    while (at + TAG_SIZE + 4 <= in->size) {
        u32 size = rd_u32(in->data + at + TAG_SIZE);

        if (size > in->size - at - TAG_SIZE - 4) {
            break;
        }
        if (memcmp(in->data + at, tag, TAG_SIZE) == 0) {
            in->at = at + TAG_SIZE + 4;
            in->chunk_end = in->at + size;
            return 1;
        }
        at += TAG_SIZE + 4 + size;
    }
    slv_log("save: no chunk %.4s\n", tag);
    in->failed = 1;
    in->at = in->chunk_end = 0;
    return 0;
}

void load_bytes(struct save_in *in, void *data, u32 size)
{
    if (in->failed || size > in->chunk_end - in->at) {
        in->failed = 1;
        memset(data, 0, size);
        return;
    }
    memcpy(data, in->data + in->at, size);
    in->at += size;
}

u32 load_u32(struct save_in *in)
{
    u8 b[4];

    load_bytes(in, b, 4);
    return rd_u32(b);
}

s32 load_s32(struct save_in *in)
{
    return (s32)load_u32(in);
}

float load_f32(struct save_in *in)
{
    u32 bits = load_u32(in);
    float v;

    memcpy(&v, &bits, 4);
    return v;
}

u32 load_count(struct save_in *in, u32 max)
{
    u32 n = load_u32(in);

    if (n > max) {
        in->failed = 1;
        return 0;
    }
    return n;
}

void load_string(struct save_in *in, char *s, u32 size)
{
    u32 n = load_u32(in), keep = n < size ? n : size - 1;

    if (in->failed || n > in->chunk_end - in->at) {
        in->failed = 1;
        s[0] = 0;
        return;
    }
    memcpy(s, in->data + in->at, keep);
    s[keep] = 0;
    in->at += n;
}

void save_path(int slot, char *path, size_t size)
{
    snprintf(path, size, SAVE_NAME_FORMAT, platform_save_dir(), slot);
}

int save_write_slot(int slot, const struct save_out *out)
{
    char path[512];
    FILE *f;
    int ok;

    if (out->failed) {
        return 0;
    }
    save_path(slot, path, sizeof(path));
    f = fopen(path, "wb");
    if (f == NULL) {
        slv_log("save: cannot write %s\n", path);
        return 0;
    }
    ok = fwrite(out->data, 1, out->size, f) == out->size;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        slv_log("save: cannot write %s\n", path);
    }
    return ok;
}

u8 *save_read_slot(int slot, u32 *size)
{
    char path[512];
    FILE *f;
    long n;
    u8 *data;

    save_path(slot, path, sizeof(path));
    f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < SAVE_MAGIC_SIZE || (unsigned long)n > SAVE_FILE_MAX
        || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = slv_alloc((size_t)n);
    if (fread(data, 1, (size_t)n, f) != (size_t)n || memcmp(data, SAVE_MAGIC, SAVE_MAGIC_SIZE) != 0) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (u32)n;
    return data;
}

int save_peek(int slot, char *description, size_t size)
{
    struct save_in in;
    u32 n = 0;
    u8 *data = save_read_slot(slot, &n);

    if (data == NULL) {
        return 0;
    }
    memset(&in, 0, sizeof(in));
    in.data = data;
    in.size = n;
    if (save_chunk(&in, SAVE_HEAD)) {
        load_u32(&in);                  /* the version */
        load_string(&in, description, (u32)size);
    }
    free(data);
    return !in.failed;
}
