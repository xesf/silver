/*
 * lift.h - lifts and rafts (lift.c in the original): an object the
 * scripts move to a point at a steady speed, and the characters riding
 * it.
 *
 * Engine function 148 (0x00514920) moves an object: it flies (flags
 * +0x22 bit 4, movement +0xF8 set, no zone at +0x44), its velocity goes
 * in movement +0x58, its ticks left in the statistics' +0x64, and its
 * routine becomes 0x00514B24, which steps it each tick and gives it
 * back the stand routine (0x004C73A0) when it gets there.
 *
 * Engine function 225 (0x0051417C) puts a rider on one: part +0x80's
 * +0x3C names the lift, the rider's offset from the lift's point goes
 * in movement +0x00, and its routine 0x00514480 keeps it there each
 * tick until engine function 252 (0x005147E0) takes it off. The lift's
 * point is its model's second bone; ours takes the lift's position,
 * the same while the bone does not move on its own.
 */

#ifndef SLV_LIFT_H
#define SLV_LIFT_H

void lift_init_natives(void);

/* Once a logic tick, after the walks: the lifts move, their riders
 * with them. */
void lift_tick(void);

/* The scene is left: no lift moves. */
void lift_leave_scene(void);

/* A lift that is a model of its own, by its number: its model, place,
 * animation (or NULL) and frame. 0 when there is none. */
struct anim;
#define LIFT_VIEWS 2
int lift_view(int i, const char **name, float at[3], const struct anim **anim, float *frame);

#endif
