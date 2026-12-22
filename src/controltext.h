/*
 * controltext.h - ours: Grandad's lessons tell the player's own controls.
 *
 * Seven lines of Davhouse (and seven for a left-handed mouse) say which
 * keys and buttons make a move, for a mouse with Ctrl. They are the only
 * ones in the game's dialogue. With a gamepad, the keys or touch these say
 * it for that; with a mouse the game's own do, with Shift for Ctrl
 * where the system keeps Ctrl (platform_ctrl_is_taken).
 */
#ifndef SLV_CONTROLTEXT_H
#define SLV_CONTROLTEXT_H

#include "input.h"

/* What the line with this key says to a player with `device`: `text`
 * itself when it names no controls, else a text good until the next
 * call, in the language in use. */
const char *controltext(const char *key, const char *text, enum input_device device);

/* --control-texts: every language's texts, written out; 0 when each
 * fits the box. */
int controltext_check(void);

#endif
