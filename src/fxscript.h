/*
 * fxscript.h - the scripted effects (silver.exe fxscript.c): lists of
 * timed operations that hurt, fire, sound and draw, from the tables of
 * chars/fxscrdef.SCT, at a point or on a character.
 */
#ifndef SLV_FXSCRIPT_H
#define SLV_FXSCRIPT_H

#include "silver.h"

/* The tables, by the script variable that holds each (fxscrdef.SCT).
 * No names in the original; 7 is the bosses'. */
#define FXSCRIPT_TABLE_0 56             /* 0x00592AEC */
#define FXSCRIPT_TABLE_1 57             /* 0x00592AE0 */
#define FXSCRIPT_TABLE_3 59             /* 0x00592AD4 */
#define FXSCRIPT_TABLE_4 60             /* 0x00592ADC */
#define FXSCRIPT_TABLE_5 61             /* 0x00592AD0 */
#define FXSCRIPT_TABLE_2 58             /* 0x00592AE4 */
#define FXSCRIPT_TABLE_6 64             /* 0x00592AD8, the characters' */
#define FXSCRIPT_APPEAR 6               /* of it: from see-through to solid */
#define FXSCRIPT_VANISH 8
#define FXSCRIPT_TABLE_7 71             /* 0x00592AE8 */

/* silver.exe 0x00437CE8 fxscript_new: starts effect `index` of the
 * table in variable `table` at a point, by a character (its pool index)
 * or by none (-1). `at` NULL: at the character. 0 when it cannot. */
int fxscript_start(int table, int index, const float at[3], int caster);

/* The same on a target: operation 20 hits it. */
int fxscript_start_on(int table, int index, const float at[3], int caster, int target);

/* The same, made by the end of a shot of `kind`: its areas spare whom
 * the shot itself just hit (0x006919E4, 0x0043A74F). */
int fxscript_start_shot(int table, int index, const float at[3], int caster, int kind);

/* Once a logic tick: they go on. */
void fxscript_tick(void);

/* The scene ends: they go. */
void fxscript_leave_scene(void);

/* Engine function 246 registered, and taken away. */
void fxscript_init_natives(void);
void fxscript_free(void);

#endif
