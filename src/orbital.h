/*
 * orbital.h - the area spells that circle their caster (silver.exe
 * areattak.c, 0x00516B88): earth's three rocks and lightning's two
 * balls, at level 1.
 */
#ifndef SLV_ORBITAL_H
#define SLV_ORBITAL_H

enum orbital_kind { ORBITAL_ROCKS, ORBITAL_LIGHTNINGS };

/* Starts one about a character; 0 when it has one already. */
int orbital_start(enum orbital_kind kind, int caster);

/* Whether one circles it. */
int orbital_about(int caster);

/* Once a logic tick: they turn and strike. */
void orbital_tick(void);

/* The scene ends: they go. */
void orbital_leave_scene(void);

#endif
