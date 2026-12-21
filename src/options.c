/*
 * options.c - the player's options (options.h).
 */

#include "options.h"
#include "screen.h"
#include "sfx.h"
#include "stream.h"

/* silver.exe 0x00569DC4: the values the game starts with. */
struct options g_options = {
    240, 240, 240,                      /* the volumes */
    OPTIONS_BRIGHTNESS_NORMAL,
    1,                                  /* MENU_SET: YES */
    1,                                  /* AUTO_RAN: YES */
    OPTIONS_DIALOG_SPEECH,
    1,                                  /* ENERGY: BATTLES */
    0                                   /* LFTMOUSE: NO */
};

/* silver.exe 0x00532C90 */
void options_set_sfx_volume(int volume)
{
    g_options.sfx_volume = volume;
    stream_options_music_volume(1);
    sfx_options_volume();
}

/* silver.exe 0x00532D80 */
void options_set_music_volume(int volume)
{
    g_options.music_volume = volume;
    stream_options_music_volume(0);
}

/* silver.exe 0x00532DE0 */
void options_set_speech_volume(int volume)
{
    g_options.speech_volume = volume;
    stream_options_speech_volume();
}

/* silver.exe 0x00532E34, with 0x0050A00C */
void options_set_brightness(int level)
{
    if (level < 0) {
        level = 0;
    }
    if (level > OPTIONS_BRIGHTNESS_MAX) {
        level = OPTIONS_BRIGHTNESS_MAX;
    }
    g_options.brightness = level;
    screen_set_brightness(level);
}
