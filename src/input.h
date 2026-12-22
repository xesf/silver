/*
 * input.h - actions from every kind of input.
 *
 * The original reads DirectInput's mouse and keyboard, and its whole game
 * (walking, picking up, the mouse gesture combat) is driven by the mouse.
 * Here every device feeds one set of actions and two vectors, and the game
 * reads only those, never a key code or a pad button:
 *
 *   - pointer devices (mouse, touch) give a position and two buttons;
 *   - direct devices (gamepad, keyboard) give a movement vector, a camera
 *     vector and verbs. No mouse pointer is emulated (docs/controls.md).
 *
 * The device used last decides what the screen shows: the pointer for the
 * mouse and touch, the mark over the focused thing for the others.
 */

#ifndef SLV_INPUT_H
#define SLV_INPUT_H

#include "platform.h"

enum input_device {
    INPUT_DEVICE_MOUSE,
    INPUT_DEVICE_TOUCH,
    INPUT_DEVICE_KEYBOARD,
    INPUT_DEVICE_PAD
};

enum input_action {
    INPUT_POINTER_PRIMARY,      /* left click, tap */
    INPUT_POINTER_SECONDARY,    /* right click */

    INPUT_CONFIRM,
    INPUT_CANCEL,

    /* Steps for menus and lists, from the left stick, the d-pad or the
     * arrows: pressed when the direction is taken, then again every
     * INPUT_REPEAT_MS while it is held. */
    INPUT_UP,
    INPUT_DOWN,
    INPUT_LEFT,
    INPUT_RIGHT,

    INPUT_INVENTORY,            /* the item ring (the pie): Y, Tab */
    INPUT_ATTACK,               /* an attack: X (pad and key) */
    INPUT_STANCE,               /* held: the combat stance, R2, Shift or Ctrl (the original's) */

    INPUT_TOGGLE_VIEW,          /* wide <-> 4:3 with bars */
    INPUT_TOGGLE_FULLSCREEN,
    INPUT_SCREENSHOT,
    INPUT_QUIT,                 /* the window was closed */

    INPUT_MAP,                  /* the map of Jarrah: M, Select */
    INPUT_ERASE,                /* Backspace: a typed name's last letter */
    INPUT_DEBUG,                /* ours: the debug menu, F1, the left stick's click */

    INPUT_MENU,                 /* the game's menu: Start, Escape */

    /* The heroes (the original's keys; the pad's d-pad in play). */
    INPUT_HERO_NEXT,            /* Tab, d-pad right */
    INPUT_HERO_PREV,            /* ours: d-pad left */
    INPUT_HERO_ALL,             /* the original's '"' (here ' with or without Shift), d-pad up */
    INPUT_HERO_1,               /* keys 1 to 3 */
    INPUT_HERO_2,
    INPUT_HERO_3,

    INPUT_PAGE_NEXT,            /* viewer: the next scene */
    INPUT_PAGE_PREV,

    INPUT_RUN,                  /* held: the walk is a run: the stick pushed fully, an arrow pressed twice */

    INPUT_ACTION_COUNT
};

#define INPUT_REPEAT_DELAY_MS 400
#define INPUT_REPEAT_MS 120
#define INPUT_TYPED_MAX 16

SLV_STATIC_ASSERT(INPUT_ACTION_COUNT <= 32, input_actions_fit_a_mask);

struct input_state {
    u32 down;       /* bit (1 << enum input_action): held now */
    u32 pressed;    /* went down this frame */
    u32 released;   /* went up this frame */

    int pointer_x, pointer_y;   /* frame pixels */
    int pointer_dx, pointer_dy; /* movement this frame while a button is held */

    /* -1 .. 1 each, dead zone applied: the left stick, d-pad or arrows,
     * and the right stick. */
    float move_x, move_y;
    float camera_x, camera_y;
    int move_analog;    /* move_x, move_y came from a stick, not only from
                         * the d-pad or arrows (four directions) */

    enum input_device last_device;

    /* The pointer's own verbs (docs/controls.md): a click, or a finger
     * lifted where it came down; and, in the stance, a drag: its
     * direction on the screen (a unit vector), the frame it is made.
     * `pointer_dragged`: the button held now has made one. */
    int tapped;
    float swipe_x, swipe_y;
    int pointer_dragged;

    /* The letters typed this frame (a save's name), printable ASCII: the
     * game's fonts have no others. Ours. */
    char typed[INPUT_TYPED_MAX + 1];
};

extern struct input_state g_input;

/* Reads every pending event and the pads; updates g_input. */
void input_update(void);

/* Whether the player points at things: the mouse or touch was used last. */
int input_pointing(void);

/* Whether the pointer is shown: with the mouse, and with touch while a
 * finger is down and a moment after. */
int input_pointer_shown(void);

static inline int input_pressed(enum input_action a)
{
    return (g_input.pressed >> a) & 1;
}

static inline int input_down(enum input_action a)
{
    return (g_input.down >> a) & 1;
}

#endif /* SLV_INPUT_H */
