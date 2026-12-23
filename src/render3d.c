/*
 * render3d.c - posing and drawing the characters.
 *
 * The bones: each is its parent's matrix times its own: moved to its
 * place, turned by its rotation, scaled. Its place is its offset in the
 * model, or the animation's position plus how far the model's bone is
 * from the template's (0x0046C4E0 anim_bone_deltas).
 *
 * The polygons (0x00403ED0 shape_draw): a polygon facing away is not
 * drawn (0x0040480C poly_facing: the corners' turn on the screen); the
 * rest are filled after their style:
 *   0, 1  one colour, the polygon's (0x0040458C)
 *   8     Gouraud: each corner's a is a colour, blended in 8.8 fixed
 *         point from a << 8 | 0x80 (0x00408FF8, 0x00405653)
 *   2, 4  the texture: from the model's texture plus the offset of the
 *         polygon's texture number, the texel at v's low 7 bits times
 *         256 plus u's low 8 bits; a and b are u and v in 16.16
 *         (0x0040938A, 0x00404E18)
 * The 0x10 styles also take the object's colour value (0x005600D0),
 * which is not done yet: they are drawn as their low four bits.
 *
 * The polygons are sorted from far to near (ours: the original sorts
 * whole meshes; a polygon's order inside its mesh is the same).
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "blend.h"
#include "render3d.h"
#include "util.h"

#define PI_F 3.14159265f
#define NEAR_DEPTH 1.0f
#define CORNERS_MAX 32
#define SHADE_ONE 256.0f            /* a << 8 | 0x80 */
#define SHADE_HALF 128.0f
#define TEXTURE_ROW 256
#define TEXTURE_U_MASK 0xFF
#define TEXTURE_V_MASK 0x7F

enum bone_state {
    BONE_NOT_DONE,
    BONE_DOING,
    BONE_DONE
};

static void matrix_identity(float *m)
{
    memset(m, 0, sizeof(render3d_matrix));
    m[0] = m[5] = m[10] = 1.0f;
}

/* out = a b */
static void matrix_mul(const float *a, const float *b, float *out)
{
    render3d_matrix r;
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++) {
            r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
        }
        r[i * 4 + 3] += a[i * 4 + 3];
    }
    memcpy(out, r, sizeof(r));
}

static void matrix_apply(const float *m, const float *v, float *out)
{
    out[0] = m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3];
    out[1] = m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7];
    out[2] = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
}

/* A bone's own matrix: moved, turned by the quaternion, scaled.
 * silver.exe 0x004026F6 quat_to_matrix: the keys keep the exporter's
 * axes (z up, right handed), so the matrix is the usual one of
 * (-x, z, -y, w) in the game's space (y up, left handed). */
static void bone_local(const float pos[3], const float q[4], const float scale[3], float *m)
{
    float x = -q[0], y = q[2], z = -q[1], w = q[3];

    m[0] = (1 - 2 * (y * y + z * z)) * scale[0];
    m[1] = (2 * (x * y - z * w)) * scale[1];
    m[2] = (2 * (x * z + y * w)) * scale[2];
    m[3] = pos[0];
    m[4] = (2 * (x * y + z * w)) * scale[0];
    m[5] = (1 - 2 * (x * x + z * z)) * scale[1];
    m[6] = (2 * (y * z - x * w)) * scale[2];
    m[7] = pos[1];
    m[8] = (2 * (x * z - y * w)) * scale[0];
    m[9] = (2 * (y * z + x * w)) * scale[1];
    m[10] = (1 - 2 * (x * x + y * y)) * scale[2];
    m[11] = pos[2];
}

static void pose_bone(const struct model *m, const struct anim_bone *ab, int b, render3d_matrix *bones, u8 *state)
{
    const struct model_bone *bone = &m->bones[b];
    static const float no_turn[4] = { 0, 0, 0, 1 };
    static const float no_scale[3] = { 1, 1, 1 };
    float pos[3], tmpl[3];
    render3d_matrix local;
    int i;

    if (state[b] != BONE_NOT_DONE) {
        if (state[b] == BONE_DOING) {
            matrix_identity(bones[b]); /* a loop of parents: none in the data */
        }
        return;
    }
    state[b] = BONE_DOING;
    memcpy(pos, bone->offset, sizeof(pos));
    if (ab != NULL && ab[b].has_position) {
        int known = anim_template_offset(m->skeleton, b, tmpl);

        for (i = 0; i < 3; i++) {
            pos[i] = ab[b].position[i] + (known ? bone->offset[i] - tmpl[i] : 0.0f);
        }
    }
    bone_local(pos, ab != NULL && ab[b].has_rotation ? ab[b].rotation : no_turn,
               ab != NULL && ab[b].has_scale ? ab[b].scale : no_scale, local);
    if (bone->parent >= 0) {
        pose_bone(m, ab, bone->parent, bones, state);
        matrix_mul(bones[bone->parent], local, bones[b]);
    } else {
        memcpy(bones[b], local, sizeof(local));
    }
    state[b] = BONE_DONE;
}

void render3d_pose(const struct model *m, const struct anim *anim, float frame, render3d_matrix *bones)
{
    render3d_pose_held(m, anim, frame, bones, 0);
}

void render3d_pose_held(const struct model *m, const struct anim *anim, float frame, render3d_matrix *bones,
                        int hold_root)
{
    struct anim_bone *ab = NULL;
    u8 *state = slv_alloc((size_t)m->bone_count + 1);
    int b;

    if (anim != NULL) {
        ab = slv_alloc((size_t)m->bone_count * sizeof(*ab));
        anim_pose(anim, frame, ab, m->bone_count);
        if (hold_root && m->bone_count > 0) {
            ab[0].position[0] = 0;
            ab[0].position[2] = 0;
        }
    }
    for (b = 0; b < m->bone_count; b++) {
        pose_bone(m, ab, b, bones, state);
    }
    free(ab);
    free(state);
}

/* ---- the fills ------------------------------------------------------- */

struct corner {
    float x, y;                     /* on the frame */
    float shade;                    /* Gouraud: 8.8 */
    float u, v;                     /* texture: 16.16 */
};

#define STYLE_HAZE (-1)                 /* ours, of fill.style: the fills table's 0x0A, 0x1A */

struct fill {
    struct render3d_target *t;
    int style;
    u8 colour;
    const u8 *texture;
};

/* A pixel, through the target's table when it has one: its values are
 * the colours below 128. Ours: one above is left out. */
static void put(const struct render3d_target *t, u8 *at, u8 colour)
{
    if (t->blend == NULL) {
        *at = colour;
    } else if (colour < BLEND_VALUES) {
        *at = t->blend[colour * 256 + *at];
    }
}

static void span(const struct fill *f, int y, float x0, float x1, const struct corner *l, const struct corner *r)
{
    u8 *row = f->t->pixels + (size_t)y * (size_t)f->t->pitch;
    int xs = (int)ceilf(x0), xe = (int)ceilf(x1), x;
    float w = x1 - x0, ds = 0, du = 0, dv = 0, s, u, v;

    if (w > 0) {
        ds = (r->shade - l->shade) / w;
        du = (r->u - l->u) / w;
        dv = (r->v - l->v) / w;
    }
    xs = SLV_MAX(xs, f->t->clip_x0);
    xe = SLV_MIN(xe, f->t->clip_x1);
    s = l->shade + ((float)xs - x0) * ds;
    u = l->u + ((float)xs - x0) * du;
    v = l->v + ((float)xs - x0) * dv;
    for (x = xs; x < xe; x++, s += ds, u += du, v += dv) {
        switch (f->style) {
        case MODEL_STYLE_GOURAUD:
            put(f->t, &row[x], (u8)((int)s >> 8));
            break;
        case MODEL_STYLE_TEXTURE:
        case MODEL_STYLE_TEXTURE_4: {
            u32 tu = (u32)(s32)u >> 16, tv = (u32)(s32)v >> 16;

            put(f->t, &row[x], f->texture[(tv & TEXTURE_V_MASK) * TEXTURE_ROW + (tu & TEXTURE_U_MASK)]);
            break;
        }
        case STYLE_HAZE: {              /* 0x00405314 */
            int hx = SLV_MIN(x + (int)u, f->t->clip_x1 - 1), hy = SLV_MIN(y + (int)v, f->t->clip_y1 - 1);

            row[x] = f->t->pixels[(size_t)hy * (size_t)f->t->pitch + (size_t)hx];
            break;
        }
        default:
            put(f->t, &row[x], f->colour);
            break;
        }
    }
}

/* A convex polygon, a scanline at a time. */
static void fill_poly(const struct fill *f, const struct corner *c, int n)
{
    float top = c[0].y, bottom = c[0].y;
    int i, y, y0, y1;

    for (i = 1; i < n; i++) {
        top = SLV_MIN(top, c[i].y);
        bottom = SLV_MAX(bottom, c[i].y);
    }
    y0 = SLV_MAX((int)ceilf(top), f->t->clip_y0);
    y1 = SLV_MIN((int)ceilf(bottom), f->t->clip_y1);
    for (y = y0; y < y1; y++) {
        struct corner l = { 0 }, r = { 0 };
        float fy = (float)y;
        int found = 0;

        for (i = 0; i < n; i++) {
            const struct corner *a = &c[i], *b = &c[(i + 1) % n];
            struct corner e;
            float t;

            if (a->y == b->y || fy < SLV_MIN(a->y, b->y) || fy >= SLV_MAX(a->y, b->y)) {
                continue;
            }
            t = (fy - a->y) / (b->y - a->y);
            e.x = a->x + (b->x - a->x) * t;
            e.shade = a->shade + (b->shade - a->shade) * t;
            e.u = a->u + (b->u - a->u) * t;
            e.v = a->v + (b->v - a->v) * t;
            if (!found) {
                l = r = e;
                found = 1;
            } else if (e.x < l.x) {
                l = e;
            } else if (e.x > r.x) {
                r = e;
            }
        }
        if (found && r.x > l.x) {
            struct render3d_target *t = f->t;
            int xs = SLV_MAX((int)ceilf(l.x), t->clip_x0), xe = SLV_MIN((int)ceilf(r.x), t->clip_x1);

            span(f, y, l.x, r.x, &l, &r);
            if (xe > xs) {
                t->drawn_x0 = SLV_MIN(t->drawn_x0, xs);
                t->drawn_x1 = SLV_MAX(t->drawn_x1, xe);
                t->drawn_y0 = SLV_MIN(t->drawn_y0, y);
                t->drawn_y1 = SLV_MAX(t->drawn_y1, y + 1);
            }
        }
    }
}

/* ---- drawing a model ------------------------------------------------- */

struct item {
    float depth;
    int part, mesh, poly;
};

static int compare_items(const void *a, const void *b)
{
    const struct item *x = a, *y = b;

    return x->depth < y->depth ? 1 : x->depth > y->depth ? -1 : 0;
}

void render3d_place(render3d_matrix place, const float pos[3], float heading)
{
    float c = cosf(heading * PI_F / 180), s = sinf(heading * PI_F / 180);

    matrix_identity(place);
    place[0] = c;
    place[2] = s;
    place[8] = -s;
    place[10] = c;
    place[3] = pos[0];
    place[7] = pos[1];
    place[11] = pos[2];
}

void render3d_draw(const struct model *m, const render3d_matrix *bones, const float *place, const struct camera *cam,
                   struct render3d_target *target)
{
    struct render3d_part part;

    part.model = m;
    part.bones = bones;
    part.place = place;
    part.flat = 0;
    render3d_draw_parts(&part, 1, cam, target);
}

/* silver.exe 0x00449EF4 (a character: 5 masks) and 0x0044A03C (an item: 1):
 * the depths, nearest first: a unit before the nearest mesh, then on by
 * equal shares of the way to the farthest. A mesh's depth is its
 * centre's. How many. */
#define MASK_BEFORE 1.0f                /* 0x0057C40C */
static int mask_depths(const struct render3d_part *part, float *const *eye, const struct camera *cam, int count,
                       float *out)
{
    const struct model *m = part->model;
    float lo = 0, hi = 0;
    int b, k, any = 0;

    for (b = 0; b < m->bone_count; b++) {
        for (k = 0; k < m->bones[b].mesh_count; k++) {
            int mi = m->bones[b].meshes[k];
            float w[3], p[3], e[3];

            if (eye[mi] == NULL) {
                continue;
            }
            matrix_apply(part->bones[b], m->meshes[mi].centre, w);
            if (part->place != NULL) {
                matrix_apply(part->place, w, p);
            } else {
                memcpy(p, w, sizeof(p));
            }
            camera_to_eye(cam, p, e);
            lo = !any || e[2] < lo ? e[2] : lo;
            hi = !any || e[2] > hi ? e[2] : hi;
            any = 1;
        }
    }
    if (!any) {
        return 0;
    }
    count = count > RENDER3D_MASKS_MAX ? RENDER3D_MASKS_MAX : count;
    for (k = 0; k < count; k++) {
        out[k] = lo - MASK_BEFORE + (hi - lo) / (float)count * (float)k;
    }
    return count;
}

static void cover_drawn(const struct render3d_target *target, float depth)
{
    if (target->drawn_x0 < target->drawn_x1) {
        target->cover(target, depth);
    }
}

void render3d_draw_parts(const struct render3d_part *parts, int part_count, const struct camera *cam,
                         struct render3d_target *target)
{
    float ***eyes = slv_alloc((size_t)part_count * sizeof(float **) + 1);
    struct item *items;
    int count = 0, total = 0, b, k, i, n, q, masks;
    float mask[RENDER3D_MASKS_MAX];

    target->drawn_x0 = target->drawn_y0 = 0x7FFFFFFF;
    target->drawn_x1 = target->drawn_y1 = -0x7FFFFFFF;

    /* Every mesh's vertices in the camera's space. */
    for (q = 0; q < part_count; q++) {
        const struct model *m = parts[q].model;
        float **eye = eyes[q] = slv_alloc((size_t)m->mesh_count * sizeof(float *) + 1);

        for (b = 0; b < m->bone_count; b++) {
            for (k = 0; k < m->bones[b].mesh_count; k++) {
                int mi = m->bones[b].meshes[k];
                const struct model_mesh *mesh = &m->meshes[mi];

                if (eye[mi] != NULL || (mesh->flags & MODEL_MESH_HIDDEN)) {
                    continue;
                }
                eye[mi] = slv_alloc((size_t)mesh->vertex_count * 3 * sizeof(float) + 1);
                for (i = 0; i < mesh->vertex_count; i++) {
                    float w[3], p[3];

                    matrix_apply(parts[q].bones[b], &mesh->vertices[i * 3], w);
                    if (parts[q].place != NULL) {
                        matrix_apply(parts[q].place, w, p);
                    } else {
                        memcpy(p, w, sizeof(p));
                    }
                    camera_to_eye(cam, p, &eye[mi][i * 3]);
                }
                total += mesh->poly_count;
            }
        }
    }

    /* The polygons in front of the eye, far first, all the parts' together:
     * a held weapon goes behind its holder when it is further. */
    items = slv_alloc((size_t)total * sizeof(*items) + 1);
    for (q = 0; q < part_count; q++) {
        const struct model *m = parts[q].model;

        for (k = 0; k < m->mesh_count; k++) {
            const struct model_mesh *mesh = &m->meshes[k];

            if (eyes[q][k] == NULL) {
                continue;
            }
            for (i = 0; i < mesh->poly_count; i++) {
                const struct model_poly *p = &mesh->polys[i];
                float depth = 0;
                int ok = 1;

                for (n = 0; n < p->count; n++) {
                    float d = eyes[q][k][mesh->corners[p->first + n].vertex * 3 + 2];

                    ok &= d > NEAR_DEPTH;
                    depth += d;
                }
                if (ok && count < total) {
                    items[count].depth = depth / (float)p->count;
                    items[count].part = q;
                    items[count].mesh = k;
                    items[count].poly = i;
                    count++;
                }
            }
        }
    }
    qsort(items, (size_t)count, sizeof(*items), compare_items);
    masks = target->cover != NULL ? mask_depths(&parts[0], eyes[0], cam, target->masks, mask) : 0;

    for (i = 0; i < count; i++) {
        const struct model *m = parts[items[i].part].model;
        const struct model_mesh *mesh = &m->meshes[items[i].mesh];
        const struct model_poly *p = &mesh->polys[items[i].poly];
        const float *e = eyes[items[i].part][items[i].mesh];
        struct corner c[CORNERS_MAX];
        struct fill f;
        float turn;

        /* The masks farther than it; the nearest is for the end. */
        for (; masks > 1 && mask[masks - 1] > items[i].depth; masks--) {
            cover_drawn(target, mask[masks - 1]);
        }
        for (n = 0; n < p->count && n < CORNERS_MAX; n++) {
            const struct model_corner *mc = &mesh->corners[p->first + n];
            const float *v = &e[mc->vertex * 3];

            c[n].x = (float)target->origin_x + cam->centre_x + cam->focal * v[0] / v[2];
            c[n].y = (float)target->origin_y + cam->centre_y - cam->focal * v[1] / v[2];
            c[n].shade = (float)mc->a * SHADE_ONE + SHADE_HALF;
            c[n].u = (float)mc->a;
            c[n].v = (float)mc->b;
        }
        /* 0x0040480C: drawn when the corners turn this way on the frame. */
        turn = (c[2].x - c[1].x) * (c[1].y - c[0].y) - (c[1].x - c[0].x) * (c[2].y - c[1].y);
        if (turn < 0) {
            continue;
        }
        f.t = target;
        f.colour = p->colour;
        f.style = p->style & MODEL_STYLE_MASK;
        f.texture = NULL;
        if (f.style == MODEL_STYLE_TEXTURE || f.style == MODEL_STYLE_TEXTURE_4) {
            if (m->texture == NULL || p->texture >= m->texture_offset_count
                || m->texture_offsets[p->texture] == MODEL_TEXTURE_NONE) {
                f.style = MODEL_STYLE_FLAT;
            } else {
                f.texture = m->texture + m->texture_offsets[p->texture];
            }
        }
        if (parts[items[i].part].flat != 0) {    /* 0x00403F4B: the entry's own colour */
            f.style = MODEL_STYLE_FLAT;
            f.colour = (u8)(parts[items[i].part].flat - 1);
        }
        if (target->haze_high > 0) {
            f.style = STYLE_HAZE;
            for (k = 0; k < n; k++) {   /* 0x00404B06: the two change places */
                c[k].u = k % 2 == 0 ? target->haze_low : target->haze_high;
                c[k].v = k % 2 == 0 ? target->haze_high : target->haze_low;
            }
        }
        fill_poly(&f, c, n);
    }
    for (; masks > 0; masks--) {
        cover_drawn(target, mask[masks - 1]);
    }

    for (q = 0; q < part_count; q++) {
        for (k = 0; k < parts[q].model->mesh_count; k++) {
            free(eyes[q][k]);
        }
        free(eyes[q]);
    }
    free(eyes);
    free(items);
}

void render3d_bounds(const struct model *m, const render3d_matrix *bones, float lo[3], float hi[3])
{
    int b, k, i, j, any = 0;

    for (b = 0; b < m->bone_count; b++) {
        for (k = 0; k < m->bones[b].mesh_count; k++) {
            const struct model_mesh *mesh = &m->meshes[m->bones[b].meshes[k]];

            if (mesh->flags & MODEL_MESH_HIDDEN) {
                continue;
            }
            for (i = 0; i < mesh->vertex_count; i++) {
                float w[3];

                matrix_apply(bones[b], &mesh->vertices[i * 3], w);
                for (j = 0; j < 3; j++) {
                    lo[j] = any ? SLV_MIN(lo[j], w[j]) : w[j];
                    hi[j] = any ? SLV_MAX(hi[j], w[j]) : w[j];
                }
                any = 1;
            }
        }
    }
    if (!any) {
        memset(lo, 0, 3 * sizeof(float));
        memset(hi, 0, 3 * sizeof(float));
    }
}
