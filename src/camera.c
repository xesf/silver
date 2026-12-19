/*
 * camera.c - a scene's camera (camera.h).
 */

#include <math.h>
#include <string.h>

#include "camera.h"

#define CAM_LENS 0x00
#define CAM_EYE 0x04
#define CAM_TARGET 0x10
#define CAM_ROLL 0x1C
#define CAM_RANGE 0x20
#define CAM_FILM 0x28
#define CAM_FLOATS_END 0x2C
#define FOCAL_ROUND 0.5f            /* 0x0057DA14 */
#define DEG_TO_RAD (3.14159265f / 180.0f)

/* out = a b, 3 x 3 */
static void mul3(const float *a, const float *b, float *out)
{
    float r[9];
    int i, j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
        }
    }
    memcpy(out, r, sizeof(r));
}

/* silver.exe 0x0046BA78 camera_look_at and 0x0046B9B8 camera_roll: the
 * heading turns about y from +z towards +x, the pitch about x (up is
 * negative), the roll about the view; camera to world is
 * Ry(heading) Rx(pitch) Rz(roll), and the matrix kept is its inverse. */
static void build(struct camera *cam)
{
    float dx = cam->target[0] - cam->eye[0];
    float dy = cam->target[1] - cam->eye[1];
    float dz = cam->target[2] - cam->eye[2];
    float h = sqrtf(dx * dx + dz * dz), len = sqrtf(dx * dx + dy * dy + dz * dz);
    float heading = h > 0 ? atan2f(dx, dz) : 0.0f;
    float pitch = len > 0 ? -atan2f(dy, h) : 0.0f;
    float roll = -cam->roll * DEG_TO_RAD;
    float ch = cosf(heading), sh = sinf(heading), cp = cosf(pitch), sp = sinf(pitch);
    float cr = cosf(roll), sr = sinf(roll);
    float ry[9] = { ch, 0, sh, 0, 1, 0, -sh, 0, ch };
    float rx[9] = { 1, 0, 0, 0, cp, -sp, 0, sp, cp };
    float rz[9] = { cr, -sr, 0, sr, cr, 0, 0, 0, 1 };
    float to_world[9];
    int i, j;

    mul3(ry, rx, to_world);
    mul3(to_world, rz, to_world);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            cam->to_eye[i * 3 + j] = to_world[j * 3 + i];
        }
    }
}

/* silver.exe 0x0046BF3C camera_set, 0x0046BC94 camera_build */
int camera_read(struct camera *cam, const u8 *data, u32 size, int width, int height)
{
    int i;

    memset(cam, 0, sizeof(*cam));
    if (data == NULL || size < CAM_FLOATS_END) {
        return 0;
    }
    cam->lens = rd_f32(data + CAM_LENS);
    for (i = 0; i < 3; i++) {
        cam->eye[i] = rd_f32(data + CAM_EYE + 4 * i);
        cam->target[i] = rd_f32(data + CAM_TARGET + 4 * i);
    }
    cam->roll = rd_f32(data + CAM_ROLL);
    cam->range[0] = rd_f32(data + CAM_RANGE);
    cam->range[1] = rd_f32(data + CAM_RANGE + 4);
    cam->film = rd_f32(data + CAM_FILM);
    if (!(cam->film > 0) || !(cam->lens > 0)) {
        return 0;
    }
    build(cam);
    cam->focal = (float)width * cam->lens / cam->film + FOCAL_ROUND;
    cam->centre_x = (float)(width >> 1); /* whole pixels, as the original's sar */
    cam->centre_y = (float)(height >> 1);
    return 1;
}

void camera_look(struct camera *cam, const float eye[3], const float target[3], float focal, int width, int height)
{
    memset(cam, 0, sizeof(*cam));
    memcpy(cam->eye, eye, sizeof(cam->eye));
    memcpy(cam->target, target, sizeof(cam->target));
    build(cam);
    cam->focal = focal;
    cam->centre_x = (float)(width >> 1);
    cam->centre_y = (float)(height >> 1);
}

/* silver.exe 0x00475CA4 camera_to_eye, 0x004028EC matrix_apply */
void camera_to_eye(const struct camera *cam, const float world[3], float eye[3])
{
    float d[3];
    int i;

    for (i = 0; i < 3; i++) {
        d[i] = world[i] - cam->eye[i];
    }
    for (i = 0; i < 3; i++) {
        eye[i] = cam->to_eye[i * 3] * d[0] + cam->to_eye[i * 3 + 1] * d[1] + cam->to_eye[i * 3 + 2] * d[2];
    }
}

void camera_ray(const struct camera *cam, float x, float y, float dir[3])
{
    float e[3];
    int i;

    e[0] = (x - cam->centre_x) / cam->focal;
    e[1] = -(y - cam->centre_y) / cam->focal;
    e[2] = 1.0f;
    for (i = 0; i < 3; i++) {
        dir[i] = cam->to_eye[i] * e[0] + cam->to_eye[3 + i] * e[1] + cam->to_eye[6 + i] * e[2];
    }
}

int camera_project(const struct camera *cam, const float world[3], float *x, float *y, float *depth)
{
    float e[3];

    camera_to_eye(cam, world, e);
    *depth = e[2];
    if (e[2] <= 0) {
        return 0;
    }
    *x = cam->centre_x + cam->focal * e[0] / e[2];
    *y = cam->centre_y - cam->focal * e[1] / e[2];
    return 1;
}
