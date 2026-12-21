/*
 * debugmenu.c - ours: a menu for testing (debugmenu.h).
 */

#include "debugmenu.h"
#include "input.h"
#include "piemenu.h"
#include "player.h"
#include "screen.h"

enum entry { ENTRY_FREE_CAMERA, ENTRY_WHERE, ENTRY_COUNT };

#define MENU_X 16                       /* ours: from the view's top left */
#define MENU_Y 16
#define LINE_HEIGHT 12

static struct {
    int open;
    int focus;
    int free_camera;
} s;

int debugmenu_is_open(void)
{
    return s.open;
}

int debugmenu_free_camera(void)
{
    return s.free_camera;
}

int debugmenu_frame(void)
{
    if (input_pressed(INPUT_DEBUG)) {
        s.open = !s.open;
        return 1;
    }
    if (!s.open) {
        return 0;
    }
    if (input_pressed(INPUT_CANCEL)) {
        s.open = 0;
    } else if (input_pressed(INPUT_UP)) {
        s.focus = (s.focus + ENTRY_COUNT - 1) % ENTRY_COUNT;
    } else if (input_pressed(INPUT_DOWN)) {
        s.focus = (s.focus + 1) % ENTRY_COUNT;
    } else if (input_pressed(INPUT_CONFIRM)) {
        if (s.focus == ENTRY_FREE_CAMERA) {
            s.free_camera = !s.free_camera;
        } else if (s.focus == ENTRY_WHERE) {
            player_log_where(-1);
        }
    }
    return 1;
}

void debugmenu_draw(void)
{
    static const char *const NAMES[ENTRY_COUNT] = { "FREE CAMERA", "WHERE" };
    int x = g_screen.origin_x + MENU_X, i;

    if (!s.open) {
        return;
    }
    piemenu_small_text("DEBUG", x, MENU_Y, 0);
    for (i = 0; i < ENTRY_COUNT; i++) {
        int y = MENU_Y + (i + 1) * LINE_HEIGHT;

        piemenu_small_text(i == s.focus ? ">" : " ", x, y, 0);
        piemenu_small_text(NAMES[i], x + 12, y, 0);
        if (i == ENTRY_FREE_CAMERA) {
            piemenu_small_text(s.free_camera ? "ON" : "OFF", x + 100, y, 0);
        }
    }
}
