/*
 * gameover.c - the end of the game when no hero stands (gameover.h).
 */

#include <string.h>

#include "control.h"
#include "font.h"
#include "gameover.h"
#include "screen.h"
#include "sfx.h"

#define GAMEOVER_RACE 0x1A              /* its sounds' list */
#define SOUND_LOOP 1                    /* for ever, at SOUND_LOOP_VOLUME */
#define SOUND_LOOP_VOLUME 0x2D
#define SOUND_AGAIN 2                   /* every SOUND_AGAIN_TICKS */
#define SOUND_AGAIN_TICKS 300
#define SOUND_FOREVER (-1)
#define CONTROL_NONE 0                  /* control_set's mode (0x00534F8C) */
#define FONT_NAME "FONT"                /* bank 22 (0x005D6FA8 +0x58) */
#define WORDS "Game Over"               /* 0x00588684 */
#define WORDS_X 320                     /* its middle; 640 x 480 */
#define WORDS_Y 240

/* The states of 0x005351CC, with their waits. The fades take a step a
 * tick (ours: 0x0050A7AC's steps are taken as ticks, not checked). */
enum {
    WAIT_RED = 1,                       /* 240 ticks, then fades to the reds over 256 */
    FADING_RED,                         /* then 60 */
    WAIT_BLACK,                         /* then fades to black over 128 */
    FADING_BLACK,                       /* then 60 */
    WAIT_WORDS,                         /* the scene goes, the words fade in over 128 */
    FADING_IN,                          /* then 360 */
    SHOWING,                            /* then fades out over 128 */
    FADING_OUT,
    OVER
};
#define FIRST_WAIT 240
#define SHORT_WAIT 60
#define WORDS_WAIT 360
#define FADE_RED_STEPS 256
#define FADE_STEPS 128

static struct {
    int state;                          /* 0: not running */
    int wait;                           /* +0x64 */
    int sound_wait;                     /* +0x68 */
    int scene_gone;
    int captured;                       /* the scene's palette taken (0x005350E1) */
    u8 from[768], to[768], now[768];
    int fade, fade_steps;               /* the fade's step and length; 0 when none */
    int to_scene;                       /* the fade goes to the scene's palette */
    u8 scene[768];
    struct font font;
    int font_loaded;
} s;

static void fade(const u8 *to, int steps)
{
    memcpy(s.from, s.now, sizeof(s.from));
    memcpy(s.to, to, sizeof(s.to));
    s.fade = 0;
    s.fade_steps = steps;
}

static void fade_step(void)
{
    int i;

    if (s.fade_steps == 0) {
        return;
    }
    s.fade++;
    for (i = 0; i < 768; i++) {
        s.now[i] = (u8)(s.from[i] + (s.to[i] - s.from[i]) * s.fade / s.fade_steps);
    }
    if (s.fade >= s.fade_steps) {
        s.fade_steps = 0;
    }
}

static int fading(void)
{
    return s.fade_steps != 0;
}

void gameover_start(void)
{
    s32 handle;

    if (s.state != 0) {
        return;
    }
    memset(&s, 0, sizeof(s));
    s.state = WAIT_RED;
    s.wait = FIRST_WAIT;
    s.sound_wait = SOUND_AGAIN_TICKS;
    control_set(CONTROL_NONE);
    sfx_race(GAMEOVER_RACE, 1);
    handle = sfx_play_race(SOUND_LOOP, SOUND_FOREVER, GAMEOVER_RACE);
    sfx_set_volume(handle, SOUND_LOOP_VOLUME);
    slv_log("Game Over\n");
}

int gameover_active(void)
{
    return s.state != 0;
}

int gameover_scene_gone(void)
{
    return s.scene_gone;
}

void gameover_palette(const u8 *scene, u8 out[768])
{
    if (!s.captured) {
        s.captured = 1;
        memcpy(s.scene, scene, sizeof(s.scene));
        memcpy(s.now, scene, sizeof(s.now));
    }
    memcpy(out, s.now, 768);
}

/* silver.exe 0x005351CC */
int gameover_tick(void)
{
    static const u8 black[768];
    u8 red[768];
    int i;

    if (s.state == 0) {
        return 0;
    }
    if (s.sound_wait-- == 0) {
        sfx_play_race(SOUND_AGAIN, 0, GAMEOVER_RACE);
        s.sound_wait = SOUND_AGAIN_TICKS;
    }
    fade_step();
    switch (s.state) {
    case WAIT_RED:
        if (s.wait-- == 0 && s.captured) {
            for (i = 0; i < 768; i += 3) {      /* the reds alone (0x0053511C) */
                red[i] = s.scene[i];
                red[i + 1] = 0;
                red[i + 2] = 0;
            }
            fade(red, FADE_RED_STEPS);
            s.state = FADING_RED;
        }
        break;
    case FADING_RED:
        if (!fading()) {
            s.wait = SHORT_WAIT;
            s.state = WAIT_BLACK;
        }
        break;
    case WAIT_BLACK:
        if (s.wait-- == 0) {
            fade(black, FADE_STEPS);
            s.state = FADING_BLACK;
        }
        break;
    case FADING_BLACK:
        if (!fading()) {
            s.wait = SHORT_WAIT;
            s.state = WAIT_WORDS;
        }
        break;
    case WAIT_WORDS:
        if (s.wait-- == 0) {
            s.scene_gone = 1;
            memset(s.now, 0, sizeof(s.now));
            fade(s.scene, FADE_STEPS);
            s.state = FADING_IN;
        }
        break;
    case FADING_IN:
        if (!fading()) {
            s.wait = WORDS_WAIT;
            s.state = SHOWING;
        }
        break;
    case SHOWING:
        if (s.wait-- == 0) {
            fade(black, FADE_STEPS);
            s.state = FADING_OUT;
        }
        break;
    case FADING_OUT:
        if (!fading()) {
            s.state = OVER;
        }
        break;
    default:
        sfx_race(GAMEOVER_RACE, 0);
        gameover_reset();
        return 1;
    }
    return 0;
}

void gameover_draw(void)
{
    if (!s.scene_gone) {
        return;
    }
    if (!s.font_loaded) {
        s.font_loaded = font_load(&s.font, FONT_NAME) ? 1 : -1;
    }
    screen_clear(0);
    if (s.font_loaded > 0) {
        font_draw(&s.font, WORDS, g_screen.fixed_x + WORDS_X - font_width(&s.font, WORDS) / 2, WORDS_Y, 0,
                  g_screen.pixels, g_screen.width, 0, 0, g_screen.width, g_screen.height);
    }
}

void gameover_reset(void)
{
    if (s.font_loaded > 0) {
        font_free(&s.font);
    }
    memset(&s, 0, sizeof(s));
}
