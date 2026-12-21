/*
 * options.h - the player's options: the PREFS and SOUND pages' values
 * (silver.exe 0x00569DC4 .. 0x00569DE4), and what changing them does.
 *
 * The menu's sliders and choices write these; the sounds, the music,
 * the speech and the palette read them.
 */

#ifndef SLV_OPTIONS_H
#define SLV_OPTIONS_H

#include "silver.h"

#define OPTIONS_VOLUME_MAX 255          /* the volume sliders' max */
#define OPTIONS_BRIGHTNESS_MAX 10       /* 0x0050A00C keeps it to 0 .. 10 */
#define OPTIONS_BRIGHTNESS_NORMAL 5     /* 1.0 in the gamma table (0x00568780) */

/* COM_DIA's values: how the characters' lines come. */
#define OPTIONS_DIALOG_TEXT 1           /* COM_TEXT */
#define OPTIONS_DIALOG_SPEECH 2         /* COM_SPE */

struct options {
    int sfx_volume;         /* 0x00569DC4 SFX_VOL, 0 .. 255 */
    int music_volume;       /* 0x00569DC8 MUS_VOL */
    int speech_volume;      /* 0x00569DCC SPEC_VOL */
    int brightness;         /* 0x00569DD0 BRIGHT, 0 .. 10 */
    int menu_set;           /* 0x00569DD4 MENU_SET: NO 0, YES 1 (read by piemenu_input) */
    int auto_ran;           /* 0x00569DD8 AUTO_RAN: NO 0, YES 1 (read by 0x00508214) */
    int dialog;             /* 0x00569DDC COM_DIA: OPTIONS_DIALOG_* */
    int energy;             /* 0x00569DE0 ENERGY: ALWAYS 0, BATTLES 1 (read by 0x004543CC) */
    int left_mouse;         /* 0x00569DE4 LFTMOUSE: NO 0, YES 1 */
    int language;           /* ours: platform_language()'s index */
    int subtitles;          /* ours: 1 shows the text with the speech */
};

extern struct options g_options;

/* silver.exe 0x00532C90: the effects' volume, to every sound playing. */
void options_set_sfx_volume(int volume);

/* silver.exe 0x00532D80: the music's volume, to the music playing. */
void options_set_music_volume(int volume);

/* silver.exe 0x00532DE0: the speech's volume, to the line playing. */
void options_set_speech_volume(int volume);

/* silver.exe 0x00532E34 (0x0050A00C): the brightness, to the palette. */
void options_set_brightness(int level);

/* Ours: the language (an index of platform_language_count()), kept in
 * the settings file. The texts and fonts already loaded stay: the menu
 * asks options_language_changed() and loads its own again. */
void options_set_language(int index);

/* Ours: the text with the speech (1) or not (0), kept in the settings. */
void options_set_subtitles(int on);

/* 1 once after a change of language. */
int options_language_changed(void);

/* Ours: the settings file (settings.txt in the save folder): the
 * language, as language=<folder>. Reading it sets the language. */
void options_load_settings(void);
void options_save_settings(void);

#endif /* SLV_OPTIONS_H */
