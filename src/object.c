/*
 * object.c - the engine's objects as the scripts see them (object.h).
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "charanim.h"
#include "clock.h"
#include "control.h"
#include "dialog.h"
#include "generate.h"
#include "lift.h"
#include "teleport.h"
#include "ai.h"
#include "items.h"
#include "lightray.h"
#include "movement.h"
#include "door.h"
#include "fxscript.h"
#include "object.h"
#include "party.h"
#include "projectile.h"
#include "combat.h"
#include "scroll.h"
#include "pie.h"
#include "scenemap.h"
#include "save.h"
#include "script.h"
#include "silvorb.h"
#include "textbox.h"
#include "treasure.h"
#include "player.h"
#include "use.h"

/* The global character scripts, in the order they run
 * (silver.exe 0x0044631C, then 0x00446424). */
static const char *const GLOBAL_SCRIPTS[] = {
    "chars/ANIMS/gen_anim.SCT", /* 0x005D8400 (0x0046DC10): the animations by slot and the move sets */
    "chars/extra.SCT",          /* 0x005D39D0 */
    "sprites/alphamap.SCT",     /* 0x005D39EC */
    "chars/damage.SCT",         /* 0x005D39F0 */
    "chars/chartemp.SCT",       /* 0x005D39E4 */
    "chars/fxscrdef.SCT",       /* 0x005D39D8 */
    "chars/charstat.SCT",       /* 0x005D39F4: the character table */
    "chars/door_key.SCT"        /* 0x005D3A04 */
};
#define GLOBAL_SCRIPT_COUNT ((int)(sizeof(GLOBAL_SCRIPTS) / sizeof(GLOBAL_SCRIPTS[0])))

/* Its parts and their sizes (0x004C636C, 0x0046D280). */
static const u32 PARTS[][2] = {
    { OBJECT_MODEL, 0xE8 },
    { OBJECT_STATS, 0x120 },
    { OBJECT_PART_70, 0x60C },
    { OBJECT_PART_7C, 0x38C },
    { OBJECT_PART_80, 0x15C },
    { OBJECT_PART_D8, 0xA44 }
};
#define PART_COUNT ((int)(sizeof(PARTS) / sizeof(PARTS[0])))
#define PART_STATS 1
#define PART_70_INDEX 2
#define PART_70_3CC 0x3CC               /* cleared as the move sets are copied; not known */

/* The routine a character starts in, by its place word (0x00565D74,
 * "Illegal Character Init State %d in 'init_character'" past 19). Both
 * starts done put the character in state 13 (standing) at its first
 * tick: 0x004C4F84's event 0x004C73A0, 0x004C4D78's 0x004C7DC4. */
#define START_WORDS 20
enum {
    START_NONE,
    START_STAND,                /* 0x004C4F84: 1 .. 10, 13 */
    START_HOVER,                /* 0x004C4D78: 16, the fliers (gulls) */
    START_541CA4,               /* 11, 12, 15: a chest already open (treasure.h) */
    START_541A80,               /* 14: a shut chest */
    START_MIMIC,                /* 17: 0x005422EC, a mimic shut (treasure.h) */
    START_DROP,                 /* 18: 0x004C51B8, it drops to the floor under it */
    START_SILVORB               /* 19: 0x0053DBB0, Silver's orb (silvorb.h) */
};
static const u8 START_OF_WORD[START_WORDS] = {
    START_NONE, START_STAND, START_STAND, START_STAND, START_STAND, START_STAND,
    START_STAND, START_STAND, START_STAND, START_STAND, START_STAND,
    START_541CA4, START_541CA4, START_STAND, START_541A80, START_541CA4,
    START_HOVER, START_MIMIC, START_DROP, START_SILVORB
};
#define FLAG_FLIES 0x40000u     /* +0x22 bit 4: behaviour 10 flies it, it hovers */
#define FLAGS_18_HOVER 0x800u   /* +0x19 bit 8, set by 0x004C4D78; not read yet */

/* The model's +0x5C and +0x60, set by 0x004C36DC after the character's
 * script: +0x5C scales a flier's speed (0x00488521), +0x60 is
 * 0x005636C4's 0.5. */
#define MODEL_5C 0x5C
#define MODEL_5C_FIRST 1.0f
#define MODEL_60 0x60
#define MODEL_60_FIRST 0.5f

/* The object flags its name gives. */
#define FLAG_HERO (0x1000u | OBJECT_FLAG_HERO) /* H: and kept */
#define FLAG_HERO_BIT OBJECT_FLAG_HERO
#define FLAG_KEPT 0x1000u           /* stays when the scene is left: heroes (0x00448B60) */
#define FLAG_NOT_FREED 0x400u       /* not freed when the scene is left either */
#define FLAG_NOT_SELECTED 0x20000u  /* a hero the player does not get */

/* The character's state, a byte in part +0x80 (0x005392B0). */
#define STATE_PART 4                /* PARTS[4], +0x80 */
#define STATE 0x24
#define STATE_IN_PARTY 1
#define STATE_SELECTED 6
#define CHAR_STATE_6 6              /* +0x14 6: not selectable (0x00539E98); not known */
#define FLAGS_18_NOT_SELECTABLE 0x100u /* +0x19 bit 1: not selectable (0x00539E98) */

#define HERO_FIRST_ID 0x10000u      /* DAVID: (table index 0 + 1) << 16 */
#define SELECTED_MAX 8              /* SELECTED CHAR LIST (0x00445B6D) */
#define SUFFIX_DOT 0x220000u        /* a name ending in '.' */
#define SUFFIX_BANG 0x400000u       /* '!' */
#define SUFFIX_BANG_HERO 0x420000u  /* '!' on a hero */
#define SUFFIX_STAR 0x2020000u      /* '*' */

/* The lists a character goes in, by its name's first letter
 * (0x00445A8C): HERO_L, ENEMY_L, NPC_L, INANIMATE_L. */
enum { LIST_HERO, LIST_ENEMY, LIST_NPC, LIST_INANIMATE, LIST_COUNT, LIST_NONE = LIST_COUNT };
static const int LIST_MAX[LIST_COUNT] = { 8, 8, 16, 8 };
#define LISTS_MAX 15                /* in all four */

/* Engine function 147's answers when it cannot (0x00432754). */
#define NEW_BAD_NAME (-1)           /* "Invalid Character Name %s" */
#define NEW_LIST_FULL (-2)          /* "Exceeded List Nodes (Hero/Enemy/NPC?)" */
#define NEW_SLOTS_FULL (-3)         /* "Exceeded Char Slots ... HEROS.CFG" */

/* The place structure (SCRIPT_OBJECT_PLACE, 0x00691860). */
#define PLACE_SIZE 0x20
#define PLACE_WORD 0x00             /* engine function 147's 4th argument */
#define PLACE_X 0x10                /* 0x00691870 */
#define PLACE_Y 0x14
#define PLACE_Z 0x18
#define PLACE_ANGLE 0x1C            /* degrees, 0 to 359 */
#define PLACE_SHIFT 16              /* the coordinates are 16.16 until the object is made */
#define PLACE_ONE (1 << PLACE_SHIFT)
#define FULL_TURN 360

/* The character table (SCRIPT_VAR_CHARACTERS): entries of 7 words, the
 * first the name, until a name of 0. */
#define CHARACTER_ENTRY 0x1C
#define CHARACTER_ENTRY_SHOWN 0x10  /* the name shown, as under a portrait (0x00446DD8) */
#define CHARACTER_TABLE_MAX 1024

/* A character's script runs entry 1 when its parts are made
 * (0x004C6173), then entry 0 (0x004C4AF2). */
enum { CHARACTER_ENTRY_SETUP = 0, CHARACTER_ENTRY_PARTS = 1 };

#define NATIVE_NEW_CHARACTER 147    /* 0x00432754 */
#define NATIVE_NAMED_AT_DOOR 146    /* 0x004345DC */
#define NATIVE_NEW_FROM_TEMPLATE 151    /* 0x00432864 */
#define NATIVE_FIND_CHARACTER 105   /* 0x0042FC84 */
#define NATIVE_NEW_AT_DOOR 150      /* 0x004346B0 */
#define NATIVE_FIRST_SELECTED 114   /* 0x004345A4 */
#define NATIVE_NEW_BY_NAME 161       /* 0x004BC294 object_new_by_name */
#define NATIVE_PRELOAD_CHARACTER 188    /* 0x004E3494 native_character_script */
#define NATIVE_CHARACTER_HERE 22    /* 0x0042FE58 */
#define NATIVE_ENEMY_COUNT 129      /* 0x0042FE34 */
#define NATIVE_WHOLE_TO_FLOATS 14   /* 0x00434038 */
#define NATIVE_DISGUISE 141         /* 0x005064C8 */
#define NATIVE_ROOM_FOR 140         /* 0x00442A0C */
#define NATIVE_LOAD_AHEAD 143       /* 0x004E3420 */
#define NATIVE_CLEAR_DOOR 59        /* 0x0053BB60 */
#define NATIVE_SELECT 163           /* 0x0053A550 */
#define NATIVE_HEROES_FREE 115      /* 0x00538054 */
#define OBJECT_98 0x98              /* door.c's, not named */
#define OBJECT_A8 0xA8
#define OBJECT_LOOKS_ID 0x104       /* whose looks it has, 0 its own (0x00506681) */
#define OBJECT_OWN_ID 0x108
#define PART_80_124 0x124           /* not named */
#define FLAGS_1C_1 1u
#define NATIVE_CHARFX_GLOW 170      /* 0x004E97C4 */
#define FLAGS_1C_HIDDEN 0x400000u   /* +0x1E bit 0x40: a hidden chest (charfx.c) */
#define HANDLE_MAX 0xC70000u        /* MAX_HANDLE: 199 << 16 (0x0042FE69) */
#define NATIVE_HERO_PAST_LINE 138   /* 0x004301A4 */
#define NATIVE_HEROES_ARRIVED 139   /* 0x0043012C */
#define NATIVE_FIRST_HERO 112       /* 0x00435684 */
#define NATIVE_NEAR 168             /* 0x00432238 */
#define NATIVE_HERO_NEAR 171        /* 0x00435724 */
#define NATIVE_NEXT_HERO 126        /* 0x004356CC */
#define NATIVE_PAST_LINE 299        /* 0x0043036C */
#define NATIVE_PROJECTILES 208      /* 0x004E31A0 */
#define NATIVE_PROJECTILE_PAST_LINE 209 /* 0x004F22F0 */
#define NATIVE_IN_STATE 56          /* 0x00430664 */
#define NATIVE_HEIGHT 120           /* 0x00430B88 */
#define NATIVE_X 119                /* 0x00430A54 */
#define NATIVE_EACH_ENEMY 207       /* 0x004340DC */
#define NATIVE_X_BELOW 169          /* 0x00434138 */
#define NATIVE_STRIKE_DOWN 179      /* 0x00434284 */
#define NATIVE_SFX_PLAY 162         /* 0x00410E74 */
#define SOUND_LIGHTNING 0x8B        /* 0x0043441A */
#define NATIVE_ID_MASK 0x00FFFFFFu  /* an engine function's address (SCRIPT_NATIVE_ADDR) less its mark */
#define NATIVE_PRINT_HEX 206        /* 0x00430E28 */
#define NATIVE_PUT 267              /* 0x00434444 */
#define LINE_SIZE 24                /* two points, x y z each */
#define NATIVE_ARRIVED 37           /* 0x0042FFCC, movement.c */
#define NATIVE_STAND 95             /* 0x004C45B0 */
#define NATIVE_REMOVE_CHARACTER 178 /* 0x00430FE0 */
#define NATIVE_FADE_AWAY 245        /* 0x004E3078 (char.c) */
#define NATIVE_IN_STATE_55 55       /* 0x00430518, the same test as 56 */
#define NATIVE_LEAVES_LIST 217          /* 0x004E04C0 */
#define NATIVE_SET_SIDE 15          /* 0x00435254 */
#define NATIVE_SET_LEVEL 266        /* 0x004C38CC */

/* The statistics (part +0x6C, the scripts' o3): eight the level raises,
 * their names not known, and their bases (0x004C3C9C). */
#define STATS_LEVEL 0x04
#define STATS_COUNT 8
static const u32 STATS_AT[STATS_COUNT] = { 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x2C };
#define STATS_BASE 0xAC                 /* the eight, as the script gave them */
#define STATS_1C_AGAIN 0x24             /* +0x1C, copied (0x004C3BD6) */
#define STATS_20_AGAIN 0x28
#define STATS_20_THIRD 0xD0
#define STATS_1C_THIRD 0xCC
#define STATS_D4 0xD4                   /* set to 0 */
#define STATS_34 0x34                   /* 60 when the script gives none (0x004C37F1) */
#define STATS_34_DEFAULT 60

/* silver.exe 0x004C2E18: the statistics a new character has before its
 * script runs, those not 0. */
static const struct { u32 at; u32 value; } STATS_FIRST[] = {
    { 0x38, 0x10000 },
    { 0x3C, 2000 },                     /* sight (ai.c) */
    { 0x40, 500 },                      /* hearing */
    { 0x58, 350 },
    { 0x60, 1400 },
    { 0x90, 50 },                       /* half the field of view, degrees */
    { 0x94, 300 },
    { 0x98, 400 },
    { 0xD8, 0xFFFFFFFFu },              /* the favourite weapon class: none */
    { 0xDC, 0xFFFFFFFFu },              /* and item */
};
#define STATS_ONES 0xE0                 /* eight floats of 1 */
#define STATS_ONES_COUNT 8
#define LEVEL_MAX 16
/* How much a level adds to each, of the last (0x004C3A94): the sixth
 * by the side, the seventh also an eighth of the fourth. */
static const double LEVEL_GAIN[STATS_COUNT] = { 0.3, 0.3, 0.2, 0.3, 0.2, 0, 0.1, 0.6 };
#define LEVEL_GAIN_HERO 0.42f           /* 0x3ED70A3D */
#define LEVEL_GAIN_OTHER 0.352f         /* 0x3EB43958 */
#define LEVEL_GAIN_7_OF_4 0.125f        /* 0x005836B4 */
#define STAT_ROUND 0.5                  /* 0x005836C4 */
#define SIDE_FLAGS (OBJECT_FLAG_HERO | OBJECT_FLAG_ENEMY | OBJECT_FLAG_NPC)   /* 0x2000C */
#define SIDE_KEEP_400000 0x400000u  /* kept only when the new flags have it; not known */
#define SIDE_KEEP_4000000 0x4000000u /* the same; Davhouse's practice sets it */
#define FLAG_KEPT 0x1000u           /* a hero's (FLAG_HERO) */
#define NATIVE_POSITION_WHOLE 103   /* 0x00431640 */
#define NATIVE_POSITION 106         /* 0x00431510 */
#define NATIVE_SCALE 194            /* 0x00434F7C */
#define NATIVE_RANDOM 211           /* 0x00406B20 */
#define NATIVE_TAG 268              /* 0x0042A218 */
#define NATIVE_CHARACTER_ID 102     /* 0x004366AC */
#define NATIVE_ON_PANEL 259         /* 0x00455454 */
#define NATIVE_SET_HANDLE 265       /* 0x00446984 (handle.c) */
#define HANDLES 4                   /* pairs in the table */
#define HANDLE_NONE (-1)
#define FLAGS_1C_ON_PANEL 0x04000000u /* set by engine function 259; read by the panel (not found yet) */
#define NATIVE_TAG_ALL 264          /* 0x0042A190 */
#define NATIVE_TEMPLATE_AI 81       /* 0x0048DFC0 */
#define NATIVE_SET_ANIM 187         /* 0x0046DF18 */
#define OWN_ANIM_NAME 0             /* an own animation entry: its name */
#define OWN_ANIM_SLOT 4             /* and its slot */
#define SET_ANIM_COPY 8             /* ours: the copy's name and slot words, then the name */
#define SET_ANIMS_MAX 16            /* ours: the most a script gives one character is 3 */

/* Engine function 103's answer: one vector for every call (0x00592A48). */
#define WHOLE_POSITION_SIZE 12

/* Part +0x80's name engine function 268 sets (PART_80_TAG, object.h):
 * 15 letters, "NULL" when none is given (0x0055FA8C). */
#define TAG_SIZE OBJECT_TAG_SIZE
#define TAG_NONE "NULL"

/* Engine function 194: the scale in 16.16 (0x00579A54, 1 / 65536). */
#define SCALE_ONE 65536.0f

/* The character templates (SCRIPT_VAR_TEMPLATES): entries of 2 words,
 * the first pointing at {name, place word}. */
#define TEMPLATE_ENTRY 8
#define TEMPLATE_INDEX_MASK 0xFF    /* engine function 151 takes a byte */
#define OBJECTS_MAX OBJECT_VIEW_MAX /* the OBJECT pool */
#define CHARACTER_SCRIPTS_MAX 256  /* ours: every character script there is (186 on the CD) */

struct object {
    u32 address;                    /* 0 when free */
    u32 parts[PART_COUNT];
    int list;
    s32 order;                      /* its place in its list, smallest first */
    char base[OBJECT_NAME_SIZE];    /* its character's name: no kind letter, suffix or instance */
    float angle;                    /* degrees, from its place */
    u32 own_anims;                  /* SCRIPT_VAR_OWN_ANIMS as its script left it, or 0 */
    u32 set_anims[SET_ANIMS_MAX];   /* entries engine function 187 gave, the newest last */
    int set_anim_count;
    int hidden;                     /* ours: drawn with no size (its model's part 0 scaled to 0) */
};

struct character_script {
    char name[OBJECT_NAME_SIZE];
    struct script script;           /* chars/<name>/<name>.SCT */
};

static struct script s_globals[GLOBAL_SCRIPT_COUNT];
static int s_globals_loaded;
static struct object s_objects[OBJECTS_MAX];
static int s_list_count[LIST_COUNT + 1];    /* LIST_NONE's too */
static struct character_script s_scripts[CHARACTER_SCRIPTS_MAX];
static int s_script_count;
static u32 s_place;
static u32 s_whole_position;
static u32 s_hero_cursor;               /* 0x00592A98: engine functions 112, 126 */
static s32 s_made;
static u32 s_selected[SELECTED_MAX];    /* 0x0068D65C SELECTED CHAR LIST */
static int s_selected_count;
static u32 s_first_selected;            /* 0x0068D688 g_first_selected_char, variable 68 */
static const struct scenemap *s_map;

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int same_name(const char *a, const char *b)
{
    while (*a != 0 && upper((u8)*a) == upper((u8)*b)) {
        a++;
        b++;
    }
    return upper((u8)*a) == upper((u8)*b);
}

static void put_float(u8 *p, float f)
{
    u32 bits;

    memcpy(&bits, &f, sizeof(bits));
    wr_u32(p, bits);
}

/* silver.exe 0x00446CF0, 0x00446B54: the character table's entry for a
 * name, a last digit being the instance; -1 when there is none. */
static int character_index(char *name, int *instance)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_CHARACTERS);
    size_t n = strlen(name);
    int i;

    *instance = 0;
    if (n > 0 && name[n - 1] >= '0' && name[n - 1] <= '9') {
        *instance = name[n - 1] - '0';
        name[n - 1] = 0;
    }
    for (i = 0; table != 0 && i < CHARACTER_TABLE_MAX; i++) {
        u8 *entry = script_memory(table + (u32)i * CHARACTER_ENTRY, CHARACTER_ENTRY);
        const char *entry_name;

        if (entry == NULL || rd_u32(entry) == 0) {
            break;
        }
        entry_name = script_string(rd_u32(entry));
        if (entry_name != NULL && same_name(entry_name, name)) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x00446DD8: the name the table shows for a character
 * (entry +0x10), or 0. */
static u32 character_shown_name(int index)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_CHARACTERS);
    const u8 *entry = table != 0 && index >= 0
                    ? script_memory(table + (u32)index * CHARACTER_ENTRY, CHARACTER_ENTRY) : NULL;

    return entry != NULL ? rd_u32(entry + CHARACTER_ENTRY_SHOWN) : 0;
}

/* The character's own script, loaded once for every object of it. */
static struct script *character_script(const char *name)
{
    char path[128];
    int i;

    for (i = 0; i < s_script_count; i++) {
        if (same_name(s_scripts[i].name, name)) {
            return &s_scripts[i].script;
        }
    }
    if (s_script_count == CHARACTER_SCRIPTS_MAX) {
        slv_log("character %s: too many character scripts\n", name);
        return NULL;
    }
    snprintf(path, sizeof(path), "chars/%s/%s.SCT", name, name);
    if (!script_load(&s_scripts[s_script_count].script, path)) {
        slv_log("character %s: no script %s\n", name, path);
        return NULL;
    }
    snprintf(s_scripts[s_script_count].name, OBJECT_NAME_SIZE, "%s", name);
    return &s_scripts[s_script_count++].script;
}

static void object_free(struct object *o)
{
    int i;

    for (i = 0; i < PART_COUNT; i++) {
        script_heap_free(o->parts[i]);
    }
    for (i = 0; i < o->set_anim_count; i++) {
        script_heap_free(o->set_anims[i]);
    }
    script_heap_free(o->address);
    s_list_count[o->list]--;
    charanim_free((int)(o - s_objects));
    combat_forget((int)(o - s_objects));
    movement_forget((int)(o - s_objects));
    pie_forget(o->address);
    ai_forget(o->address);
    memset(o, 0, sizeof(*o));
}

static void unselect(u32 object);
static void stats_settle(u32 object);
static void stats_first(u32 stats);

/* silver.exe 0x004C61A6: the character gets its copy of the move sets
 * (SCRIPT_VAR_MOVE_SETS) at part +0x70's +0x16C, and +0x3CC cleared. */
static void move_sets_copy(struct object *o)
{
    u32 sets = (u32)script_variable(SCRIPT_VAR_MOVE_SETS);
    u8 *part = script_memory(o->parts[PART_70_INDEX], PARTS[PART_70_INDEX][1]);
    const u8 *from = sets != 0 ? script_memory(sets, COMBAT_MOVE_SETS_SIZE) : NULL;

    if (part == NULL) {
        return;
    }
    if (from != NULL) {
        memcpy(part + COMBAT_MOVE_SETS, from, COMBAT_MOVE_SETS_SIZE);
    }
    memset(part + PART_70_3CC, 0, COMBAT_MOVE_SETS_SIZE);
}

static u8 *state_of(u32 object)
{
    const struct object *o = NULL;
    int i;

    for (i = 0; i < OBJECTS_MAX && o == NULL; i++) {
        if (s_objects[i].address == object) {
            o = &s_objects[i];
        }
    }
    return o != NULL ? script_memory(o->parts[STATE_PART] + STATE, 1) : NULL;
}

static void set_first_selected(u32 object)
{
    s_first_selected = object;
    script_set_variable(SCRIPT_VAR_FIRST_SELECTED, (s32)object);
}

/* silver.exe 0x005392B0 select_char: the one selected, the rest of the
 * party in it. Not done: what it does when the selection changed. */
static void select_char(u32 object)
{
    int i;

    set_first_selected(0);
    for (i = 0; i < s_selected_count; i++) {
        u8 *state = state_of(s_selected[i]);

        if (state != NULL) {
            *state = s_selected[i] == object ? STATE_SELECTED : STATE_IN_PARTY;
        }
        if (s_selected[i] == object) {
            set_first_selected(object);
        }
    }
}

/* silver.exe 0x005395E0 select_char_add: into the party, and selected
 * when no one is. */
static void select_char_add(u32 object)
{
    int i;

    for (i = 0; i < s_selected_count; i++) {
        if (s_selected[i] == object) {
            if (s_first_selected == 0) {
                select_char(object);
            }
            return;
        }
    }
    if (s_selected_count == SELECTED_MAX) {
        slv_log("the party is full\n");
        return;
    }
    s_selected[s_selected_count++] = object;
    *state_of(object) = STATE_IN_PARTY;
    if (s_first_selected == 0) {
        select_char(object);
    }
}

/* silver.exe 0x004DFB04 hero_add: DAVID goes first in the hero list (the
 * others after the last), and the first hero made is selected. */
static void hero_add(struct object *o)
{
    const u8 *object = script_memory(o->address, OBJECT_SIZE);

    if (s_list_count[LIST_HERO] > 1 && (rd_u32(object + OBJECT_ID) & OBJECT_ID_CHARACTER) != HERO_FIRST_ID) {
        o->order = ++s_made;
    } else {
        o->order = -(++s_made);
    }
    if (!(rd_u32(object + OBJECT_FLAGS) & FLAG_NOT_SELECTED) && s_first_selected == 0) {
        select_char_add(o->address);
    }
}

/* The list of a name's first letter and the flags it gives; -1 for the
 * kinds that are not characters. */
static int name_list(int letter, u32 *flags)
{
    switch (letter) {
    case 'H': *flags = FLAG_HERO; return LIST_HERO;
    case 'F': *flags = OBJECT_FLAG_ENEMY; return LIST_ENEMY;
    case 'N': *flags = OBJECT_FLAG_NPC; return LIST_NPC;
    case 'B': *flags = OBJECT_FLAG_INANIMATE; return LIST_INANIMATE;
    default: return -1;
    }
}

/* The flags of a name's last character, which is taken off. */
static u32 name_suffix(char *name, u32 flags)
{
    size_t n = strlen(name);
    u32 more = 0;

    if (n == 0) {
        return 0;
    }
    switch (name[n - 1]) {
    case '.': more = SUFFIX_DOT; break;
    case '!': more = flags & FLAG_HERO_BIT ? SUFFIX_BANG_HERO : SUFFIX_BANG; break;
    case '*': more = SUFFIX_STAR; break;
    default: return 0;
    }
    name[n - 1] = 0;
    return more;
}

/* silver.exe 0x004C4C92: the character's start by its place word. Ours
 * sets at once the state its first tick would. */
static void start_state(u8 *object, int index)
{
    u32 word = rd_u32(object + OBJECT_STATE);
    int start = word < START_WORDS ? START_OF_WORD[word] : START_NONE;
    static u32 s_not_done[START_WORDS];

    wr_u32(object + OBJECT_START_WORD, word);
    switch (start) {
    case START_HOVER:
        wr_u32(object + OBJECT_FLAGS, rd_u32(object + OBJECT_FLAGS) | FLAG_FLIES);
        wr_u32(object + OBJECT_FLAGS_18, rd_u32(object + OBJECT_FLAGS_18) | FLAGS_18_HOVER);
        wr_u32(object + OBJECT_STATE, OBJECT_STANDING);
        break;
    case START_STAND:
        wr_u32(object + OBJECT_STATE, OBJECT_STANDING);
        break;
    case START_DROP:
        /* silver.exe 0x004C51B8: the face under it (0x004DD6B8, "No face
         * under %s start position"), then the drop's events
         * (char_drop_start 0x004E18A0, 0x00425AE4, 0x004C3D44,
         * 0x004DE63C). Ours: it stands and drops at once (movement_drop,
         * as f41's). */
        wr_u32(object + OBJECT_STATE, OBJECT_STANDING);
        if (!movement_drop(index)) {
            slv_log("No face under %s start position\n", (const char *)object + OBJECT_NAME);
        }
        break;
    case START_MIMIC:
        treasure_mimic_start(index);
        break;
    case START_541A80:
    case START_541CA4:
        treasure_start(index, start == START_541CA4);
        break;
    case START_SILVORB:
        silvorb_start(index);
        break;
    case START_NONE:
        slv_log("Illegal Character Init State %u in 'init_character' For '%s'\n", (unsigned)word,
                (const char *)object + OBJECT_NAME);
        break;
    default:
        if (s_not_done[word]++ == 0) {
            slv_log("%s: start state %u not done yet\n", (const char *)object + OBJECT_NAME,
                    (unsigned)word);
        }
        break;
    }
}

static int s_restoring;             /* ours: object_restore makes it */

static s32 native_tag(s32 object, s32 name, s32 c, s32 d);

/* silver.exe 0x004C4A70: +0xCC, the portrait of its name past the kind
 * letter (dialog_portrait); ours keeps the frame + 1, 0 for none. */
static void set_portrait(u8 *object)
{
    int frame = textbox_portrait_frame((const char *)object + OBJECT_NAME + 1);

    wr_u32(object + OBJECT_PORTRAIT, frame >= 0 ? (u32)frame + 1 : 0);
}

/* silver.exe 0x004C4774 object_new_character: an object, its parts, its
 * script run, at the place. The object's address, or a NEW_ value. */
static u32 word_at(u32 address);

/* Ours: a scene entered again for a saved game runs its act's start
 * again, and its script makes the act's heroes, who are still here (the
 * original saves only where its scripts expect them). It gets those. */
#define RECORD_FLAGS_18_KEPT 0xF3FFF7FEu    /* 0x0051E684 */
#define RECORD_FLAGS_1C_KEPT 0xFFFEFF38u    /* 0x0051E695 */
static int s_entering_saved;
static int s_made_again[OBJECTS_MAX];

static struct object *hero_here(u32 id)
{
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        struct object *o = &s_objects[i];

        if (o->address != 0 && o->list == LIST_HERO && word_at(o->address + OBJECT_ID) == id) {
            return o;
        }
    }
    return NULL;
}

/* The character stands where the script makes it, with nothing begun:
 * its things and its statistics stay. */
static s32 make_again(struct object *o, u32 flags)
{
    u8 *object = script_memory(o->address, OBJECT_SIZE), *place = script_memory(s_place, PLACE_SIZE);
    int index = (int)(o - s_objects), i;
    float at[3];

    slv_log("object %s: here already\n", (const char *)object + OBJECT_NAME);
    s_made_again[index] = 1;
    charanim_free(index);
    combat_forget(index);
    movement_forget(index);
    ai_init(o->address);
    wr_u32(object + OBJECT_FLAGS, (rd_u32(object + OBJECT_FLAGS) & ~SUFFIX_DOT) | flags);
    wr_u32(object + OBJECT_FLAGS_18, rd_u32(object + OBJECT_FLAGS_18) & RECORD_FLAGS_18_KEPT);
    wr_u32(object + OBJECT_FLAGS_1C, rd_u32(object + OBJECT_FLAGS_1C) & RECORD_FLAGS_1C_KEPT);
    wr_u32(object + OBJECT_STATE, rd_u32(place + PLACE_WORD));
    for (i = 0; i < 3; i++) {
        at[i] = (float)(s32)rd_u32(place + PLACE_X + 4 * (u32)i);
    }
    object_place(index, at, (float)(s32)rd_u32(place + PLACE_ANGLE));
    start_state(object, index);
    script_set_variable(SCRIPT_VAR_OBJECT, (s32)o->address);
    ai_hero_start(o->address);
    return (s32)o->address;
}

void object_enter_saved(int entering)
{
    s_entering_saved = entering;
    if (entering) {
        memset(s_made_again, 0, sizeof(s_made_again));
    }
}

int object_made_again(int index)
{
    return index >= 0 && index < OBJECTS_MAX && s_made_again[index];
}

/* Ours: saves made before that may hold a hero twice. The one selected
 * stays, else the first made. */
void object_drop_doubles(void)
{
    int i, j;

    for (i = 0; i < OBJECTS_MAX; i++) {
        for (j = 0; j < OBJECTS_MAX; j++) {
            struct object *o = &s_objects[i], *other = &s_objects[j];
            int mine, theirs, k;

            if (i == j || o->address == 0 || other->address == 0 || o->list != LIST_HERO || other->list != LIST_HERO
                || word_at(o->address + OBJECT_ID) != word_at(other->address + OBJECT_ID)) {
                continue;
            }
            for (mine = theirs = k = 0; k < s_selected_count; k++) {
                mine |= s_selected[k] == o->address;
                theirs |= s_selected[k] == other->address;
            }
            if (mine > theirs || (mine == theirs && o->order < other->order)) {
                slv_log("object %s: twice in the saved game, one goes\n",
                        (const char *)script_memory(other->address + OBJECT_NAME, 1));
                unselect(other->address);
                object_free(other);
            }
        }
    }
}

static s32 new_character(const char *given)
{
    char name[OBJECT_NAME_SIZE];
    struct object *o = NULL;
    struct script *script;
    u8 *object, *place, *model;
    u32 flags = 0;
    int list, index, instance, total, i;

    snprintf(name, sizeof(name), "%s", given);
    for (i = 0; name[i] != 0; i++) {
        name[i] = (char)upper((u8)name[i]);
    }
    total = s_list_count[LIST_HERO] + s_list_count[LIST_ENEMY] + s_list_count[LIST_NPC]
          + s_list_count[LIST_INANIMATE];
    if (total >= LISTS_MAX) {
        return NEW_SLOTS_FULL;
    }
    list = name_list(name[0], &flags);
    if (list < 0) {
        return NEW_BAD_NAME;
    }
    if (s_list_count[list] >= LIST_MAX[list]) {
        return NEW_LIST_FULL;
    }
    flags |= name_suffix(name, flags);
    index = character_index(name + 1, &instance);
    if (index < 0) {
        return NEW_BAD_NAME;
    }
    if (s_entering_saved && list == LIST_HERO
        && (o = hero_here(((u32)(index + 1) << 16) + (u32)instance)) != NULL) {
        return make_again(o, flags);
    }
    for (i = 0; i < OBJECTS_MAX && o == NULL; i++) {
        if (s_objects[i].address == 0) {
            o = &s_objects[i];
        }
    }
    if (o == NULL || (o->address = script_heap_new(OBJECT_SIZE)) == 0) {
        return NEW_SLOTS_FULL;
    }
    o->list = list;
    o->order = ++s_made;
    snprintf(o->base, sizeof(o->base), "%s", name + 1);
    s_list_count[list]++;
    for (i = 0; i < PART_COUNT; i++) {
        o->parts[i] = script_heap_new(PARTS[i][1]);
        if (o->parts[i] == 0) {
            object_free(o);
            return NEW_SLOTS_FULL;
        }
        wr_u32(script_memory(o->address + PARTS[i][0], 4), o->parts[i]);
    }
    stats_first(o->parts[PART_STATS]);  /* 0x004C4AC6 */
    ai_init(o->address);                /* 0x004C4ACE */
    object = script_memory(o->address, OBJECT_SIZE);
    wr_u32(object, OBJECT_MAGIC);
    wr_u32(object + OBJECT_ID, ((u32)(index + 1) << 16) + (u32)instance);
    wr_u32(object + OBJECT_HANDLE, character_shown_name(index));  /* 0x004C4A2E */
    wr_u32(object + OBJECT_FLAGS, OBJECT_FLAG_CHARACTER | flags);
    snprintf((char *)object + OBJECT_NAME, OBJECT_NAME_SIZE, "%s", name);
    set_portrait(object);

    script_set_variable(SCRIPT_VAR_OBJECT, (s32)o->address);
    script = character_script(name + 1);
    script_set_variable(SCRIPT_VAR_OWN_ANIMS, 0);       /* 0x004C6130 */
    script_set_variable(SCRIPT_VAR_SECOND_ANIMS, 0);
    if (script != NULL) {
        script_run(script, CHARACTER_ENTRY_PARTS);
        script_set_variable(SCRIPT_VAR_OBJECT, (s32)o->address);
        script_run(script, CHARACTER_ENTRY_SETUP);
    }
    o->own_anims = (u32)script_variable(SCRIPT_VAR_OWN_ANIMS);
    move_sets_copy(o);
    stats_settle(o->address);           /* 0x004C4AFA */
    native_tag((s32)o->address, 0, 0, 0);   /* 0x004C4B04: "NULL", the default topic (0x0055FA8C) */
    model = script_memory(o->parts[0], PARTS[0][1]);
    put_float(model + MODEL_5C, MODEL_5C_FIRST);      /* 0x004C2E18 */
    put_float(model + MODEL_60, MODEL_60_FIRST);
    if (!s_restoring) {                 /* 0x0051EBD9 clears the list it reads */
        pie_character_items(o->address);    /* 0x004C4BE3 */
    }

    /* 0x004BC474: the place. */
    place = script_memory(s_place, PLACE_SIZE);
    model = script_memory(o->parts[0], PARTS[0][1]);
    wr_u32(object + OBJECT_STATE, rd_u32(place + PLACE_WORD));
    for (i = 0; i < 3; i++) {
        float f = (float)(s32)rd_u32(place + PLACE_X + 4 * (u32)i);

        put_float(model + MODEL_POSITION + 4 * (u32)i, f);
        put_float(model + MODEL_POSITION_2 + 4 * (u32)i, f);
    }
    o->angle = (float)(s32)rd_u32(place + PLACE_ANGLE);
    start_state(object, (int)(o - s_objects));
    if (rd_u32(object + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) {
        door_enemy_came();              /* 0x004C4CFA */
    }
    party_character_made(o->address);    /* 0x004C4D02 */
    if (flags & FLAG_HERO_BIT) {
        hero_add(o);
    }
    ai_hero_start(o->address);          /* 0x004C4D55 */
    return (s32)o->address;
}

/* Engine function 188 (silver.exe 0x004E3494 native_character_script,
 * 0x004E3508): f188(name) loads a character ahead of its making. The
 * original loads its script, runs the script's entry 1 with the engine
 * collecting (0x005C6110 bit 0) the animations (0x004E3674) and sounds
 * (0x004E3740) it names, and loads them. Here the script is loaded; the
 * animations and sounds load when first used. */
static s32 native_preload_character(s32 name, s32 b, s32 c, s32 d)
{
    const char *n = script_string((u32)name);

    (void)b;
    (void)c;
    (void)d;
    if (n == NULL) {
        slv_log("Ensure Failed. (char_name_p != NULL)\n");
        return 0;
    }
    character_script(n);
    return 0;
}

/* A 16.16 place coordinate to a whole one, toward zero (0x004BC2A5:
 * the original adds 0xFFFF to a negative one and shifts). */
static s32 place_whole(u32 fixed)
{
    return (s32)fixed / PLACE_ONE;
}

/* silver.exe 0x004BC294 object_new_by_name: the place's coordinates
 * made whole, then the object its name's first letter says. */
static s32 make_by_name(const char *name)
{
    u8 *place = script_memory(s_place, PLACE_SIZE);
    s32 result;
    int i;

    if (name == NULL || place == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        u8 *p = place + PLACE_X + 4 * (u32)i;

        wr_u32(p, (u32)place_whole(rd_u32(p)));
    }
    if (name[0] == 'I' || name[0] == 'i') {
        float at[3];

        for (i = 0; i < 3; i++) {
            at[i] = (float)(s32)rd_u32(place + PLACE_X + 4 * (u32)i);
        }
        return (s32)pie_item_by_name(name, at, rd_u32(place + PLACE_WORD));
    }
    if (name[0] == 'E' || name[0] == 'e') {
        /* Effects (0x004BC3C0): not done. */
        slv_log("object %s: effects not done yet\n", name);
        return 0;
    }
    result = new_character(name);
    switch (result) {
    case NEW_BAD_NAME: slv_log("Invalid Character Name %s\n", name); return 0;
    case NEW_LIST_FULL: slv_log("Exceeded List Nodes (Hero/Enemy/NPC?) with character %s\n", name); return 0;
    case NEW_SLOTS_FULL: slv_log("Exceeded Char Slots with character %s\n", name); return 0;
    default: return result;
    }
}

/* Sets the place (SCRIPT_OBJECT_PLACE) as engine function 147 does
 * (0x00432754: the coordinates in 16.16) and makes the object. 0 when
 * it cannot. */
static s32 make_at(const char *name, const s32 at[3], s32 angle, u32 word)
{
    u8 *place = script_memory(s_place, PLACE_SIZE);
    int i;

    if (place == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        wr_u32(place + PLACE_X + 4 * (u32)i, (u32)at[i] << PLACE_SHIFT);
    }
    wr_u32(place + PLACE_ANGLE, (u32)(angle < 0 ? angle + FULL_TURN : angle));
    wr_u32(place + PLACE_WORD, word);
    return make_by_name(name);
}

/* Engine function 161 (silver.exe 0x004BC294 object_new_by_name):
 * f161(name), at the place the script has set (16.16 coordinates). */
static s32 native_new_by_name(s32 name, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    return make_by_name(script_string((u32)name));
}

/* The character with an id ((table index + 1) << 16 | instance), from
 * the hero, enemy, NPC and inanimate lists in turn. The original's lists
 * are linked; here a list is searched in the order its objects were
 * made. */
static const struct object *find_character(u32 id)
{
    int list, i;
    const struct object *found = NULL;

    for (list = 0; list < LIST_COUNT && found == NULL; list++) {
        for (i = 0; i < OBJECTS_MAX; i++) {
            const struct object *o = &s_objects[i];
            u8 *object = o->address != 0 ? script_memory(o->address + OBJECT_ID, 4) : NULL;

            if (object != NULL && o->list == list && rd_u32(object) == id
                && (found == NULL || o->order < found->order)) {
                found = o;
            }
        }
    }
    return found;
}

/* Engine function 105 (silver.exe 0x0042FC84): find_character. The
 * original stops the game when there is none ("Character Handle 0x%x
 * For Character '%s' Not Found"). */
static s32 native_find_character(s32 id, s32 b, s32 c, s32 d)
{
    const struct object *found = find_character((u32)id);

    (void)b;
    (void)c;
    (void)d;
    if (found == NULL) {
        slv_log("Character Handle 0x%x Not Found In Hero/Enemy/NPC/Inanimate Lists\n", (unsigned)id);
        return 0;
    }
    return (s32)found->address;
}

/* Engine function 22 (silver.exe 0x0042FE58): find_character, 0 when
 * there is none. */
/* Engine function 14 (silver.exe 0x00434038): f14(&vector), its three
 * whole numbers made floats in place ("vec_p != NULL"). */
static s32 native_whole_to_floats(s32 vector, s32 b, s32 c, s32 d)
{
    u8 *p = vector != 0 ? script_memory((u32)vector, 12) : NULL;
    int i;

    (void)b;
    (void)c;
    (void)d;
    if (p == NULL) {
        slv_log("Ensure Failed. (vec_p != NULL)\n");
        return 0;
    }
    for (i = 0; i < 3; i++) {
        put_float(p + 4 * i, (float)(s32)rd_u32(p + 4 * i));
    }
    return 0;
}

static u32 word_at(u32 address);
static struct object *character_checked(s32 address, int fn);
static const struct object *next_hero(const struct object *after);

static void put_word(u32 address, u32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, value);
    }
}

/* Engine function 170 (silver.exe 0x004E97C4, charfx.c): f170(object)
 * hides a chest: charfx.c draws it as a haze and keeps it from opening
 * until an Amulet of Seeing shows it. */
static s32 native_hide_chest(s32 object, s32 b, s32 c, s32 d)
{
    u8 *o = object != 0 ? script_memory((u32)object, OBJECT_SIZE) : NULL;

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Accessing NULL Object\n");
        return 0;
    }
    wr_u32(o + OBJECT_FLAGS_1C, rd_u32(o + OBJECT_FLAGS_1C) | FLAGS_1C_HIDDEN);
    return 0;
}

/* silver.exe 0x00446CA8 character_name_by_id: the folder of the looks an
 * object has now. */
static const char *looks_of(const struct object *o)
{
    const u8 *p = script_memory(o->address, OBJECT_SIZE), *entry;
    u32 id = p != NULL ? rd_u32(p + OBJECT_LOOKS_ID) : 0;
    const char *name;

    if (id == 0) {
        return o->base;
    }
    entry = script_memory((u32)script_variable(SCRIPT_VAR_CHARACTERS) + (((id >> 16) - 1) & 0xFFFF) * CHARACTER_ENTRY, 4);
    name = entry != NULL ? script_string(rd_u32(entry)) : NULL;
    return name != NULL ? name : o->base;
}

static void stats_level(u32 object, int level);

void object_set_level(int index, int level)
{
    if (object_address(index) != 0) {
        stats_level(object_address(index), level);
    }
}

int object_disguised(int index)
{
    return object_address(index) != 0 && word_at(object_address(index) + OBJECT_OWN_ID) != 0;
}

/* Its script again for the looks it has now (object_character_setup,
 * 0x00506724): the animations; the statistics stay (0x0050671A, copied
 * out and back), and ours, the flags and what it has on. */
static void looks_setup(struct object *o)
{
    static u8 stats[0x120], part70[0x60C];     /* as PARTS */
    u8 *s = script_memory(o->parts[PART_STATS], sizeof(stats));
    u8 *p = script_memory(o->parts[PART_70_INDEX], sizeof(part70));
    u8 *object = script_memory(o->address, OBJECT_SIZE);
    struct script *script;
    u32 flags, flags18, flags1c;

    if (s == NULL || p == NULL || object == NULL) {
        return;
    }
    memcpy(stats, s, sizeof(stats));
    memcpy(part70, p, sizeof(part70));
    flags = rd_u32(object + OBJECT_FLAGS);
    flags18 = rd_u32(object + OBJECT_FLAGS_18);
    flags1c = rd_u32(object + OBJECT_FLAGS_1C);
    script_set_variable(SCRIPT_VAR_OBJECT, (s32)o->address);
    script = character_script(looks_of(o));
    script_set_variable(SCRIPT_VAR_OWN_ANIMS, 0);
    script_set_variable(SCRIPT_VAR_SECOND_ANIMS, 0);
    if (script != NULL) {
        script_run(script, CHARACTER_ENTRY_PARTS);
        script_set_variable(SCRIPT_VAR_OBJECT, (s32)o->address);
        script_run(script, CHARACTER_ENTRY_SETUP);
    }
    o->own_anims = (u32)script_variable(SCRIPT_VAR_OWN_ANIMS);
    memcpy(script_memory(o->parts[PART_STATS], sizeof(stats)), stats, sizeof(stats));
    memcpy(script_memory(o->parts[PART_70_INDEX], sizeof(part70)), part70, sizeof(part70));
    object = script_memory(o->address, OBJECT_SIZE);
    wr_u32(object + OBJECT_FLAGS, flags);
    wr_u32(object + OBJECT_FLAGS_18, flags18);
    wr_u32(object + OBJECT_FLAGS_1C, flags1c);
}

void object_disguise(int index, u32 looks)
{
    struct object *o = index >= 0 && index < OBJECTS_MAX && s_objects[index].address != 0 ? &s_objects[index] : NULL;
    u8 *p = o != NULL ? script_memory(o->address, OBJECT_SIZE) : NULL;

    if (p == NULL) {
        return;
    }
    wr_u32(p + OBJECT_OWN_ID, looks != 0 ? rd_u32(p + OBJECT_ID) & OBJECT_ID_CHARACTER : 0);
    wr_u32(p + OBJECT_LOOKS_ID, looks);
    looks_setup(o);
    slv_log("%s takes the looks of %s\n", (const char *)script_memory(o->address + OBJECT_NAME, 1), looks_of(o));
}

/* silver.exe 0x005064C8 (weapon.c): f141(character, id), it takes the
 * looks of another character (its model, animations, portrait), or,
 * when it had, its own again: NETHER's David becomes Nemesis' double. */
static s32 native_disguise(s32 object, s32 id, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_DISGUISE);
    int index = o != NULL ? (int)(o - s_objects) : -1;

    (void)c;
    (void)d;
    if (o != NULL) {
        object_disguise(index, object_disguised(index) ? 0 : (u32)id);
    }
    return 0;
}

/* silver.exe 0x00442A0C: f140(id), whether there is room to load a
 * character (15 slots there); ours always has it. */
static s32 native_room_for(s32 id, s32 b, s32 c, s32 d)
{
    (void)id;
    (void)b;
    (void)c;
    (void)d;
    return 1;
}

/* silver.exe 0x004E3420: f143(name), a character's files loaded ahead.
 * Ours loads them when they are first needed. */
static s32 native_load_ahead(s32 name, s32 b, s32 c, s32 d)
{
    (void)name;
    (void)b;
    (void)c;
    (void)d;
    return 0;
}

/* silver.exe 0x0053BB60 (door.c): f59(character), its +0x98 and +0xA8
 * cleared. */
static s32 native_clear_door(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (object != 0) {
        put_word((u32)object + OBJECT_98, 0);
        put_word((u32)object + OBJECT_A8, 0);
    }
    return 0;
}

/* silver.exe 0x0053A550 (select.c): f163(character), the one selected. */
static s32 native_select(s32 object, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (object != 0 && state_of((u32)object) != NULL) {
        set_first_selected(0);
        select_char_add((u32)object);
    }
    return 0;
}

/* silver.exe 0x00538054: f115(), each hero's part +0x80 +0x124 and
 * +0x1C bit 0 cleared, and an event taken from it (0x0044656D: not
 * read). */
static s32 native_heroes_free(s32 a, s32 b, s32 c, s32 d)
{
    const struct object *o;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (o = next_hero(NULL); o != NULL; o = next_hero(o)) {
        put_word(word_at(o->address + OBJECT_PART_80) + PART_80_124, 0);
        put_word(o->address + OBJECT_FLAGS_1C, word_at(o->address + OBJECT_FLAGS_1C) & ~FLAGS_1C_1);
    }
    return 0;
}

/* silver.exe 0x0042FE34, 0x00442B3C char_slots_enemies: f129(), the
 * characters holding a slot of the character memory (0x005B0E90, 15 of
 * them, one character's group counted once) less the heroes, the NPCs
 * and the inanimate, less the slot kept at the start (0x00562B30) unless
 * character 0xC6 (0x00442C00) holds it, less 0x00562B34 (only ever 0):
 * the enemies there are. */
static s32 native_enemy_count(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return s_list_count[LIST_ENEMY];
}

static s32 native_character_here(s32 id, s32 b, s32 c, s32 d)
{
    const struct object *found;

    (void)b;
    (void)c;
    (void)d;
    if ((u32)id >= HANDLE_MAX) {
        slv_log("Ensure Failed. (handle < MAX_HANDLE)\n");
    }
    found = find_character((u32)id);
    return found != NULL ? (s32)found->address : 0;
}

/* x, y, z from script memory. */
static int read_position(s32 address, s32 at[3])
{
    const u8 *p = script_memory((u32)address, 12);
    int i;

    for (i = 0; p != NULL && i < 3; i++) {
        at[i] = (s32)rd_u32(p + 4 * (u32)i);
    }
    return p != NULL;
}

/* Engine function 114 (silver.exe 0x004345A4 get_first_selected_char):
 * the selected hero. The original stops when there is none ("NULL
 * Character Pointer In 'get_first_selected_char'. Should Only Be NULL If
 * All Heros Are Dead."). */
static s32 native_first_selected(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    if (s_first_selected == 0) {
        slv_log("NULL Character Pointer In 'get_first_selected_char'\n");
    }
    return (s32)s_first_selected;
}

/* Engine function 147 (silver.exe 0x00432754): a character by name at a
 * position, facing an angle. f147(&position, name, angle, word). */
static s32 native_new_character(s32 position, s32 name_address, s32 angle, s32 word)
{
    s32 at[3];

    if (!read_position(position, at)) {
        return 0;
    }
    return make_at(script_string((u32)name_address), at, angle, (u32)word);
}

/* Engine function 146 (silver.exe 0x004345DC): f146(door, name, angle,
 * word), engine function 147 at the door's point (its slot's +0x40,
 * in whole numbers, as engine function 150). The original stops the game for a door the scene
 * has not; ours logs it. Not done: the movement part's +0x348 (the
 * door). */
static s32 native_named_at_door(s32 letter, s32 name_address, s32 angle, s32 word)
{
    const struct scenemap_door *door = s_map != NULL ? scenemap_door(s_map, (int)letter) : NULL;
    s32 at[3];

    if (door == NULL) {
        slv_log("Ensure Failed. (door) (f%d)\n", NATIVE_NAMED_AT_DOOR);
        return 0;
    }
    at[0] = (s32)door->x;
    at[1] = (s32)door->y;
    at[2] = (s32)door->z;
    return make_at(script_string((u32)name_address), at, angle, (u32)word);
}

/* Engine function 151 (silver.exe 0x00432864): a character from the
 * templates, its name followed by the instance when there is one.
 * f151(template, instance, &position, angle). Not done: it counts the
 * makings of template 0xB2 (0x0055FD8C) and sets variable 46 around the
 * making from an engine flag (0x00562D70). */
/* A template's name, with the instance when there is one, and its place
 * word. 0 when there is no such template. */
static int template_name(s32 index, s32 instance, char *full, u32 *word)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_TEMPLATES);
    const u8 *entry, *template;
    const char *name;

    entry = script_memory(table + ((u32)index & TEMPLATE_INDEX_MASK) * TEMPLATE_ENTRY, 4);
    template = entry != NULL ? script_memory(rd_u32(entry), 8) : NULL;
    name = template != NULL ? script_string(rd_u32(template)) : NULL;
    if (name == NULL) {
        slv_log("no character template %d\n", (int)index);
        return 0;
    }
    if (instance > 0) {
        snprintf(full, OBJECT_NAME_SIZE, "%s%d", name, (int)instance);
    } else {
        snprintf(full, OBJECT_NAME_SIZE, "%s", name);
    }
    *word = rd_u32(template + 4);
    return 1;
}

/* A template (engine functions 150, 151): {name, place word, sleeping
 * animation, waking animation, items {item, equip, state[, its +0x154
 * for items below 8]} to -1, then the AI (ai_template)}. */
#define ITEM_OBJECT_154 0x154          /* an item object's word a template sets (0x0048DC11) */
#define TEMPLATE_WORD 0x04
#define TEMPLATE_SLEEP 0x08             /* -1, or an animation (0x004DC950) and the AI held */
#define TEMPLATE_WAKE 0x0C              /* -1, or one of 0x00592AD8's (0x00437CE8) */
#define TEMPLATE_ITEMS 0x10
#define TEMPLATE_ITEM_EXTRA_BELOW 8


static u32 template_address(s32 index)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_TEMPLATES);
    const u8 *entry = script_memory(table + ((u32)index & TEMPLATE_INDEX_MASK) * TEMPLATE_ENTRY, 4);

    return entry != NULL ? rd_u32(entry) : 0;
}

/* silver.exe 0x0048DB70: the rest of a template, once the character is
 * made: its items, its AI, a sleeper's animation (ai_sleep) and the
 * effect it comes with (0x0048DDF3, fxscript_new). Not done: state 18's
 * start (0x0048DDAC). */
static void template_setup(u32 object, u32 template)
{
    u8 *o = script_memory(object, OBJECT_SIZE);
    u32 at = template + TEMPLATE_ITEMS;
    s32 sleep = (s32)word_at(template + TEMPLATE_SLEEP), wake = (s32)word_at(template + TEMPLATE_WAKE);

    if (o == NULL) {
        return;
    }
    /* The place word 0x12 sets OBJECT_UNTOUCHED here until it has dropped
     * to the floor (0x004E1F0B); ours drops as it is made (start_state). */
    for (; (s32)word_at(at) != -1; at += 12) {
        s32 item = (s32)word_at(at);
        u32 made = s_entering_saved && object_made_again(object_index(object)) ? 0  /* it has them */
                 : pie_add(object, (int)item, word_at(at + 8), (int)word_at(at + 4));

        if (item < TEMPLATE_ITEM_EXTRA_BELOW) {
            at += 4;
            if (made != 0) {
                wr_u32(script_memory(made + ITEM_OBJECT_154, 4), word_at(at + 8));
            }
        }
    }
    ai_template(object, at + 4, sleep > -1);
    if (sleep > -1) {
        ai_sleep(object, (int)sleep);
    }
    if (wake > -1) {
        fxscript_start(FXSCRIPT_TABLE_6, (int)wake, NULL, object_index(object));
    }
}

/* silver.exe 0x0046DF18: f187(character, &entry), an own animation
 * entry ({name, slot, ...}) loaded for the character after it is made
 * (chars\<character>\<name>.ANM into part +0x7C's +0x74 slot). Ours
 * keeps a copy of the entry's name and slot in the script heap, which
 * the game saves: the entry itself lies in the calling scene's data,
 * which the next scene reuses. The file is found when the slot is
 * played. */
static int set_anim(struct object *o, const char *name, u32 slot)
{
    u32 copy;
    size_t length = strlen(name) + 1;

    copy = script_heap_new((u32)(SET_ANIM_COPY + length));
    if (copy == 0) {
        return 0;
    }
    wr_u32(script_memory(copy + OWN_ANIM_NAME, 4), copy + SET_ANIM_COPY);
    wr_u32(script_memory(copy + OWN_ANIM_SLOT, 4), slot);
    memcpy(script_memory(copy + SET_ANIM_COPY, (u32)length), name, length);
    if (o->set_anim_count == SET_ANIMS_MAX) {
        script_heap_free(o->set_anims[0]);
        memmove(o->set_anims, o->set_anims + 1, sizeof(o->set_anims) - sizeof(o->set_anims[0]));
        o->set_anim_count--;
    }
    o->set_anims[o->set_anim_count++] = copy;
    return 1;
}

static s32 native_set_anim(s32 object, s32 entry, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_SET_ANIM);
    const char *name;

    (void)c;
    (void)d;
    if (o == NULL || entry == 0 || (name = script_string(word_at((u32)entry + OWN_ANIM_NAME))) == NULL) {
        return 0;
    }
    set_anim(o, name, word_at((u32)entry + OWN_ANIM_SLOT));
    return 0;
}

int object_set_own_anim(int index, int slot, const char *name)
{
    struct object *o = index >= 0 && index < OBJECTS_MAX && s_objects[index].address != 0 ? &s_objects[index] : NULL;
    int i;

    if (o == NULL) {
        return 0;
    }
    for (i = o->set_anim_count - 1; i >= 0; i--) {
        if ((s32)word_at(o->set_anims[i] + OWN_ANIM_SLOT) == slot) {
            script_heap_free(o->set_anims[i]);
            memmove(o->set_anims + i, o->set_anims + i + 1, sizeof(o->set_anims[0]) * (size_t)(o->set_anim_count - i - 1));
            o->set_anim_count--;
        }
    }
    return name == NULL || set_anim(o, name, (u32)slot);
}

/* silver.exe 0x0048DFC0: f81(character, template), the template's AI
 * (after its items) given to a character made already. */
static s32 native_template_ai(s32 object, s32 index, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_TEMPLATE_AI);
    u32 template = template_address(index), at;

    (void)c;
    (void)d;
    if (o == NULL || template == 0) {
        return 0;
    }
    for (at = template + TEMPLATE_ITEMS; (s32)word_at(at) != -1; at += 12) {
        if ((s32)word_at(at) < TEMPLATE_ITEM_EXTRA_BELOW) {
            at += 4;
        }
    }
    ai_template(o->address, at + 4, 0);
    return 0;
}

static s32 from_template(s32 index, s32 instance, const s32 at[3], s32 angle)
{
    char full[OBJECT_NAME_SIZE];
    s32 made;
    u32 word;

    if (!template_name(index, instance, full, &word)) {
        return 0;
    }
    made = make_at(full, at, angle, word);
    if (made != 0) {
        template_setup((u32)made, template_address(index));
    }
    return made;
}

static s32 native_new_from_template(s32 index, s32 instance, s32 position, s32 angle)
{
    s32 at[3];

    if (!read_position(position, at)) {
        return 0;
    }
    return from_template(index, instance, at, angle);
}

/* Engine function 150 (silver.exe 0x004346B0 init_char_at_door): a
 * character from the templates at a door of the scene, its position
 * truncated to whole numbers. f150(template, instance, door, angle),
 * door 0 = A. Not done: the same counter and variable 46 as 151. */
static s32 native_new_at_door(s32 index, s32 instance, s32 letter, s32 angle)
{
    const struct scenemap_door *door = s_map != NULL ? scenemap_door(s_map, (int)letter) : NULL;
    s32 at[3];

    if (door == NULL) {
        /* The original stops: "Door %c Does Not Exist in Destination Room." */
        slv_log("Door %c Does Not Exist in Destination Room.\n", (int)('A' + letter));
        return 0;
    }
    at[0] = (s32)door->x;
    at[1] = (s32)door->y;
    at[2] = (s32)door->z;
    return from_template(index, instance, at, angle);
}

int object_template_sleeps(int template)
{
    u32 t = template_address(template);

    return t != 0 && ((s32)word_at(t + TEMPLATE_SLEEP) != -1 || (s32)word_at(t + TEMPLATE_WAKE) != -1);
}

int object_new_from_template(int template, const s32 at[3])
{
    return object_index((u32)from_template(template, 0, at, 0));
}

int object_new_at_door(int template, int letter)
{
    return object_index((u32)native_new_at_door(template, 0, letter, 0));
}

int object_template_kind(int template)
{
    u32 address = template_address(template);
    const u8 *t = address != 0 ? script_memory(address, 4) : NULL;
    const char *name = t != NULL ? script_string(rd_u32(t)) : NULL;

    return name != NULL ? toupper((unsigned char)name[0]) : 0;
}

/* silver.exe 0x0042B880 dialog_find_speaker. The original's lists are
 * linked; here a list is searched in the order its objects were made. */
u32 object_find_speaker(const char *speaker)
{
    char name[OBJECT_NAME_SIZE];
    const struct object *found = NULL;
    size_t n;
    u32 instance = 0;
    int list, i;

    snprintf(name, sizeof(name), "%s", speaker);
    n = strlen(name);
    if (n > 0 && name[n - 1] >= '0' && name[n - 1] <= '9') {
        instance = (u32)(name[n - 1] - '0');
        name[n - 1] = 0;
    }
    for (list = LIST_HERO; list <= LIST_NPC && found == NULL; list++) {
        for (i = 0; i < OBJECTS_MAX; i++) {
            const struct object *o = &s_objects[i];
            const u8 *object = o->address != 0 ? script_memory(o->address, OBJECT_SIZE) : NULL;

            if (object != NULL && o->list == list
                && same_name((const char *)object + OBJECT_NAME + 1, name)
                && (rd_u32(object + OBJECT_ID) & OBJECT_INSTANCE_MASK) == instance
                && (found == NULL || o->order < found->order)) {
                found = o;
            }
        }
    }
    return found != NULL ? found->address : 0;
}

void object_set_scene_map(const struct scenemap *map)
{
    s_map = map;
}

/* The checks the engine functions on a character make first; its
 * object, or NULL. */
static struct object *character_checked(s32 address, int fn)
{
    const u8 *o;
    int i = object_index((u32)address);

    if (address == 0) {
        slv_log("Accessing NULL Object (f%d)\n", fn);
        return NULL;
    }
    o = script_memory((u32)address, OBJECT_SIZE);
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC || i < 0) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", fn);
        return NULL;
    }
    return &s_objects[i];
}

/* silver.exe 0x004366AC: f102(character), its id (+0x10). */
static s32 native_character_id(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_CHARACTER_ID);
    const u8 *p = o != NULL ? script_memory(o->address, OBJECT_SIZE) : NULL;

    (void)b;
    (void)c;
    (void)d;
    return p != NULL ? (s32)rd_u32(p + OBJECT_ID) : 0;
}

/* silver.exe 0x00455454 (panel.c): f259(character), an enemy gets
 * flags +0x1C bit 0x04000000; others nothing. The flag goes when the
 * character's kind changes (0x004353B1). */
static s32 native_on_panel(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_ON_PANEL);
    u8 *p = o != NULL ? script_memory(o->address, OBJECT_SIZE) : NULL;

    (void)b;
    (void)c;
    (void)d;
    if (p != NULL && (rd_u32(p + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
        wr_u32(p + OBJECT_FLAGS_1C, rd_u32(p + OBJECT_FLAGS_1C) | FLAGS_1C_ON_PANEL);
    }
    return 0;
}

/* silver.exe 0x00446984: f265(character, n), pair n (0 to 3; -1 none)
 * of charstat.sct's table (variable 78): its first word goes in +0x68,
 * its second, unless -1, picks a frame of BIGPORTS (0x00592A58) for
 * +0xCC, the inventory page's portrait. */
static s32 native_set_handle(s32 object, s32 n, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_SET_HANDLE);
    u32 table = (u32)script_variable(SCRIPT_VAR_HANDLES);
    const u8 *pair = table != 0 && n >= 0 && n < HANDLES ? script_memory(table + 8 * (u32)n, 8) : NULL;
    u8 *p = o != NULL ? script_memory(o->address, OBJECT_SIZE) : NULL;

    (void)c;
    (void)d;
    if (p == NULL) {
        return 0;
    }
    if (n >= HANDLES) {
        slv_log("f%d: no handle %d\n", NATIVE_SET_HANDLE, (int)n);
    }
    if (n == HANDLE_NONE) {
        wr_u32(p + OBJECT_HANDLE, 0);
    } else if (pair != NULL) {
        wr_u32(p + OBJECT_HANDLE, rd_u32(pair));
        if ((s32)rd_u32(pair + 4) != HANDLE_NONE) {
            wr_u32(p + OBJECT_PORTRAIT, rd_u32(pair + 4) + 1);
        }
    }
    return 0;
}

/* silver.exe 0x00431640: f103(object), the address of its position
 * in whole units (toward zero), in one vector every call shares. */
static s32 native_position_whole(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_POSITION_WHOLE);
    u8 *out = script_memory(s_whole_position, WHOLE_POSITION_SIZE);
    const u8 *model;
    int i;

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL || out == NULL || (model = script_memory(o->parts[0], PARTS[0][1])) == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        wr_u32(out + 4 * (u32)i, (u32)(s32)rd_f32(model + MODEL_POSITION + 4 * (u32)i));
    }
    return (s32)s_whole_position;
}

/* silver.exe 0x00431510: f106(object), the address of its position (the
 * model's +0x10, three floats). */
static s32 native_position(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_POSITION);

    (void)b;
    (void)c;
    (void)d;
    return o != NULL ? (s32)(o->parts[0] + MODEL_POSITION) : 0;
}

/* silver.exe 0x00434F7C: f194(object, scale) in 16.16, the model's +0x5C. */
static s32 native_scale(s32 object, s32 scale, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_SCALE);
    u8 *model;

    (void)c;
    (void)d;
    if (o != NULL && (model = script_memory(o->parts[0], PARTS[0][1])) != NULL) {
        put_float(model + MODEL_5C, (float)scale / SCALE_ONE);
    }
    return 0;
}

/* silver.exe 0x0042A218: f268(object, name) sets part +0x80's name, at
 * most 15 letters ("NULL" without one). */
static s32 native_tag(s32 object, s32 name, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_TAG);
    const char *n = name != 0 ? script_string((u32)name) : TAG_NONE;
    char *tag;

    (void)c;
    (void)d;
    if (o == NULL || n == NULL || (tag = (char *)script_memory(o->parts[STATE_PART] + PART_80_TAG, TAG_SIZE)) == NULL) {
        return 0;
    }
    if (strlen(n) >= TAG_SIZE) {
        slv_log("f268: '%s' is longer than %d letters\n", n, TAG_SIZE - 1);
    }
    snprintf(tag, TAG_SIZE, "%s", n);
    return 0;
}

/* silver.exe 0x0042A190: f264(tag), engine function 268 for every hero
 * (0x005D3CFC) and then every NPC (0x005D3C84). */
static s32 native_tag_all(s32 name, s32 b, s32 c, s32 d)
{
    int list, i;

    (void)b;
    (void)c;
    (void)d;
    for (list = LIST_HERO; list <= LIST_NPC; list++) {
        if (list == LIST_ENEMY) {
            continue;
        }
        for (i = 0; i < OBJECTS_MAX; i++) {
            if (s_objects[i].address != 0 && s_objects[i].list == list) {
                native_tag((s32)s_objects[i].address, name, 0, 0);
            }
        }
    }
    return 0;
}

/* The heroes (HERO_L, 0x005D3CFC) in the order of their list: ours, the
 * order they were made. The next after `after` (NULL: the first). */
static const struct object *next_hero(const struct object *after)
{
    const struct object *best = NULL;
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        const struct object *o = &s_objects[i];

        if (o->address != 0 && o->list == LIST_HERO && (after == NULL || o->order > after->order)
            && (best == NULL || o->order < best->order)) {
            best = o;
        }
    }
    return best;
}

/* silver.exe 0x004C15B8: whether p is on the left of the line from a to
 * b, seen from above (x and z). */
static int past_line(const float a[3], const float b[3], const float p[3])
{
    float dz = a[2] - b[2], dx = b[0] - a[0];

    return dx * p[2] + dz * p[0] > dx * a[2] + dz * a[0];
}

/* An object's position, 0 when it has no model. */
static int position_of(const struct object *o, float out[3])
{
    const u8 *model = script_memory(o->parts[0], PARTS[0][1]);
    int i;

    if (model == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        out[i] = rd_f32(model + MODEL_POSITION + 4 * (u32)i);
    }
    return 1;
}

/* A line given to the scripts' functions: two points, whole units. */
static int line_at(s32 line, float a[3], float b[3])
{
    const u8 *l = script_memory((u32)line, LINE_SIZE);
    int i;

    if (l == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        a[i] = (float)(s32)rd_u32(l + 4 * (u32)i);
        b[i] = (float)(s32)rd_u32(l + 12 + 4 * (u32)i);
    }
    return 1;
}

/* silver.exe 0x004301A4: f138(&line), the first hero past a line, else
 * 0. The original draws the line when 0x005637A0 is set. */
static s32 native_hero_past_line(s32 line, s32 b, s32 c, s32 d)
{
    const struct object *o;
    float a[3], e[3], p[3];

    (void)b;
    (void)c;
    (void)d;
    if (!line_at(line, a, e)) {
        return 0;
    }
    for (o = next_hero(NULL); o != NULL; o = next_hero(o)) {
        if (position_of(o, p) && past_line(a, e, p)) {
            return (s32)o->address;
        }
    }
    return 0;
}

/* silver.exe 0x0043036C: f299(object, &line), whether it is past a line. */
static s32 native_past_line(s32 object, s32 line, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_PAST_LINE);
    float a[3], e[3], p[3];

    (void)c;
    (void)d;
    return o != NULL && line_at(line, a, e) && position_of(o, p) && past_line(a, e, p);
}

/* silver.exe 0x0043012C: f139(), 1 when every hero has arrived (engine
 * function 37 for each). */
static s32 native_heroes_arrived(s32 a, s32 b, s32 c, s32 d)
{
    const struct object *o;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (o = next_hero(NULL); o != NULL; o = next_hero(o)) {
        if (script_call(NATIVE_ARRIVED, (s32)o->address, 0, 0, 0) == 0) {
            return 0;
        }
    }
    return 1;
}

/* silver.exe 0x00435684: f112(), the first hero, or 0; f126
 * (0x004356CC) the next, until 0. */
static s32 native_first_hero(s32 a, s32 b, s32 c, s32 d)
{
    const struct object *o = next_hero(NULL);

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    s_hero_cursor = o != NULL ? o->address : 0;
    return (s32)s_hero_cursor;
}

static s32 native_next_hero(s32 a, s32 b, s32 c, s32 d)
{
    const struct object *o;
    int i = object_index(s_hero_cursor);

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    if (i < 0) {
        s_hero_cursor = 0;
        return 0;
    }
    o = next_hero(&s_objects[i]);
    s_hero_cursor = o != NULL ? o->address : 0;
    return (s32)s_hero_cursor;
}

/* silver.exe 0x00432238: whether an object is within `reach` of a point
 * (x y z whole), in three dimensions (0x004768E4, squared). */
static int near_point(const struct object *o, const u8 *point, s32 reach)
{
    const u8 *model = script_memory(o->parts[0], PARTS[0][1]);
    float d2 = 0;
    int i;

    if (model == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        float d = (float)(s32)rd_u32(point + 4 * (u32)i) - rd_f32(model + MODEL_POSITION + 4 * (u32)i);

        d2 += d * d;
    }
    return d2 <= (float)(reach * reach);
}

/* Engine function 168: f168(object, &point, reach). */
static s32 native_near(s32 object, s32 point, s32 reach, s32 d)
{
    struct object *o = character_checked(object, NATIVE_NEAR);
    const u8 *p = script_memory((u32)point, 12);

    (void)d;
    return o != NULL && p != NULL && near_point(o, p, reach);
}

/* silver.exe 0x00435724: f171(reach, &point), the first hero within reach
 * of a point, else 0. */
static s32 native_hero_near(s32 reach, s32 point, s32 c, s32 d)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    const struct object *o;

    (void)c;
    (void)d;
    if (p == NULL) {
        slv_log("Ensure Failed. (point_p != NULL)\n");
        return 0;
    }
    for (o = next_hero(NULL); o != NULL; o = next_hero(o)) {
        if (near_point(o, p, reach)) {
            return (s32)o->address;
        }
    }
    return 0;
}

/* silver.exe 0x004E31A0: f208(), how many projectiles fly (PROJECT_L,
 * 0x005D3D04, its +0x14); 0x004F22F0: f209(&line), the first of them
 * past a line. Ours returns none past a line yet (it gives an object). */
static s32 native_projectiles(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return projectile_count();
}

static s32 native_projectile_past_line(s32 line, s32 b, s32 c, s32 d)
{
    (void)line;
    (void)b;
    (void)c;
    (void)d;
    return 0;
}

/* silver.exe 0x00430664: f56(object, state), whether it is in that state
 * (+0x14). */
static s32 native_in_state(s32 object, s32 state, s32 c, s32 d)
{
    const u8 *o = object != 0 ? script_memory((u32)object, OBJECT_SIZE) : NULL;

    (void)c;
    (void)d;
    if (object == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_IN_STATE);
        return 0;
    }
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_IN_STATE);
        return 0;
    }
    return (s32)rd_u32(o + OBJECT_STATE) == state;
}

/* silver.exe 0x00430B88: f120(object), its height (y) in whole units,
 * toward zero. */
/* silver.exe 0x00434138: f169(character, x), whether its x is below
 * x. */
static s32 native_x_below(s32 object, s32 x, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_X_BELOW);
    float p[3];

    (void)c;
    (void)d;
    return o != NULL && position_of(o, p) && (float)x > p[0];
}

/* silver.exe 0x00434284: f179(character, &x y z), lightning from the
 * point strikes the character (0x0050C784, engine function 240's
 * effect: not drawn yet), sound 0x8B plays there, and it dies
 * (0x00530B58). */
static s32 native_strike_down(s32 object, s32 point, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_STRIKE_DOWN);

    (void)c;
    (void)d;
    if (o == NULL) {
        return 0;
    }
    if (point == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_STRIKE_DOWN);
        return 0;
    }
    script_call(NATIVE_SFX_PLAY, SOUND_LIGHTNING, 0, 0, point);
    combat_kill((int)(o - s_objects));
    return 0;
}

/* silver.exe 0x004340DC: f207(&test, &act, c, d), for each enemy (ENEMY_L
 * in order): when test(enemy, c) answers nonzero, act(enemy, d). */
static s32 native_each_enemy(s32 test, s32 act, s32 c, s32 d)
{
    int n, index;

    if (((u32)test & ~NATIVE_ID_MASK) != SCRIPT_NATIVE_ADDR || ((u32)act & ~NATIVE_ID_MASK) != SCRIPT_NATIVE_ADDR) {
        slv_log("f%d: not engine functions\n", NATIVE_EACH_ENEMY);
        return 0;
    }
    for (n = 0; (index = object_enemy(n)) >= 0; n++) {
        s32 enemy = (s32)object_address(index);

        if (script_call((int)((u32)test & NATIVE_ID_MASK), enemy, c, 0, 0)) {
            script_call((int)((u32)act & NATIVE_ID_MASK), enemy, d, 0, 0);
        }
    }
    return 0;
}

/* silver.exe 0x00430A54: f119(character), its x, cut to a whole
 * number. */
static s32 native_x(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_X);
    float p[3];

    (void)b;
    (void)c;
    (void)d;
    return o != NULL && position_of(o, p) ? (s32)p[0] : 0;
}

static s32 native_height(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_HEIGHT);
    float p[3];

    (void)b;
    (void)c;
    (void)d;
    return o != NULL && position_of(o, p) ? (s32)p[1] : 0;
}

/* silver.exe 0x00430E28: f206(value) prints it to the debug console. */
static s32 native_print_hex(s32 value, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    slv_log("%8x (Hex)\n", (unsigned)value);
    return 0;
}

/* silver.exe 0x00434444: f267(object, &point, angle) puts it at a point
 * (whole units), facing an angle in degrees (0x004BC948, << 8). */
static s32 native_put(s32 object, s32 point, s32 angle, s32 d)
{
    struct object *o = character_checked(object, NATIVE_PUT);
    const u8 *p = script_memory((u32)point, 12);
    float at[3];
    int i;

    (void)d;
    if (o == NULL || p == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        at[i] = (float)(s32)rd_u32(p + 4 * (u32)i);
    }
    object_place((int)(o - s_objects), at, (float)angle);
    return 0;
}

int object_flies(u32 address)
{
    return address != 0 && (rd_u32(script_memory(address + OBJECT_FLAGS, 4)) & FLAG_FLIES) != 0;
}

/* silver.exe 0x004C45B0: f95(object), the character stops what it does
 * and stands (char_stand 0x004C73A0, a flier char_hover 0x004C7DC4:
 * state 13). Not done: the five words it clears, 0x0053A750, and
 * character 0xC5's own (0x0053DE24). */
static s32 native_stand(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_STAND);

    (void)b;
    (void)c;
    (void)d;
    if (o != NULL) {
        object_stand((int)(o - s_objects));
        player_stop_door((int)(o - s_objects));
    }
    return 0;
}

void object_stand(int index)
{
    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0) {
        return;
    }
    movement_forget(index);
    charanim_forget(index);
    wr_u32(script_memory(s_objects[index].address + OBJECT_STATE, 4), OBJECT_STANDING);
}

/* silver.exe 0x00430FE0 (dialog.c): f178(character), the character
 * leaves the game: the heroes aiming at it stop (0x00430E74), then it is
 * freed (0x004C68FC). */
static s32 native_remove_character(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_REMOVE_CHARACTER);

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL) {
        return 0;
    }
    object_remove((int)(o - s_objects));
    return 0;
}

/* Engine function 245 (silver.exe 0x004E3078 char.c, its work in
 * 0x00509020 char_fade_away): f245(character), the character stops
 * being one (0x00509084: its parts let go, 0x004C6B08, its flags 2) and
 * an effect (0x005091F0) fades its model out over 60 ticks. Ours
 * removes it as engine function 178 does; the fade is not done. */
static s32 native_fade_away(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_FADE_AWAY);

    (void)b;
    (void)c;
    (void)d;
    if (o != NULL) {
        object_remove((int)(o - s_objects));
    }
    return 0;
}

void object_remove(int index)
{
    struct object *o = index >= 0 && index < OBJECTS_MAX ? &s_objects[index] : NULL;

    if (o == NULL || o->address == 0) {
        return;
    }
    use_forget_target(index);
    unselect(o->address);
    object_free(o);
}

static u32 stat_get(u32 stats, u32 at)
{
    const u8 *p = script_memory(stats + at, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static void stat_put(u32 stats, u32 at, u32 v)
{
    u8 *p = script_memory(stats + at, 4);

    if (p != NULL) {
        wr_u32(p, v);
    }
}

/* silver.exe 0x004C38CC: the statistics of a level, from the bases. A
 * character of no side keeps its bases. */
static void stats_level(u32 object, int level)
{
    u32 stats = rd_u32(script_memory(object + OBJECT_STATS, 4));
    float v[STATS_COUNT];
    int i, l;

    if (stats == 0) {
        return;
    }
    if (level > LEVEL_MAX) {
        level = LEVEL_MAX;
    }
    for (i = 0; i < STATS_COUNT; i++) {
        v[i] = (float)(s32)stat_get(stats, STATS_BASE + 4 * (u32)i);
    }
    if (!(rd_u32(script_memory(object + OBJECT_FLAGS, 4)) & (OBJECT_FLAG_HERO | OBJECT_FLAG_ENEMY | OBJECT_FLAG_NPC))) {
        for (i = 0; i < STATS_COUNT; i++) {
            stat_put(stats, STATS_AT[i], (u32)(s32)v[i]);
        }
    } else {
        float sixth = rd_u32(script_memory(object + OBJECT_FLAGS, 4)) & OBJECT_FLAG_HERO ? LEVEL_GAIN_HERO
                                                                                       : LEVEL_GAIN_OTHER;

        for (l = 1; l < level; l++) {
            for (i = 0; i < STATS_COUNT; i++) {
                if (i == 5) {
                    v[i] = v[i] * sixth + v[i];
                } else if (i == 6) {
                    v[i] = (float)(v[i] * LEVEL_GAIN[i] + v[i] + v[3] * LEVEL_GAIN_7_OF_4);
                } else {
                    v[i] = (float)(v[i] * LEVEL_GAIN[i] + v[i]);
                }
            }
        }
        for (i = 0; i < STATS_COUNT; i++) {
            stat_put(stats, STATS_AT[i], (u32)(s32)(v[i] + STAT_ROUND));
        }
        stat_put(stats, STATS_1C_AGAIN, stat_get(stats, 0x1C));
        stat_put(stats, STATS_20_AGAIN, stat_get(stats, 0x20));
        stat_put(stats, STATS_20_THIRD, stat_get(stats, 0x20));
        stat_put(stats, STATS_1C_THIRD, stat_get(stats, 0x1C));
        stat_put(stats, STATS_D4, 0);
    }
    stat_put(stats, STATS_LEVEL, (u32)level);
}

/* silver.exe 0x004C37B4, the parts done: the bases kept (0x004C3C9C),
 * the statistics of the level the script gave, +0x34 60 when none. */
static void stats_first(u32 stats)
{
    u8 *p = script_memory(stats, PARTS[PART_STATS][1]);
    size_t i;

    if (p == NULL) {
        return;
    }
    for (i = 0; i < sizeof(STATS_FIRST) / sizeof(STATS_FIRST[0]); i++) {
        wr_u32(p + STATS_FIRST[i].at, STATS_FIRST[i].value);
    }
    for (i = 0; i < STATS_ONES_COUNT; i++) {
        put_float(p + STATS_ONES + 4 * i, 1.0f);
    }
}

static void stats_settle(u32 object)
{
    u32 stats = rd_u32(script_memory(object + OBJECT_STATS, 4));
    int i;

    if (stats == 0) {
        return;
    }
    for (i = 0; i < STATS_COUNT; i++) {
        stat_put(stats, STATS_BASE + 4 * (u32)i, stat_get(stats, STATS_AT[i]));
    }
    stats_level(object, (int)(s32)stat_get(stats, STATS_LEVEL));
    if (stat_get(stats, STATS_34) == 0) {
        stat_put(stats, STATS_34, STATS_34_DEFAULT);
    }
}

/* silver.exe 0x004C38CC: f266(character, level). */
static s32 native_set_level(s32 object, s32 level, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_SET_LEVEL);

    (void)c;
    (void)d;
    if (o != NULL) {
        stats_level(o->address, (int)level);
    }
    return 0;
}

/* silver.exe 0x00435254: f15(character, flags), the character's side:
 * the flags are added to +0x20, and when the hero, enemy or NPC bits
 * change it leaves its list (0x004DFCCC, 0x004E04C0, 0x004E0240) for
 * the new one (hero_add 0x004DFB04, 0x004DF86C, 0x004DF9B8). Not done:
 * the portraits (0x004555A8, 0x00455454) and the fight's start
 * (0x0053B488) when it becomes an enemy. */
static s32 native_set_side(s32 object, s32 flags_in, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_SET_SIDE);
    u8 *p;
    u32 flags, now = (u32)flags_in;
    int changed, list;

    (void)c;
    (void)d;
    if (o == NULL || (p = script_memory(o->address, OBJECT_SIZE)) == NULL) {
        return 0;
    }
    flags = rd_u32(p + OBJECT_FLAGS);
    changed = (flags & SIDE_FLAGS) != (now & SIDE_FLAGS);
    if (!(now & SIDE_KEEP_400000)) {
        flags &= ~SIDE_KEEP_400000;
    }
    if (!(now & SIDE_KEEP_4000000)) {
        flags &= ~SIDE_KEEP_4000000;
    }
    if (changed) {
        if (flags & OBJECT_FLAG_HERO) {
            unselect(o->address);
            flags &= ~(OBJECT_FLAG_HERO | OBJECT_FLAG_NPC);
        } else if (flags & OBJECT_FLAG_NPC) {
            flags &= ~OBJECT_FLAG_NPC;
        }
    }
    flags = (flags & ~OBJECT_FLAG_ENEMY) | now;
    if (changed) {
        list = flags & OBJECT_FLAG_HERO ? LIST_HERO : flags & OBJECT_FLAG_ENEMY ? LIST_ENEMY
             : flags & OBJECT_FLAG_NPC ? LIST_NPC : o->list;
        s_list_count[o->list]--;
        s_list_count[list]++;
        o->list = list;
        if (list == LIST_HERO) {
            flags |= FLAG_KEPT;
        } else {
            flags &= ~FLAG_KEPT;
        }
    }
    wr_u32(p + OBJECT_FLAGS, flags);
    if (changed && o->list == LIST_HERO) {
        hero_add(o);
    }
    return 0;
}

/* silver.exe 0x004E04C0: f217(character), an NPC is in no list any more:
 * the raft, which nobody is to talk to or to walk round. */
static s32 native_leaves_list(s32 object, s32 b, s32 c, s32 d)
{
    struct object *o = character_checked(object, NATIVE_LEAVES_LIST);

    (void)b;
    (void)c;
    (void)d;
    if (o != NULL && o->list == LIST_NPC) {
        s_list_count[o->list]--;
        o->list = LIST_NONE;
        s_list_count[o->list]++;
        unselect(o->address);
    }
    return 0;
}

/* silver.exe 0x00406B20: f211(lo, hi), lo .. hi - 1 at random. */
static s32 native_random(s32 lo, s32 hi, s32 c, s32 d)
{
    (void)c;
    (void)d;
    return clock_random_range(lo, hi);
}

static const struct {
    int id;
    script_native_fn fn;
} CHARACTER_NATIVES[] = {
    { NATIVE_CHARACTER_HERE, native_character_here },
    { NATIVE_ENEMY_COUNT, native_enemy_count },
    { NATIVE_WHOLE_TO_FLOATS, native_whole_to_floats },
    { NATIVE_CHARFX_GLOW, native_hide_chest },
    { NATIVE_DISGUISE, native_disguise },
    { NATIVE_ROOM_FOR, native_room_for },
    { NATIVE_LOAD_AHEAD, native_load_ahead },
    { NATIVE_CLEAR_DOOR, native_clear_door },
    { NATIVE_SELECT, native_select },
    { NATIVE_HEROES_FREE, native_heroes_free },
    { NATIVE_STAND, native_stand },
    { NATIVE_IN_STATE_55, native_in_state },
    { NATIVE_SET_SIDE, native_set_side },
    { NATIVE_LEAVES_LIST, native_leaves_list },
    { NATIVE_SET_LEVEL, native_set_level },
    { NATIVE_REMOVE_CHARACTER, native_remove_character },
    { NATIVE_FADE_AWAY, native_fade_away },
    { NATIVE_HERO_PAST_LINE, native_hero_past_line },
    { NATIVE_HEROES_ARRIVED, native_heroes_arrived },
    { NATIVE_FIRST_HERO, native_first_hero },
    { NATIVE_NEXT_HERO, native_next_hero },
    { NATIVE_IN_STATE, native_in_state },
    { NATIVE_HEIGHT, native_height },
    { NATIVE_X, native_x },
    { NATIVE_EACH_ENEMY, native_each_enemy },
    { NATIVE_X_BELOW, native_x_below },
    { NATIVE_STRIKE_DOWN, native_strike_down },
    { NATIVE_PRINT_HEX, native_print_hex },
    { NATIVE_PUT, native_put },
    { NATIVE_PROJECTILES, native_projectiles },
    { NATIVE_PROJECTILE_PAST_LINE, native_projectile_past_line },
    { NATIVE_PAST_LINE, native_past_line },
    { NATIVE_NEAR, native_near },
    { NATIVE_HERO_NEAR, native_hero_near },
    { NATIVE_POSITION_WHOLE, native_position_whole },
    { NATIVE_CHARACTER_ID, native_character_id },
    { NATIVE_ON_PANEL, native_on_panel },
    { NATIVE_SET_HANDLE, native_set_handle },
    { NATIVE_POSITION, native_position },
    { NATIVE_SCALE, native_scale },
    { NATIVE_RANDOM, native_random },
    { NATIVE_TAG, native_tag },
    { NATIVE_TAG_ALL, native_tag_all },
    { NATIVE_TEMPLATE_AI, native_template_ai },
    { NATIVE_SET_ANIM, native_set_anim }
};
#define CHARACTER_NATIVE_COUNT ((int)(sizeof(CHARACTER_NATIVES) / sizeof(CHARACTER_NATIVES[0])))

int object_load_globals(void)
{
    int i, ok = 1;

    object_shutdown();
    s_place = script_heap_new(PLACE_SIZE);
    script_set_object(SCRIPT_OBJECT_PLACE, s_place);
    s_whole_position = script_heap_new(WHOLE_POSITION_SIZE);
    for (i = 0; i < GLOBAL_SCRIPT_COUNT; i++) {
        if (!script_load(&s_globals[i], GLOBAL_SCRIPTS[i])) {
            slv_log("cannot load %s\n", GLOBAL_SCRIPTS[i]);
            ok = 0;
        }
    }
    s_globals_loaded = 1;
    for (i = 0; i < GLOBAL_SCRIPT_COUNT && ok; i++) {
        ok = script_run(&s_globals[i], 0);
    }
    /* 0x00445E5D, then 0x0044D5D0's pie. */
    if (ok && !items_load()) {
        ok = 0;
    }
    if (ok) {
        pie_new_game();
    }
    script_set_native(NATIVE_NEW_CHARACTER, native_new_character);
    script_set_native(NATIVE_NAMED_AT_DOOR, native_named_at_door);
    script_set_native(NATIVE_NEW_FROM_TEMPLATE, native_new_from_template);
    script_set_native(NATIVE_FIND_CHARACTER, native_find_character);
    script_set_native(NATIVE_NEW_AT_DOOR, native_new_at_door);
    script_set_native(NATIVE_FIRST_SELECTED, native_first_selected);
    script_set_native(NATIVE_PRELOAD_CHARACTER, native_preload_character);
    script_set_native(NATIVE_NEW_BY_NAME, native_new_by_name);
    for (i = 0; i < CHARACTER_NATIVE_COUNT; i++) {
        script_set_native(CHARACTER_NATIVES[i].id, CHARACTER_NATIVES[i].fn);
    }
    charanim_init_natives();
    combat_init_natives();
    movement_init_natives();
    ai_init_natives();
    generate_init_natives();
    lift_init_natives();
    teleport_init_natives();
    use_init_natives();
    player_init_natives();
    dialog_init_natives();
    control_init_natives();
    scroll_init_natives();
    lightray_init_natives();
    return ok;
}

void object_unselect(int index)
{
    if (index >= 0 && index < OBJECTS_MAX && s_objects[index].address != 0) {
        unselect(s_objects[index].address);
    }
}

/* Takes an object out of the party. */
static void unselect(u32 object)
{
    int i, j = 0;

    for (i = 0; i < s_selected_count; i++) {
        if (s_selected[i] != object) {
            s_selected[j++] = s_selected[i];
        }
    }
    s_selected_count = j;
    if (s_first_selected == object) {
        set_first_selected(0);
    }
}

/* silver.exe 0x00448B60 objects_leave_scene: every object but the heroes
 * and those flagged to stay is freed. Not done: the heroes' own
 * scene-change handler (+0x50, 0x004C5B88). */
void object_leave_scene(void)
{
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        struct object *o = &s_objects[i];
        u32 flags;

        if (o->address == 0) {
            continue;
        }
        flags = rd_u32(script_memory(o->address + OBJECT_FLAGS, 4));
        if (!(flags & (FLAG_KEPT | FLAG_NOT_FREED))) {
            unselect(o->address);
            object_free(o);
        }
    }
    script_set_variable(SCRIPT_VAR_OBJECT, 0);
}

void object_free_all(void)
{
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        if (s_objects[i].address != 0) {
            object_free(&s_objects[i]);
        }
    }
    s_selected_count = 0;
    set_first_selected(0);
    for (i = 0; i < s_script_count; i++) {
        script_free(&s_scripts[i].script);
    }
    s_script_count = 0;
    script_set_variable(SCRIPT_VAR_OBJECT, 0);
}

void object_shutdown(void)
{
    int i;

    object_free_all();
    pie_free_all();
    items_free();
    if (s_globals_loaded) {
        for (i = 0; i < GLOBAL_SCRIPT_COUNT; i++) {
            if (s_globals[i].bytes != NULL) {
                script_free(&s_globals[i]);
            }
        }
        memset(s_globals, 0, sizeof(s_globals));
        s_globals_loaded = 0;
    }
    if (s_whole_position != 0) {
        script_heap_free(s_whole_position);
        s_whole_position = 0;
    }
    if (s_place != 0) {
        script_heap_free(s_place);
        s_place = 0;
    }
    script_set_object(SCRIPT_OBJECT_PLACE, 0);
    script_set_native(NATIVE_NEW_CHARACTER, NULL);
    script_set_native(NATIVE_NAMED_AT_DOOR, NULL);
    script_set_native(NATIVE_NEW_FROM_TEMPLATE, NULL);
    script_set_native(NATIVE_FIND_CHARACTER, NULL);
    script_set_native(NATIVE_NEW_AT_DOOR, NULL);
    script_set_native(NATIVE_FIRST_SELECTED, NULL);
    script_set_native(NATIVE_PRELOAD_CHARACTER, NULL);
    script_set_native(NATIVE_NEW_BY_NAME, NULL);
    for (i = 0; i < CHARACTER_NATIVE_COUNT; i++) {
        script_set_native(CHARACTER_NATIVES[i].id, NULL);
    }
    ai_free_natives();
    generate_free_natives();
    s_map = NULL;
}

void object_place(int index, const float position[3], float angle)
{
    u8 *model;
    int i;

    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0
        || (model = script_memory(s_objects[index].parts[0], PARTS[0][1])) == NULL) {
        return;
    }
    for (i = 0; i < 3; i++) {
        put_float(model + MODEL_POSITION + 4 * (u32)i, position[i]);
        put_float(model + MODEL_POSITION_2 + 4 * (u32)i, position[i]);
    }
    s_objects[index].angle = angle;
}

int object_get_place(int index, float position[3], float *angle)
{
    const u8 *model;
    int i;

    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0
        || (model = script_memory(s_objects[index].parts[0], PARTS[0][1])) == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        position[i] = rd_f32(model + MODEL_POSITION + 4 * (u32)i);
    }
    *angle = s_objects[index].angle;
    return 1;
}

/* What a history record keeps of an object (silver.exe 0x0051E5B4). */
#define STATS_4 0x04                        /* not named yet */
#define STATS_HIT_POINTS 0x1C
#define STATS_20 0x20                       /* not named yet */
#define PART_80_FIRST 0x00                  /* not named yet */
#define NAME_DOT_FLAG 0x200000u             /* 0x0051F528: the name ends in '.' */
static const u32 RECORD_EQUIPPED[OBJECT_RECORD_EQUIPPED] = { 0xE4, 0xF0, 0x108, 0xFC };

int object_record(int index, struct object_record *r)
{
    const struct object *o;
    const u8 *object, *model, *stats, *part70, *part80;
    int i, k, node, octant, pairs = 0;

    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0) {
        return 0;
    }
    o = &s_objects[index];
    object = script_memory(o->address, OBJECT_SIZE);
    model = script_memory(o->parts[0], PARTS[0][1]);
    stats = script_memory(rd_u32(object + OBJECT_STATS), 4 + STATS_20);
    part70 = script_memory(rd_u32(object + OBJECT_PART_70), 0x10C);
    part80 = script_memory(rd_u32(object + OBJECT_PART_80), 4);
    if (object == NULL || model == NULL) {
        return 0;
    }
    memset(r, 0, sizeof(*r));
    r->flags = rd_u32(object + OBJECT_FLAGS);
    r->start_word = rd_u32(object + OBJECT_START_WORD);
    r->flags18 = rd_u32(object + OBJECT_FLAGS_18) & RECORD_FLAGS_18_KEPT;
    r->flags1c = rd_u32(object + OBJECT_FLAGS_1C) & RECORD_FLAGS_1C_KEPT;
    r->id = rd_u32(object + OBJECT_ID);
    for (i = 0; i < 3; i++) {
        r->at[i] = (s32)rd_f32(model + MODEL_POSITION + 4 * (u32)i);
    }
    r->angle = (s32)o->angle;
    if (stats != NULL) {
        r->stats_4 = rd_u32(stats + STATS_4);
        r->hit_points = rd_u32(stats + STATS_HIT_POINTS);
        r->stats_20 = rd_u32(stats + STATS_20);
    }
    r->part80 = part80 != NULL ? rd_u32(part80 + PART_80_FIRST) : 0;
    for (i = 0; i < OBJECT_RECORD_EQUIPPED; i++) {
        u32 item = part70 != NULL ? rd_u32(part70 + RECORD_EQUIPPED[i]) : 0;

        r->equipped[i] = item != 0 ? pie_item_index(item) : -1;
    }
    /* Not done: the AI's running behaviours and variant (0x0048C41C). */
    r->ai_mask = 0;
    r->ai_variant = -1;
    for (i = 0; i < OBJECT_RECORD_ITEMS * 2; i++) {
        r->items[i] = -1;
    }
    /* 0x0051E8BC: a character's own pie, nodes from the last. */
    if (!(r->flags & OBJECT_FLAG_HERO)) {
        for (node = PIE_NODES - 1; node >= 0; node--) {
            for (octant = 0; octant < PIE_OCTANTS; octant++) {
                u32 items[PIE_OCTANT_ITEMS];

                if (!pie_octant(o->address, node, octant, items)) {
                    continue;
                }
                for (k = 0; k < PIE_OCTANT_ITEMS && pairs < OBJECT_RECORD_ITEMS; k++) {
                    if (items[k] != 0) {
                        r->items[2 * pairs] = pie_item_index(items[k]);
                        r->items[2 * pairs + 1] = (s32)pie_item_state(items[k]);
                        pairs++;
                    }
                }
            }
        }
    }
    return 1;
}

/* silver.exe 0x0051EB88, with 0x0051F4AC for the name. Not done:
 * 0x004C38CC with the stats' +4, the heroes' items (0x0051EDC4), the AI
 * (engine function 80 with the mask, 0x0048D0E8 with the variant). */
int object_restore(const struct object_record *r)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_CHARACTERS);
    const u8 *entry = script_memory(table + (((r->id >> 16) - 1) & 0xFFFF) * CHARACTER_ENTRY, 4);
    const char *base = entry != NULL ? script_string(rd_u32(entry)) : NULL;
    char name[OBJECT_NAME_SIZE];
    int letter, index, i;
    u8 *object, *stats, *part80;
    s32 made;

    letter = r->flags & OBJECT_FLAG_INANIMATE ? 'B' : r->flags & OBJECT_FLAG_ENEMY ? 'F'
           : r->flags & OBJECT_FLAG_HERO ? 'H' : r->flags & OBJECT_FLAG_NPC ? 'N' : 0;
    if (base == NULL || letter == 0) {
        slv_log("history: no character for id 0x%x\n", (unsigned)r->id);
        return -1;
    }
    if ((r->id & OBJECT_INSTANCE_MASK) != 0) {
        snprintf(name, sizeof(name), "%c%s%u%s", letter, base, (unsigned)(r->id & OBJECT_INSTANCE_MASK),
                 r->flags & NAME_DOT_FLAG ? "." : "");
    } else {
        snprintf(name, sizeof(name), "%c%s%s", letter, base, r->flags & NAME_DOT_FLAG ? "." : "");
    }
    s_restoring = 1;
    made = make_at(name, r->at, r->angle, r->start_word);
    s_restoring = 0;
    index = object_index((u32)made);
    object = made != 0 ? script_memory((u32)made, OBJECT_SIZE) : NULL;
    if (object == NULL) {
        return -1;
    }
    wr_u32(object + OBJECT_FLAGS, r->flags);
    wr_u32(object + OBJECT_FLAGS_18, r->flags18);
    wr_u32(object + OBJECT_FLAGS_1C, r->flags1c);
    stats = script_memory(rd_u32(object + OBJECT_STATS), 4 + STATS_20);
    if (stats != NULL) {
        wr_u32(stats + STATS_4, r->stats_4);
        wr_u32(stats + STATS_HIT_POINTS, r->hit_points);
        wr_u32(stats + STATS_20, r->stats_20);
    }
    part80 = script_memory(rd_u32(object + OBJECT_PART_80), 4);
    if (part80 != NULL) {
        wr_u32(part80 + PART_80_FIRST, r->part80);
    }
    if (!(r->flags & OBJECT_FLAG_HERO)) {
        for (i = 0; i < OBJECT_RECORD_ITEMS && r->items[2 * i] != -1; i++) {   /* 0x0051E9FC */
            pie_add((u32)made, r->items[2 * i], (u32)r->items[2 * i + 1], 0);
        }
        for (i = 0; i < OBJECT_RECORD_EQUIPPED; i++) {
            if (r->equipped[i] != -1) {
                pie_add((u32)made, r->equipped[i], 0, 1);
            }
        }
    }
    return index;
}

int object_kind(int index)
{
    static const char KIND[LIST_COUNT] = { 'H', 'F', 'N', 'B' };

    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0) {
        return 0;
    }
    return KIND[s_objects[index].list];
}

int object_list_full(int kind)
{
    switch (kind) {
    case 'H': return s_list_count[LIST_HERO] >= LIST_MAX[LIST_HERO];
    case 'F': return s_list_count[LIST_ENEMY] >= LIST_MAX[LIST_ENEMY];
    case 'N': return s_list_count[LIST_NPC] >= LIST_MAX[LIST_NPC];
    case 'B': return s_list_count[LIST_INANIMATE] >= LIST_MAX[LIST_INANIMATE];
    default: return -1;
    }
}

int object_enemy_count(void)
{
    return s_list_count[LIST_ENEMY];
}

static int listed(int list, int n)
{
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        if (s_objects[i].address != 0 && s_objects[i].list == list && n-- == 0) {
            return i;
        }
    }
    return -1;
}

int object_enemy(int n)
{
    return listed(LIST_ENEMY, n);
}

int object_hero(int n)
{
    return listed(LIST_HERO, n);
}

int object_first_selected(void)
{
    return object_index(s_first_selected);
}

int object_selected(int n)
{
    return n >= 0 && n < s_selected_count ? object_index(s_selected[n]) : -1;
}

/* 0x00539E98's test: a hero that may be selected. */
static int selectable(u32 object)
{
    const u8 *o = script_memory(object, OBJECT_SIZE);

    return rd_u32(o + OBJECT_STATE) != CHAR_STATE_6 && !(rd_u32(o + OBJECT_FLAGS_18) & FLAGS_18_NOT_SELECTABLE);
}

static int not_for_player(u32 object)
{
    return (rd_u32(script_memory(object, OBJECT_SIZE) + OBJECT_FLAGS) & FLAG_NOT_SELECTED) != 0;
}

/* The hero list (g_hero_list 0x005D3CFC) in its order, DAVID first: the heroes'
 * addresses; answers how many. */
static int hero_list(u32 *out)
{
    s32 order[OBJECTS_MAX];
    int i, j, n = 0;

    for (i = 0; i < OBJECTS_MAX; i++) {
        if (s_objects[i].address == 0 || s_objects[i].list != LIST_HERO) {
            continue;
        }
        for (j = n; j > 0 && order[j - 1] > s_objects[i].order; j--) {
            out[j] = out[j - 1];
            order[j] = order[j - 1];
        }
        out[j] = s_objects[i].address;
        order[j] = s_objects[i].order;
        n++;
    }
    return n;
}

/* silver.exe 0x00539B70: the selected list emptied, each one's state 0. */
static void unselect_all(void)
{
    int i;

    for (i = 0; i < s_selected_count; i++) {
        u8 *state = state_of(s_selected[i]);

        if (state != NULL) {
            *state = 0;
        }
    }
    s_selected_count = 0;
    set_first_selected(0);
}

/* silver.exe 0x00539E98 and 0x00539D48: added to the selected list
 * when it may be, and made the first. */
static void select_add(u32 object)
{
    if (!selectable(object)) {
        return;
    }
    set_first_selected(0);
    select_char_add(object);
}

/* silver.exe 0x0053936C, Tab: alone, the next hero of the hero list
 * (around) that may be selected takes the place; with several, the
 * next of them leads. `step` -1 goes back (ours, for the d-pad). */
void object_select_next(int step)
{
    u32 heroes[OBJECTS_MAX];
    int i, n, at = -1, count;

    if (s_first_selected == 0) {
        return;
    }
    if (s_selected_count > 1) {
        for (i = 0; i < s_selected_count && s_selected[i] != s_first_selected; i++) {
        }
        if (i < s_selected_count) {
            select_char(s_selected[(i + step + s_selected_count) % s_selected_count]);
        }
        return;
    }
    count = hero_list(heroes);
    for (i = 0; i < count; i++) {
        if (heroes[i] == s_first_selected) {
            at = i;
        }
    }
    for (n = 1; at >= 0 && n < count; n++) {
        u32 h = heroes[(at + n * step + n * count) % count];

        if (!not_for_player(h) && selectable(h)) {
            unselect(s_first_selected);
            select_add(h);
            slv_log("selected %s\n", (const char *)script_memory(h + OBJECT_NAME, 1));
            return;
        }
    }
}

/* silver.exe 0x005398A0, '"': every hero the player may have selected,
 * the first one staying first. */
void object_select_all(void)
{
    u32 heroes[OBJECTS_MAX], first = s_first_selected;
    int i, count = hero_list(heroes);

    unselect_all();
    for (i = 0; i < count; i++) {
        if (!not_for_player(heroes[i])) {
            select_add(heroes[i]);
        }
    }
    if (first != 0) {
        select_char(first);
    }
}

/* silver.exe 0x00539920 (and 0x0053997C), keys 1 to 3: the n-th hero
 * the player may have, alone. Not done: 0x0053D570 after it. */
void object_select_hero(int n)
{
    u32 heroes[OBJECTS_MAX];
    int i, k = 0, count = hero_list(heroes);

    for (i = 0; i < count; i++) {
        if (not_for_player(heroes[i])) {
            continue;
        }
        if (k++ == n) {
            if (selectable(heroes[i])) {
                unselect_all();
                select_add(heroes[i]);
            }
            return;
        }
    }
}

void object_select_one(int index)
{
    u32 address = object_address(index);

    if (address != 0 && object_kind(index) == 'H' && !not_for_player(address) && selectable(address)) {
        unselect_all();
        select_add(address);
    }
}

void object_place_heroes(const float position[3])
{
    int i;

    for (i = 0; i < OBJECTS_MAX; i++) {
        if (s_objects[i].address != 0 && s_objects[i].list == LIST_HERO) {
            object_place(i, position, s_objects[i].angle);
        }
    }
}

/* silver.exe 0x0046DDE4: the character's own animation list is pairs
 * {entries, count} to a NULL, each entry 0x18 bytes {name, slot, ...}
 * to a NULL name; the original loads each into its slot (part +0x7C's
 * +0x74 table). Here the name is found when it is played. */
#define OWN_ANIMS_PAIR 8
#define OWN_ANIM_ENTRY 0x18

static u32 word_at(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

const char *object_own_anim(int index, int slot, const char **character)
{
    const struct object *o = index >= 0 && index < OBJECTS_MAX ? &s_objects[index] : NULL;
    u32 pair, entry;
    int i;

    if (o == NULL || o->address == 0) {
        return NULL;
    }
    for (i = o->set_anim_count - 1; i >= 0; i--) {
        if ((s32)word_at(o->set_anims[i] + OWN_ANIM_SLOT) == slot) {
            *character = o->base;
            return script_string(word_at(o->set_anims[i] + OWN_ANIM_NAME));
        }
    }
    for (pair = o->own_anims; pair != 0 && word_at(pair) != 0; pair += OWN_ANIMS_PAIR) {
        for (entry = word_at(pair); word_at(entry + OWN_ANIM_NAME) != 0; entry += OWN_ANIM_ENTRY) {
            if ((s32)word_at(entry + OWN_ANIM_SLOT) == slot) {
                *character = looks_of(o);
                return script_string(word_at(entry + OWN_ANIM_NAME));
            }
        }
    }
    return NULL;
}

u32 object_address(int index)
{
    return index >= 0 && index < OBJECTS_MAX ? s_objects[index].address : 0;
}

int object_index(u32 address)
{
    int i;

    for (i = 0; address != 0 && i < OBJECTS_MAX; i++) {
        if (s_objects[i].address == address) {
            return i;
        }
    }
    return -1;
}

int object_view(int index, struct object_view *out)
{
    const struct object *o;
    const u8 *model;
    int i;

    if (index < 0 || index >= OBJECTS_MAX || s_objects[index].address == 0) {
        return 0;
    }
    o = &s_objects[index];
    model = script_memory(o->parts[0], PARTS[0][1]);
    if (model == NULL) {
        return 0;
    }
    out->name = looks_of(o);
    for (i = 0; i < 3; i++) {
        out->position[i] = rd_f32(model + MODEL_POSITION + 4 * (u32)i);
    }
    out->angle = o->angle;
    out->hero = o->list == LIST_HERO;
    out->hidden = o->hidden;
    return 1;
}

void object_hide(int index, int hidden)
{
    if (index >= 0 && index < OBJECTS_MAX && s_objects[index].address != 0) {
        s_objects[index].hidden = hidden;
    }
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_OBJECTS "OBJS"

void object_save(struct save_out *out)
{
    int i, j, n = 0;

    save_chunk_begin(out, SAVE_OBJECTS);
    save_u32(out, s_place);
    save_u32(out, s_whole_position);
    save_u32(out, s_hero_cursor);
    save_s32(out, s_made);
    save_u32(out, (u32)s_selected_count);
    for (i = 0; i < s_selected_count; i++) {
        save_u32(out, s_selected[i]);
    }
    save_u32(out, s_first_selected);
    save_u32(out, LIST_COUNT);
    for (i = 0; i < LIST_COUNT; i++) {
        save_s32(out, s_list_count[i]);
    }
    save_u32(out, (u32)s_script_count);
    for (i = 0; i < s_script_count; i++) {
        save_string(out, s_scripts[i].name);
    }
    for (i = 0; i < OBJECTS_MAX; i++) {
        n += s_objects[i].address != 0;
    }
    save_u32(out, (u32)n);
    for (i = 0; i < OBJECTS_MAX; i++) {
        const struct object *o = &s_objects[i];

        if (o->address == 0) {
            continue;
        }
        save_u32(out, (u32)i);
        save_u32(out, o->address);
        for (j = 0; j < PART_COUNT; j++) {
            save_u32(out, o->parts[j]);
        }
        save_s32(out, o->list);
        save_s32(out, o->order);
        save_string(out, o->base);
        save_f32(out, o->angle);
        save_u32(out, o->own_anims);
        save_u32(out, (u32)o->set_anim_count);
        for (j = 0; j < o->set_anim_count; j++) {
            save_u32(out, o->set_anims[j]);
        }
    }
    save_chunk_end(out);
}

/* After script_restore_memory: the heap holds the objects already. The
 * character scripts are loaded again (script_restore_images moves them
 * to their slots). */
int object_load_saved(struct save_in *in)
{
    int i, j, n;

    if (!save_chunk(in, SAVE_OBJECTS)) {
        return 0;
    }
    memset(s_objects, 0, sizeof(s_objects));
    s_place = load_u32(in);
    s_whole_position = load_u32(in);
    s_hero_cursor = load_u32(in);
    s_made = load_s32(in);
    s_selected_count = (int)load_count(in, SELECTED_MAX);
    for (i = 0; i < s_selected_count; i++) {
        s_selected[i] = load_u32(in);
    }
    s_first_selected = load_u32(in);
    if (load_u32(in) != LIST_COUNT) {
        return 0;
    }
    for (i = 0; i < LIST_COUNT; i++) {
        s_list_count[i] = load_s32(in);
    }
    n = (int)load_count(in, CHARACTER_SCRIPTS_MAX);
    for (i = 0; i < n && !in->failed; i++) {
        char name[OBJECT_NAME_SIZE];

        load_string(in, name, sizeof(name));
        if (character_script(name) == NULL) {
            return 0;
        }
    }
    n = (int)load_count(in, OBJECTS_MAX);
    for (i = 0; i < n && !in->failed; i++) {
        u32 index = load_u32(in);
        struct object *o;

        if (index >= OBJECTS_MAX || s_objects[index].address != 0) {
            return 0;
        }
        o = &s_objects[index];
        o->address = load_u32(in);
        for (j = 0; j < PART_COUNT; j++) {
            o->parts[j] = load_u32(in);
        }
        o->list = load_s32(in);
        o->order = load_s32(in);
        load_string(in, o->base, sizeof(o->base));
        o->angle = load_f32(in);
        o->own_anims = load_u32(in);
        o->set_anim_count = (int)load_count(in, SET_ANIMS_MAX);
        for (j = 0; j < o->set_anim_count; j++) {
            o->set_anims[j] = load_u32(in);
        }
        if (o->list < 0 || o->list > LIST_NONE) {
            return 0;
        }
    }
    for (i = 0; i < OBJECTS_MAX && !in->failed; i++) {
        if (s_objects[i].address != 0 && s_objects[i].list != LIST_INANIMATE) {
            u8 *object = script_memory(s_objects[i].address, OBJECT_SIZE);

            /* ours: saves made before the roster link and the portrait */
            party_character_made(s_objects[i].address);
            if (object != NULL && rd_u32(object + OBJECT_PORTRAIT) == 0) {
                set_portrait(object);
            }
        }
    }
    return !in->failed;
}
