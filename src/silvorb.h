/*
 * silvorb.h - Silver's orb in his throne room (silver.exe silv_orb.c):
 * it is each of the eight elements in turn, and only that element hurts
 * it. Beaten as the last, light, it bursts.
 */
#ifndef SLV_SILVORB_H
#define SLV_SILVORB_H

#include "silver.h"

/* silver.exe 0x0053DBB0, start state 19: a character (its pool index)
 * is the orb. */
void silvorb_start(int index);

/* Whether a character (its address) is the orb. */
int silvorb_is(u32 address);

/* The item index of the orb whose element hurts it now, or -1 (no orb
 * here, or it bursts); *index its pool index. */
int silvorb_element(int *index);

/* silver.exe 0x0053E470: it has no hit points left. 1: it goes on as
 * the next element, or bursts by itself. */
int silvorb_beaten(u32 address);

/* Once a logic tick. */
void silvorb_tick(void);
void silvorb_leave_scene(void);

/* Draws the light that swells as it bursts. */
struct camera;
struct render3d_target;
void silvorb_draw(const struct camera *cam, struct render3d_target *target);

#endif
