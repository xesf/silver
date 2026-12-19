/*
 * player.c - the player's hand on the heroes (player.h).
 */

#include <math.h>

#include "control.h"
#include "input.h"
#include "movement.h"
#include "object.h"
#include "player.h"

#define PROBE 100.0f                /* world units: the floor's axes on screen */
#define STICK_MIN 0.2f              /* below this the walk action is let go */

static const struct camera *s_camera;
static const struct scenemap *s_map;
static int s_origin_x, s_origin_y;

void player_set_scene(const struct camera *camera, const struct scenemap *map, int origin_x, int origin_y)
{
    s_camera = camera;
    s_map = map;
    s_origin_x = origin_x;
    s_origin_y = origin_y;
}

static int hero(struct object_view *v)
{
    int index = object_first_selected();

    if (s_camera == NULL || s_map == NULL || control_mode() != CONTROL_USER || index < 0
        || !object_view(index, v)) {
        return -1;
    }
    return index;
}

void player_frame(void)
{
    struct object_view v;
    float dir[3], at[3];
    int index = hero(&v);

    if (index < 0 || !input_pressed(INPUT_POINTER_PRIMARY)) {
        return;
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    if (scenemap_hit(s_map, s_camera->eye, dir, at) >= 0) {
        movement_walk_to(index, at);
    }
}

/* The floor direction that looks like screen direction sx sy at p: the
 * floor's x and z axes as seen there, solved for. */
static int floor_direction(const float p[3], float sx, float sy, float *dx, float *dz)
{
    float q[3], x0, y0, ax, ay, bx, by, depth, det;

    if (!camera_project(s_camera, p, &x0, &y0, &depth)) {
        return 0;
    }
    q[0] = p[0] + PROBE;
    q[1] = p[1];
    q[2] = p[2];
    if (!camera_project(s_camera, q, &ax, &ay, &depth)) {
        return 0;
    }
    q[0] = p[0];
    q[2] = p[2] + PROBE;
    if (!camera_project(s_camera, q, &bx, &by, &depth)) {
        return 0;
    }
    ax -= x0;
    ay -= y0;
    bx -= x0;
    by -= y0;
    det = ax * by - ay * bx;
    if (det > -1e-6f && det < 1e-6f) {
        return 0;
    }
    *dx = (sx * by - sy * bx) / det;
    *dz = (ax * sy - ay * sx) / det;
    return 1;
}

void player_tick(void)
{
    struct object_view v;
    float dx = 0, dz = 0;
    int index = hero(&v);

    if (index < 0) {
        return;
    }
    if (sqrtf(g_input.move_x * g_input.move_x + g_input.move_y * g_input.move_y) >= STICK_MIN) {
        if (!floor_direction(v.position, g_input.move_x, g_input.move_y, &dx, &dz)) {
            dx = dz = 0;
        }
    }
    movement_steer(index, dx, dz);
}

int player_focus(float *x, float *y)
{
    struct object_view v;
    float depth;

    return hero(&v) >= 0 && camera_project(s_camera, v.position, x, y, &depth);
}
