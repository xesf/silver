/*
 * combat.h - the characters' moves in a fight (silver.exe's char.c).
 *
 * Every character has a copy of the five move sets (SCRIPT_VAR_MOVE_SETS,
 * gen_anim.sct) at part +0x70's +0x16C: 28 slots each, a slot the
 * address of {kind, animation name, animation}. The weapon in its hand
 * (part +0x70's +0xF0) chooses the set (0x0046E4E0): none, fists, set 0;
 * a prof 2 weapon set 1 (set 3 with a second item); kinds 1 and 7 set 2.
 *
 * A move by kind (0x0046E310) is a slot below 28, or one of a few slots
 * at random:
 *
 *   28 NORMAL_ATTACK       slots 0 to 5
 *   29 LUNGE_ATTACK_1      10, 11
 *   30 SLICE_LEFT_ATTACK   12, 13
 *   31 SLICE_RIGHT_ATTACK  14, 15
 *   32 AIR_ATTACK          18, 19
 *
 * Engine function 13 (0x004350B0, 0x004B656C) leaves a move for the
 * character in part +0x70 (+0xC0 the point, +0xCC the target, +0xD8 the
 * kind, +0xD4 1) for its attack state (0x004D3E18, then 0x004D43CC) to
 * take. Function 19 (0x004D5FA4) dodges back (state 26, the general
 * animation 13 "DodgeB"), 47 (0x004D6AA0) parries (state 37, 17
 * "RParryR" or 18 "LParryL").
 *
 * Ours, until the attack state, the hits and the damage are done: a move
 * plays its animation facing the point in state 3, the kind kept at
 * part +0x70's +0x2C, and the character stands when it ends.
 */

#ifndef SLV_COMBAT_H
#define SLV_COMBAT_H

#include "silver.h"

#define PART_70_HITS 0x3C               /* the hits it took (0x004E0A16) */
/* A shot hits a character (0x0048ADF0): the damage of row `row` of
 * chars/damage.SCT by its maker's level, `magic` or a missile. */
void combat_shot_hit(int attacker, int target, int row, int magic, int weapon_level);

/* The level of the weapon in hand, the most a shot of it hurts by; 0
 * when it has none (projectile_new 0x004EA645). */
int combat_weapon_level(int index);

/* An effect's area hits a character (0x0048B148): `damage` at its row's
 * `row_level`, by the maker's level and measure; `attacker` its pool
 * index or -1. A kind the target absorbs heals it. */
void combat_area_hit(int attacker, int target, s32 damage, s32 row_level, s32 level, s32 measure, u32 kinds);

#define COMBAT_MOVE_SETS 0x16C          /* in part +0x70 */
#define COMBAT_MOVE_SETS_SIZE 0x230     /* five sets of 28 slots */

/* Slots the scripts ask for by number. */
#define COMBAT_SLOT_TURN_SLICE 16       /* "rslc180a" with a sword; 17 "rslc180c": the Davhouse turn lesson */

enum combat_kind {
    COMBAT_NORMAL_ATTACK = 28,
    COMBAT_LUNGE_ATTACK = 29,
    COMBAT_SLICE_LEFT_ATTACK = 30,
    COMBAT_SLICE_RIGHT_ATTACK = 31,
    COMBAT_AIR_ATTACK = 32
};

/* The animation name of a move or slot for a character (its pool index),
 * or NULL. silver.exe 0x0046E310 */
const char *combat_move_anim(int index, int kind);

/* A move toward a point (the character's facing when NULL). 0 when it
 * has no animation for it. */
int combat_move(int index, int kind, const float point[3]);

/* Ours: the same for a script's move (action 12): it hits any character
 * of another side in front, as the Temple's skaven hit Muscles. */
int combat_move_any(int index, int kind, const float point[3]);

/* A dodge back, as engine function 19 (state 26). 0 when it cannot. */
int combat_dodge(int index);

/* The shield up (1) or down (0), as the stance's right button held and
 * let go. 0 when the character has no shield in its off hand. */
int combat_shield(int index, int up);

/* A move or an animation that goes on (one that loops) is over: the
 * character stands. */
void combat_end_move(int index);

/* silver.exe 0x005228C4 char_init_cast_magic: the character casts the
 * orb it holds at itself: an area spell about it, or life. 0 when it
 * holds none or cannot. */
int combat_cast_self(int index);

/* The special move of the scroll readied, toward a point (the facing
 * when NULL). 0 when the character has none or cannot make it. */
int combat_special(int index, const float point[3]);

/* The nearest foe (a hero's enemy, an enemy's hero) within a move's
 * reach: its pool index with its position, or -1. Ours: the target the
 * hero's moves face. */
int combat_nearest_foe(int index, float position[3]);

/* Ours: the foe after pool index `after` (around) within the same
 * reach, with its position, or -1: the pad's choice of target. */
int combat_next_foe(int index, int after, float position[3]);

/* Sets the character on its nearest foe at any distance, as engine
 * function 199 does: it walks there and attacks until the foe is gone.
 * Ours, for the test routes. 0 when there is no foe. */
int combat_engage(int index);

/* The character fights the other until it is gone (engine function 199,
 * behaviour 7). */
void combat_fight(int index, int other);

/* It leaves its fight. */
void combat_stop(int index);

/* Whether it plays its death (ours: it leaves the game after). */
int combat_dying(int index);

/* silver.exe 0x004D9A5C: whether it lies broken, to be raised (a golem
 * while an enemy that raises them is about, ai_raiser), and its raising
 * (0x004D9C6C: OBJECT_FLAGS_18's FLAGS_18_BROKEN cleared). */
int combat_broken(int index);
void combat_mend(int index);

/* Whether it is in a fight. */
int combat_fighting(int index);

/* The handle of a character's general animation `slot` (its own, else
 * the table's), loaded; 0 when it has none. */
int combat_general_anim(int index, int slot);

/* Whether a move plays on the character. */
int combat_busy(int index);

/* A use of an item paid with its power (item_use_cost); 0 when it is not
 * charged for one. */
int combat_use_paid(u32 item, u32 character);

/* Once a logic tick: moves waiting and moves ending. */
void combat_tick(void);

void combat_forget(int index);
void combat_leave_scene(void);

/* Gives the scripts engine functions 13, 19 and 47. */
void combat_init_natives(void);

/* silver.exe 0x00530B58 char_kill: the character dies, as if hit. */
void combat_kill(int index);

/* silver.exe 0x004DA9A8 char_forget_fallen: the others stop fighting
 * character `index` and forget it as a target. */
void combat_forget_fallen(int index);

/* Whether objects a and b (addresses) are on the sides that fight each
 * other: a hero and an enemy. */
int combat_foes(u32 a, u32 b);

/* Character `index` strikes `target` from where it stands, with its
 * wand or its orb (engine function 30); 0 when it cannot. */
int combat_strike(int index, int target);

/* The same, or with the bow or what is thrown in its hand. */
int combat_shoot(int index, int target);

/* Whether it fights with a wand, magic, a bow or what it throws; whom it
 * fights now, or -1; whether it holds a blade or a wand (0x005063E0). */
int combat_shoots(int index);
int combat_target(int index);
int combat_holds_blade(int index);

/* Character `index` hits `target` (pool indexes): a hit counted, its
 * damage, and the target reels. */
void combat_hit(int index, int target);

/* Character `index` plays general animation `slot` (its own first) in
 * `state`, and stands when it ends; 0 when it has none. */
int combat_play_general(int index, int slot, u32 state);

/* Ours, for testing (route.h's heal): the character's hit points and
 * magic points back to their most. */
void combat_heal(int index);

/* Ours, for testing (route.h's guard): heals it below half its most. */
void combat_heal_if_low(int index);

/* silver.exe 0x0048A620 calc_weapon_stat: a weapon's damage in the
 * character's hands, or a shield's defence; 0 for other items. */
int combat_item_stat(u32 character, u32 item);

/* Ours, for testing (route.h's hurt): n hit points taken, never below 1. */
void combat_hurt(int index, int n);

/* silver.exe 0x00520CA4: a time spell on a character ends. */
void combat_time_ends(int index);

#endif
