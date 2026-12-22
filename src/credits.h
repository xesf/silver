/*
 * credits.h - the credits at the game's end (game state 14).
 *
 * silver.exe 0x00540CD4 runs them: a script of lines (0x0056BFC4)
 * scrolls up over a black screen at 0.3 pixels a frame, and the line
 * that brings a picture fades the last one out and the new one in. The
 * pictures are levels/credit/<name>, .RAW images (background.h). Then
 * the game is left for the main menu (game state 5).
 *
 * The lines' text is in the program, not in the player's files; ours
 * keeps it in credits.c.
 */

#ifndef SLV_CREDITS_H
#define SLV_CREDITS_H

#include "silver.h"

/* Starts the credits: the music, a black screen. `fixed` is fixed.pal's
 * first 32 colours, the text's. */
void credits_start(const u8 *fixed);

/* A tick: 1 while they run, 0 when they ended or were skipped. */
int credits_tick(int skip);

void credits_free(void);

/* make check: loads every picture, prints a line, and answers how many
 * would not load. */
int credits_check(void);

#endif
