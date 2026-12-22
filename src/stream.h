/*
 * stream.h - music and speech, the long sounds the original plays as
 * Miles streams (silver.exe 0x0046A114 .. 0x0046B114).
 *
 * The music is a table built into the program (0x00563244): a name in
 * sound/, how loud it plays, and how it goes on. Some tracks come in two
 * parts: the first plays once, and the second follows it and loops. The
 * scripts start a track by name (function 200), fade it out (88) or up
 * (90), pause it (270) and go on (61). One track plays at a time; a
 * 60 Hz timer moves its volume.
 *
 * Speech is one stream more. While it plays, the music goes down.
 */

#ifndef SLV_STREAM_H
#define SLV_STREAM_H

/* A new game: gives the scripts the music functions. */
void stream_init(void);

/* Once a frame, `ms` after the last: the fade timer, and a track's
 * second part when the first ends. */
void stream_update(int ms);

/* Starts track `name` (function 200, 0x0046A114); 0 when it is the
 * track playing, not in the table, or not in the data. */
int stream_play_music(const char *name);

/* Plays speech file `path` (0x0046A588, which names it
 * SILVER\LEVELS\<level>\<name>.WAV); 0 when it cannot. */
int stream_play_speech(const char *path);

/* Ours: the speech ends here, its line skipped. */
void stream_stop_speech(void);

/* The speech's length in ms, 0 when none plays: a game without sound
 * output times its lines by it (ours). */
int stream_speech_ms(void);

/* 1 when no speech plays (0x0046A6A0). */
int stream_speech_done(void);

/* Pauses every sound, or goes on (0x0046ADDC: the game's menu and a
 * window put behind others). */
void stream_pause_all(int pause);

/* The options' volumes (g_options) to the music playing: `sfx` 1 for
 * the effects' slider, 0 the music's. */
void stream_options_music_volume(int sfx);

/* The options' speech volume to the line playing. */
void stream_options_speech_volume(void);

/* Stops the music and the speech (function 292, 0x0046A7E8). */
void stream_stop_all(void);

/* Leaving the game: stops and frees everything. */
void stream_shutdown(void);

/* --sounds: opens every track of the music table; 0 when one is
 * missing or damaged. Prints a line. */
int stream_check(void);

#endif
