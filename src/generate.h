/*
 * generate.h - the generators: waves of characters a scene's script
 * sets going (silver.exe generate.c, engine functions 164, 290, 9, 10).
 */

#ifndef SLV_GENERATE_H
#define SLV_GENERATE_H

#include "silver.h"

struct scenemap;

/* The scene's map, for the doors and the floor, and the door the party
 * came in by (0 = A, -1 none); NULL when there is no scene. */
void generate_set_scene(const struct scenemap *map, int arrival_door);

/* One logic tick of every generator: they are timed events of the
 * original (0x00447D94). */
void generate_tick(void);

/* silver.exe 0x0051003C: 1 when no generator still at work (not done)
 * gives its characters behaviour 1's group `group`. */
int generate_group_done(s32 group);

/* The scene is left: the generators go with its objects. */
void generate_leave_scene(void);

/* How many a generator (engine function 164's handle) has sent so far;
 * -1 when it is gone or all its waves are out. */
int generate_sent(s32 handle);

void generate_init_natives(void);
void generate_free_natives(void);

#endif /* SLV_GENERATE_H */
