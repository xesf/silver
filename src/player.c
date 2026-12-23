/*
 * player.c - the player's hand on the heroes (player.h).
 */

#include <math.h>
#include <string.h>
#include <strings.h>

#include "actors.h"
#include "charfx.h"
#include "clock.h"
#include "combat.h"
#include "control.h"
#include "dialog.h"
#include "door.h"
#include "ground.h"
#include "input.h"
#include "level.h"
#include "movement.h"
#include "object.h"
#include "pie.h"
#include "piemenu.h"
#include "player.h"
#include "screen.h"
#include "script.h"
#include "treasure.h"
#include "use.h"

#define PROBE 100.0f                /* world units: the floor's axes on screen */
#define STICK_MIN 0.2f              /* below this the walk action is let go */
#define DOOR_REACH 60.0f            /* ours, world units: walking this near a door uses it */
#define FLICK 0.8f                  /* ours: in the stance, a stick past this is a move */
#define FLICK_BACK 0.3f             /* ours: and back within this ends it */
#define FOCUS_REACH 500.0f          /* ours: the use action reaches things this near */
static int s_pick = -1;             /* ours: the thing R1 / L1 chose, while it is in reach */
static int s_target = -1;           /* ours: the foe L1 chose in the stance, while it is in reach */
#define DEGREES_RADIAN (3.14159265f / 180.0f)

static const struct camera *s_camera;
static const struct scenemap *s_map;
static float s_walk_point[3];      /* 0x0068D628: where the player last sent the hero */
#define NATIVE_WALK_POINT_Y 116     /* 0x004B6A94 */
#define NATIVE_WALK_POINT_RESET 220 /* 0x004B6A14 */
#define WALK_POINT_RESET 0.5f       /* 0x005822D8 */
#define NATIVE_GOING_OUT 57         /* 0x0053AF14 (door.c) */
#define DOOR_WALK_TICKS 1           /* ours: the walk out lasts a tick, for engine function 57 */
static int s_origin_x, s_origin_y;
static const struct scenemap_door *s_door;
static int s_door_wait;                 /* ticks before the party leaves by s_door */
static int s_door_hero;                 /* the hero who walks out */

static void go_out(const struct scenemap_door *door, int hero)
{
    s_door = door;
    s_door_wait = DOOR_WALK_TICKS;
    s_door_hero = hero;
}

void player_set_scene(const struct camera *camera, const struct scenemap *map, int origin_x, int origin_y)
{
    s_camera = camera;
    if (map != s_map) {
        s_pick = -1;
    }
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

    if (s_door_wait > 0) {
        s_door_wait--;
        return NULL;
    }
    s_door = NULL;
    return door;
}

static void use_door(const struct scenemap_door *door)
{
    if (door != NULL && s_door == NULL && door_use(door)) {
        go_out(door, object_first_selected());
    }
}

#define DOUBLE_CLICK_TICKS 21       /* ours: 0.3 s */
static u32 s_click_tick = 0x80000000u;  /* the last walk click's tick */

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

/* What the pointer is on: an object (its pool index) or an item on the
 * ground (GROUND_FIRST + its slot), the nearest to the eye; -1 none. */
#define GROUND_FIRST OBJECT_VIEW_MAX
#define GROUND_CLICK_MIN 24         /* ours: an item lying is clicked in a box this big at least */
#define SPOT_FIRST (GROUND_FIRST + GROUND_MAX)  /* ours: then a hotspot, + its place in the map */
#define DOOR_FIRST (SPOT_FIRST + SCENEMAP_SPOTS_MAX) /* ours: then a door, + its place in the map */
#define SPOT_ALWAYS_LAST 18         /* hotspots up to this one are never turned off (0x004B3549) */
#define SPOT_MASKED_LAST 33         /* the last with a bit in variable 53 (0x00565AF8) */
#define SPOT_BIT_BASE 17            /* its bit: 1 << (id - this) */

static int pointed(int hero_index, int x, int y)
{
    int i, best = -1, x0, y0, x1, y1;
    float best_d = 0;

    for (i = 0; i < OBJECT_VIEW_MAX + GROUND_MAX; i++) {
        struct object_view v;
        struct ground_view g;
        const float *p;
        float d;

        if (i < GROUND_FIRST) {
            if (i == hero_index || charfx_unseen(object_address(i)) || !actors_drawn(i, &x0, &y0, &x1, &y1)
                || !object_view(i, &v)) {
                continue;
            }
            p = v.position;
        } else {
            if (!actors_ground_drawn(i - GROUND_FIRST, &x0, &y0, &x1, &y1) || !ground_view(i - GROUND_FIRST, &g)) {
                continue;
            }
            if (x1 - x0 < GROUND_CLICK_MIN) {
                x0 = (x0 + x1 - GROUND_CLICK_MIN) / 2;
                x1 = x0 + GROUND_CLICK_MIN;
            }
            if (y1 - y0 < GROUND_CLICK_MIN) {
                y0 = (y0 + y1 - GROUND_CLICK_MIN) / 2;
                y1 = y0 + GROUND_CLICK_MIN;
            }
            p = g.position;
        }
        if (x < x0 || x >= x1 || y < y0 || y >= y1) {
            continue;
        }
        d = dist2(s_camera->eye, p);
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

/* silver.exe 0x004B33B8 (a polygon of type 4 clicked): variable 39
 * takes the hotspot's number, or 0 when variable 53 turns it off. */
static int use_spot(const struct scenemap_spot *spot)
{
    int id = spot->id;
    u32 off = (u32)script_variable(SCRIPT_VAR_SPOTS_OFF);

    if (id > SPOT_ALWAYS_LAST && id <= SPOT_MASKED_LAST && (off & (1u << (id - SPOT_BIT_BASE)))) {
        id = 0;
    }
    script_set_variable(SCRIPT_VAR_SPOT_USED, id);
    return id != 0;
}

static int use(int index, int thing)
{
    if (thing >= DOOR_FIRST) {
        use_door(&s_map->door[thing - DOOR_FIRST]);
        return 1;
    }
    if (thing >= SPOT_FIRST) {
        return use_spot(&s_map->spot[thing - SPOT_FIRST]);
    }
    use_cancel(index);
    return thing < GROUND_FIRST ? use_object(index, thing) : use_ground(index, thing - GROUND_FIRST);
}

/* Ours, the use action's focus: the things the hero can use within
 * FOCUS_REACH, those ahead of it first, then the nearest; answers how
 * many, at most FOCUS_MAX. */
#define FOCUS_MAX 32                /* ours */

static int focus_list(int index, const struct object_view *hero_view, int *list)
{
    float fx = sinf(hero_view->angle * DEGREES_RADIAN), fz = cosf(hero_view->angle * DEGREES_RADIAN);
    float dist[FOCUS_MAX];
    int ahead_of[FOCUS_MAX];
    int i, j, n = 0;

    for (i = 0; i < DOOR_FIRST + s_map->door_count; i++) {
        struct object_view v;
        struct ground_view g;
        const float *p;
        float dx, dz, d;
        int ahead;

        if (i >= SPOT_FIRST + s_map->spot_count && i < DOOR_FIRST) {
            continue;
        }
        if (i >= DOOR_FIRST) {
            if (door_flags(s_map->door[i - DOOR_FIRST].letter) & DOOR_SECRET) {
                continue;
            }
            p = s_map->door[i - DOOR_FIRST].point;
        } else if (i >= SPOT_FIRST) {
            p = s_map->spot[i - SPOT_FIRST].centre;
        } else if (i < GROUND_FIRST) {
            if (i == index || !object_view(i, &v) || !player_usable(i)) {
                continue;
            }
            p = v.position;
        } else {
            if (!ground_view(i - GROUND_FIRST, &g) || !g.resting) {
                continue;
            }
            p = g.position;
        }
        dx = p[0] - hero_view->position[0];
        dz = p[2] - hero_view->position[2];
        d = sqrtf(dx * dx + dz * dz);
        ahead = dx * fx + dz * fz >= 0;
        if (d > FOCUS_REACH || n == FOCUS_MAX) {
            continue;
        }
        for (j = n; j > 0 && ((ahead && !ahead_of[j - 1]) || (ahead == ahead_of[j - 1] && d < dist[j - 1])); j--) {
            list[j] = list[j - 1];
            dist[j] = dist[j - 1];
            ahead_of[j] = ahead_of[j - 1];
        }
        list[j] = i;
        dist[j] = d;
        ahead_of[j] = ahead;
        n++;
    }
    return n;
}

/* The thing A uses: the one R1 / L1 picked while it stays in reach,
 * else the first of the list. */
static int focus(int index, const struct object_view *hero_view)
{
    int list[FOCUS_MAX], i, n = focus_list(index, hero_view, list);

    for (i = 0; i < n; i++) {
        if (list[i] == s_pick) {
            return s_pick;
        }
    }
    s_pick = -1;
    return n > 0 ? list[0] : -1;
}

/* R1 / L1: the next or previous thing of the list, around. */
static void focus_step(int index, const struct object_view *hero_view, int step)
{
    int list[FOCUS_MAX], i, n = focus_list(index, hero_view, list), now = focus(index, hero_view);

    for (i = 0; i < n; i++) {
        if (list[i] == now) {
            s_pick = list[(i + step + n) % n];
            return;
        }
    }
}

/* Ours: where an attack goes: the nearest foe, else (as the gamepad
 * has no pointer to aim with) the nearest hotspot a shot strikes
 * (SPOT_STRUCK_FIRST .. LAST) within SPOT_AIM_REACH; the hero turns to it;
 * NULL: straight ahead. */
#define SPOT_AIM_REACH 2500.0f      /* ours */
static const float *aim(int index, float at[3])
{
    struct object_view v;
    float best = SPOT_AIM_REACH * SPOT_AIM_REACH;
    int i, found = 0;

    if (s_target >= 0 && combat_next_foe(index, s_target - 1, at) == s_target) {
        return at;
    }
    s_target = -1;
    if (combat_nearest_foe(index, at) >= 0) {
        return at;
    }
    if (s_map == NULL || !object_view(index, &v)) {
        return NULL;
    }
    for (i = 0; i < s_map->spot_count; i++) {
        const struct scenemap_spot *spot = &s_map->spot[i];
        float dx = spot->centre[0] - v.position[0], dz = spot->centre[2] - v.position[2];

        if (spot->id >= SPOT_STRUCK_FIRST && spot->id <= SPOT_STRUCK_LAST && dx * dx + dz * dz < best) {
            best = dx * dx + dz * dz;
            memcpy(at, spot->centre, 3 * sizeof(float));
            found = 1;
        }
    }
    return found ? at : NULL;
}

/* The point of the floor under the pointer; 0 when there is none. */
static int floor_under_pointer(float at[3])
{
    float dir[3];

    if (s_camera == NULL || s_map == NULL) {
        return 0;
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    return scenemap_hit(s_map, s_camera->eye, dir, at) >= 0;
}

/* The original's gestures, a drag in the stance (docs/controls.md): the
 * move by its direction on the screen, from the hero's own facing:
 * forward lunges, backward slices turning, to a side slices that way.
 * Ours: the same for a stick, the d-pad and the arrows; and with a foe
 * in reach, whom the move turns to, forward is toward it. */
#define FACING_PROBE 100.0f
static int gesture_kind(int index, float sx, float sy)
{
    struct object_view v;
    float ahead[3], at[3], x0, y0, x1, y1, depth, fx = 0, fy = -1, length, along, side;

    if (s_camera != NULL && object_view(index, &v)) {
        float dx = sinf(v.angle * DEGREES_RADIAN), dz = cosf(v.angle * DEGREES_RADIAN);

        if (aim(index, at) != NULL) {
            float tx = at[0] - v.position[0], tz = at[2] - v.position[2], far = sqrtf(tx * tx + tz * tz);

            if (far > 0) {
                dx = tx / far;
                dz = tz / far;
            }
        }
        ahead[0] = v.position[0] + dx * FACING_PROBE;
        ahead[1] = v.position[1];
        ahead[2] = v.position[2] + dz * FACING_PROBE;
        if (camera_project(s_camera, v.position, &x0, &y0, &depth) && camera_project(s_camera, ahead, &x1, &y1, &depth)) {
            length = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
            if (length > 0) {
                fx = (x1 - x0) / length;
                fy = (y1 - y0) / length;
            }
        }
    }
    along = sx * fx + sy * fy;
    side = sy * fx - sx * fy;           /* above 0: to its right */
    if (fabsf(along) >= fabsf(side)) {
        return along > 0 ? COMBAT_LUNGE_ATTACK : COMBAT_SLOT_TURN_SLICE;
    }
    return side < 0 ? COMBAT_SLICE_LEFT_ATTACK : COMBAT_SLICE_RIGHT_ATTACK;
}

/* Ours (docs/controls.md): X attacks ahead. In the stance (R1, Ctrl)
 * the hero stands; a flick of either stick (the d-pad, the arrows) ahead
 * of it lunges, behind slices turning, to a side slices (gesture_kind);
 * X attacks, B (Escape) dodges back. The pointer: a click attacks toward the point, a drag is a move,
 * held still the special move. 1 when the hero is held. */
#define SPECIAL_HOLD_TICKS 20       /* input_dispatch 0x004B24D0: 0x00565B8C reaching 20 */
#define RIGHT_TAP_TICKS 16          /* input_dispatch 0x004B24D0: let go with 0x00565B94 at most this, a dodge */
static int attack(int index)
{
    static int flicked, shielding, right_held, attack_held, pointed_at;
    static float point[3];
    float x = g_input.camera_x, y = g_input.camera_y, at[3];
    int kind = 0;
    int guard = input_down(INPUT_STANCE) && (input_down(INPUT_PAGE_NEXT) || input_down(INPUT_POINTER_SECONDARY));

    /* input_dispatch (0x004B24D0), the right button (0x0068D680) in the
     * stance: held (here also R1), it raises the shield, let go lowers
     * it; a short press of the mouse's dodges. */
    if (input_down(INPUT_STANCE) && input_down(INPUT_POINTER_SECONDARY)) {
        right_held++;
    } else {
        if (right_held > 0 && right_held <= RIGHT_TAP_TICKS && input_down(INPUT_STANCE) && !shielding) {
            combat_dodge(index);
        }
        right_held = 0;
    }
    if (shielding && !guard) {
        combat_shield(index, 0);
        shielding = 0;
    } else if (guard && right_held != 1 && (shielding || !combat_busy(index))) {
        shielding = combat_shield(index, 1);
        if (shielding) {
            use_cancel(index);
            return 1;
        }
    }
    if (input_down(INPUT_STANCE) && input_pressed(INPUT_PAGE_PREV)) {
        int now = s_target >= 0 ? s_target : combat_nearest_foe(index, at);

        s_target = combat_next_foe(index, now, at);
    }
    if (!input_down(INPUT_STANCE)) {
        flicked = 0;
        attack_held = 0;
        pointed_at = 0;
        if (input_pressed(INPUT_ATTACK) && !combat_busy(index)) {
            use_cancel(index);
            combat_move(index, COMBAT_NORMAL_ATTACK, aim(index, at));
            return 1;
        }
        return 0;
    }
    use_cancel(index);
    if (combat_busy(index)) {
        return 1;
    }
    if (x * x + y * y < g_input.move_x * g_input.move_x + g_input.move_y * g_input.move_y) {
        x = g_input.move_x;
        y = g_input.move_y;
    }
    if (x == 0 && y == 0) {             /* the d-pad */
        x = (float)((input_down(INPUT_RIGHT) != 0) - (input_down(INPUT_LEFT) != 0));
        y = (float)((input_down(INPUT_DOWN) != 0) - (input_down(INPUT_UP) != 0));
    }
    if (g_input.swipe_x != 0 || g_input.swipe_y != 0) {
        kind = gesture_kind(index, g_input.swipe_x, g_input.swipe_y);
        attack_held = -1;               /* its button let go does no more */
    } else if (x * x + y * y < FLICK_BACK * FLICK_BACK) {
        flicked = 0;
    } else if (!flicked && x * x + y * y >= FLICK * FLICK) {
        flicked = 1;
        kind = gesture_kind(index, x, y);
    }
    /* input_dispatch (0x004B24D0): the left button in the stance (here
     * also X) attacks when let go; held still SPECIAL_HOLD_TICKS, the
     * special move (char_special_move 0x004B4194), or with an orb in
     * hand the cast at oneself (the original's click on the hero). */
    if (input_down(INPUT_POINTER_PRIMARY)) {
        pointed_at = floor_under_pointer(point);
    }
    if (input_down(INPUT_ATTACK) || input_down(INPUT_POINTER_PRIMARY)) {
        if (attack_held >= 0 && ++attack_held == SPECIAL_HOLD_TICKS
            && (combat_special(index, aim(index, at)) || combat_cast_self(index))) {
            attack_held = -1;
        }
    } else if (attack_held != 0) {
        if (attack_held > 0 && kind == 0) {
            if (pointed_at) {           /* the pointer's: toward its point */
                combat_move(index, COMBAT_NORMAL_ATTACK, point);
            } else {
                kind = COMBAT_NORMAL_ATTACK;
            }
        }
        attack_held = 0;
        pointed_at = 0;
    }
    if (kind != 0) {
        combat_move(index, kind, aim(index, at));
    } else if (input_pressed(INPUT_CANCEL)) {
        combat_dodge(index);
    }
    return 1;
}

/* What is under the pointer: a character or an item, else a hotspot. */
static int under_pointer(int index)
{
    int thing = pointed(index, g_input.pointer_x, g_input.pointer_y), spot;
    float dir[3];

    if (thing >= 0 || s_camera == NULL || s_map == NULL) {
        return thing;
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    spot = scenemap_spot_hit(s_map, s_camera->eye, dir);
    return spot >= 0 ? SPOT_FIRST + spot : -1;
}

/* Ours, touch alone (it has no Ctrl): a tap on a foe strikes it when it is
 * near, or when the hero shoots, else the hero runs to it. */
#define TAP_REACH 300.0f
static int tap_foe(int index, int foe)
{
    struct object_view v, t;

    if (!object_view(index, &v) || !object_view(foe, &t) || combat_busy(index)) {
        return 1;
    }
    use_cancel(index);
    if (combat_shoots(index) || dist2(v.position, t.position) <= TAP_REACH * TAP_REACH) {
        combat_move(index, COMBAT_NORMAL_ATTACK, t.position);
    } else {
        movement_set_run(index, 1);
        movement_walk_to(index, t.position);
    }
    return 1;
}

void player_frame(void)
{
    struct object_view v;
    const struct scenemap_door *door;
    float dir[3], at[3];
    int index = hero(&v), thing;

    if (index < 0) {
        return;
    }
    if (piemenu_is_open()) {
        piemenu_frame();
        return;
    }
    if (attack(index)) {
        return;
    }
    if (input_pressed(INPUT_INVENTORY) || input_pressed(INPUT_POINTER_SECONDARY)) {
        int x = g_input.pointer_x, y = g_input.pointer_y, x0, y0, x1, y1;

        if (!input_pressed(INPUT_POINTER_SECONDARY)) {
            /* Ours: from a pad or the keys, around the hero, else the view's middle. */
            if (actors_drawn(index, &x0, &y0, &x1, &y1)) {
                x = (x0 + x1) / 2;
                y = (y0 + y1) / 2;
            } else {
                x = g_screen.origin_x + g_screen.view_width / 2;
                y = g_screen.height / 2;
            }
        }
        use_cancel(index);
        piemenu_open(index, x, y);
        return;
    }
    if (!input_down(INPUT_STANCE) && (input_pressed(INPUT_PAGE_NEXT) || input_pressed(INPUT_PAGE_PREV))) {
        focus_step(index, &v, input_pressed(INPUT_PAGE_NEXT) ? 1 : -1);
    }
    if (input_pressed(INPUT_CONFIRM) && (thing = focus(index, &v)) >= 0) {
        use(index, thing);
        return;
    }
    if (!g_input.tapped) {
        return;
    }
    thing = under_pointer(index);
    if (thing >= 0 && thing < GROUND_FIRST) {
        if (object_kind(thing) == 'H') {
            object_select_one(thing);   /* the original's click on a hero */
            return;
        }
        if (g_input.last_device == INPUT_DEVICE_TOUCH && object_kind(thing) == 'F' && tap_foe(index, thing)) {
            return;
        }
    }
    if (thing >= 0 && use(index, thing)) {
        return;
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    /* A door in the way: the original's click on a door polygon. */
    door = scenemap_door_hit(s_map, s_camera->eye, dir);
    if (door != NULL && (scenemap_hit(s_map, s_camera->eye, dir, at) < 0
                         || dist2(s_camera->eye, door->point) <= dist2(s_camera->eye, at))) {
        use_door(door);
        return;
    }
    if (scenemap_hit(s_map, s_camera->eye, dir, at) >= 0) {
        /* Ours: a second click or tap soon after the first runs there
         * (the original's double click; its timing is not read). */
        int again = g_tick_count - s_click_tick <= (u32)DOUBLE_CLICK_TICKS;

        s_click_tick = g_tick_count;
        use_cancel(index);
        memcpy(s_walk_point, at, sizeof(s_walk_point));
        movement_set_run(index, again);
        movement_walk_to(index, at);
    }
}

/* silver.exe 0x004B6A94: f116(), the walk point's y, whole. */
static s32 native_walk_point_y(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return (s32)s_walk_point[1];
}

/* silver.exe 0x004B6A14: f220(), the walk point put back: the scene
 * map's header floats +0x00, +0x08, +0x10 halved (0x005822D8). */
static s32 native_walk_point_reset(s32 a, s32 b, s32 c, s32 d)
{
    int i;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (i = 0; s_map != NULL && i < 3; i++) {
        s_walk_point[i] = s_map->header_0[i] * WALK_POINT_RESET;
    }
    return 0;
}

void player_stop_door(int object)
{
    if (s_door != NULL && object == s_door_hero) {
        s_door = NULL;
        s_door_wait = 0;
    }
}

/* silver.exe 0x0053AF14: f57(character), whether it walks out by a door
 * (the door walk's state +0xA8: 1 and not yet past the door's reach
 * times 0x00588F40, or 2). Ours: the hero who goes out, the tick before
 * the party leaves; engine function 95 then stops it. */
static s32 native_going_out(s32 object, s32 b, s32 c, s32 d)
{
    int index = object_index((u32)object);

    (void)b;
    (void)c;
    (void)d;
    if (object == 0 || index < 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_GOING_OUT);
        return 0;
    }
    return s_door != NULL && index == s_door_hero;
}

void player_init_natives(void)
{
    script_set_native(NATIVE_GOING_OUT, native_going_out);
    script_set_native(NATIVE_WALK_POINT_Y, native_walk_point_y);
    script_set_native(NATIVE_WALK_POINT_RESET, native_walk_point_reset);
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

    if (index < 0 || combat_busy(index) || input_down(INPUT_STANCE)) {
        if (index >= 0 && !combat_busy(index)) {
            movement_steer(index, 0, 0);
        }
        return;
    }
    /* Ours: the hero stands while the ring is open: the stick or the
     * arrows are the ring's. */
    if (!piemenu_is_open()
        && sqrtf(g_input.move_x * g_input.move_x + g_input.move_y * g_input.move_y) >= STICK_MIN) {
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
        use_door(scenemap_door_crossed(s_map, v.position, ahead));
        use_cancel(index);
    }
    /* Ours: the stick pushed fully, or Shift with the arrows, runs, as
     * the original's double click. */
    movement_steer_run(index, dx, dz, input_down(INPUT_RUN));
}

int player_focus(float *x, float *y)
{
    struct object_view v;
    int index = object_first_selected();
    float depth;

    return s_camera != NULL && index >= 0 && object_view(index, &v)
        && camera_project(s_camera, v.position, x, y, &depth);
}

/* A thing the use action offers: a shut chest, or a mimic, which looks
 * like one; someone the selected hero can talk with (0x0042D620, the
 * original's talk pointer). */
int player_usable(int object)
{
    u32 address = object_address(object);
    const u8 *p = address != 0 ? script_memory(address, OBJECT_SIZE) : NULL;
    u32 id = p != NULL ? rd_u32(p + OBJECT_ID) & OBJECT_ID_CHARACTER : 0;
    int hero = object_first_selected();

    if (p != NULL && (rd_u32(p + OBJECT_FLAGS) & OBJECT_FLAG_NPC) && hero >= 0) {
        return dialog_can_talk(address, object_address(hero));
    }
    return p != NULL && (rd_u32(p + OBJECT_FLAGS) & OBJECT_FLAG_INANIMATE)
        && ((id == TREASURE_ID && rd_u32(p + OBJECT_STATE) == TREASURE_SHUT)
            || (id == MIMIC_ID && rd_u32(p + OBJECT_STATE) == MIMIC_SHUT));
}

/* The original's pointer over a thing (0x004B56C8), MOUSE.SPR frames. */
#define SPOT_ITEM_FIRST 0x12        /* hotspots 0x12 .. 0x19 want an item (pointer_choose 0x004B5ED6) */
#define SPOT_ITEM_LAST 0x19
#define SPOT_1A_FIRST 0x1A
#define SPOT_1A_LAST 0x21
enum {
    POINTER_TALK = 9,               /* +180: someone to talk to */
    POINTER_FOE = 12,               /* +240: a foe, in a fight */
    POINTER_DOOR_SHUT = 10,         /* +200: a door not cleared (or 0x00513840, not read) */
    POINTER_DOOR = 11,              /* +220: a door the party can go through */
    POINTER_DOOR_LOCKED = 24,       /* +480: a locked door (its key's picture blinks: not done) */
    POINTER_TAKE = 16,              /* +320 */
    POINTER_SPOT_1A = 13,           /* +260: hotspots 0x1A .. 0x21 */
    POINTER_USE = 18,               /* +360: hotspots 0x12 .. 0x19 (struck), the item at hand; ours, the others */
    POINTER_CHEST = 22              /* +440: a shut chest; a hotspot without its item */
};

/* The pointer's frame over a thing the hero can use, and the picture of
 * the item it wants (a hotspot), 0 none. */
static int thing_frame(int thing, u32 *icon)
{
    if (thing >= DOOR_FIRST) {
        int flags = door_flags(s_map->door[thing - DOOR_FIRST].letter);

        return flags & DOOR_LOCKED ? POINTER_DOOR_LOCKED : flags & DOOR_CLEARED ? POINTER_DOOR : POINTER_DOOR_SHUT;
    }
    if (thing >= SPOT_FIRST) {
        int id = s_map->spot[thing - SPOT_FIRST].id;

        if (id < SPOT_ITEM_FIRST || id > SPOT_ITEM_LAST) {
            return id >= SPOT_1A_FIRST && id <= SPOT_1A_LAST ? POINTER_SPOT_1A : POINTER_USE;
        }
        /* pointer_choose 0x004B5EF3: done (its bit in variable 53), else
         * the hotspot wants an item, variable 97's */
        if ((u32)script_variable(SCRIPT_VAR_SPOTS_OFF) & (1u << (id - SPOT_BIT_BASE))) {
            return POINTER_USE;
        }
        if ((u32)script_variable(SCRIPT_VAR_SPOT_ITEM) != SPOT_ITEM_NONE) {
            *icon = (u32)script_variable(SCRIPT_VAR_SPOT_ITEM);
        }
        return POINTER_CHEST;
    }
    if (thing >= GROUND_FIRST) {
        return POINTER_TAKE;
    }
    return rd_u32(script_memory(object_address(thing), OBJECT_SIZE) + OBJECT_FLAGS) & OBJECT_FLAG_NPC ? POINTER_TALK
                                                                                                     : POINTER_CHEST;
}

/* silver.exe 0x004B56C8 pointer_choose, for the mouse: its frame by what
 * is under it, `plain` over nothing. */
int player_pointer(int plain, u32 *icon)
{
    struct object_view v;
    const struct scenemap_door *door;
    float dir[3], at[3];
    int index = hero(&v), thing;

    *icon = 0;
    if (index < 0 || s_camera == NULL || s_map == NULL || piemenu_is_open() || control_mode() != CONTROL_USER) {
        return plain;
    }
    thing = under_pointer(index);
    if (thing >= 0 && thing < GROUND_FIRST) {
        if (object_kind(thing) == 'F') {
            return input_down(INPUT_STANCE) || g_input.last_device == INPUT_DEVICE_TOUCH ? POINTER_FOE : plain;
        }
        return player_usable(thing) ? thing_frame(thing, icon) : plain;
    }
    if (thing >= 0) {
        return thing_frame(thing, icon);
    }
    camera_ray(s_camera, (float)(g_input.pointer_x - s_origin_x), (float)(g_input.pointer_y - s_origin_y), dir);
    door = scenemap_door_hit(s_map, s_camera->eye, dir);
    if (door != NULL && !(door_flags(door->letter) & DOOR_SECRET)
        && (scenemap_hit(s_map, s_camera->eye, dir, at) < 0
            || dist2(s_camera->eye, door->point) <= dist2(s_camera->eye, at))) {
        return thing_frame(DOOR_FIRST + (int)(door - s_map->door), icon);
    }
    return plain;
}

int player_focus_marker(int *x, int *y, int *frame, u32 *icon)
{
    struct object_view v;
    struct ground_view g;
    int index = hero(&v), thing, x0, y0, x1, y1;
    float fx, fy, depth;
    const float *p;

    *icon = 0;

    if (index < 0 || s_camera == NULL || piemenu_is_open() || control_mode() != CONTROL_USER) {
        return 0;
    }
    if (input_down(INPUT_STANCE)) {
        float at[3];

        /* The stance: the foe the hero's moves go to (aim). */
        thing = s_target >= 0 && combat_next_foe(index, s_target - 1, at) == s_target ? s_target
                                                                                    : combat_nearest_foe(index, at);
        *frame = POINTER_FOE;
        return thing >= 0 && actors_drawn(thing, &x0, &y0, &x1, &y1)
               && (*x = (x0 + x1) / 2, *y = y0, 1);
    }
    if ((thing = focus(index, &v)) < 0) {
        return 0;
    }
    *frame = thing_frame(thing, icon);
    if (thing >= DOOR_FIRST) {
        p = s_map->door[thing - DOOR_FIRST].point;
    } else if (thing >= SPOT_FIRST) {
        p = s_map->spot[thing - SPOT_FIRST].centre;
    } else if (thing >= GROUND_FIRST) {
        if (!ground_view(thing - GROUND_FIRST, &g)) {
            return 0;
        }
        p = g.position;
    } else {
        if (actors_drawn(thing, &x0, &y0, &x1, &y1)) {
            *x = (x0 + x1) / 2;
            *y = y0;
            return 1;
        }
        if (!object_view(thing, &v)) {
            return 0;
        }
        p = v.position;
    }
    if (!camera_project(s_camera, p, &fx, &fy, &depth)) {
        return 0;
    }
    *x = (int)fx + s_origin_x;
    *y = (int)fy + s_origin_y;
    return 1;
}

int player_use_spot(int id)
{
    struct object_view v;
    int i;

    for (i = 0; hero(&v) >= 0 && i < s_map->spot_count; i++) {
        if (s_map->spot[i].id == id) {
            return use_spot(&s_map->spot[i]);
        }
    }
    return 0;
}

int player_door_to(const char *name)
{
    int i, found = -1;

    for (i = 0; s_map != NULL && i < s_map->door_count; i++) {
        const struct scenemap_door *d = &s_map->door[i];
        const char *scene = level_scene_name(d->to_level, d->to_scene);

        if (scene != NULL && strcasecmp(scene, name) == 0) {
            int flags = door_flags(d->letter);

            if ((flags & DOOR_CLEARED) && !(flags & (DOOR_LOCKED | DOOR_HIDDEN))) {
                return i;
            }
            found = i;
        }
    }
    return found;
}

int player_use_named(const char *name, int nth)
{
    struct object_view v;
    int index = hero(&v), i;

    for (i = 0; index >= 0 && i < OBJECT_VIEW_MAX; i++) {
        struct object_view o;

        if (i != index && object_view(i, &o) && strcasecmp(o.name, name) == 0 && --nth <= 0) {
            return use(index, i);
        }
    }
    return 0;
}

int player_use_door_at(int n)
{
    struct object_view v;

    if (hero(&v) < 0 || n < 0 || n >= s_map->door_count) {
        return 0;
    }
    use_door(&s_map->door[n]);
    return s_door == &s_map->door[n];
}

int player_in_scene(void)
{
    return s_map != NULL && s_camera != NULL;
}

int player_ready_named(const char *model)
{
    struct object_view v;
    int index = hero(&v);
    u32 address = index >= 0 ? object_address(index) : 0, item = address != 0 ? pie_item_named(address, model) : 0;

    return item != 0 && pie_ready(address, item);
}

int player_pick_up(const char *model)
{
    struct object_view v;
    struct ground_view g;
    int index = hero(&v), i, best = -1;
    float best_d = 0;

    for (i = 0; index >= 0 && i < GROUND_MAX; i++) {
        float dx, dz;

        if (ground_item(i) == 0 || !ground_view(i, &g) || !g.resting
            || (model != NULL && (g.model == NULL || strcmp(g.model, model) != 0))) {
            continue;
        }
        dx = g.position[0] - v.position[0];
        dz = g.position[2] - v.position[2];
        if (best < 0 || dx * dx + dz * dz < best_d) {
            best = i;
            best_d = dx * dx + dz * dz;
        }
    }
    return best >= 0 && use_ground(index, best);
}

int player_use_focus(void)
{
    struct object_view v;
    int index = hero(&v), thing = index >= 0 ? focus(index, &v) : -1;

    return thing >= 0 && use(index, thing);
}

int player_attack(int kind)
{
    struct object_view v;
    int index = hero(&v);

    if (index >= 0 && combat_busy(index)) {
        return 0;
    }

    if (kind == PLAYER_DODGE) {
        return index >= 0 && combat_dodge(index);
    }
    float at[3];

    return index >= 0 && combat_move(index, kind, aim(index, at));
}

int player_fight(void)
{
    struct object_view v;
    int index = hero(&v);

    return index >= 0 && combat_engage(index);
}

int player_ring(void)
{
    struct object_view v;
    int index = hero(&v), x0, y0, x1, y1;

    if (index < 0 || !actors_drawn(index, &x0, &y0, &x1, &y1)) {
        return 0;
    }
    return piemenu_open(index, (x0 + x1) / 2, (y0 + y1) / 2);
}

int player_walk_to(const float point[3])
{
    struct object_view v;
    int index = hero(&v);

    if (index >= 0) {
        use_cancel(index);
        memcpy(s_walk_point, point, sizeof(s_walk_point));
        movement_set_run(index, 0);
    }
    return index >= 0 && movement_walk_to(index, point);
}

int player_door_walk(int object, int letter)
{
    int i;

    if (s_map == NULL || object != object_first_selected() || s_door != NULL) {
        return 0;
    }
    for (i = 0; i < s_map->door_count; i++) {
        if (s_map->door[i].letter == letter) {
            go_out(&s_map->door[i], object);
            return 1;
        }
    }
    return 0;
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
            use_door(&s_map->door[i]);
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
    for (index = 0; index < OBJECT_VIEW_MAX; index++) {
        struct object_view o;

        if (object_view(index, &o)) {
            slv_log("where: %s at %.0f %.0f %.0f, state %u, flags 0x%08X\n", o.name, o.position[0], o.position[1],
                    o.position[2], (unsigned)rd_u32(script_memory(object_address(index) + OBJECT_STATE, 4)),
                    (unsigned)rd_u32(script_memory(object_address(index) + OBJECT_FLAGS, 4)));
        }
    }
    for (index = 0; index < GROUND_MAX; index++) {
        struct ground_view g;

        if (ground_view(index, &g)) {
            slv_log("where: item %s at %.0f %.0f %.0f%s\n", g.model, g.position[0], g.position[1], g.position[2],
                    g.resting ? ", resting" : "");
        }
    }
    for (index = 0; s_map != NULL && index < s_map->door_count; index++) {
        const struct scenemap_door *d = &s_map->door[index];

        slv_log("where: door %c at %.0f %.0f %.0f to level %d scene %d door %c, flags 0x%x\n",
                'A' + d->letter, d->x, d->y, d->z, d->to_level, d->to_scene, 'A' + d->to_door,
                door_flags(d->letter));
    }
    for (index = 0; s_map != NULL && index < s_map->spot_count; index++) {
        const struct scenemap_spot *sp = &s_map->spot[index];

        slv_log("where: hotspot %d at %.0f %.0f %.0f\n", sp->id, sp->centre[0], sp->centre[1], sp->centre[2]);
    }
}
