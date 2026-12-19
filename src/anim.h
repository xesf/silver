/*
 * anim.h - the characters' animations (.ANM, silver.exe 0x0046CA18
 * anim_load) and the template skeletons they are made for
 * (chars/TEMPLATE.GBL, 0x0046D8B8 templates_load).
 *
 * An animation moves bones with tracks of keys: a track is one bone's
 * position, rotation or scale. Keys are at whole frames; between two a
 * position or a scale is a straight blend, and a rotation turns about
 * the axis the later key gives.
 *
 * Positions are a template's (TEMPLATE.GBL: 7 skeletons, the first the
 * people's 46 bones); a model whose bones are longer or shorter than
 * its template's moves by the difference (0x0046C4E0).
 */

#ifndef SLV_ANIM_H
#define SLV_ANIM_H

#include "silver.h"

enum anim_kind {
    ANIM_POSITION = 0,
    ANIM_ROTATION = 1,
    ANIM_SCALE = 2,
    ANIM_KINDS = 5                  /* the header's tables; 3 and 4 are always empty */
};

struct anim_track {
    int bone;
    int kind;
    int count;
    const u8 *keys;
};

struct anim {
    u8 *file;
    int skeleton;                   /* +0x00: its template */
    int frames;                     /* +0x04 */
    int flags;                      /* +0x08 */
    int bone_count;                 /* +0x0C */
    int track_count;
    struct anim_track *tracks;
};

/* One bone's place in a pose. */
struct anim_bone {
    int has_position, has_rotation, has_scale;
    float position[3];
    float rotation[4];              /* a quaternion, x y z w */
    float scale[3];
};

enum anim_result {
    ANIM_DAMAGED = 0,
    ANIM_OK = 1,
    ANIM_OLD = 2                    /* an older layout (1997), not read */
};

/* Loads `path` (e.g. chars/anims/STAND.ANM): an anim_result. */
int anim_load(struct anim *a, const char *path);
int anim_parse(struct anim *a, u8 *file, size_t size);
void anim_free(struct anim *a);

/* The pose at `frame` (0 .. frames - 1, between whole frames too) into
 * `bones` (bone_count of them, cleared first). */
void anim_pose(const struct anim *a, float frame, struct anim_bone *bones, int bone_count);

/* The template skeletons. */
int anim_templates_load(void);
void anim_templates_free(void);

/* Bone `bone` of template `skeleton`: 0 when there is none. */
int anim_template_offset(int skeleton, int bone, float out[3]);

/* --anims: reads every animation and TEMPLATE.GBL; prints a line. */
int anim_check(void);

#endif
