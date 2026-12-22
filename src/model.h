/*
 * model.h - the 3D characters' models: chars/<NAME>/<NAME>.CHR
 * (silver.exe 0x0046D048 model_load and its chunk handlers).
 *
 * A model is a skeleton of bones, each with the meshes that move with
 * it, and a texture. Its file is a tree of chunks: a 16 bit tag (bit 15:
 * the chunk holds chunks), 16 bits, a 32 bit size, the data.
 *
 *   0x8000 > 0x8001 >
 *     0x7F01  the texture offsets: a count, then byte offsets into the
 *             texture, one a polygon's texture number
 *     0x7F03  the meshes: a count, the first mesh's id, then 0x7F02
 *             chunks, one a mesh
 *     0x7F04  the texture: 256 texels a row, 8 bits (palette indices)
 *     0x7F05  the skeleton: its template (TEMPLATE.GBL), a bone count,
 *             then a bone in 16 bytes: its parent (itself: the root, -1:
 *             unused) and its offset from the parent, x y z (y up)
 *     0x7F06  each bone's meshes: 0 none, 1 and a mesh id, 2 a count and
 *             as many ids
 *
 * The layout of a mesh is in model.c.
 */

#ifndef SLV_MODEL_H
#define SLV_MODEL_H

#include "silver.h"

/* How a polygon is filled (its first byte; silver.exe's
 * render_function_table at 0x00556320 by it). */
enum model_style {
    MODEL_STYLE_FLAT_0 = 0x00,      /* as 1 */
    MODEL_STYLE_FLAT = 0x01,        /* one colour: the polygon's */
    MODEL_STYLE_TEXTURE = 0x02,     /* the texture, u v at the corners */
    MODEL_STYLE_TEXTURE_4 = 0x04,   /* the texture through another span (0x00404F60) */
    MODEL_STYLE_GOURAUD = 0x08,     /* a colour at each corner, between them a blend */
    MODEL_STYLE_MASK = 0x0F,
    MODEL_STYLE_10 = 0x10           /* with the object's colour value (0x005600D0); not done */
};

/* A polygon's corner. */
struct model_corner {
    u16 vertex;
    s32 a, b;                       /* u v (16.16) for the texture, a the
                                     * colour for Gouraud */
};

struct model_poly {
    u8 style;
    u8 texture;                     /* the texture offset's number */
    u8 colour;                      /* the flat colour */
    u8 count;                       /* corners, 3 .. 12 */
    u16 first;                      /* its first corner in the mesh's */
};

struct model_mesh {
    u32 id;
    u32 flags;                      /* & MODEL_MESH_HIDDEN: not drawn */
    float centre[3];                /* +0x20: its depth is this point's (0x00402CEE) */
    int vertex_count;
    float *vertices;                /* x y z, in its bone's space */
    int poly_count;
    struct model_poly *polys;
    struct model_corner *corners;
};

#define MODEL_TEXTURE_NONE 0xFFFFFFFFu /* an unused texture number (chars/Orc, chars/SGRUNT) */
#define MODEL_MESH_HIDDEN 0x0F      /* 0x00403ED0 skips a mesh with these */

struct model_bone {
    int parent;                     /* -1: none (a root, or unused) */
    int used;
    float offset[3];
    int mesh_count;
    int *meshes;                    /* indexes into the model's meshes */
};

struct model {
    int skeleton;                   /* its template in TEMPLATE.GBL */
    int bone_count;
    struct model_bone *bones;
    int mesh_count;
    struct model_mesh *meshes;
    int texture_width, texture_height;
    u8 *texture;                    /* rows of 256, from the file's +0x18 */
    u32 texture_size;
    int texture_offset_count;
    u32 *texture_offsets;           /* MODEL_TEXTURE_NONE: unused */
};

enum model_result {
    MODEL_DAMAGED = 0,
    MODEL_OK = 1,
    MODEL_OLD = 2                   /* an older skeleton (fixed point bones), not read */
};

/* Loads chars/<name>/<name>.CHR. 1 when read. */
int model_load(struct model *m, const char *name);

/* Reads a model from its file's bytes: a model_result. */
int model_parse(struct model *m, const u8 *data, size_t size);

void model_free(struct model *m);

/* --models: reads every .CHR; prints a line. 0 when one is damaged. */
int model_check(void);

#endif
