/*
 * script.h - the game's compiled scripts (.SCT) and their interpreter,
 * silver.exe's interp.c.
 *
 * A .SCT file is a u32 checksum, the sum of every byte after it, then
 * the script:
 *
 *   0  u32  entry count
 *   4  u32  code offset (0x20)
 *   8  u32  entry table offset: a code word index per entry
 *  12  u32  data size, in bytes
 *  16  u32  data offset
 *  20  u32  relocation count
 *  24  u32  relocation table offset
 *  28  u32  the script's size (the file's, less the checksum)
 *
 * Offsets count from the script's start. A relocation is a word index
 * (low 30 bits); bit 31 says the word is in the data (else the code),
 * bit 30 that it points into the data (else the code). The word holds a
 * word index, which becomes an address when the script is loaded.
 *
 * Code is s32 words. A block is SCRIPT_TOKEN_BLOCK and its length in
 * words (counted from the token), then statements. A statement is a
 * label (SCRIPT_TOKEN_LABEL and a kind: a call, a native call, or an
 * assignment) or a keyword (SCRIPT_TOKEN_KEYWORD: if, else, return,
 * while, break, switch). An expression is SCRIPT_TOKEN_EXPRESSION and
 * its number of tokens, evaluated left to right without precedence.
 *
 * Values are s32. An address in a script is a value too: here a script
 * is mapped at SCRIPT_ADDR_BASE plus a window of its own, so the values
 * stay 32 bits on any machine.
 *
 * Checked over every script of the CD and Steam releases (`--scripts`):
 * 460 of 461 decode, every entry to its end. SWAMPY.SCT (chars/Bigswamp,
 * August 1998) has no checksum word, an older layout; nothing loads it.
 */

#ifndef SLV_SCRIPT_H
#define SLV_SCRIPT_H

#include "silver.h"

#define SCRIPT_HEADER_SIZE 32

/* Tokens (the first word of a statement or an expression item). */
enum {
    SCRIPT_TOKEN_BLOCK = -4,
    SCRIPT_TOKEN_EXPRESSION = -3,
    SCRIPT_TOKEN_LABEL = 0,
    SCRIPT_TOKEN_KEYWORD = 1,
    SCRIPT_TOKEN_CONSTANT = 2,
    SCRIPT_TOKEN_ARITHMETIC = 3,    /* the operator in the next word */
    SCRIPT_TOKEN_COMPARE = 4,
    SCRIPT_TOKEN_LOGIC = 6,         /* followed by its right operand, an expression */
    SCRIPT_TOKEN_ASSIGN = 7         /* the assignment operator after a label */
};

/* Label kinds (the word after SCRIPT_TOKEN_LABEL). */
enum {
    SCRIPT_LABEL_CALL = 1,          /* another entry of the same script */
    SCRIPT_LABEL_VARIABLE = 2,      /* an engine variable: index, size */
    SCRIPT_LABEL_NATIVE = 3,        /* an engine function: id, argument count */
    SCRIPT_LABEL_FIELD = 4,         /* a field of an engine object: kind, offset, size */
    SCRIPT_LABEL_ARRAY = 5,         /* a data word array, indexed by an expression */
    SCRIPT_LABEL_DATA = 6,          /* a data word */
    SCRIPT_LABEL_ADDRESS = 7,       /* the address of data, constant */
    SCRIPT_LABEL_NATIVE_ADDRESS = 8,
    SCRIPT_LABEL_INDIRECT = 9       /* through an engine pointer; no script uses it */
};

/* Keywords. */
enum {
    SCRIPT_KEYWORD_IF = 0,
    SCRIPT_KEYWORD_ELSE = 1,
    SCRIPT_KEYWORD_RETURN = 2,
    SCRIPT_KEYWORD_WHILE = 7,
    SCRIPT_KEYWORD_BREAK = 8,       /* leaves the innermost switch */
    SCRIPT_KEYWORD_SWITCH = 9,
    SCRIPT_KEYWORD_FLOAT = 14       /* in an expression: the result as a float */
};

#define SCRIPT_SWITCH_CASES 64      /* a switch: count, default, 64 values, 64 offsets */
#define SCRIPT_SWITCH_WORDS (4 + 2 * SCRIPT_SWITCH_CASES)
#define SCRIPT_NATIVE_COUNT 308     /* silver.exe's table at 0x00568264 */
#define SCRIPT_NATIVE_ARGS 4        /* passed in eax, edx, ebx, ecx */
#define SCRIPT_VARIABLE_COUNT 102   /* silver.exe's table at 0x00562954 */

/* Engine variables the scripts set or read (index: silver.exe address). */
enum {
    SCRIPT_VAR_LEVEL = 0,           /* 0x005C9B14: the level's index */
    SCRIPT_VAR_SCENE = 1,           /* 0x005C9B10: the scene's index */
    SCRIPT_VAR_MOUSE_X = 4,         /* 0x0055CFEC */
    SCRIPT_VAR_MOUSE_Y = 5,         /* 0x0055CFF0 */
    SCRIPT_VAR_SOUND_EVENTS = 14,   /* 0x00691A24: the sound lists, a race each (sfxdefs.sct) */
    SCRIPT_VAR_GEN_ANIMS = 15,      /* 0x005D8410: the general animations, 0x14 bytes each, the name first (gen_anim.sct; 0x0046DC10) */
    SCRIPT_VAR_SECOND_ANIMS = 16,   /* 0x005D8404: a character's second animation list (its script; 0x0046E138) */
    SCRIPT_VAR_OWN_ANIMS = 17,      /* 0x005D840C: a character's own animations (its script; 0x0046DDE4) */
    SCRIPT_VAR_CHARACTER_ITEMS = 18,    /* 0x00565E44: a new character's items, {index, flags} to -1 (its script) */
    SCRIPT_VAR_PLACE_X = 22,        /* 0x0069235C: where the next scene animation goes */
    SCRIPT_VAR_PLACE_Y = 23,        /* 0x00692358 */
    SCRIPT_VAR_EQUIP_ITEM_2 = 24,   /* 0x00565E4C: of those, one to equip, after the other */
    SCRIPT_VAR_LEVELS = 26,         /* 0x0069166C: the level table (levels.sct) */
    SCRIPT_VAR_TICKS = 29,          /* 0x00691654: one more each tick (0x00444FF7); the scripts reset it */
    SCRIPT_VAR_DOOR_USED = 31,      /* 0x0068D63C: the door the player used last, A 0 (0x0053AC28, 0x004B3445) */
    SCRIPT_VAR_TALKED_TO = 32,      /* 0x0068D650: what the player clicked on last, talked to (0x004B5259) */
    SCRIPT_VAR_CHARACTERS = 33,     /* 0x005D3AEC: the character table (charstat.sct) */
    SCRIPT_VAR_ITEMS = 34,          /* 0x00691A08: the item table (weapons.sct) */
    SCRIPT_VAR_ITEM_COUNT = 35,     /* 0x00691A04: its entries, counted by the engine */
    SCRIPT_VAR_OBJECT = 37,         /* 0x00691A28: the running object, the fields' base */
    SCRIPT_VAR_SPOT_USED = 39,      /* 0x00565BDC: the hotspot the player used last (0x004B3558) */
    SCRIPT_VAR_SPOT_STRUCK = 67,    /* 0x00565D24: the hotspot a shot struck last (0x004C12D8) */
    SCRIPT_VAR_DOOR_KEYS = 41,      /* 0x0069165C: the locks (chars/door_key.sct, door.c) */
    SCRIPT_VAR_EQUIP_ITEM_1 = 43,
    SCRIPT_VAR_MAP_PLACES = 75,     /* 0x00693490: the map's places (map.sct, mapscreen.h) */
    SCRIPT_VAR_MAP_ALLOWED = 76,    /* 0x006934BC: the word whose 1 lets the map open (levels.sct's first) */
    SCRIPT_VAR_HANDLES = 78,
    SCRIPT_VAR_83 = 83,             /* 0x00592AAC: -1 at a new game (0x0042AB35); engine functions 110 and 269 use it */        /* 0x005D3AE0: engine function 265's four pairs (charstat.sct) */   /* 0x00565E50: of a new character's items, one to equip */
    SCRIPT_VAR_NO_CHARACTER_ITEMS = 48, /* 0x00565E40: the next character gets no items */
    SCRIPT_VAR_START_ITEMS = 49,    /* 0x00565E48: the party's first items, {index, flags} to -1 (weapons.sct) */
    SCRIPT_VAR_SPOTS_OFF = 53,      /* 0x0068D638: hotspots 19 .. 33 the player cannot use, bit id - 17 */
    SCRIPT_VAR_WATCHED_COUNTERS = 50,   /* 0x00691A00: two item counters, +0xC and +0x2C (weapons.sct) */
    SCRIPT_VAR_STACK_ROWS = 63,     /* 0x005D75E0: a stacking item's icon, statistics and scale by count (weapons.sct) */
    SCRIPT_VAR_FIRST_SELECTED = 68, /* 0x0068D688: the first selected hero (object.c) */
    SCRIPT_VAR_MOVE_SETS = 69,      /* 0x005D8408: five move sets of 28 slots (gen_anim.sct) */
    SCRIPT_VAR_TEMPLATES = 70,      /* 0x0068D370: the character templates (chartemp.sct) */
    SCRIPT_VAR_MENU_PAGE = 85,      /* 0x00692FBC */
    SCRIPT_VAR_ROSTER = 87,         /* 0x005D3AE8: the heroes the party may take (charstat.sct, party.h) */
    SCRIPT_VAR_SOUND_STOP_NOW = 86, /* 0x0055D02C: 1 makes f89 cut a sound, not fade it */
    SCRIPT_VAR_GOT_COUNTER_1 = 94,  /* 0x0069349C: a flag's address, set when the party gets +0xC's item */
    SCRIPT_VAR_GOT_COUNTER_2 = 95,  /* 0x006934A0: the same for +0x2C */
    SCRIPT_VAR_SPOT_ITEM = 97       /* 0x0068D640: the icon of the item hotspots 18 .. 25 want (pointer_choose
                                     * 0x004B5F4A), SPOT_ITEM_NONE none */
};

#define SPOT_ITEM_NONE 0x20000     /* variable 97 at a scene's start (0x004BB599) */

/* Engine functions the scripts call (silver.exe's table index). */
enum {
    SCRIPT_NATIVE_SCENE_ANIM = 160, /* 0x00512240: a scene animation (.smk) */
    SCRIPT_NATIVE_DEBUG_PRINT = 205, /* 0x00430DF0: a line in the debug log */
    SCRIPT_NATIVE_LOAD_BANKS = 0xB9 /* 0x0044A518: sprite banks from a name list */
};

/* The object a SCRIPT_LABEL_FIELD reads (silver.exe 0x004F80E8): kinds
 * 0 and 7 the running object (SCRIPT_VAR_OBJECT); 12 its +0x64; 1 and 11
 * the pointer at its +0x64, 3 at +0x6C, 4 at +0x70, 5 at +0x7C, 6 at
 * +0x80, 10 at +0xD8; 2, 8 and 9 structures the engine holds. */
enum {
    SCRIPT_OBJECT_KINDS = 13,
    SCRIPT_OBJECT_PLACE = 2,        /* 0x00691860: where engine function 147 puts a character */
    SCRIPT_OBJECT_8 = 8,            /* the pointer at 0x00691660 */
    SCRIPT_OBJECT_SCENE = 9         /* 0x00691668: the scene's entry in levels.sct */
};

/* Addresses: each loaded script has a window of 1 MiB (the largest
 * script is 104344 bytes). */
#define SCRIPT_ADDR_BASE 0x10000000u
#define SCRIPT_ADDR_WINDOW_BITS 20
#define SCRIPT_MAX_LOADED 256        /* up to the heap: the 186 character scripts stay loaded, and the rest */
#define SCRIPT_NATIVE_ADDR 0x7F000000u   /* SCRIPT_LABEL_NATIVE_ADDRESS values */

/* Engine memory the scripts can address: blocks of up to 64 KiB. */
#define SCRIPT_HEAP_BASE 0x20000000u
#define SCRIPT_HEAP_BLOCK_BITS 16
#define SCRIPT_HEAP_BLOCKS 8192

struct script {
    char name[128];
    u8 *bytes;              /* the script (after the checksum), relocated */
    u32 size;
    u32 address;            /* where the script is mapped */
    int entry_count;
    u32 code, entries, data, data_size;
    int slot;
    int errors_logged;
};

typedef s32 (*script_native_fn)(s32 a, s32 b, s32 c, s32 d);

/* Loads and maps a script, e.g. "levels/levels.SCT". 0 when it is
 * missing or not in the layout above. silver.exe 0x004F8CC8 */
int script_load(struct script *script, const char *name);

void script_free(struct script *script);

/* Runs an entry. 0 when the script stopped on an error (logged).
 * silver.exe 0x004F8C44 */
int script_run(struct script *script, int entry);

/* Decodes every entry without running it: 1 when the code is whole. */
int script_check(const struct script *script);

/* `--scripts`: loads and decodes every script. 0 when all do. */
int script_check_all(void);

/* The bytes at a script address, `size` of them, or NULL. */
u8 *script_memory(u32 address, u32 size);

/* A NUL terminated string at a script address, or NULL. */
const char *script_string(u32 address);

/* An engine variable (as the scripts see it), and setting one. */
s32 script_variable(int index);
void script_set_variable(int index, s32 value);

/* Where one of the engine's own structures is (SCRIPT_OBJECT_PLACE, _8,
 * _SCENE), as a script address; 0 when the engine does not have it. */
void script_set_object(int kind, u32 address);

/* Engine memory the scripts can address, zeroed; 0 when full. Free it
 * with script_heap_free. */
u32 script_heap_new(u32 size);
void script_heap_free(u32 address);

/* Gives an engine function to the scripts. */
void script_set_native(int id, script_native_fn fn);

/* Calls engine function `id` as the engine does: the original's own
 * routines call some of the engine functions directly. One not done
 * is counted as the scripts' calls are. */
s32 script_call(int id, s32 a, s32 b, s32 c, s32 d);

/* How many times the scripts called engine function `id` while it was
 * not done. */
u32 script_native_missing(int id);

/* Saved games (save.h): the variables, the heap and every script's
 * bytes. A load restores the memory (variables and heap) first; then,
 * once the scripts' owners have loaded them again, their images. */
struct save_out;
struct save_in;
void script_save(struct save_out *out);
int script_restore_memory(struct save_in *in);
int script_restore_images(struct save_in *in);

#endif /* SLV_SCRIPT_H */
