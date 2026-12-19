/*
 * camera.h - a scene's camera: chunk 5 of its .PAK (silver.exe names it
 * after the scene's ".CAM"; 0x0046BF3C camera_set from
 * 0x004B7CC8 scene_background_load).
 *
 * The chunk (112 bytes) starts with the 3D Studio camera the background
 * was rendered with, 11 floats:
 *   +0x00  the lens (mm)
 *   +0x04  the eye, x y z
 *   +0x10  the point it looks at, x y z
 *   +0x1C  the roll (degrees)
 *   +0x20  two distances (the depth range? 0 1000 in Dockside)
 *   +0x28  the film width (mm)
 * The rest of the chunk is zeros in the scenes looked at.
 *
 * The world is y up and left handed, as the models; the camera space x
 * right, y up, z away from the eye. A point lands at
 *   (centre_x + focal * x / z, centre_y - focal * y / z)
 * with the focal length width * lens / film + 0.5 and the centre the
 * picture's middle (0x0046BC94 camera_build, 0x00475CA4 camera_to_eye).
 */

#ifndef SLV_CAMERA_H
#define SLV_CAMERA_H

#include "silver.h"

#define CAMERA_CHUNK_SIZE 112

struct camera {
    float lens;
    float eye[3];
    float target[3];
    float roll;
    float range[2];
    float film;
    float to_eye[9];                /* world to camera, 3 x 3 (+0x40) */
    float focal;                    /* +0xA0, +0xA4 */
    float centre_x, centre_y;       /* +0xAC, +0xB0 */
};

/* Reads chunk 5 for a picture of width x height. 0 when too short. */
int camera_read(struct camera *cam, const u8 *data, u32 size, int width, int height);

/* A camera at `eye` looking at `target`, for a picture of width x height
 * with the given focal length (the model viewer's). */
void camera_look(struct camera *cam, const float eye[3], const float target[3], float focal, int width, int height);

/* World to the camera's space. */
void camera_to_eye(const struct camera *cam, const float world[3], float eye[3]);

/* The direction from the eye through picture point x y, in the world
 * (camera_project undone; the camera's rotation is orthonormal). */
void camera_ray(const struct camera *cam, float x, float y, float dir[3]);

/* World to the picture: 0 when behind the eye. */
int camera_project(const struct camera *cam, const float world[3], float *x, float *y, float *depth);

#endif
