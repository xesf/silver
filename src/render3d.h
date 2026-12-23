/*
 * render3d.h - drawing the characters: their bones posed by an
 * animation, their polygons filled into an 8 bit frame (silver.exe
 * 0x00403ED0 shape_draw and the fills in render_function_table at
 * 0x00556320).
 */

#ifndef SLV_RENDER3D_H
#define SLV_RENDER3D_H

#include "anim.h"
#include "camera.h"
#include "model.h"

/* A 3 x 4 matrix, row by row: x' = m[0] x + m[1] y + m[2] z + m[3]. */
typedef float render3d_matrix[12];

#define RENDER3D_MASKS_MAX 5            /* a character's (0x00449EF4) */

/* An 8 bit frame to draw into, and the part of it to fill. */
struct render3d_target {
    u8 *pixels;
    int pitch;
    int clip_x0, clip_y0, clip_x1, clip_y1; /* x1 y1 excluded */
    int origin_x, origin_y;         /* where the camera's picture (0, 0) is */
    int drawn_x0, drawn_y0, drawn_x1, drawn_y1; /* set by render3d_draw: the box it drew in */

    /* What of the scene hides the model (silver.exe 0x00449EF4): while it
     * is drawn, far parts first, `cover` is called at `masks` depths from
     * the first model's farthest mesh to just before its nearest, to put
     * back over the box drawn so far what is nearer than that. So a step
     * nearer than the feet does not hide the head, nearer still. NULL:
     * nothing does. */
    void (*cover)(const struct render3d_target *target, float depth);
    int masks;

    const u8 *blend;                /* a table (blend.h) the colours go through, or NULL */

    /* Not 0: the polygons show the frame behind them, this many pixels
     * off at their corners in turn (0x00404B33). */
    float haze_low, haze_high;
};

/* The bones' places for `anim` at `frame` (NULL: the model's own pose),
 * one matrix a bone, in the model's space. */
void render3d_pose(const struct model *m, const struct anim *anim, float frame, render3d_matrix *bones);

/* The same, the root bone held over its place on the floor: a walk's
 * forward motion is the character's own (movement.h). */
void render3d_pose_held(const struct model *m, const struct anim *anim, float frame, render3d_matrix *bones,
                        int hold_root);

/* Draws the model with its bones at `bones`, the model put in the world
 * by `place` (NULL: as it is), seen by `cam`. */
void render3d_draw(const struct model *m, const render3d_matrix *bones, const float *place, const struct camera *cam,
                   struct render3d_target *target);

/* Several models drawn as one: their polygons sorted together, so that
 * a held item and its holder hide each other as they stand. */
struct render3d_part {
    const struct model *model;
    const render3d_matrix *bones;
    const float *place;
    int flat;                       /* all of one colour: 1 + it; 0 as it is */
};
void render3d_draw_parts(const struct render3d_part *parts, int part_count, const struct camera *cam,
                         struct render3d_target *target);

/* A placement: at x y z, turned `heading` degrees about y from +z
 * towards +x. */
void render3d_place(render3d_matrix place, const float pos[3], float heading);

/* The box around the drawn meshes, in the model's space. */
void render3d_bounds(const struct model *m, const render3d_matrix *bones, float lo[3], float hi[3]);

#endif
