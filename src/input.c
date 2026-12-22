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
/* Touch (docs/controls.md). One finger points: lifted where it came down
 * it is a click, held still TOUCH_HOLD_MS it opens the ring. With a second
 * finger the first holds the stance, and the second is the button: a tap
 * attacks, a swipe is a move, held still the special move. A third is the
 * right button: a tap dodges, held it is the shield. NO_FINGER: none. */
#define NO_FINGER (-1)
#define TOUCH_HOLD_MS 450
#define TOUCH_STILL 14      /* frame pixels: a finger moved less is still */
#define TOUCH_SHOWN_MS 900  /* the pointer stays this long after the finger */
#define SWIPE 28            /* frame pixels: a drag in the stance this long is a move */
static u32 s_touch_down;
static int s_finger = NO_FINGER, s_second = NO_FINGER, s_third = NO_FINGER;
static int s_touch_stance, s_touch_done;    /* the first finger held the stance; or has had its use */
static u32 s_touch_ms;                      /* when it came down, */
static u32 s_touch_last;                    /* and the last touch */
static int s_press_x, s_press_y;            /* where the pointer's button went down */
static u32 s_pad_down;
#define TYPED_FIRST 0x20            /* printable ASCII */
#define TYPED_LAST 0x7E

/* An arrow pressed twice runs, until the arrows are let go: the original's
 * double click, on the keys (ours). */
#define DOUBLE_TAP_MS 300
static int s_keys_run, s_tapped_arrow = -1;
static u32 s_tapped_ms;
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
    case KEY_SHIFT: return INPUT_STANCE;       /* the original's other key: macOS keeps Ctrl's clicks and arrows */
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

/* A stick's vector, its dead zone round: the direction stays as pushed
 * and the length goes from 0 past the dead zone to 1 before the rim, as
 * many sticks do not reach it, on the diagonals least of all. */
#define STICK_RIM 0.92f
#define STICK_RUN 0.85f     /* pushed this far of it, it runs */
static float stick(s16 x, s16 y, float *out_x, float *out_y)
{
    float fx = (float)x / 32767.0f, fy = (float)y / 32767.0f, length = sqrtf(fx * fx + fy * fy), to;

    if (length < STICK_DEAD_ZONE) {
        return 0;
    }
    to = (length - STICK_DEAD_ZONE) / (STICK_RIM - STICK_DEAD_ZONE);
    to = to > 1 ? 1 : to;
    *out_x += fx / length * to;
    *out_y += fy / length * to;
    return to;
}

/* The shoulder buttons. A right one held is the stance, either of them:
 * on a handheld the triggers are easily taken for the bumpers, and some
 * have none. In the stance a left one held raises the shield (or both
 * right ones). A bumper let go at once is a tap: the next or the last
 * thing in reach, and L1's in the stance the next foe. */
#define BUMPER_TAP_MS 200u
#define SHOULDERS_RIGHT (1u << PAD_R1 | 1u << PAD_R2)
static void shoulders(u32 b)
{
    static const struct { int button; enum input_action tap; } BUMPERS[2] = {
        { PAD_R1, INPUT_PAGE_NEXT }, { PAD_L1, INPUT_PAGE_PREV }
    };
    static int was[2], taps[2];
    static u32 since[2];
    u32 now = platform_ticks();
    int i;

    for (i = 0; i < 2; i++) {
        int held = (b >> BUMPERS[i].button) & 1;

        if (held && !was[i]) {
            since[i] = now;
            taps[i] = 1;
        }
        if (i == 0 && held && (b & ~(1u << PAD_R1)) != 0) {
            taps[i] = 0;                /* it held the stance for another button */
        }
        if (!held && was[i] && taps[i] && now - since[i] <= BUMPER_TAP_MS) {
            s_pad_down |= 1u << BUMPERS[i].tap;
        }
        was[i] = held;
    }
    if (b & SHOULDERS_RIGHT) {
        s_pad_down |= 1u << INPUT_STANCE;
        if ((b & SHOULDERS_RIGHT) == SHOULDERS_RIGHT || (b & (1u << PAD_L2)) || (was[1] && now - since[1] > BUMPER_TAP_MS)) {
            s_pad_down |= 1u << INPUT_PAGE_NEXT;    /* the shield, as Page Down */
        }
    }
}

static void read_pads(void)
{
    u32 all = 0;
    struct pad_state pad;
    float mx = 0, my = 0, cx = 0, cy = 0;
    int i, analog = 0;

    s_pad_down = 0;
    memset(s_dpad, 0, sizeof(s_dpad));
    for (i = 0; i < PAD_MAX; i++) {
        float walk;
        u32 b;

        if (!platform_pad_state(i, &pad)) {
            continue;
        }
        b = pad.buttons;
        all |= b;
        if (b & (1u << PAD_A)) s_pad_down |= 1u << INPUT_CONFIRM;
        if (b & (1u << PAD_B)) s_pad_down |= 1u << INPUT_CANCEL;
        if (b & (1u << PAD_Y)) s_pad_down |= 1u << INPUT_INVENTORY;
        if (b & (1u << PAD_X)) s_pad_down |= 1u << INPUT_ATTACK;
        if (b & (1u << PAD_R3)) s_pad_down |= 1u << INPUT_TOGGLE_VIEW;
        if (b & (1u << PAD_L3)) s_pad_down |= 1u << INPUT_DEBUG;
        if (b & (1u << PAD_SELECT)) s_pad_down |= 1u << INPUT_MAP;
        if (b & (1u << PAD_START)) s_pad_down |= 1u << INPUT_MENU;
        if (!(b & SHOULDERS_RIGHT)) {     /* in the stance they are its moves */
            if (b & (1u << PAD_RIGHT)) s_pad_down |= 1u << INPUT_HERO_NEXT;
            if (b & (1u << PAD_LEFT)) s_pad_down |= 1u << INPUT_HERO_PREV;
            if (b & (1u << PAD_UP)) s_pad_down |= 1u << INPUT_HERO_ALL;
        }
        walk = stick(pad.axes[PAD_AXIS_LX], pad.axes[PAD_AXIS_LY], &mx, &my);
        analog |= walk > 0;
        if (walk >= STICK_RUN) s_pad_down |= 1u << INPUT_RUN;
        stick(pad.axes[PAD_AXIS_RX], pad.axes[PAD_AXIS_RY], &cx, &cy);
        s_dpad[0] |= (b & (1u << PAD_UP)) != 0;
        s_dpad[1] |= (b & (1u << PAD_DOWN)) != 0;
        s_dpad[2] |= (b & (1u << PAD_LEFT)) != 0;
        s_dpad[3] |= (b & (1u << PAD_RIGHT)) != 0;
        if (b != 0 || mx != 0 || my != 0 || cx != 0 || cy != 0) {
            g_input.last_device = INPUT_DEVICE_PAD;
        }
    }
    shoulders(all);
    mx += (float)(s_arrow[3] - s_arrow[2]);
    my += (float)(s_arrow[1] - s_arrow[0]);
    g_input.move_analog = analog;
    g_input.move_x = mx > 1 ? 1 : mx < -1 ? -1 : mx;
    g_input.move_y = my > 1 ? 1 : my < -1 ? -1 : my;
    g_input.camera_x = cx > 1 ? 1 : cx < -1 ? -1 : cx;
    g_input.camera_y = cy > 1 ? 1 : cy < -1 ? -1 : cy;
}

static void press_at(int x, int y)
{
    g_input.pointer_x = s_press_x = x;
    g_input.pointer_y = s_press_y = y;
    g_input.pointer_dragged = 0;
}

static int moved_from_press(int least)
{
    int dx = g_input.pointer_x - s_press_x, dy = g_input.pointer_y - s_press_y;

    return dx * dx + dy * dy >= least * least;
}

static void touches_forget(void)
{
    s_touch_down = 0;
    s_finger = s_second = s_third = NO_FINGER;
    s_touch_stance = s_touch_done = 0;
}

/* What a finger's coming down starts: the actions pressed. */
static u32 touch_down(int finger, int x, int y)
{
    if (s_finger == NO_FINGER) {
        s_finger = finger;
        s_touch_stance = s_touch_done = 0;
        s_touch_ms = platform_ticks();
        press_at(x, y);
        set_bit(&s_touch_down, INPUT_POINTER_PRIMARY, 1);
        return 1u << INPUT_POINTER_PRIMARY;
    }
    if (s_second == NO_FINGER) {
        s_second = finger;
        s_touch_stance = 1;
        press_at(x, y);
        set_bit(&s_touch_down, INPUT_STANCE, 1);
        set_bit(&s_touch_down, INPUT_POINTER_PRIMARY, 1);
        return 0;
    }
    if (s_third == NO_FINGER) {
        s_third = finger;
        set_bit(&s_touch_down, INPUT_POINTER_SECONDARY, 1);
        return 1u << INPUT_POINTER_SECONDARY;
    }
    return 0;
}

static void touch_up(int finger)
{
    if (finger == s_finger) {
        g_input.tapped = !s_touch_stance && !s_touch_done && !moved_from_press(TOUCH_STILL);
        touches_forget();
    } else if (finger == s_second) {
        s_second = NO_FINGER;
        set_bit(&s_touch_down, INPUT_POINTER_PRIMARY, 0);
    } else if (finger == s_third) {
        s_third = NO_FINGER;
        set_bit(&s_touch_down, INPUT_POINTER_SECONDARY, 0);
    }
}

int input_pointing(void)
{
    return g_input.last_device == INPUT_DEVICE_MOUSE || g_input.last_device == INPUT_DEVICE_TOUCH;
}

int input_pointer_shown(void)
{
    return g_input.last_device == INPUT_DEVICE_MOUSE
        || (g_input.last_device == INPUT_DEVICE_TOUCH
            && (s_finger != NO_FINGER || platform_ticks() - s_touch_last < TOUCH_SHOWN_MS));
}

void input_update(void)
{
    struct platform_event e;
    u32 before = g_input.down;
    u32 pressed_now = 0;

    size_t typed = 0;

    g_input.pointer_dx = 0;
    g_input.pointer_dy = 0;
    g_input.tapped = 0;
    g_input.swipe_x = g_input.swipe_y = 0;
    while (platform_poll_event(&e)) {
        int a, arrow;

        switch (e.kind) {
        case PLATFORM_EVENT_QUIT:
            pressed_now |= 1u << INPUT_QUIT;
            break;
        case PLATFORM_EVENT_KEY_DOWN:
        case PLATFORM_EVENT_KEY_UP:
            arrow = arrow_index(e.code);
            /* The other keys go with the mouse too (Ctrl and a click):
             * they do not take the pointer away. */
            if (!input_pointing() || arrow >= 0 || e.code == KEY_RETURN || e.code == KEY_SPACE) {
                g_input.last_device = INPUT_DEVICE_KEYBOARD;
            }
            if (arrow >= 0) {
                if (e.kind == PLATFORM_EVENT_KEY_DOWN && !s_arrow[arrow]) {
                    u32 t = platform_ticks();

                    s_keys_run |= arrow == s_tapped_arrow && t - s_tapped_ms <= DOUBLE_TAP_MS;
                    s_tapped_arrow = arrow;
                    s_tapped_ms = t;
                }
                s_arrow[arrow] = e.kind == PLATFORM_EVENT_KEY_DOWN;
                s_keys_run &= s_arrow[0] || s_arrow[1] || s_arrow[2] || s_arrow[3];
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
                    if (a == INPUT_POINTER_PRIMARY) {
                        press_at(e.x, e.y);
                        g_input.tapped = 1;
                    }
                }
            }
            break;
        case PLATFORM_EVENT_TOUCH_DOWN:
            g_input.last_device = INPUT_DEVICE_TOUCH;
            s_touch_last = platform_ticks();
            pressed_now |= touch_down(e.code, e.x, e.y);
            break;
        case PLATFORM_EVENT_TOUCH_MOVE:
            g_input.last_device = INPUT_DEVICE_TOUCH;
            s_touch_last = platform_ticks();
            /* In the stance the second finger is the pointer. */
            if (e.code == (s_touch_stance ? s_second : s_finger) && e.code != NO_FINGER) {
                g_input.pointer_dx += e.x - g_input.pointer_x;
                g_input.pointer_dy += e.y - g_input.pointer_y;
                g_input.pointer_x = e.x;
                g_input.pointer_y = e.y;
            }
            break;
        case PLATFORM_EVENT_TOUCH_UP:
            s_touch_last = platform_ticks();
            touch_up(e.code);
            break;
        case PLATFORM_EVENT_TEXT:
            if (e.code >= TYPED_FIRST && e.code <= TYPED_LAST && typed < INPUT_TYPED_MAX) {
                g_input.typed[typed++] = (char)e.code;
            }
            break;
        case PLATFORM_EVENT_FOCUS_LOST:
            s_keys_down = 0;
            s_mouse_down = 0;
            touches_forget();
            memset(s_arrow, 0, sizeof(s_arrow));
            s_keys_run = 0;
            break;
        default:
            break;
        }
    }
    g_input.typed[typed] = 0;
    read_pads();
    if (s_finger != NO_FINGER && !s_touch_stance && !s_touch_done) {
        if (moved_from_press(TOUCH_STILL)) {
            s_touch_done = 1;           /* a drag */
        } else if (platform_ticks() - s_touch_ms >= TOUCH_HOLD_MS) {
            s_touch_done = 1;
            pressed_now |= 1u << INPUT_INVENTORY;
        }
    }
    g_input.down = s_keys_down | s_mouse_down | s_touch_down | s_pad_down | (s_keys_run ? 1u << INPUT_RUN : 0);
    if (input_down(INPUT_STANCE) && input_down(INPUT_POINTER_PRIMARY) && !g_input.pointer_dragged
        && moved_from_press(SWIPE)) {
        float dx = (float)(g_input.pointer_x - s_press_x), dy = (float)(g_input.pointer_y - s_press_y);
        float length = sqrtf(dx * dx + dy * dy);

        g_input.swipe_x = dx / length;
        g_input.swipe_y = dy / length;
        g_input.pointer_dragged = 1;
    }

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
