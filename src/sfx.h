/*
 * sfx.h - sound effects: the sound events of sound/sfxdefs.SCT and the
 * engine functions that play them (the original's sfx_res.c and
 * sevent.c, silver.exe 0x00410AD0 .. 0x004132A4).
 *
 * sfxdefs.SCT's entry 0 points script variable 14 at a table of 85 sound
 * lists, one a race of characters (0 the general sounds, 4 the people
 * of Verdante's docks, ...). A list is a NULL ended array of events,
 * and the scripts name an event by its list and its place in it, from
 * 1. An event is a run of 0x18 byte entries (sfx.c). f189 loads a
 * list's samples for the scene; f162 plays an event and returns the
 * sound's handle, which the scripts pass back to change its volume or
 * pan, fade it or stop it.
 *
 * Twelve sounds play at once, on twelve channels. A handle is the tick
 * count when it started, times 16, plus its channel from 1.
 */

#ifndef SLV_SFX_H
#define SLV_SFX_H

/* The channels, on mixer voices 0 .. SFX_CHANNELS - 1 (0x005D8120: the
 * Miles sample handles). */
#define SFX_CHANNELS 12

/* A new game: loads sound/sfxdefs.SCT, its general sounds, and gives the
 * scripts the sound functions (silver.exe 0x00412C90). 0 when it
 * cannot; the game then plays no effects. */
int sfx_load_defs(void);

/* silver.exe 0x00410E74 sfx_play(number, 0, 0, 0): an event of the
 * engine's own list, not placed. */
s32 sfx_play(int number);

/* silver.exe 0x00410E74 sfx_play(number, object, race, 0): an event of
 * a list (race), `object` -1 for ever. The handle, 0 for none. */
s32 sfx_play_race(int number, s32 object, int race);

/* silver.exe 0x00413044 sfx_load_race, 0x004130B0 sfx_free_race: a
 * list's samples loaded or freed. */
void sfx_race(int race, int load);

/* The options' effects volume (g_options) to every sound playing. */
void sfx_options_volume(void);

/* silver.exe 0x0041188C sfx_set_volume (SetSfxVolume), 0 .. 127. */
void sfx_set_volume(s32 handle, int volume);

/* One logic tick of the waiting sound events (0x00411E9C). */
void sfx_events_tick(void);

/* Once a frame, after `ticks` logic ticks: fades, and sounds that
 * follow a place (0x00412578). */
void sfx_update(int ticks);

/* Leaving a scene: stops every sound (0x00412434), drops the waiting
 * events and the scene's lists (0x00412DB0). */
void sfx_leave_scene(void);

/* Leaving the game: frees everything, sfxdefs too. */
void sfx_shutdown(void);

/* `--sounds`: decodes every .wav and plays no sound: checks that every
 * event of sfxdefs.SCT names a sample there is. 0 when all are good. */
int sfx_check(void);

#endif /* SLV_SFX_H */
