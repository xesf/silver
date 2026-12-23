/*
 * linux.h - between the Linux backend's files: linux.c (X11, ALSA, the
 * start) and linux_pads.c (evdev gamepads).
 */

#ifndef SLV_LINUX_H
#define SLV_LINUX_H

/* Reads what the pads sent, and looks for new ones every 2 s. Called
 * with the window's events. */
void linux_pads_update(void);

/* Whether the window has the keyboard: pads count only while it does. */
void linux_pads_focus(int focused);

#endif /* SLV_LINUX_H */
