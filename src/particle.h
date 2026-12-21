/*
 * particle.h - the particle effects (silver.exe particle.c): rain, snow,
 * fire, smoke and the others a scene script starts by name.
 */
#ifndef SLV_PARTICLE_H
#define SLV_PARTICLE_H

#include "silver.h"

/* A new game: engine functions 244 and 303 registered. */
void particle_init_natives(void);

/* A scene is left: its effects go. */
void particle_leave_scene(void);

/* Once a logic tick: the composite effects (engine function 232). */
void particle_tick(void);

/* silver.exe 0x00415010 particle_new_effect for the engine's own
 * routines: effect `name` at `place` (a script address of three words
 * or floats, as engine function 244 takes it), its number `arg`. The
 * parent, 0 for none. */
u32 particle_effect(const char *name, u32 place, s32 arg);

/* silver.exe 0x0045E154 particle_stop: the parent makes no more. */
void particle_stop(u32 parent);

/* The number of effects running, for the logs and checks. */
int particle_count(void);

void particle_free(void);

#endif
