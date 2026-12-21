/*
 * debugmenu.h - ours: a menu for testing, not in the original. F1 or
 * the left stick's click (INPUT_DEBUG) opens it over the scene and the
 * game waits; up and down pick an entry, confirm changes it, cancel or
 * INPUT_DEBUG again closes it.
 *
 *   FREE CAMERA  the stick, arrows and a drag move the view while no
 *                hero is followed (off: the view stays)
 *   WHERE        the hero, the characters and the doors to the log
 */

#ifndef SLV_DEBUGMENU_H
#define SLV_DEBUGMENU_H

int debugmenu_is_open(void);

/* Once a frame in the game: opens, steers and closes it. 1 while it
 * is open (the game then waits). */
int debugmenu_frame(void);

/* Draws it over the scene. */
void debugmenu_draw(void);

/* Whether the free camera is on. */
int debugmenu_free_camera(void);

#endif /* SLV_DEBUGMENU_H */
