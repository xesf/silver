/*
 * object.h - the engine's objects as the scripts see them: characters
 * made by engine function 147, with their parts, in script memory.
 *
 * An object is 0x27C bytes (the OBJECT pool, silver.exe 0x00445A5F);
 * its parts hang off pointers in it, and the scripts reach them through
 * field kinds (script.h): +0x64 the model (kind 1), +0x6C the statistics
 * (kind 3, what a character's own script fills), +0x70 (kind 4), +0x7C
 * (kind 5), +0x80 (kind 6), +0xD8 (kind 10).
 *
 * Only what the scripts read and write is kept, and what drawing needs
 * (object_view); the animations are in charanim.h. No behaviour yet.
 */

#ifndef SLV_OBJECT_H
#define SLV_OBJECT_H

#include "silver.h"

/* The object (silver.exe 0x004C4774 object_new_character), and its
 * parts' pointers. */
#define OBJECT_SIZE 0x27C
#define OBJECT_MAGIC 0x05464563u
#define OBJECT_ID 0x10          /* (table index + 1) << 16 | instance digit */
#define OBJECT_INSTANCE_MASK 0xFFFFu
#define OBJECT_ID_CHARACTER 0xFFFF0000u /* the id without the instance */
#define OBJECT_STATE 0x14       /* the place word, then its state (13 standing) */
#define OBJECT_FLAGS_18 0x18
#define OBJECT_UNTOUCHED 0x00800000u    /* of +0x18: no blow, shot or spell touches it (0x004D8828, 0x004EE37A) */
#define OBJECT_FLAGS_1C 0x1C
#define OBJECT_FLAGS 0x20
#define OBJECT_STATE_DOWN 6     /* a hero fallen (0x004DAC14); not sensed, not fought */
#define OBJECT_STATE_DYING 27   /* its death plays (0x004DA28B); the scripts wait for it */
#define OBJECT_NAME 0x24        /* the name as given, its kind letter first */
#define OBJECT_HANDLE 0x68      /* the name shown: under the portrait, on the inventory page (0x00450AA3); from the character table (0x004C4A2E), engine function 265 changes it */
#define OBJECT_PORTRAIT 0xCC    /* its BIGPORTS frame + 1, 0 none (ours: the original keeps the frame's address) */
#define OBJECT_NAME_SIZE 40     /* with its NUL: "Object Name '%s' Too Long" */
#define OBJECT_START_WORD 0x60  /* the place word it was made with (0x004C4C98) */
#define OBJECT_MODEL 0x64       /* field kind 1 */
#define OBJECT_STATS 0x6C       /* field kind 3 */
#define OBJECT_PART_70 0x70     /* field kind 4 */
#define OBJECT_PART_7C 0x7C     /* field kind 5: the movement */
#define OBJECT_PART_80 0x80     /* field kind 6 */
#define PART_80_TAG 0x44        /* engine function 268's name: the act a talk with it plays */
#define OBJECT_TAG_SIZE 16
#define OBJECT_DROP_COUNT 0xD0  /* its items that drop, and ranged weapons (0x0044E62D) */
#define OBJECT_PART_D8 0xD8     /* field kind 10: the AI block */

/* The object flags (+0x20) a name's first letter gives (0x00445A8C). */
#define OBJECT_FLAG_CHARACTER 0x2u      /* every character */
#define OBJECT_FLAG_HERO 0x4u           /* H */
#define OBJECT_FLAG_ENEMY 0x8u          /* F: the player attacks it (0x004B4087) */
#define OBJECT_FLAG_NPC 0x20000u        /* N: the player talks to it (0x004B3C15) */
#define OBJECT_FLAG_INANIMATE 0x80000u  /* B: the player opens it (0x004B3BF3) */

#define OBJECT_STANDING 13      /* +0x14 of a character standing (0x004C73A0) */

/* The model part: its position, as floats, twice (0x004BC474). */
#define MODEL_POSITION 0x10
#define MODEL_POSITION_2 0x1C

/* Loads and runs the character scripts a new game starts with
 * (silver.exe 0x0044631C, 0x00446424) and gives the scripts engine
 * function 147. 0 when one is missing. */
int object_load_globals(void);

struct scenemap;

/* The scene's map, for the doors engine function 150 puts characters
 * at; NULL when there is no scene. */
void object_set_scene_map(const struct scenemap *map);

/* The scene is left: frees every object but the heroes. */
void object_leave_scene(void);

/* Ours: from 1 to 0 a scene is entered again for a saved game: a hero
 * its script makes who is here already is that one, made again
 * (object_made_again), not another. */
void object_enter_saved(int entering);
int object_made_again(int index);

/* Ours: a loaded game's heroes that are there twice, once. */
void object_drop_doubles(void);

/* Frees every object, the heroes too, and the characters' scripts. */
void object_free_all(void);

/* What drawing an object needs. */
struct object_view {
    const char *name;               /* its character: chars/<name>/<name>.CHR */
    float position[3];              /* in the world */
    float angle;                    /* degrees about y */
    int hero;
    int hidden;                     /* object_hide */
};

#define OBJECT_VIEW_MAX 512         /* object_view's indexes: 0 .. this - 1 */

/* The object at a pool index: 0 when the slot is free. */
int object_view(int index, struct object_view *out);

/* The model's part 0 scaled to 0 (hidden) or back to its part 1's
 * scale, as the fire boss does in its hole (silver.exe 0x0049DFA2). */
void object_hide(int index, int hidden);

/* Moves an object: its model's position, and its facing (degrees). */
void object_place(int index, const float position[3], float angle);

/* Where an object stands and its angle; 0 when it is not. */
int object_get_place(int index, float position[3], float *angle);

/* The name of an object's own animation in a slot (its script's
 * SCRIPT_VAR_OWN_ANIMS), and its character's folder: chars/<character>/
 * <name>.ANM. NULL when it has none there. */
const char *object_own_anim(int index, int slot, const char **character);

/* Object `index` plays its own `name` for general animation `slot` (the
 * file chars\<character>\<name>.ANM), or, with NULL, its own again. */
int object_set_own_anim(int index, int slot, const char *name);

/* silver.exe 0x004C45B0: the character stops what it does and stands
 * (engine function 95). */
/* Whether an object flies (+0x20 bit 0x40000, the fliers: 0x004C4D78). */
int object_flies(u32 address);
void object_stand(int index);

/* The character leaves the game as engine function 178 takes it: the
 * heroes aiming at it stop, and it is freed. */
void object_remove(int index);

/* The character leaves the party's selection (the hero the player has
 * and the ones that follow). */
void object_unselect(int index);

/* The script address of the object at a pool index, or 0. */
u32 object_address(int index);

/* An object's pool index from its script address, or -1. */
int object_index(u32 address);

/* Frees the objects and the global character scripts. */
/* What the game history keeps of an object when its scene is left
 * (silver.exe 0x0051E5B4, a record of kind 1). */
#define OBJECT_RECORD_EQUIPPED 4
#define OBJECT_RECORD_ITEMS 12
struct object_record {
    u32 flags, start_word, flags18, flags1c, id;        /* +0x10 .. +0x20 */
    s32 at[3], angle;                                   /* +0x24 .. +0x30 */
    u32 stats_4, hit_points, stats_20, part80;          /* +0x34 .. +0x40 */
    s32 equipped[OBJECT_RECORD_EQUIPPED];               /* +0x44: item indexes, -1 none */
    u32 ai_mask;                                        /* +0x54 */
    s32 ai_variant;                                     /* +0x58 */
    s32 items[OBJECT_RECORD_ITEMS * 2];                 /* +0x5C: item, state, to -1 */
};

/* The record of an object; 0 when there is none. */
int object_record(int index, struct object_record *r);

/* The object made again from its record (silver.exe 0x0051EB88): its
 * pool index, or -1. */
int object_restore(const struct object_record *r);

/* The list an object is on, by its kind letter: 'H' hero, 'F' enemy,
 * 'N' NPC, 'B' inanimate; 0 when the slot is free. */
int object_kind(int index);

/* Whether the list of a kind letter is full (8 heroes, 8 enemies, 16
 * NPCs, 8 inanimate: silver.exe 0x005120B0); -1 for another letter. */
int object_list_full(int kind);

/* A character from a template, as engine function 151 makes it with no
 * instance, facing angle 0: at a position (whole numbers), or at a door
 * of the scene (150, 0 = A). Its pool index, or -1. */
int object_new_from_template(int template, const s32 at[3]);
int object_new_at_door(int template, int letter);

/* A template's kind letter (its name's first, upper case), or 0. */
int object_template_kind(int template);

/* silver.exe 0x00511950: a template with a sleeping or waking
 * animation. */
int object_template_sleeps(int template);

/* How many enemies are in the scene (ENEMY_L, 0x005D3C74). */
int object_enemy_count(void);

/* The pool index of the n-th enemy (ENEMY_L, 0x005D3C74) or hero
 * (HERO_L, 0x005D3CFC), -1 past the last. Ours keeps them in pool
 * order. */
int object_enemy(int n);
int object_hero(int n);

/* The pool index of the first selected hero (0x0068D688), or -1. */
int object_first_selected(void);

/* silver.exe 0x005064C8 char_disguise: it takes the looks and the
 * animations of the character with an id, 0 its own again. */
void object_disguise(int index, u32 looks);
int object_disguised(int index);

/* silver.exe char_set_level: the statistics of a level. */
void object_set_level(int index, int level);

/* The pool index of the n-th selected hero (0x0068D65C, in order), or
 * -1 past the last. */
int object_selected(int n);

/* The player's choice of heroes: the next (step 1) or previous (-1),
 * every one, or the n-th alone (from 0). */
void object_select_next(int step);
void object_select_all(void);
void object_select_hero(int n);
void object_select_one(int index);      /* by its pool index: a click on it */

/* Puts every hero at `position`, as a scene change asks (engine
 * function 230). The original places the party around it (0x004BAA98,
 * 0x00486318, not read yet); here they all stand on it. */
void object_place_heroes(const float position[3]);

/* The character a line's speaker names (silver.exe 0x0042B880
 * dialog_find_speaker): its name, a last digit its instance, from the
 * hero, enemy and NPC lists in turn. Its address, or 0. */
u32 object_find_speaker(const char *speaker);

void object_shutdown(void);

/* Saved games (save.h): the objects' table, the selection and the
 * character scripts' names. object_load_saved goes after
 * script_restore_memory and before script_restore_images. */
struct save_out;
struct save_in;
void object_save(struct save_out *out);
int object_load_saved(struct save_in *in);

#endif /* SLV_OBJECT_H */
