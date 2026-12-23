/*
 * route.h - ours, for testing: a route the player's hero follows while
 * --shot runs, from a text file, one order a line:
 *
 *   TICK walk X Y Z     walk to a point of the floor (the pointer's walk)
 *   TICK door LETTER    use a door of the scene (A, B, ...)
 *   TICK goto SCENE     use the door to that scene (a name, as Rain's
 *                       Jack3), an open one first
 *   TICK use NAME [N]   use the Nth object (from 1) of a character (TREASURE, ...)
 *   TICK spot ID        use the scene's hotspot ID (a lever, ...)
 *   TICK pickup [MODEL] pick up the item on the ground nearest the hero
 *                       (of that model, samulet ..., when named)
 *   TICK ready MODEL    the hero wields its item of that model (an orb ...)
 *   TICK confirm        the use action (A) on the focused thing
 *   TICK steer DX DZ N  the stick held toward DX DZ (world x z) for N ticks
 *   TICK stick X Y N    the left stick pushed so for N ticks; rstick the right
 *   TICK ring           open the item ring around the hero
 *   TICK choose N       act on octant N of the open ring
 *   TICK attack KIND    the hero's move of that kind (28 a normal attack)
 *   TICK dodge          the hero dodges back
 *   TICK fight          the hero fights its nearest foe until it is gone
 *   TICK give INDEX     item INDEX into the selected hero's pie
 *   TICK answer 0|1     answers the question its box asks (it waits
 *                       for one): 0 no, 1 yes
 *   TICK pick N         the heroes' choice ('+' line): portrait N taken
 *                       or dropped, -1 OK (it waits for the choice)
 *   TICK heal           the heroes' hit and magic points back to their most
 *   TICK clear [MOST]   with a foe, the hero fights (shooting one it has
 *                       no way to, if it can) until none has come
 *                       for 300 ticks (at most MOST, 6000 without); the
 *                       orders after it wait as long
 *   TICK guard          from then on, a hero below half its hit points
 *                       is healed while the player has control (the
 *                       fights come when they will; a story's are its own)
 *   TICK effect V N     effect script N of the table in variable V (fxscript.h)
 *                       at the hero, to look at
 *   TICK hurt N         the heroes' hit points N below their most
 *   TICK where          log the scene, the control mode and the hero
 *   TICK travel PLACE   on the open map, travel to a place: its name or
 *                       LEVEL/SCENE (press map opens it)
 *   TICK point X Y      the mouse moved there, in frame pixels; click X Y
 *                       with its button (also in a conversation)
 *   TICK press ACTION   an action pressed for a tick, as a key: map, confirm,
 *                       cancel, up, down, left, right
 *
 * TICK counts the logic ticks from the start of the run. An order
 * waits, as the player would, until the player has control (IC_USER).
 * Lines starting with # are comments. The log (SLV_DEBUG=1) says what
 * happened.
 */

#ifndef SLV_ROUTE_H
#define SLV_ROUTE_H

/* 0 when the file cannot be read or a line is not understood. */
int route_load(const char *path);

/* Once a logic tick, with the tick number. */
void route_tick(int tick);

/* The orders not given yet, logged; 0 when every order was given. */
int route_left(void);

#endif
