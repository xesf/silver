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

/* The number of effects running, for the logs and checks. */
int particle_count(void);

void particle_free(void);

#endif
