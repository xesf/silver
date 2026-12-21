/*
 * options.c - the player's options (options.h).
 */

#include <stdio.h>
#include <string.h>

#include "options.h"
#include "platform.h"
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
    0,                                  /* LFTMOUSE: NO */
    0,                                  /* the data folder's language */
    1                                   /* ours: the text shows with the speech, as the portraits do */
};

#define SETTINGS_FILE "settings.txt"    /* ours */
#define SETTING_LANGUAGE "language="
#define SETTING_SUBTITLES "subtitles="

static int s_language_changed;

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

void options_set_language(int index)
{
    if (index < 0 || index >= platform_language_count()) {
        return;
    }
    platform_set_language(platform_language_folder(index));
    g_options.language = platform_language();
    s_language_changed = 1;
    options_save_settings();
}

void options_set_subtitles(int on)
{
    g_options.subtitles = on != 0;
    options_save_settings();
}

int options_language_changed(void)
{
    int changed = s_language_changed;

    s_language_changed = 0;
    return changed;
}

void options_load_settings(void)
{
    char path[1200], line[256];
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", platform_save_dir(), SETTINGS_FILE);
    f = fopen(path, "r");
    if (f == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, SETTING_LANGUAGE, strlen(SETTING_LANGUAGE)) == 0
            && !platform_set_language(line + strlen(SETTING_LANGUAGE))) {
            slv_log("%s: no language %s here\n", SETTINGS_FILE, line + strlen(SETTING_LANGUAGE));
        } else if (strncmp(line, SETTING_SUBTITLES, strlen(SETTING_SUBTITLES)) == 0) {
            g_options.subtitles = line[strlen(SETTING_SUBTITLES)] != '0';
        }
    }
    fclose(f);
    g_options.language = platform_language();
}

void options_save_settings(void)
{
    char path[1200];
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", platform_save_dir(), SETTINGS_FILE);
    f = fopen(path, "w");
    if (f == NULL) {
        slv_log("cannot write %s\n", path);
        return;
    }
    fprintf(f, "%s%s\n", SETTING_LANGUAGE, platform_language_folder(platform_language()));
    fprintf(f, "%s%d\n", SETTING_SUBTITLES, g_options.subtitles);
    fclose(f);
}
