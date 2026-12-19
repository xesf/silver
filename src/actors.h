/*
 * actors.h - the characters drawn in their scene: each object's model
 * at its place, seen through the scene's camera.
 *
 * Each is posed by the animation the scripts gave it (charanim.h), else
 * stands in frame 0 of its own STDSTILL (ours, until the characters'
 * behaviour, ai.c, picks one).
 */

#ifndef SLV_ACTORS_H
#define SLV_ACTORS_H

#include "camera.h"
#include "render3d.h"
#include "scenedepth.h"

/* The scene the characters are drawn into. */
struct actors_scene {
    const struct camera *camera;
    const struct scenedepth *depth; /* NULL: nothing in front of them */
    const u8 *picture;
    int picture_width, picture_height;
};

/* Draws every object, far first, each covered by what of the picture
 * is in front of it. */
void actors_draw(const struct actors_scene *scene, struct render3d_target *target);

/* Frees the models loaded for them. */
void actors_free(void);

#endif
