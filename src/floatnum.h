/*
 * floatnum.h - the numbers that float over a character: what a blow
 * took, what food or a potion gave (silver.exe panel.c's "DamageRoll",
 * 0x00455DE4).
 */

#ifndef SLV_FLOATNUM_H
#define SLV_FLOATNUM_H

/* A blow took `amount` off the character at a pool index: its colour
 * says how much of its hit points is left (0x0048B690), and a critical
 * one bursts. */
void floatnum_hit(int index, int amount, int critical);

/* It was given hit points, or magic. */
void floatnum_healed(int index, int amount);
void floatnum_magic(int index, int amount);

/* Once a logic tick; and over the scene. */
void floatnum_tick(void);
void floatnum_draw(void);

void floatnum_leave_scene(void);

#endif
