/*
 * party.h - who goes with David (the original's history.c and dialog.c
 * parts of it).
 *
 * charstat.sct's roster (variable 87, 0x005D3AE8) has an entry of 0x1C
 * bytes for each character who may be a hero, to an entry whose id's
 * high half is 0:
 *   +0x00  the character's id (its high half: table index + 1)
 *   +0x04  x, y, z and angle at Haven's camp (h_camptp), where it waits
 *          when left out
 *   +0x14  the character, while it is left out of the party
 *   +0x18  the door it leaves by
 * A character's part +0x80 keeps its entry at +0x120 (0x0044692C).
 *
 * A dialog line whose key starts with '+' asks the player to choose the
 * heroes (0x0042AFD8): those already heroes (not David) and the NPCs with
 * an entry, two at most and one at least. Engine function 172 asks
 * whether a character was left out, 258 sends those left out away.
 */
#ifndef SLV_PARTY_H
#define SLV_PARTY_H

#include "silver.h"

#define PARTY_CHOICE_MAX 8          /* ours: room for every entry */

struct party_choice {
    int count;
    u32 who[PARTY_CHOICE_MAX];      /* 0x005929F4 */
    u32 chosen;                     /* 0x00592924: bit i for who[i] */
    int chosen_count;               /* 0x005929CC */
};

/* silver.exe 0x0044692C: a new character's roster entry, kept in its
 * part +0x80. */
void party_character_made(u32 object);

/* silver.exe 0x0042AFD8: the candidates of a '+' line. */
void party_choice_start(struct party_choice *c);

/* silver.exe 0x00429947: candidate i taken or put back; 0 when the
 * rules refuse (two at most, one at least). */
int party_choice_toggle(struct party_choice *c, int i);

/* silver.exe 0x004299E6: the choice made: those chosen become heroes,
 * the others are left out. */
void party_choice_apply(const struct party_choice *c);

/* Those left out walking away leave the scene when they arrive. */
void party_tick(void);

/* Engine functions 172 and 258. */
void party_init_natives(void);

#endif
