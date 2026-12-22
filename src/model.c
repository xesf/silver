/*
 * model.c - the .CHR models (silver.exe 0x0046D048 model_load,
 * 0x0046D310 model_chunks and the handlers it gives 0x0046CF28
 * chunk_walk).
 *
 * A mesh, a 0x7F02 chunk (0x0046D4E0, 0x0046D65C mesh_fixup):
 *   +0x00 u32  kind: 1, or 3 with a block after the polygons (not read)
 *   +0x04 u32  id
 *   +0x08 u32  flags (MODEL_MESH_HIDDEN)
 *   +0x0C u32  vertices
 *   +0x10 u32  normals
 *   +0x14 u32  polygons
 *   +0x6C      the vertices, x y z floats; the normals, x y z; the
 *              polygons
 * A polygon: +0 its style, +1 its number, +2 its corners (s8), +3 its
 * texture number, +4 its colour (four times the same byte), then a
 * corner in 16 bytes: the vertex, 0 (the original puts its screen
 * vertex there, 0x004774BC), a, b.
 *
 * The texture, a 0x7F04 chunk: +0x04 its width (always 256), +0x08 its
 * height, +0x10 its bytes, +0x18 where the loader takes the pixels from,
 * then the exporter's fields to +0x28, a row pointer a row (its
 * addresses), the pixels. +0x18 is 8 bytes past the first row in all
 * 388 models (counted from the chunk's header, the loader counts from
 * its data); as the game, the texels are read from there.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "datafiles.h"
#include "model.h"
#include "util.h"

#define CHUNK_HEADER 8
#define CHUNK_HOLDS 0x8000

enum {
    CHUNK_FILE = 0x8000,
    CHUNK_MODEL = 0x8001,
    CHUNK_TEXTURE_OFFSETS = 0x7F01,
    CHUNK_MESH = 0x7F02,
    CHUNK_MESHES = 0x7F03,
    CHUNK_TEXTURE = 0x7F04,
    CHUNK_SKELETON = 0x7F05,
    CHUNK_BONE_MESHES = 0x7F06
};

/* The mesh record. */
#define MESH_ID 0x04
#define MESH_FLAGS 0x08
#define MESH_VERTEX_COUNT 0x0C
#define MESH_NORMAL_COUNT 0x10
#define MESH_POLY_COUNT 0x14
#define MESH_CENTRE 0x20
#define MESH_DATA 0x6C
#define VERTEX_SIZE 12

#define POLY_HEADER 8
#define POLY_STYLE 0
#define POLY_CORNERS 2
#define POLY_TEXTURE 3
#define POLY_COLOUR 4
#define CORNER_SIZE 16
#define CORNER_VERTEX 0
#define CORNER_A 8
#define CORNER_B 12
#define POLY_CORNERS_MAX 32

/* The texture block (0x0046D550). */
#define TEXTURE_WIDTH 0x04
#define TEXTURE_HEIGHT 0x08
#define TEXTURE_BYTES 0x10
#define TEXTURE_PIXELS 0x18     /* the pixels, from the block (0x0046D550) */
#define TEXTURE_HEADER 0x28     /* then a row pointer a row, then the pixels */
#define TEXTURE_ROW 256         /* 0x00404E18: u is the low byte of the address */
#define TEXTURE_ROWS_REACHED 128 /* and v its 7 bits above */
#define TEXTURE_OFFSET_LIMIT 0x100000

/* The skeleton. */
#define SKELETON_BONES 8
#define BONE_SIZE 16
#define BONE_LIMIT 256

enum bone_meshes_kind {
    BONE_MESHES_NONE = 0,
    BONE_MESHES_ONE = 1,
    BONE_MESHES_LIST = 2
};

#define CHUNK_SLOTS 8            /* the model's chunks by tag & 7 */
#define CHUNK_SLOT(tag) ((tag) & (CHUNK_SLOTS - 1))
#define CHUNK_DEPTH_MAX 2        /* 0x8000 > 0x8001 */

struct chunks {
    const u8 *at[CHUNK_SLOTS];
    u32 size[CHUNK_SLOTS];
};

/* The chunks under 0x8001, by tag & 7. */
static int find_chunks(const u8 *data, size_t size, struct chunks *c)
{
    size_t p = 0;
    int depth = 0;

    memset(c, 0, sizeof(*c));
    while (p + CHUNK_HEADER <= size) {
        u32 tag = rd_u16(data + p), n = rd_u32(data + p + 4);

        if (n > size - p - CHUNK_HEADER) {
            return 0;
        }
        if (tag & CHUNK_HOLDS) {
            if (depth++ > CHUNK_DEPTH_MAX) {
                return 0;
            }
            p += CHUNK_HEADER;      /* into it */
            continue;
        }
        if (tag >= CHUNK_TEXTURE_OFFSETS && tag <= CHUNK_BONE_MESHES) {
            c->at[CHUNK_SLOT(tag)] = data + p + CHUNK_HEADER;
            c->size[CHUNK_SLOT(tag)] = n;
        }
        p += CHUNK_HEADER + n;
    }
    return p == size;
}

static int parse_mesh(struct model_mesh *mesh, const u8 *d, u32 size)
{
    u32 nv, nn, np, i, at, corners = 0, c;

    if (size < MESH_DATA) {
        return 0;
    }
    mesh->id = rd_u32(d + MESH_ID);
    mesh->flags = rd_u32(d + MESH_FLAGS);
    mesh->centre[0] = rd_f32(d + MESH_CENTRE);
    mesh->centre[1] = rd_f32(d + MESH_CENTRE + 4);
    mesh->centre[2] = rd_f32(d + MESH_CENTRE + 8);
    nv = rd_u32(d + MESH_VERTEX_COUNT);
    nn = rd_u32(d + MESH_NORMAL_COUNT);
    np = rd_u32(d + MESH_POLY_COUNT);
    if (nv > 0xFFFF || nn > 0xFFFF || np > 0xFFFF || MESH_DATA + (nv + nn) * VERTEX_SIZE > size) {
        return 0;
    }
    /* Count the corners first. */
    at = MESH_DATA + (nv + nn) * VERTEX_SIZE;
    for (i = 0; i < np; i++) {
        int n;

        if (at + POLY_HEADER > size) {
            return 0;
        }
        n = (s8)d[at + POLY_CORNERS];
        if (n < 3 || n > POLY_CORNERS_MAX || at + POLY_HEADER + (u32)n * CORNER_SIZE > size) {
            return 0;
        }
        corners += (u32)n;
        at += POLY_HEADER + (u32)n * CORNER_SIZE;
    }
    mesh->vertex_count = (int)nv;
    mesh->vertices = slv_alloc(nv * 3 * sizeof(float) + 1);
    for (i = 0; i < nv * 3; i++) {
        mesh->vertices[i] = rd_f32(d + MESH_DATA + 4 * i);
    }
    mesh->poly_count = (int)np;
    mesh->polys = slv_alloc(np * sizeof(struct model_poly) + 1);
    mesh->corners = slv_alloc(corners * sizeof(struct model_corner) + 1);
    at = MESH_DATA + (nv + nn) * VERTEX_SIZE;
    corners = 0;
    for (i = 0; i < np; i++) {
        struct model_poly *p = &mesh->polys[i];

        p->style = d[at + POLY_STYLE];
        p->count = (u8)(s8)d[at + POLY_CORNERS];
        p->texture = d[at + POLY_TEXTURE];
        p->colour = d[at + POLY_COLOUR];
        p->first = (u16)corners;
        for (c = 0; c < p->count; c++) {
            const u8 *e = d + at + POLY_HEADER + c * CORNER_SIZE;
            struct model_corner *k = &mesh->corners[corners++];
            u32 v = rd_u32(e + CORNER_VERTEX);

            if (v >= nv) {
                return 0;
            }
            k->vertex = (u16)v;
            k->a = rd_s32(e + CORNER_A);
            k->b = rd_s32(e + CORNER_B);
        }
        at += POLY_HEADER + (u32)p->count * CORNER_SIZE;
    }
    return 1;
}

/* silver.exe 0x0046D424 model_meshes */
static int parse_meshes(struct model *m, const u8 *d, u32 size, u32 *first_id)
{
    u32 count, p = 8;
    int i;

    if (size < 8) {
        return 0;
    }
    count = rd_u32(d);
    *first_id = rd_u32(d + 4);
    if (count > 0xFFFF) {
        return 0;
    }
    m->mesh_count = (int)count;
    m->meshes = slv_alloc(count * sizeof(struct model_mesh) + 1);
    for (i = 0; i < m->mesh_count; i++) {
        u32 n;

        if (p + CHUNK_HEADER > size || rd_u16(d + p) != CHUNK_MESH) {
            return 0;
        }
        n = rd_u32(d + p + 4);
        if (n > size - p - CHUNK_HEADER || !parse_mesh(&m->meshes[i], d + p + CHUNK_HEADER, n)) {
            return 0;
        }
        p += CHUNK_HEADER + n;
    }
    return 1;
}

/* The bones' meshes by id. */
static int parse_bone_meshes(struct model *m, const u8 *d, u32 size, u32 first_id)
{
    u32 p = 0;
    int b;

    for (b = 0; b < m->bone_count; b++) {
        u32 kind, n, i;

        if (p + 4 > size) {
            return 0;
        }
        kind = rd_u32(d + p);
        p += 4;
        if (kind == BONE_MESHES_NONE) {
            continue;
        }
        if (kind == BONE_MESHES_ONE) {
            n = 1;
        } else if (kind == BONE_MESHES_LIST && p + 4 <= size) {
            n = rd_u32(d + p);
            p += 4;
        } else {
            return 0;
        }
        if (n > (u32)m->mesh_count || p + 4 * n > size) {
            return 0;
        }
        m->bones[b].mesh_count = (int)n;
        m->bones[b].meshes = slv_alloc(n * sizeof(int));
        for (i = 0; i < n; i++) {
            u32 id = rd_u32(d + p + 4 * i);

            if (id - first_id >= (u32)m->mesh_count) {
                return 0;
            }
            m->bones[b].meshes[i] = (int)(id - first_id);
        }
        p += 4 * n;
    }
    return p == size;
}

int model_parse(struct model *m, const u8 *data, size_t size)
{
    struct chunks c;
    u32 first_id = 0, i, reach = 0;
    const u8 *d;

    memset(m, 0, sizeof(*m));
    if (!find_chunks(data, size, &c) || c.at[CHUNK_SLOT(CHUNK_MESHES)] == NULL || c.at[CHUNK_SLOT(CHUNK_SKELETON)] == NULL
        || c.at[CHUNK_SLOT(CHUNK_BONE_MESHES)] == NULL) {
        return 0;
    }
    if (!parse_meshes(m, c.at[CHUNK_SLOT(CHUNK_MESHES)], c.size[CHUNK_SLOT(CHUNK_MESHES)], &first_id)) {
        return 0;
    }

    /* The skeleton (0x0046C050). */
    d = c.at[CHUNK_SLOT(CHUNK_SKELETON)];
    if (c.size[CHUNK_SLOT(CHUNK_SKELETON)] < SKELETON_BONES) {
        return 0;
    }
    m->skeleton = (int)rd_u32(d);
    m->bone_count = (int)rd_u32(d + 4);
    if (m->bone_count == 0 && c.size[CHUNK_SLOT(CHUNK_SKELETON)] > SKELETON_BONES) {
        return MODEL_OLD;           /* chars/oldman: its count first, 14 byte bones */
    }
    if (m->bone_count <= 0 || m->bone_count > BONE_LIMIT
        || SKELETON_BONES + (u32)m->bone_count * BONE_SIZE > c.size[CHUNK_SLOT(CHUNK_SKELETON)]) {
        return 0;
    }
    m->bones = slv_alloc((size_t)m->bone_count * sizeof(struct model_bone));
    for (i = 0; i < (u32)m->bone_count; i++) {
        const u8 *b = d + SKELETON_BONES + i * BONE_SIZE;
        s32 parent = rd_s32(b);

        m->bones[i].used = parent >= 0;
        m->bones[i].parent = parent == (s32)i || parent < 0 ? -1 : parent;
        if (parent >= m->bone_count) {
            return 0;
        }
        m->bones[i].offset[0] = rd_f32(b + 4);
        m->bones[i].offset[1] = rd_f32(b + 8);
        m->bones[i].offset[2] = rd_f32(b + 12);
    }
    if (!parse_bone_meshes(m, c.at[CHUNK_SLOT(CHUNK_BONE_MESHES)], c.size[CHUNK_SLOT(CHUNK_BONE_MESHES)], first_id)) {
        return 0;
    }

    /* The texture offsets, then the texture. */
    d = c.at[CHUNK_SLOT(CHUNK_TEXTURE_OFFSETS)];
    if (d != NULL && c.size[CHUNK_SLOT(CHUNK_TEXTURE_OFFSETS)] >= 4) {
        u32 n = rd_u32(d);

        if (n > 0xFFFF || 4 + 4 * n > c.size[CHUNK_SLOT(CHUNK_TEXTURE_OFFSETS)]) {
            return 0;
        }
        m->texture_offset_count = (int)n;
        m->texture_offsets = slv_alloc(4 * n + 1);
        for (i = 0; i < n; i++) {
            m->texture_offsets[i] = rd_u32(d + 4 + 4 * i);
            if (m->texture_offsets[i] == MODEL_TEXTURE_NONE) {
                continue;
            }
            if (m->texture_offsets[i] > TEXTURE_OFFSET_LIMIT) {
                return 0;
            }
            reach = SLV_MAX(reach, m->texture_offsets[i]);
        }
    }
    d = c.at[CHUNK_SLOT(CHUNK_TEXTURE)];
    if (d != NULL && c.size[CHUNK_SLOT(CHUNK_TEXTURE)] >= TEXTURE_HEADER) {
        u32 size = c.size[CHUNK_SLOT(CHUNK_TEXTURE)], bytes = rd_u32(d + TEXTURE_BYTES);
        u32 w = rd_u32(d + TEXTURE_WIDTH), h = rd_u32(d + TEXTURE_HEIGHT);
        u32 pixels = rd_u32(d + TEXTURE_PIXELS);

        if (h > 0xFFFF || bytes != w * h || TEXTURE_HEADER + 4 * h + bytes != size
            || (h != 0 && w != TEXTURE_ROW)) {
            return 0;
        }
        m->texture_width = (int)w;
        m->texture_height = (int)h;
        /* Every texel a span can reach, zeros past the chunk. */
        m->texture_size = reach + TEXTURE_ROW * TEXTURE_ROWS_REACHED;
        m->texture = slv_alloc(m->texture_size);
        if (pixels < size) {        /* chars/LIFT: an empty texture, +0x18 past it */
            memcpy(m->texture, d + pixels, SLV_MIN(size - pixels, m->texture_size));
        }
    }
    return 1;
}

int model_load(struct model *m, const char *name)
{
    char path[128];
    size_t size;
    u8 *data;
    int ok;

    if (strchr(name, '/') != NULL) {
        snprintf(path, sizeof(path), "chars/%s.CHR", name);     /* e.g. ITEMS/SHRTSWRD */
    } else {
        snprintf(path, sizeof(path), "chars/%s/%s.CHR", name, name);
    }
    data = slv_load_file(path, &size);
    if (data == NULL) {
        memset(m, 0, sizeof(*m));
        return 0;
    }
    ok = model_parse(m, data, size) == MODEL_OK;
    free(data);
    if (!ok) {
        model_free(m);
    }
    return ok;
}

void model_free(struct model *m)
{
    int i;

    for (i = 0; i < m->mesh_count; i++) {
        free(m->meshes[i].vertices);
        free(m->meshes[i].polys);
        free(m->meshes[i].corners);
    }
    for (i = 0; i < m->bone_count; i++) {
        free(m->bones[i].meshes);
    }
    free(m->meshes);
    free(m->bones);
    free(m->texture);
    free(m->texture_offsets);
    memset(m, 0, sizeof(*m));
}

int model_check(void)
{
    struct datafiles list;
    int i, bad = 0, old = 0, meshes = 0, polys = 0;

    memset(&list, 0, sizeof(list));
    datafiles_find(&list, "chars", ".chr", 1);
    for (i = 0; i < list.count; i++) {
        struct model m;
        size_t size;
        u8 *data = slv_load_file(list.name[i], &size);
        int r, k;

        memset(&m, 0, sizeof(m));
        r = data != NULL ? model_parse(&m, data, size) : MODEL_DAMAGED;
        free(data);
        if (r != MODEL_OK) {
            printf("%s: %s\n", list.name[i], r == MODEL_OLD ? "an older layout" : "damaged");
            bad += r == MODEL_DAMAGED;
            old += r == MODEL_OLD;
            model_free(&m);
            continue;
        }
        meshes += m.mesh_count;
        for (k = 0; k < m.mesh_count; k++) {
            polys += m.meshes[k].poly_count;
        }
        printf("%s: %d bones (template %d), %d meshes, texture %d x %d\n", list.name[i], m.bone_count, m.skeleton,
               m.mesh_count, m.texture_width, m.texture_height);
        model_free(&m);
    }
    printf("%d models, %d damaged, %d old, %d meshes, %d polygons\n", list.count, bad, old, meshes, polys);
    datafiles_free(&list);
    return bad == 0;
}
