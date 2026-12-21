/*
 * save.h - saved games: our own file, written and read in chunks.
 *
 * A save is taken as the original takes it (silver.exe 0x00528948): the
 * scene as left, then the heroes and the scripts' memory kept; a load
 * enters the scene again (0x005292BC). The original copies its memory
 * blocks into one file; ours writes each module's lasting state as a
 * chunk: a 4 character tag, a u32 size, the data, all little endian
 * (docs/formats.md).
 */

#ifndef SLV_SAVE_H
#define SLV_SAVE_H

#include "silver.h"

/* The first chunk: SAVE_VERSION, the description, then the game's own
 * (game.c). */
#define SAVE_HEAD "HEAD"
#define SAVE_VERSION 1

/* A save being written: a growing buffer. */
struct save_out {
    u8 *data;
    u32 size, capacity;
    u32 chunk;          /* where the open chunk's size goes */
    int failed;
};

/* A save being read. Past the end, the reads give 0 and `failed` is set. */
struct save_in {
    const u8 *data;
    u32 size, at;
    u32 chunk_end;
    int failed;
};

void save_out_begin(struct save_out *out);
void save_out_free(struct save_out *out);
void save_chunk_begin(struct save_out *out, const char *tag);
void save_chunk_end(struct save_out *out);
void save_u32(struct save_out *out, u32 v);
void save_s32(struct save_out *out, s32 v);
void save_f32(struct save_out *out, float v);
void save_bytes(struct save_out *out, const void *data, u32 size);
void save_string(struct save_out *out, const char *s);

/* Finds a chunk; 0 when there is none (the reads then fail). */
int save_chunk(struct save_in *in, const char *tag);
u32 load_u32(struct save_in *in);
s32 load_s32(struct save_in *in);
float load_f32(struct save_in *in);
void load_bytes(struct save_in *in, void *data, u32 size);
/* A string into `s` (size bytes, cut and ended). */
void load_string(struct save_in *in, char *s, u32 size);
/* A size read and checked against `max`: 0 and failed above it. */
u32 load_count(struct save_in *in, u32 max);

/* The file of a slot: <save dir>/<number, 8 digits>.slv. */
void save_path(int slot, char *path, size_t size);

/* The buffer to a slot's file; 0 when it cannot be written. */
int save_write_slot(int slot, const struct save_out *out);

/* A slot's file: the data (to free), its size; NULL when it is missing
 * or not a save of ours. */
u8 *save_read_slot(int slot, u32 *size);

/* The file's first chunk without reading the rest: the description and
 * where it was saved. 0 when the slot is empty. */
int save_peek(int slot, char *description, size_t size);

#endif /* SLV_SAVE_H */
