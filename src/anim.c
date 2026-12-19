/*
 * anim.c - the .ANM animations and TEMPLATE.GBL.
 *
 * An .ANM: the header (0x38 bytes)
 *   +0x00 u32  template (byte +2 bit 0 set by the loader when the name
 *              starts with '_')
 *   +0x04 u32  frames
 *   +0x08 u32  flags
 *   +0x0C u32  bones
 *   +0x10 u32  x 5  tracks of each kind (positions, rotations, scales,
 *                   two never used)
 *   +0x24      the loader's pointers
 * then each track's offset, from the end of the offsets. A track: u32
 * kind | bone << 8 | keys << 16, then its keys:
 *   position, scale: u32 frame, x y z                      16 bytes
 *   rotation: u32 frame, an axis x y z, u32 an angle in 1/256 degree
 *             (from the key before), the quaternion x y z w   36 bytes
 * The quaternion is the one before times the axis turned by the angle,
 * in all 14882 pairs of the animations' keys.
 *
 * TEMPLATE.GBL: u32 templates, as many u32 (the loader's pointers),
 * then a template: u32 its number, u32 bones, x y z each.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "anim.h"
#include "datafiles.h"
#include "util.h"

#define ANM_HEADER 0x38
#define ANM_SKELETON 0x00
#define ANM_FRAMES 0x04
#define ANM_FLAGS 0x08
#define ANM_BONES 0x0C
#define ANM_COUNTS 0x10

#define TRACK_HEADER 4
#define KEY_FRAME 0
#define KEY_VALUE 4
#define KEY_SIZE 16
#define ROT_AXIS 4
#define ROT_ANGLE 16
#define ROT_QUAT 20
#define ROT_KEY_SIZE 36
#define ANGLE_UNITS 256.0f          /* a degree */
#define HALF_RADIANS_A_DEGREE (3.14159265f / 360.0f) /* a quaternion takes half the angle */
#define TRACK_LIMIT 4096
#define OLD_TRACK_MARK 0x4F         /* the older layout's track headers end with it:
                                     * kind, bone, keys, 0x4F, a byte each */

#define TEMPLATE_PATH "chars/TEMPLATE.GBL"
#define TEMPLATE_LIMIT 64

static struct {
    u8 *file;
    size_t size;
    int count;
    const u8 *at[TEMPLATE_LIMIT];   /* 0x005D83F4 */
    int bones[TEMPLATE_LIMIT];
} s_templates;

int anim_parse(struct anim *a, u8 *file, size_t size)
{
    u32 counts[ANIM_KINDS], total = 0, base, i;
    int k, t = 0;

    memset(a, 0, sizeof(*a));
    a->file = file;
    if (file == NULL || size < ANM_HEADER) {
        return 0;
    }
    a->skeleton = (int)rd_u32(file + ANM_SKELETON);
    a->frames = (int)rd_u32(file + ANM_FRAMES);
    a->flags = (int)rd_u32(file + ANM_FLAGS);
    a->bone_count = (int)rd_u32(file + ANM_BONES);
    for (k = 0; k < ANIM_KINDS; k++) {
        counts[k] = rd_u32(file + ANM_COUNTS + 4 * k);
        if (counts[k] > TRACK_LIMIT) {
            return 0;
        }
        total += counts[k];
    }
    base = ANM_HEADER + 4 * total;
    if (base > size) {
        return 0;
    }
    a->tracks = slv_alloc(total * sizeof(struct anim_track) + 1);
    for (k = 0; k < ANIM_KINDS; k++) {
        for (i = 0; i < counts[k]; i++, t++) {
            u32 off = rd_u32(file + ANM_HEADER + 4 * (u32)t), head, n, key;
            struct anim_track *tr = &a->tracks[t];

            if (off > size - base || size - base - off < TRACK_HEADER) {
                return 0;
            }
            head = rd_u32(file + base + off);
            n = head >> 16;
            key = k == ANIM_ROTATION ? ROT_KEY_SIZE : KEY_SIZE;
            if (t == 0 && head >> 24 == OLD_TRACK_MARK) {
                return ANIM_OLD;
            }
            if ((int)(head & 0xFF) != k || n == 0 || n * key > size - base - off - TRACK_HEADER) {
                return ANIM_DAMAGED;
            }
            tr->kind = k;
            tr->bone = (int)((head >> 8) & 0xFF);
            tr->count = (int)n;
            tr->keys = file + base + off + TRACK_HEADER;
        }
    }
    a->track_count = t;
    return ANIM_OK;
}

int anim_load(struct anim *a, const char *path)
{
    size_t size;
    u8 *file = slv_load_file(path, &size);
    int r = anim_parse(a, file, size);

    if (r != ANIM_OK) {
        anim_free(a);
    }
    return r;
}

void anim_free(struct anim *a)
{
    free(a->file);
    free(a->tracks);
    memset(a, 0, sizeof(*a));
}

/* The keys either side of `frame`, and how far between. */
static void keys_at(const struct anim_track *tr, int size, float frame, int *k0, int *k1, float *t)
{
    int i;

    *k0 = *k1 = 0;
    *t = 0;
    for (i = 0; i < tr->count; i++) {
        float f = (float)rd_u32(tr->keys + (size_t)i * (size_t)size + KEY_FRAME);

        if (f <= frame) {
            *k0 = *k1 = i;
        } else {
            float f0 = (float)rd_u32(tr->keys + (size_t)*k0 * (size_t)size + KEY_FRAME);

            if (i > 0 && f > f0) {
                *k1 = i;
                *t = (frame - f0) / (f - f0);
            }
            break;
        }
    }
}

static void quat_mul(const float a[4], const float b[4], float out[4])
{
    float r[4];

    r[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    r[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    r[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    r[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    memcpy(out, r, sizeof(r));
}

void anim_pose(const struct anim *a, float frame, struct anim_bone *bones, int bone_count)
{
    int t, i;

    memset(bones, 0, (size_t)bone_count * sizeof(*bones));
    for (t = 0; t < a->track_count; t++) {
        const struct anim_track *tr = &a->tracks[t];
        struct anim_bone *b;
        int k0, k1;
        float f;

        if (tr->bone >= bone_count) {
            continue;
        }
        b = &bones[tr->bone];
        if (tr->kind == ANIM_ROTATION) {
            const u8 *e0, *e1;
            float q0[4], turn[4], half;

            keys_at(tr, ROT_KEY_SIZE, frame, &k0, &k1, &f);
            e0 = tr->keys + (size_t)k0 * ROT_KEY_SIZE;
            e1 = tr->keys + (size_t)k1 * ROT_KEY_SIZE;
            for (i = 0; i < 4; i++) {
                q0[i] = rd_f32(e0 + ROT_QUAT + 4 * i);
            }
            half = (float)rd_u32(e1 + ROT_ANGLE) / ANGLE_UNITS * f * HALF_RADIANS_A_DEGREE;
            for (i = 0; i < 3; i++) {
                turn[i] = rd_f32(e1 + ROT_AXIS + 4 * i) * sinf(half);
            }
            turn[3] = cosf(half);
            if (k1 == k0) {
                memcpy(b->rotation, q0, sizeof(q0));
            } else {
                quat_mul(q0, turn, b->rotation);
            }
            b->has_rotation = 1;
        } else if (tr->kind == ANIM_POSITION || tr->kind == ANIM_SCALE) {
            float *out = tr->kind == ANIM_POSITION ? b->position : b->scale;
            const u8 *e0, *e1;

            keys_at(tr, KEY_SIZE, frame, &k0, &k1, &f);
            e0 = tr->keys + (size_t)k0 * KEY_SIZE + KEY_VALUE;
            e1 = tr->keys + (size_t)k1 * KEY_SIZE + KEY_VALUE;
            for (i = 0; i < 3; i++) {
                float v0 = rd_f32(e0 + 4 * i), v1 = rd_f32(e1 + 4 * i);

                out[i] = v0 + (v1 - v0) * f;
            }
            if (tr->kind == ANIM_POSITION) {
                b->has_position = 1;
            } else {
                b->has_scale = 1;
            }
        }
    }
}

/* ---- the templates ---------------------------------------------------- */

/* silver.exe 0x0046D8B8 templates_load */
int anim_templates_load(void)
{
    u32 n, p, i;

    if (s_templates.file != NULL) {
        return 1;
    }
    s_templates.file = slv_load_file(TEMPLATE_PATH, &s_templates.size);
    if (s_templates.file == NULL || s_templates.size < 4) {
        anim_templates_free();
        return 0;
    }
    n = rd_u32(s_templates.file);
    p = 4 + 4 * n;
    if (n > TEMPLATE_LIMIT || p > s_templates.size) {
        anim_templates_free();
        return 0;
    }
    for (i = 0; i < n; i++) {
        u32 bones;

        if (p + 8 > s_templates.size) {
            anim_templates_free();
            return 0;
        }
        bones = rd_u32(s_templates.file + p + 4);
        if (bones > (u32)(s_templates.size - p - 8) / 12) {
            anim_templates_free();
            return 0;
        }
        s_templates.at[i] = s_templates.file + p + 8;
        s_templates.bones[i] = (int)bones;
        p += 8 + 12 * bones;
    }
    s_templates.count = (int)n;
    return p == s_templates.size;
}

void anim_templates_free(void)
{
    free(s_templates.file);
    memset(&s_templates, 0, sizeof(s_templates));
}

int anim_template_offset(int skeleton, int bone, float out[3])
{
    int i;

    if (skeleton < 0 || skeleton >= s_templates.count || bone < 0 || bone >= s_templates.bones[skeleton]) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        out[i] = rd_f32(s_templates.at[skeleton] + 12 * bone + 4 * i);
    }
    return 1;
}

int anim_check(void)
{
    struct datafiles list;
    int i, bad = 0, old = 0, tracks = 0, no_template = 0;

    if (!anim_templates_load()) {
        printf("%s: damaged\n", TEMPLATE_PATH);
        return 0;
    }
    memset(&list, 0, sizeof(list));
    datafiles_find(&list, "chars", ".anm", 1);
    for (i = 0; i < list.count; i++) {
        struct anim a;
        int r = anim_load(&a, list.name[i]);

        if (r != ANIM_OK) {
            printf("%s: %s\n", list.name[i], r == ANIM_OLD ? "an older layout" : "damaged");
            bad += r == ANIM_DAMAGED;
            old += r == ANIM_OLD;
            continue;
        }
        if (a.skeleton >= s_templates.count) {
            no_template++;
        }
        tracks += a.track_count;
        printf("%s: template %d, %d frames, %d bones, %d tracks\n", list.name[i], a.skeleton, a.frames, a.bone_count,
               a.track_count);
        anim_free(&a);
    }
    printf("%d animations, %d damaged, %d old, %d tracks, %d templates (%d unknown)\n", list.count, bad, old,
           tracks, s_templates.count, no_template);
    datafiles_free(&list);
    return bad == 0;
}
