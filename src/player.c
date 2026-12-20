/*
 * player.c - the player's hand on the heroes (player.h).
 */

#include <math.h>

#include "control.h"
#include "door.h"
#include "input.h"
#include "movement.h"
#include "object.h"
#include "player.h"

#define PROBE 100.0f                /* world units: the floor's axes on screen */
#define STICK_MIN 0.2f              /* below this the walk action is let go */
#define DOOR_REACH 60.0f            /* ours, world units: walking this near a door uses it */

static const struct camera *s_camera;
static const struct scenemap *s_map;
static int s_origin_x, s_origin_y;
static const struct scenemap_door *s_door;

void player_set_scene(const struct camera *camera, const struct scenemap *map, int origin_x, int origin_y)
{
    s_camera = camera;
    s_map = map;
    s_origin_x = origin_x;
    s_origin_y = origin_y;
    if (map == NULL) {
        s_door = NULL;
    }
}

const struct scenemap_door *player_take_door(void)
{
    const struct scenemap_door *door = s_door;

    s_door = NULL;
    return door;
}

static void use(const struct scenemap_door *door)
{
    if (door != NULL && s_door == NULL && door_use(door)) {
        s_door = door;
    }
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

static float dist2(const float a[3], const float b[3])
{
    return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
}

void player_frame(void)
{
    struct object_view v;
    const struct scenemap_door *door;
    float dir[3], at[3];
    int index = hero(&v);

    if (index < 0 || !input_pressed(INPUT_POINTER_PRIMARY)) {
        return;
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    /* A door in the way: the original's click on a door polygon. */
    door = scenemap_door_hit(s_map, s_camera->eye, dir);
    if (door != NULL && (scenemap_hit(s_map, s_camera->eye, dir, at) < 0
                         || dist2(s_camera->eye, door->point) <= dist2(s_camera->eye, at))) {
        use(door);
        return;
    }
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
    if (dx != 0 || dz != 0) {
        float d = sqrtf(dx * dx + dz * dz);
        float ahead[3];

        ahead[0] = v.position[0] + dx / d * DOOR_REACH;
        ahead[1] = v.position[1];
        ahead[2] = v.position[2] + dz / d * DOOR_REACH;
        use(scenemap_door_crossed(s_map, v.position, ahead));
    }
    movement_steer(index, dx, dz);
}

int player_focus(float *x, float *y)
{
    struct object_view v;
    float depth;

    return hero(&v) >= 0 && camera_project(s_camera, v.position, x, y, &depth);
}

int player_walk_to(const float point[3])
{
    struct object_view v;
    int index = hero(&v);

    return index >= 0 && movement_walk_to(index, point);
}

int player_use_door(int letter)
{
    struct object_view v;
    int i;

    if (hero(&v) < 0) {
        return 0;
    }
    for (i = 0; i < s_map->door_count; i++) {
        if (s_map->door[i].letter == letter) {
            use(&s_map->door[i]);
            return s_door == &s_map->door[i];
        }
    }
    return 0;
}

void player_log_where(int tick)
{
    struct object_view v;
    int index = object_first_selected();

    if (index >= 0 && object_view(index, &v)) {
        slv_log("where: tick %d, control %d, %s at %.0f %.0f %.0f\n", tick, control_mode(), v.name,
                v.position[0], v.position[1], v.position[2]);
    } else {
        slv_log("where: tick %d, control %d, no hero\n", tick, control_mode());
    }
    for (index = 0; s_map != NULL && index < s_map->door_count; index++) {
        const struct scenemap_door *d = &s_map->door[index];

        slv_log("where: door %c at %.0f %.0f %.0f to level %d scene %d door %c, flags 0x%x\n",
                'A' + d->letter, d->x, d->y, d->z, d->to_level, d->to_scene, 'A' + d->to_door,
                door_flags(d->letter));
    }
}
