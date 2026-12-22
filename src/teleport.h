/*
 * teleport.h - the heroes' teleports (teleport.c in the original).
 *
 * Engine function 153 (0x00536AA0) makes a "hero teleport" object, its
 * +0x64 the kind, +0x68 the script's data, +0x6C the next point, and
 * its routine (0x00536D84) checks the heroes each tick. A hero that is
 * not busy (0x004E40F8) and is within the radius of one point
 * (0x00432238) is sent to the other:
 *
 *   kind 1, data {&point A, radius, &point B}: a hero at A goes to B,
 *   one at B to A (whole numbers x y z). Once there it waits until it
 *   has left that point's radius (0x00537E40) before it can go again.
 *   kind 0, data +0x08 a count and +0x0C a list of points: each hero
 *   sent goes to the next point of the list in turn, and is free again at
 *   once.
 *
 * The hero (0x00537544) plays general animation 0, takes state 21 and
 * the effect scripts of 0x00592AD8 +0x44 (+0x4C with +0x18 bit 6) out
 * and +0x40 (+0x3C) in; it is moved at the effect's signal (0x0053773C,
 * 0x0053798C, state 22) and freed at the end (0x00537B8C). Ours moves
 * it at once: the effect scripts are not done.
 */

#ifndef SLV_TELEPORT_H
#define SLV_TELEPORT_H

void teleport_init_natives(void);

/* Once a logic tick, after the walks. */
void teleport_tick(void);

/* The scene is left: its teleports go. */
void teleport_leave_scene(void);

#endif
