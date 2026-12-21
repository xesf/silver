/*
 * door.h - the scene's doors: their state, and the party going through.
 *
 * A door is a polygon of the walk map (scenemap.h, type 3): its letter,
 * and where it leads, level +0x28, scene +0x29 and the door it comes in
 * by there +0x2A (signed bytes, silver.exe 0x00445470 and 0x004BBF5A).
 *
 * Locks: chars/door_key.sct (script variable 41, 0x0069165C) lists
 * them, 0x28 bytes each: the level and scene names, the door, the key's
 * item index, the point the hero unlocks from (whole numbers), the
 * level and scene indexes (set at a new game, 0x004BAC9C, which also
 * locks each door) and flags (bit 0: a key opens it). Using a locked,
 * cleared door, the first selected hero with a free key walks to the
 * point (aim 6, 0x004BAD90); there (0x0053B3A0) the door unlocks, "Door
 * unlocked...", the key is used up, sound 0xE3 plays. Not done: the
 * door's particles then (0x00466C80).
 *
 * Each door of the scene, A to H, has flags in its scene entry
 * (0x00691668, +0x0C + letter * 4; engine function 113 sets them in any
 * scene), named by the original's debug text (0x0053AAB4):
 * 1 Locked, 2 Cleared, 4 Secret, 8 Hidden; 0x10 keeps a door from being
 * cleared (0x0053B63C).
 *
 *  - Entering a scene, every door is uncleared (0x0053B6D8), and the one
 *    the party came in by is cleared (0x0053C94C).
 *  - Every 32 ticks the doors clear when no enemy holds them
 *    (0x0053B488 door_clear_tick). Ours: when there is no enemy; the
 *    original's test of each enemy (0x004BA578: dead, flagged, or out of
 *    the heroes' sight) is not done.
 *  - Using a door (0x0053AAB4 door_use, from 0x004B447C when the player
 *    clicks a door): a Secret door does nothing; a Locked one tries the
 *    selected heroes' keys (0x004BAD2C); a Cleared one that is
 *    not Locked takes the party through (0x0053ACA8). Ours: the party
 *    leaves at once, without the walk out (0x0053AD70, 0x0053A794).
 */

#ifndef SLV_DOOR_H
#define SLV_DOOR_H

#include "scenemap.h"

#define DOOR_LOCKED 0x01
#define DOOR_CLEARED 0x02
#define DOOR_SECRET 0x04
#define DOOR_HIDDEN 0x08
#define DOOR_STAYS 0x10             /* not cleared with the others (0x0053B63C) */
#define DOOR_CLEAR_TICKS 32         /* 0x0053B4D7: the test runs when the count's low 5 bits are 0 */

/* A new scene, its entry in the level table (level.h), entered by door
 * `letter` (-1: not by a door). The flags live in that entry. */
void door_enter_scene(u32 entry, int letter);

/* silver.exe 0x0053B488 door_clear_tick(1): an enemy came; the doors
 * close until the enemies are weighed again. */
void door_enemy_came(void);

/* Once a logic tick. */
void door_tick(void);

/* A door's flags. */
int door_flags(int letter);

/* A new game: the doors with a lock (chars/door_key.sct) are locked. */
void door_lock_all(void);

/* The hero with the key reached the lock: the door opens, the key is
 * used up. */
void door_unlock(int letter, int hero, u32 key);

/* The player uses a door: 1 when the party goes through it. A locked
 * one sends a selected hero with its key to the lock. */
int door_use(const struct scenemap_door *door);

#endif
