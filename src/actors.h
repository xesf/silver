/*
 * actors.h - the characters drawn in their scene: each object's model
 * at its place, seen through the scene's camera.
 *
 * Each is posed by the animation the scripts gave it (charanim.h), else
 * stands in frame 0 of its own STDSTILL (ours, until the characters'
 * behaviour, ai.c, picks one), else keeps the last pose it had. The
 * items on the ground (ground.h) are drawn with them, unposed.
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

/* The box an object was last drawn in, in the frame (x1 y1 excluded):
 * 0 when it was not drawn. The original keeps it in the model at +0x8C
 * to +0x98 (0x0042BEB4 reads it). */
int actors_drawn(int index, int *x0, int *y0, int *x1, int *y1);

/* The same for an item on the ground, by its slot (ground.h). */
int actors_ground_drawn(int slot, int *x0, int *y0, int *x1, int *y1);

/* An object and what it holds drawn through a table of blend.h, until
 * another; -1 none (silver.exe 0x004E6514, 0x004E71A0). */
void actors_set_fade(int index, int table);
void actors_leave_scene(void);

/* The shadow under it: 0 whole, to 7 hardly seen. */
void actors_set_shadow(int index, int faint);

/* All of it, not what it holds, in one colour of the palette (or one
 * value of its table), until -1 (silver.exe 0x004E68A0, 0x004E6A50). */
void actors_set_flat(int index, int colour);

/* Where a bone of an object was last drawn, in the world; 0 when it has
 * not been: its own place. */
int actors_bone(int index, int bone, float at[3]);

/* Frees the models loaded for them. */
void actors_free(void);

#endif
