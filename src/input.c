/*
 * input.c - events and pads to actions (input.h).
 */

#include <math.h>
#include <string.h>

#include "input.h"

struct input_state g_input;

#define STICK_DEAD_ZONE 0.24f
#define STEP_THRESHOLD 0.5f   /* how far the vector goes before it is a step */

/* What each device holds, kept apart so that letting go on one does not
 * release the action held on another. */
static u32 s_keys_down;
static u32 s_mouse_down;
/* Touch (docs/controls.md): the first finger down is the pointer, its
 * primary button held while it stays; a second finger meanwhile is the
 * secondary button. NO_FINGER: none. */
#define NO_FINGER (-1)
static u32 s_touch_down;
static int s_finger = NO_FINGER, s_second = NO_FINGER;
static u32 s_pad_down;
#define TYPED_FIRST 0x20            /* printable ASCII */
#define TYPED_LAST 0x7E

static int s_arrow[4]; /* up, down, left, right keys held */
static u32 s_step_next[4]; /* when a held direction repeats */
static int s_dpad[4]; /* the pads' d-pads: steps, not walking (up, down, left, right) */

static void set_bit(u32 *mask, enum input_action a, int on)
{
    if (on) {
        *mask |= 1u << a;
    } else {
        *mask &= ~(1u << a);
    }
}

static int key_action(int key, int modifiers)
{
    switch (key) {
    case KEY_RETURN:
        if (modifiers & PLATFORM_MOD_ALT) {
            return INPUT_TOGGLE_FULLSCREEN;
        }
        return INPUT_CONFIRM;
    case KEY_SPACE: return INPUT_CONFIRM;
    case KEY_ESCAPE: return INPUT_CANCEL;
    case KEY_BACKSPACE: return INPUT_ERASE;
    case KEY_TAB: return INPUT_HERO_NEXT;
    case 'i': return INPUT_INVENTORY;
    case '1': return INPUT_HERO_1;
    case '2': return INPUT_HERO_2;
    case '3': return INPUT_HERO_3;
    case '\'': return INPUT_HERO_ALL;
    case KEY_CONTROL: return INPUT_STANCE;
    case 'x': return INPUT_ATTACK;
    case 'm': return INPUT_MAP;
    case KEY_F1: return INPUT_DEBUG;
    case KEY_F1 + 1: return INPUT_TOGGLE_VIEW;          /* F2 */
    case KEY_F1 + 10: return INPUT_TOGGLE_FULLSCREEN;   /* F11 */
    case KEY_F1 + 11: return INPUT_SCREENSHOT;          /* F12 */
    case KEY_PAGE_DOWN: return INPUT_PAGE_NEXT;
    case KEY_PAGE_UP: return INPUT_PAGE_PREV;
    default: return -1;
    }
}

static int arrow_index(int key)
{
    switch (key) {
    case KEY_UP: case 'w': return 0;
    case KEY_DOWN: case 's': return 1;
    case KEY_LEFT: case 'a': return 2;
    case KEY_RIGHT: case 'd': return 3;
    default: return -1;
    }
}

static float stick(s16 v)
{
    float f = v / 32767.0f;

    if (fabsf(f) < STICK_DEAD_ZONE) {
        return 0;
    }
    /* Rescale past the dead zone so the vector starts at 0. */
    f = (fabsf(f) - STICK_DEAD_ZONE) / (1.0f - STICK_DEAD_ZONE) * (f < 0 ? -1.0f : 1.0f);
    return f > 1 ? 1 : f < -1 ? -1 : f;
}

static void read_pads(void)
{
    struct pad_state pad;
    float mx = 0, my = 0, cx = 0, cy = 0;
    int i, analog = 0;

    s_pad_down = 0;
    memset(s_dpad, 0, sizeof(s_dpad));
    for (i = 0; i < PAD_MAX; i++) {
        u32 b;

        if (!platform_pad_state(i, &pad)) {
            continue;
        }
        b = pad.buttons;
        if (b & (1u << PAD_A)) s_pad_down |= 1u << INPUT_CONFIRM;
        if (b & (1u << PAD_B)) s_pad_down |= 1u << INPUT_CANCEL;
        if (b & (1u << PAD_Y)) s_pad_down |= 1u << INPUT_INVENTORY;
        if (b & (1u << PAD_X)) s_pad_down |= 1u << INPUT_ATTACK;
        if (b & (1u << PAD_R2)) s_pad_down |= 1u << INPUT_STANCE;
        if (b & (1u << PAD_R3)) s_pad_down |= 1u << INPUT_TOGGLE_VIEW;
        if (b & (1u << PAD_L3)) s_pad_down |= 1u << INPUT_DEBUG;
        if (b & (1u << PAD_SELECT)) s_pad_down |= 1u << INPUT_MAP;
        if (b & (1u << PAD_R1)) s_pad_down |= 1u << INPUT_PAGE_NEXT;
        if (b & (1u << PAD_L1)) s_pad_down |= 1u << INPUT_PAGE_PREV;
        if (b & (1u << PAD_START)) s_pad_down |= 1u << INPUT_MENU;
        if (b & (1u << PAD_RIGHT)) s_pad_down |= 1u << INPUT_HERO_NEXT;
        if (b & (1u << PAD_LEFT)) s_pad_down |= 1u << INPUT_HERO_PREV;
        if (b & (1u << PAD_UP)) s_pad_down |= 1u << INPUT_HERO_ALL;
        mx += stick(pad.axes[PAD_AXIS_LX]);
        my += stick(pad.axes[PAD_AXIS_LY]);
        analog |= mx != 0 || my != 0;
        cx += stick(pad.axes[PAD_AXIS_RX]);
        cy += stick(pad.axes[PAD_AXIS_RY]);
        s_dpad[0] |= (b & (1u << PAD_UP)) != 0;
        s_dpad[1] |= (b & (1u << PAD_DOWN)) != 0;
        s_dpad[2] |= (b & (1u << PAD_LEFT)) != 0;
        s_dpad[3] |= (b & (1u << PAD_RIGHT)) != 0;
        if (b != 0 || mx != 0 || my != 0 || cx != 0 || cy != 0) {
            g_input.last_device = INPUT_DEVICE_PAD;
        }
    }
    mx += (float)(s_arrow[3] - s_arrow[2]);
    my += (float)(s_arrow[1] - s_arrow[0]);
    g_input.move_analog = analog;
    g_input.move_x = mx > 1 ? 1 : mx < -1 ? -1 : mx;
    g_input.move_y = my > 1 ? 1 : my < -1 ? -1 : my;
    g_input.camera_x = cx > 1 ? 1 : cx < -1 ? -1 : cx;
    g_input.camera_y = cy > 1 ? 1 : cy < -1 ? -1 : cy;
}

void input_update(void)
{
    struct platform_event e;
    u32 before = g_input.down;
    u32 pressed_now = 0;

    size_t typed = 0;

    g_input.pointer_dx = 0;
    g_input.pointer_dy = 0;
    while (platform_poll_event(&e)) {
        int a, arrow;

        switch (e.kind) {
        case PLATFORM_EVENT_QUIT:
            pressed_now |= 1u << INPUT_QUIT;
            break;
        case PLATFORM_EVENT_KEY_DOWN:
        case PLATFORM_EVENT_KEY_UP:
            g_input.last_device = INPUT_DEVICE_KEYBOARD;
            arrow = arrow_index(e.code);
            if (arrow >= 0) {
                s_arrow[arrow] = e.kind == PLATFORM_EVENT_KEY_DOWN;
            }
            a = key_action(e.code, e.modifiers);
            if (a >= 0) {
                set_bit(&s_keys_down, (enum input_action)a, e.kind == PLATFORM_EVENT_KEY_DOWN);
                if (e.kind == PLATFORM_EVENT_KEY_DOWN) {
                    /* A tap shorter than a frame still counts. */
                    pressed_now |= 1u << a;
                }
            }
            break;
        case PLATFORM_EVENT_MOUSE_MOVE:
            if (s_mouse_down != 0) {
                g_input.pointer_dx += e.x - g_input.pointer_x;
                g_input.pointer_dy += e.y - g_input.pointer_y;
            }
            g_input.pointer_x = e.x;
            g_input.pointer_y = e.y;
            g_input.last_device = INPUT_DEVICE_MOUSE;
            break;
        case PLATFORM_EVENT_MOUSE_DOWN:
        case PLATFORM_EVENT_MOUSE_UP:
            g_input.pointer_x = e.x;
            g_input.pointer_y = e.y;
            g_input.last_device = INPUT_DEVICE_MOUSE;
            a = e.code == 1 ? INPUT_POINTER_PRIMARY : e.code == 2 ? INPUT_POINTER_SECONDARY : -1;
            if (a >= 0) {
                set_bit(&s_mouse_down, (enum input_action)a, e.kind == PLATFORM_EVENT_MOUSE_DOWN);
                if (e.kind == PLATFORM_EVENT_MOUSE_DOWN) {
                    pressed_now |= 1u << a;
                }
            }
            break;
        case PLATFORM_EVENT_TOUCH_DOWN:
            g_input.last_device = INPUT_DEVICE_TOUCH;
            if (s_finger == NO_FINGER) {
                s_finger = e.code;
                g_input.pointer_x = e.x;
                g_input.pointer_y = e.y;
                set_bit(&s_touch_down, INPUT_POINTER_PRIMARY, 1);
                pressed_now |= 1u << INPUT_POINTER_PRIMARY;
            } else if (s_second == NO_FINGER) {
                s_second = e.code;
                set_bit(&s_touch_down, INPUT_POINTER_SECONDARY, 1);
                pressed_now |= 1u << INPUT_POINTER_SECONDARY;
            }
            break;
        case PLATFORM_EVENT_TOUCH_MOVE:
            if (e.code == s_finger) {
                g_input.pointer_dx += e.x - g_input.pointer_x;
                g_input.pointer_dy += e.y - g_input.pointer_y;
                g_input.pointer_x = e.x;
                g_input.pointer_y = e.y;
            }
            break;
        case PLATFORM_EVENT_TOUCH_UP:
            if (e.code == s_finger) {
                s_finger = NO_FINGER;
                set_bit(&s_touch_down, INPUT_POINTER_PRIMARY, 0);
            } else if (e.code == s_second) {
                s_second = NO_FINGER;
                set_bit(&s_touch_down, INPUT_POINTER_SECONDARY, 0);
            }
            break;
        case PLATFORM_EVENT_TEXT:
            if (e.code >= TYPED_FIRST && e.code <= TYPED_LAST && typed < INPUT_TYPED_MAX) {
                g_input.typed[typed++] = (char)e.code;
            }
            break;
        case PLATFORM_EVENT_FOCUS_LOST:
            s_keys_down = 0;
            s_mouse_down = 0;
            s_touch_down = 0;
            s_finger = s_second = NO_FINGER;
            memset(s_arrow, 0, sizeof(s_arrow));
            break;
        default:
            break;
        }
    }
    g_input.typed[typed] = 0;
    read_pads();
    g_input.down = s_keys_down | s_mouse_down | s_touch_down | s_pad_down;

    /* Steps from the movement vector, with repeat while held. */
    {
        static const enum input_action step[4] = { INPUT_UP, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT };
        int held[4];
        u32 now = platform_ticks();
        int i;

        held[0] = g_input.move_y < -STEP_THRESHOLD;
        held[1] = g_input.move_y > STEP_THRESHOLD;
        held[2] = g_input.move_x < -STEP_THRESHOLD;
        held[3] = g_input.move_x > STEP_THRESHOLD;
        for (i = 0; i < 4; i++) {
            held[i] |= s_dpad[i];
        }
        for (i = 0; i < 4; i++) {
            if (!held[i]) {
                continue;
            }
            g_input.down |= 1u << step[i];
            if (!((before >> step[i]) & 1)) {
                s_step_next[i] = now + INPUT_REPEAT_DELAY_MS;
            } else if ((s32)(now - s_step_next[i]) >= 0) {
                pressed_now |= 1u << step[i];
                s_step_next[i] = now + INPUT_REPEAT_MS;
            }
        }
    }
    g_input.pressed = (g_input.down & ~before) | pressed_now;
    g_input.released = before & ~g_input.down;
}
