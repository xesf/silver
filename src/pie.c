/*
 * pie.c - what the characters carry (pie.h).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "ground.h"
#include "combat.h"
#include "floatnum.h"
#include "items.h"
#include "object.h"
#include "pie.h"
#include "potion.h"
#include "util.h"
#include "save.h"
#include "script.h"
#include "summon.h"
#include "show.h"
#include "sfx.h"

/* The object (object.c). */

/* In part +0x70: the item objects equipped, by the item's "prof"
 * (entry +0x14, "Illegal Item Prof"), 0x00501788 and 0x005024A8. */
#define EQUIPPED_PROF_1 0xE4
#define EQUIPPED_PROF_2_3 0xF0
#define EQUIPPED_PROF_4_6 0xFC
#define EQUIPPED_PROF_5 0x108
/* And the last item equipped of each kind (entry +4), as an index
 * (0x00501AA4). */
#define LAST_KIND_1 0x11C
#define LAST_KIND_6_7 0x120
#define LAST_KIND_2_11 0x124
#define LAST_KIND_3 0x128

/* An item object's fields (silver.exe 0x004F3C70 item_new). */
#define ITEM_OBJECT_FLAGS_NEW 0x80u
#define ITEM_OBJECT_IN_PIE 0x400u       /* in a pie (0x0044E5B1) */
#define ITEM_OBJECT_SECOND 0x10C        /* the item object it comes with */
#define ITEM_OBJECT_OWNER 0x118         /* its character; 0 for the party's */
#define ITEM_OBJECT_ENTRY 0xE4          /* its entry in the item table */
#define ITEM_OBJECT_EQUIPPED_BY 0x11C   /* the character it is equipped by (0x00501A6F) */
#define ITEM_OBJECT_154 0x154           /* 1 when made; engine function 247 sets it; not known */
#define ITEM_OBJECT_158 0x158           /* 1 when made; not known */
#define ITEM_OBJECT_STATS 0x15C         /* a ranged weapon's statistics, three times */
#define ITEM_OBJECT_STATS_2 0x160
#define ITEM_OBJECT_STATS_3 0x164
#define ITEM_OBJECT_POWER 0x168         /* float: what a use takes from (combat.c) */
#define ITEM_OBJECT_STATE 0x16C         /* engine function 6's third argument, and flags */
#define ITEM_OBJECT_STATE_SECOND 0x40u  /* it has a second item object */
#define ITEM_OBJECT_STATE_DROPS 0x1u    /* START_ITEM_DROPPED: dropped from its owner; counts in +0xD0 */

/* Items that stack: one object, and the entry counts them
 * (0x0044E37D): their icons. */
static const u32 STACKING_ICONS[] = { 0x3C, 0x192, 0x194, 0x196 };
#define STACK_MAX 3                     /* 0x00451A76 */
#define STACK_ROW 16                    /* SCRIPT_VAR_STACK_ROWS: icon, statistics, scale, - */
#define STACK_ROW_ICON 0
#define STACK_ROW_STATS 4
#define STACK_ROW_SCALE 8

#define ITEM_INDEX_MAX 0x7B             /* NUM_ITEM_INDEX */
#define THREE 3                         /* ITEM_FLAG_THREE: how many the party gets */

/* SCRIPT_VAR_START_ITEMS: {index, flags}, until an index of -1. */
#define START_ITEM 8
#define START_ITEM_FLAGS 4
#define START_ITEM_DROPPED 0x1u         /* "Can't Set Item Drop Flag In Global Inventory." */
#define START_ITEM_SKIPPED 0x20u        /* skipped unless the engine's 0x00562D74 is set */
#define START_END 0xFFFFFFFFu

/* SCRIPT_VAR_WATCHED_COUNTERS: the counters at these offsets. */
#define WATCHED_1 0x0C
#define WATCHED_2 0x2C
/* An item's counter (ITEM_COUNTER): {most, now, how many it gives}. */
#define COUNTER_MOST 0
#define COUNTER_NOW 4
#define COUNTER_GIVES 8
/* SCRIPT_VAR_WATCHED_COUNTERS is a table of 8 byte entries, the
 * counter at +4 (0x004E40C0). */
#define COUNTER_ENTRY_SIZE 8
#define COUNTER_ENTRY_POINTER 4
#define COUNTER_FIRST 0                 /* engine functions 134 and 108's (0x00436440) */
#define ITEM_ENTRY_0C 0x0C              /* an entry's, set against the first counter by engine function 108 */
#define NATIVE_COUNTER_ADD 21           /* 0x004E40C0 */
#define NATIVE_COUNTER_FIRST 134        /* 0x00436440 */
#define NATIVE_COUNTER_FIRST_SET 272    /* 0x0043646C */
#define NATIVE_ITEMS_WITHIN 108         /* 0x004373EC (dialog.c) */

/* The nodes' names (0x004504C0), and the octants that lead to a node
 * with their icons (0x0044DFE4). */
static const char *const NODE_TOKENS[PIE_NODES] = {
    "MAIN", "INVENT", "INV_ORBS", "RANGED", "MAGICAL", "BACKPACK",
    "SHIELDS", "SWORDS", "SPECIALS", "POTIONS", "FOOD", "KEYS"
};
static const struct { int node, octant, child; u32 icon; } LINKS[] = {
    { PIE_MAIN, 0, PIE_FOOD, 0xA2 },
    { PIE_MAIN, 1, PIE_INV_ORBS, 0x02 },
    { PIE_MAIN, 2, PIE_RANGED, 0x04 },
    { PIE_MAIN, 3, PIE_MAGICAL, 0x06 },
    { PIE_MAIN, 4, PIE_BACKPACK, 0x08 },
    { PIE_MAIN, 5, PIE_SHIELDS, 0x0A },
    { PIE_MAIN, 6, PIE_SWORDS, 0x0C },
    { PIE_MAIN, 7, PIE_SPECIALS, 0x0E },
    { PIE_BACKPACK, 1, PIE_POTIONS, 0xA0 },
    { PIE_BACKPACK, 0, PIE_INVENT, 0x00 },  /* and a handler, 0x004511DC */
    { PIE_BACKPACK, 2, PIE_KEYS, 0xAA }
};
#define LINK_COUNT ((int)(sizeof(LINKS) / sizeof(LINKS[0])))

#define NO_CHILD (-1)
#define NO_ICON 0xFFFFFFFFu

struct octant {                         /* 0x3C bytes in the original */
    int child;                          /* +4: the node it leads to, or NO_CHILD */
    u32 icon;                           /* +8 */
    int count;                          /* +0xC: items in it */
    u32 items[PIE_OCTANT_ITEMS];        /* +0x10 */
    int total;                          /* +0x34: items ever put in it */
};

struct node {                           /* 0x1F0 bytes */
    int used;                           /* +8: octants leading on, and items put */
    struct octant octants[PIE_OCTANTS]; /* +0x10 */
};

struct pie {
    u32 owner;                          /* 0 for the global pie */
    int in_use;
    struct node nodes[PIE_NODES];
};

#define PIES_MAX 64                     /* ours: the characters with a pie at once */
#define ITEM_OBJECTS_MAX PIE_ITEM_OBJECTS   /* ours */

static struct pie s_global;
static struct pie s_pies[PIES_MAX];
static u32 s_item_objects[ITEM_OBJECTS_MAX];
static u32 s_item_order[ITEM_OBJECTS_MAX];      /* ITEM_L's order: when each was made */
static u32 s_items_made;

#define NATIVE_ADD_ITEM 6               /* 0x004E3A50 script_add_item_to_char_inventory */
#define NATIVE_ITEM_PRELOAD 184         /* 0x004F5FE4 */
#define NATIVE_ITEM_IN_GLOBAL 48        /* 0x0050358C item_in_global_inventory */
#define NATIVE_GIVE_TESTED_ITEM 84      /* 0x00436498 */
#define NATIVE_ITEM_OBJECT 175          /* 0x0042FBC0 */
#define NATIVE_ITEM_COUNT 66            /* 0x00451AE8 */
#define NATIVE_ITEM_AT 154              /* 0x004F3730 init_item_at_pos */
#define NATIVE_ITEM_SLIDE 155           /* 0x004F6F1C */
#define NATIVE_ITEM_THROW 156           /* 0x004F6DC4 item_throw */
#define NATIVE_READY_INDEX 85           /* 0x004336E4 */
#define NATIVE_EQUIP_INDEX 86           /* 0x004338A8 */
#define NATIVE_DROP_INDEX 20            /* 0x005003B4 (weapon.c) */
#define NATIVE_ITEM_FLAGS 274           /* 0x004F61E4 (items.c) */
#define NATIVE_ITEM_154 247             /* 0x0052267C (magic.c) */
#define NATIVE_USE_ITEM 253             /* 0x00502EA4 (weapon.c) */
#define NATIVE_PUT_AWAY_INDEX 306       /* 0x00433A78 (dialog.c) */
#define NATIVE_PUT_AWAY_WEAPON 254      /* 0x00503158 (weapon.c) */
#define NATIVE_WEAPON_KIND 128          /* 0x00504E00 (weapon.c) */
#define NATIVE_ITEM_OR_LESS 224         /* 0x00451EA0 (pie.c) */
#define NATIVE_EMPTY_GLOBAL 142         /* 0x0045015C (pie.c) */
#define NATIVE_ITEM_FLAGS_CLEAR 107     /* 0x004F6310 (items.c) */
#define OBJECT_FLAG_ITEM 0x80u          /* +0x20: an item object (0x0052275B) */
#define NATIVE_DROP_ALL 40              /* 0x00500168 */
#define DROP_SPEED 2.0f                 /* 0x00585A80: engine function 40's, outwards */
#define DEGREES_RADIAN (3.14159265f / 180.0f)
#define DROP_TURN 360.0f                /* 0x00500294: 0x16800 in 1/256 degree, shared out */
#define DROP_UP 20.0f                   /* 0x00500579: the dropped item's velocity, straight up */
#define NATIVE_READY 229                /* 0x00502C40 */
#define NATIVE_UNEQUIP_ALL 97           /* 0x00504F54 */
#define NATIVE_UNEQUIP 96               /* 0x005058C8 */
#define NATIVE_KEEP_EQUIPPED 104        /* 0x00505344 */
#define NATIVE_EQUIP_KEPT 125           /* 0x00505588 */
#define NATIVE_EQUIPPED_ITEM 174        /* 0x00504128 */
#define NATIVE_FREE_ITEM_OF 176         /* 0x00503294 */
#define NATIVE_REMOVE_ITEM 181          /* 0x00451D44 */
#define NATIVE_TAKE_AWAY 182            /* 0x0044E694 */
#define NATIVE_FREE_ITEM 238            /* 0x004F7444 */
#define PART_70_118 0x118               /* nonzero: function 174 answers nothing (0x005042B2); not known */
#define NO_ITEM_INDEX (-1)

/* The engine's flag at 0x00562D74: with it, the party starts with the
 * START_ITEM_SKIPPED items, characters get theirs, and engine function
 * 84 gives items. Nothing in the program sets it; it is 0 here. */
#define ITEMS_FOR_TESTING 0

static u32 get(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static void put(u32 address, u32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, value);
    }
}

static int is_hero(u32 object)
{
    return object != 0 && (get(object + OBJECT_FLAGS) & OBJECT_FLAG_HERO) != 0;
}

/* silver.exe 0x0044EA1C pie_node_init (and 0x0044EAD8 for INVENT, the
 * same but for its octants' unused back pointers). */
static void node_init(struct node *n)
{
    int i;

    memset(n, 0, sizeof(*n));
    for (i = 0; i < PIE_OCTANTS; i++) {
        n->octants[i].child = NO_CHILD;
        n->octants[i].icon = NO_ICON;
    }
}

/* The slots 0x005050CC notes and empties (part +0x70's): its +0x3BC to
 * +0x3C8 keep their item indices. */
static const u32 JOIN_SLOT[] = { 0xE4, 0xF0, 0xFC, 0x108 };
#define JOIN_SLOTS ((int)(sizeof(JOIN_SLOT) / sizeof(JOIN_SLOT[0])))

/* silver.exe 0x0044DFE4 pie_new, after the global pie: the nodes, the
 * octants that lead on (0x0044EB98 pie_link), and the icons of the
 * octants items have their place in (0x0044E2BC pie_icons). */
static void pie_init(struct pie *p, u32 owner)
{
    int i;

    memset(p, 0, sizeof(*p));
    p->owner = owner;
    p->in_use = 1;
    for (i = 0; i < PIE_NODES; i++) {
        node_init(&p->nodes[i]);
    }
    for (i = 0; i < LINK_COUNT; i++) {
        struct octant *o = &p->nodes[LINKS[i].node].octants[LINKS[i].octant];

        o->icon = LINKS[i].icon;
        o->child = LINKS[i].child;
        p->nodes[LINKS[i].node].used++;
    }
    for (i = 0; i < items_count(); i++) {
        const u8 *e = script_memory(items_entry(i), ITEM_ENTRY);
        u32 place = rd_u32(e + ITEM_PLACE);
        int node = (int)(place >> 16);

        /* +0x36, the icon's high half, is 0 for all of them. */
        if (place < ITEM_PLACE_FIXED_BELOW && node < PIE_NODES && rd_u32(e + ITEM_ICON) <= 0xFFFFu) {
            p->nodes[node].octants[place & 7].icon = rd_u32(e + ITEM_ICON);
        }
    }
}

/* A character's pie: the global one for the party (0x0044DFE4 gives it
 * to the heroes); made when first wanted. NULL when there is no room. */
static struct pie *pie_of(u32 owner, int make)
{
    struct pie *free_pie = NULL;
    int i;

    if (owner == 0 || is_hero(owner)) {
        return &s_global;
    }
    for (i = 0; i < PIES_MAX; i++) {
        if (s_pies[i].in_use && s_pies[i].owner == owner) {
            return &s_pies[i];
        }
        if (!s_pies[i].in_use && free_pie == NULL) {
            free_pie = &s_pies[i];
        }
    }
    if (!make || free_pie == NULL) {
        return NULL;
    }
    pie_init(free_pie, owner);
    return free_pie;
}

/* silver.exe 0x005036E4 item_place: an item's place, its dynamic ones
 * made a first octant. */
static int item_place(u32 entry, int *node, int *octant)
{
    u32 place = get(entry + ITEM_PLACE);

    if (place == ITEM_PLACE_KEYS) {
        place = (u32)PIE_KEYS << 16;
    } else if (place == ITEM_PLACE_BACKPACK) {
        place = (u32)PIE_BACKPACK << 16 | 3;
    } else if (place >= ITEM_PLACE_FIXED_BELOW) {
        slv_log("Illegal Type in 'item_in_chars_inventory'\n");
        return -1;
    }
    *node = (int)(place >> 16);
    *octant = (int)(place & 7);
    if (*node >= PIE_NODES) {
        return -1;
    }
    return place == get(entry + ITEM_PLACE);    /* 1: a fixed place */
}

static u32 entry_of(u32 item)
{
    return get(item + ITEM_OBJECT_ENTRY);
}

/* silver.exe 0x00450744: the place in an octant of an item of `entry`. */
static int octant_has(const struct octant *o, u32 entry)
{
    int i;

    for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
        if (o->items[i] != 0 && entry_of(o->items[i]) == entry) {
            return 1;
        }
    }
    return 0;
}

/* A dynamic place's octant: the first empty one, else the first holding
 * the same item before it, from the first octant on (0x0044E46C). -1
 * when every one is full. */
static int find_octant(const struct node *n, int first, u32 entry)
{
    int empty = -1, same = -1, i;

    for (i = first; i < PIE_OCTANTS; i++) {
        const struct octant *o = &n->octants[i];

        if (o->count == PIE_OCTANT_ITEMS) {
            continue;
        }
        if (o->count == 0) {
            if (empty < 0) {
                empty = i;
            }
        } else if (octant_has(o, entry)) {
            same = i;
            break;
        }
    }
    return empty >= 0 ? empty : same;
}

static void forget_item_object(u32 item)
{
    int i;

    for (i = 0; i < ITEM_OBJECTS_MAX; i++) {
        if (s_item_objects[i] == item) {
            s_item_objects[i] = 0;
            script_heap_free(item);
        }
    }
}

/* silver.exe 0x004F3C70 item_new_one, with 0x004F3F20: one with a cost
 * starts with its whole power. Not done: 0x004F4DB8. */
static u32 item_new_one(int index)
{
    u32 entry = items_entry(index), item;
    u8 *o;
    int i;

    for (i = 0; i < ITEM_OBJECTS_MAX && s_item_objects[i] != 0; i++) {
    }
    if (entry == 0 || i == ITEM_OBJECTS_MAX || (item = script_heap_new(OBJECT_SIZE)) == 0) {
        return 0;
    }
    s_item_objects[i] = item;
    s_item_order[i] = ++s_items_made;
    o = script_memory(item, OBJECT_SIZE);
    wr_u32(o, OBJECT_MAGIC);
    wr_u32(o + OBJECT_FLAGS, ITEM_OBJECT_FLAGS_NEW);
    snprintf((char *)o + OBJECT_NAME, OBJECT_NAME_SIZE, "%s", items_shown(index));
    wr_u32(o + ITEM_OBJECT_ENTRY, entry);
    wr_u32(o + ITEM_OBJECT_154, 1);
    wr_u32(o + ITEM_OBJECT_158, 1);
    if (get(entry + ITEM_COST) != 0) {
        wr_f32(o + ITEM_OBJECT_POWER, 1.0f);
    }
    if (get(entry + ITEM_KIND) == ITEM_KIND_SHIELD) {
        u32 stats = get(entry + ITEM_STATS);

        wr_u32(o + ITEM_OBJECT_STATS, stats);
        wr_u32(o + ITEM_OBJECT_STATS_2, stats);
        wr_u32(o + ITEM_OBJECT_STATS_3, stats);
    }
    return item;
}

/* silver.exe 0x004F3C08 item_new: with its second object when its entry
 * says so. */
static u32 item_new(int index, u32 state)
{
    u32 item = item_new_one(index), entry = items_entry(index);

    if (item == 0) {
        return 0;
    }
    put(item + ITEM_OBJECT_STATE, state);
    if (get(entry + ITEM_SECOND) != 0) {
        put(item + ITEM_OBJECT_SECOND, item_new_one(index));
        put(item + ITEM_OBJECT_STATE, get(item + ITEM_OBJECT_STATE) | ITEM_OBJECT_STATE_SECOND);
    }
    return item;
}

/* silver.exe 0x004F4F98 item_free, the item and its second object. */
static void item_free(u32 item)
{
    u32 second = get(item + ITEM_OBJECT_SECOND);

    if (second != 0) {
        forget_item_object(second);
    }
    forget_item_object(item);
}

static int is_stacking(u32 entry)
{
    u32 icon = get(entry + ITEM_ICON);
    size_t i;

    for (i = 0; i < sizeof(STACKING_ICONS) / sizeof(STACKING_ICONS[0]); i++) {
        if (icon == STACKING_ICONS[i]) {
            return 1;
        }
    }
    return 0;
}

/* silver.exe 0x00451A5C item_stack_update: a stacking item's icon,
 * statistics and scale from how many there are, at most three. */
static void stack_update(u32 item)
{
    u32 entry = entry_of(item), row;
    s32 count = (s32)get(entry + ITEM_STACKED);

    if (count > STACK_MAX) {
        put(entry + ITEM_STACKED, STACK_MAX);
        return;
    }
    row = (u32)script_variable(SCRIPT_VAR_STACK_ROWS) + (u32)(count - 1) * STACK_ROW;
    put(entry + ITEM_STATS, get(row + STACK_ROW_STATS));
    put(entry + ITEM_ICON, get(row + STACK_ROW_ICON));
    put(entry + ITEM_STACK_SCALE, get(row + STACK_ROW_SCALE));
}

/* silver.exe 0x00451984: an item object of the same entry in the
 * octant `item` has its place in. */
static u32 find_same(u32 owner, u32 item)
{
    struct pie *p = pie_of(owner, 1);
    int node, octant, i;

    if (p == NULL || item_place(entry_of(item), &node, &octant) < 0) {
        return 0;
    }
    for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
        u32 other = p->nodes[node].octants[octant].items[i];

        if (other != 0 && entry_of(other) == entry_of(item)) {
            return other;
        }
    }
    return 0;
}

/* silver.exe 0x0044E34C pie_add_item: puts an item object in its
 * owner's pie. The item it ends as (a stacking item joins the one
 * there), or 0 where the original stops. */
static u32 pie_add_item(u32 item, u32 owner);

u32 pie_give(u32 item, u32 owner)
{
    return pie_add_item(item, owner);
}

void pie_item_free(u32 item)
{
    item_free(item);
}

u32 pie_item_state(u32 item)
{
    return get(item + ITEM_OBJECT_STATE);
}

int pie_item_index(u32 item)
{
    return items_index(entry_of(item));
}

const char *pie_item_model(u32 item)
{
    u32 entry = entry_of(item);
    const char *name = entry != 0 ? script_string(get(entry + ITEM_NAME)) : NULL;

    if (name == NULL || name[0] == 0) {
        return NULL;
    }
    return name[0] >= '0' && name[0] <= '9' ? name + 1 : name;
}

static u32 pie_add_item(u32 item, u32 owner)
{
    u32 entry = entry_of(item), counter = get(entry + ITEM_COUNTER);
    struct pie *p = pie_of(owner, 1);
    struct octant *o;
    int node, octant, fixed, i;

    if (p == NULL) {
        slv_log("pie: no room for %s's pie\n", (const char *)script_memory(owner + OBJECT_NAME, 1));
        return 0;
    }
    if (is_stacking(entry)) {
        u32 same = find_same(owner, item);

        if (same != 0) {
            item_free(item);
            put(entry + ITEM_STACKED, get(entry + ITEM_STACKED) + 1);
            stack_update(same);
            return same;
        }
        stack_update(item);
    }
    fixed = item_place(entry, &node, &octant);
    if (fixed < 0) {
        return 0;
    }
    if (!fixed) {
        octant = find_octant(&p->nodes[node], octant, entry);
        if (octant < 0) {
            slv_log("No Dynamic Pie Slots Free.\n");
            return 0;
        }
    }
    if (node == PIE_MAIN) {
        slv_log("Can't Add Item To Root Menu Of Pie.\n");
        return 0;
    }
    o = &p->nodes[node].octants[octant];
    if (o->child != NO_CHILD) {
        slv_log("Trying To Add Item To a Parent Octant %d of '%s'\n", octant, NODE_TOKENS[node]);
        return 0;
    }
    for (i = 0; i < PIE_OCTANT_ITEMS && o->items[i] != 0; i++) {
    }
    if (i == PIE_OCTANT_ITEMS) {
        slv_log("Too Many Items In Pie Segment.\n");
        return 0;
    }
    o->items[i] = item;
    o->count++;
    o->total++;
    p->nodes[node].used++;
    put(item + OBJECT_FLAGS, get(item + OBJECT_FLAGS) | ITEM_OBJECT_IN_PIE);
    /* The original marks the second object only for kind 2 (+0x14); none has one. */
    put(item + ITEM_OBJECT_OWNER, is_hero(owner) ? 0 : owner);
    if (owner != 0 && ((get(item + ITEM_OBJECT_STATE) & ITEM_OBJECT_STATE_DROPS)
                       || get(entry + ITEM_KIND) == ITEM_KIND_SHIELD)) {
        put(owner + OBJECT_DROP_COUNT, get(owner + OBJECT_DROP_COUNT) + 1);
    }
    if (p == &s_global && counter != 0) {
        u32 watched = (u32)script_variable(SCRIPT_VAR_WATCHED_COUNTERS);

        if (counter == get(watched + WATCHED_1)) {
            put((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_1), 1);
        } else if (counter == get(watched + WATCHED_2)) {
            put((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_2), 1);
        }
    }
    return item;
}

/* silver.exe 0x00451AE8 pie_item_count: the items in an owner's octant
 * for item `index`: of its entry, or with the same name shown. */
static int item_count(u32 owner, int index)
{
    u32 entry = items_entry(index);
    struct pie *p = pie_of(owner, 1);
    int node, octant, i, n = 0;

    if (p == NULL || entry == 0 || item_place(entry, &node, &octant) < 0) {
        return 0;
    }
    for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
        u32 item = p->nodes[node].octants[octant].items[i];

        if (item != 0 && (entry_of(item) == entry
                          || strcmp(items_shown(items_index(entry_of(item))), items_shown(index)) == 0)) {
            n++;
        }
    }
    return n;
}

/* The octant an item object is in (the original keeps it at +0x108). */
static struct octant *octant_of(u32 item)
{
    int p, n, o, k;

    for (p = -1; p < PIES_MAX; p++) {
        struct pie *pie = p < 0 ? &s_global : &s_pies[p];

        for (n = 0; pie->in_use && n < PIE_NODES; n++) {
            for (o = 0; o < PIE_OCTANTS; o++) {
                for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                    if (pie->nodes[n].octants[o].items[k] == item) {
                        return &pie->nodes[n].octants[o];
                    }
                }
            }
        }
    }
    return NULL;
}

/* Where in part +0x70 an item of this prof is equipped; 0 for none. */
static void take_off(u32 owner, u32 item);
static u32 free_item_of(u32 character, int index);

static u32 equipped_slot(u32 prof, int equipping)
{
    switch (prof) {
    case 1: return EQUIPPED_PROF_1;
    case 2: case 3: return EQUIPPED_PROF_2_3;
    case 4: return EQUIPPED_PROF_4_6;
    case 6: return equipping ? EQUIPPED_PROF_4_6 : 0;   /* 0x005024A8 stops on 6 */
    case 5: return EQUIPPED_PROF_5;
    default: return 0;
    }
}

#define ITEM_SHADE 0x5C                 /* a spell's colour on the page */
#define ITEM_PROF 0x14                  /* the entry's: how it is held */

/* silver.exe 0x005024A8 char_equipped_in: the item object equipped
 * where `item` would go, or 0. */
static u32 equipped_in(u32 owner, u32 item)
{
    u32 slot = equipped_slot(get(entry_of(item) + ITEM_PROF), 0);

    if (slot == 0) {
        slv_log("Illegal Item Prof In 'char_equipped_in'\n");
        return 0;
    }
    return get(get(owner + OBJECT_PART_70) + slot);
}

/* silver.exe 0x00501AA4 char_last_of_kind. */
static void last_of_kind(u32 owner, u32 entry)
{
    u32 part = get(owner + OBJECT_PART_70), at;

    switch (get(entry + ITEM_KIND)) {
    case 1: at = LAST_KIND_1; break;
    case 2: case 11: at = LAST_KIND_2_11; break;
    case 3: at = LAST_KIND_3; break;
    case 6: case 7: at = LAST_KIND_6_7; break;
    default: return;
    }
    put(part + at, (u32)items_index(entry));
}

/* silver.exe 0x00501788 char_equip_item, what it keeps. Not done: the
 * model in the hand and its animations (0x004FE4A0, after it). */
static void char_equip(u32 owner, u32 item)
{
    u32 entry = entry_of(item), slot = equipped_slot(get(entry + ITEM_PROF), 1);
    struct octant *o = octant_of(item);

    last_of_kind(owner, entry);
    if (slot == 0) {
        slv_log("Illegal Item Prof In 'char_equip_item'\n");
    } else {
        put(get(owner + OBJECT_PART_70) + slot, item);
    }
    put(item + ITEM_OBJECT_EQUIPPED_BY, owner);
    if (o != NULL) {
        o->total--;
    }
    if (get(item + ITEM_OBJECT_OWNER) != 0) {
        put(item + ITEM_OBJECT_OWNER, owner);
    }
}

/* silver.exe 0x004E407C counter_add: up to its most. */
static void counter_add(u32 counter, s32 n)
{
    s32 now = (s32)get(counter + COUNTER_NOW) + n, most = (s32)get(counter + COUNTER_MOST);

    put(counter + COUNTER_NOW, (u32)(now > most ? most : now));
}

/* The counter of a SCRIPT_VAR_WATCHED_COUNTERS entry, or 0. */
static u32 counter_of(s32 index)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_WATCHED_COUNTERS);

    if (table == 0 || index < 0) {
        return 0;
    }
    return get(table + (u32)index * COUNTER_ENTRY_SIZE + COUNTER_ENTRY_POINTER);
}

/* silver.exe 0x004E40C0: f21(counter, n) adds n to a counter. */
static s32 native_counter_add(s32 index, s32 n, s32 c, s32 d)
{
    u32 counter = counter_of(index);

    (void)c;
    (void)d;
    if (counter != 0) {
        counter_add(counter, n);
    }
    return 0;
}

/* silver.exe 0x00436440: f134(), the first counter's value. */
static s32 native_counter_first(s32 a, s32 b, s32 c, s32 d)
{
    u32 counter = counter_of(COUNTER_FIRST);

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return counter != 0 ? (s32)get(counter + COUNTER_NOW) : 0;
}

/* The pick-up's items by their icon (silver.exe 0x004F594B, 0x004F5AC1). */
#define ICON_KNIVES 0x22                /* thknife: three of them */
#define ICON_AXES 0x28                  /* thaxe */
#define ICON_BOMBS 0x2A                 /* bombs */
#define ICON_QUIVER 0x168               /* quiver: arrows, to the first watched counter */
#define ICON_MONEYBAG 0x16C             /* moneybag: gold, the amount in its state's high half */
#define ICON_MAGIC_ORB 0x178            /* borb: refills the statistics' +0x20 by half */
#define ICON_FIRE_QUIVER 0x17A          /* quiverb: fire arrows, to the second watched counter */
#define ITEM_GIVES_AT 0x50              /* quiver, quiverb: the entry's +0x50, how many it gives */
#define ITEM_DUAL_SWORD 117             /* 0x004F5D1F: dualswrd, picked up as ... */
#define ITEM_DAVID_SWORD 23             /* ... daveswrd */
#define STATS_20 0x20                   /* the magic orb's statistic, now (0x0048A1EC) */
#define STATS_20_MOST 0x28              /* and its most */
#define MAGIC_ORB_SHARE 0.5             /* 0x00584EDC: of the most */
#define MONEYBAG_SHIFT 16

/* silver.exe 0x0048A1EC stats_20_add: adds n to the statistics' +0x20, up to +0x28. */
static void stats_20_add(u32 character, s32 n)
{
    u32 st = get(character + OBJECT_STATS);
    s32 now = (s32)get(st + STATS_20) + n, most = (s32)get(st + STATS_20_MOST);

    put(st + STATS_20, (u32)(now > most ? most : now));
}

/* silver.exe 0x004F57C4 item_pick_up, what becomes of an item the hero picks up:
 * into the party's pie, or used up at once (gold, arrows, the magic
 * orb, a fourth throwing weapon). 0 when it could not be taken. Not
 * done: the sound and the floating amount (0x004F5E50). */
static u32 take(u32 hero, u32 item)
{
    u32 entry = entry_of(item), counter = get(entry + ITEM_COUNTER), icon = get(entry + ITEM_ICON);
    u32 watched = (u32)script_variable(SCRIPT_VAR_WATCHED_COUNTERS);
    int index = items_index(entry);

    if ((icon == ICON_KNIVES || icon == ICON_AXES || icon == ICON_BOMBS) && counter != 0) {
        if (item_count(hero, index) != 0) {
            counter_add(counter, (s32)get(counter + COUNTER_GIVES));
            item_free(item);
            return item;
        }
        if (is_hero(hero)) {            /* 0x004F5A06: the other two */
            pie_add_item(item_new(index, 0), hero);
            pie_add_item(item_new(index, 0), hero);
        }
    }
    if (get(entry + ITEM_PLACE) > ITEM_PLACE_FIXED_BELOW && (get(entry + ITEM_FLAGS) & ITEM_FLAG_NOT_EQUIPPED)) {
        switch (icon) {
        case ICON_FIRE_QUIVER:
            counter_add(get(watched + WATCHED_2), (s32)get(entry + ITEM_GIVES_AT));
            put((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_2), 1);
            break;
        case ICON_QUIVER:
            counter_add(get(watched + WATCHED_1), (s32)get(entry + ITEM_GIVES_AT));
            put((u32)script_variable(SCRIPT_VAR_GOT_COUNTER_1), 1);
            break;
        case ICON_MONEYBAG:
            counter_add(counter, (s32)(get(item + ITEM_OBJECT_STATE) >> MONEYBAG_SHIFT));
            break;
        case ICON_MAGIC_ORB:
            stats_20_add(hero, (s32)(get(get(hero + OBJECT_STATS) + STATS_20_MOST) * MAGIC_ORB_SHARE));
            break;
        default:
            slv_log("Unknown Special Item %d\n", index);
            return 0;
        }
        item_free(item);
        return item;
    }
    if (get(entry + ITEM_PLACE) <= ITEM_PLACE_FIXED_BELOW && index == ITEM_DUAL_SWORD) {
        item_free(item);
        item = item_new(ITEM_DAVID_SWORD, 0);
    }
    if (counter != 0) {
        counter_add(counter, (s32)get(counter + COUNTER_GIVES));
    }
    return pie_add_item(item, hero);
}

/* silver.exe 0x004F57C4 item_pick_up: what it took is shown for 80
 * ticks (show_item_index), unless the hero's FLAGS_1C_NO_SHOW is set. */
#define FLAGS_1C_NO_SHOW 0x40000000u    /* +0x1F bit 0x40 (0x004F59CC); not named */
#define SHOW_PICKED_UP 80               /* 0x004F59D2 */
u32 pie_take(u32 hero, u32 item)
{
    int index = items_index(entry_of(item));
    u32 taken = take(hero, item);

    if (taken != 0 && !(get(hero + OBJECT_FLAGS_1C) & FLAGS_1C_NO_SHOW)) {
        show_item(index, SHOW_PICKED_UP);
    }
    return taken;
}

/* silver.exe 0x0043646C counter_first_set: f272(n), the first counter (gold) set to n. */
static s32 native_counter_first_set(s32 n, s32 b, s32 c, s32 d)
{
    u32 counter = counter_of(COUNTER_FIRST);

    (void)b;
    (void)c;
    (void)d;
    if (counter != 0) {
        put(counter + COUNTER_NOW, (u32)n);
    }
    return 0;
}

/* silver.exe 0x004373EC: f108(character), how many items of its pie
 * have their entry's +0x0C within the first counter's value (Buzuki's
 * potions the party can take). */
static s32 native_items_within(s32 owner, s32 b, s32 c, s32 d)
{
    struct pie *p;
    s32 value = native_counter_first(0, 0, 0, 0), count = 0;
    int n, o, k;

    (void)b;
    (void)c;
    (void)d;
    if (owner == 0) {
        slv_log("Accessing NULL Object (f108)\n");
        return 0;
    }
    if ((p = pie_of((u32)owner, 0)) == NULL) {
        return 0;                       /* no items yet */
    }
    for (n = PIE_NODES - 1; n >= 0; n--) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            const struct octant *t = &p->nodes[n].octants[o];

            for (k = 0; t->count != 0 && k < PIE_OCTANT_ITEMS; k++) {
                if (t->items[k] != 0 && value >= (s32)get(get(t->items[k] + ITEM_OBJECT_ENTRY) + ITEM_ENTRY_0C)) {
                    count++;
                }
            }
        }
    }
    return count;
}

/* silver.exe 0x004E3CA8 char_add_item: a new item object of item
 * `index` in the owner's pie (0: the party's); the party gets three of
 * an ITEM_FLAG_THREE item and never more. Equipped when asked: not done,
 * taking off what was there (0x005058C8, which calls each kind's own
 * routine). */
static u32 char_add_item(u32 owner, int index, u32 state, int equip)
{
    u32 entry = items_entry(index), counter, item, flags;
    int party = owner == 0 || is_hero(owner), threes;

    if (index < 0 || index >= ITEM_INDEX_MAX || entry == 0) {
        slv_log("Ensure Failed. (index < NUM_ITEM_INDEX) %d\n", index);
        return 0;
    }
    flags = get(entry + ITEM_FLAGS);
    if (flags & ITEM_FLAG_NOT_EQUIPPED) {
        equip = 0;
    }
    counter = owner == 0 ? get(entry + ITEM_COUNTER) : 0;
    threes = party && (flags & ITEM_FLAG_THREE) && get(entry + ITEM_KIND) != ITEM_KIND_SCROLL;
    if (threes && item_count(owner, index) >= THREE) {
        return 0;
    }
    item = pie_add_item(item_new(index, state), owner);
    if (item == 0) {
        return 0;
    }
    if (counter != 0 && (s32)get(counter + COUNTER_NOW) < (s32)get(counter + COUNTER_GIVES)) {
        counter_add(counter, (s32)get(counter + COUNTER_GIVES));
    }
    if (threes && item_count(owner, index) == 1) {
        pie_add_item(item_new(index, 0), owner);
        pie_add_item(item_new(index, 0), owner);
    }
    if (equip && owner != 0) {
        u32 was = equipped_in(owner, item);

        if (was != 0 && entry_of(was) == entry_of(item)) {
            slv_log("%s Already Had %s Equipped.\n", (const char *)script_memory(owner + OBJECT_NAME, 1),
                    items_shown(index));
        } else {
            if (was != 0) {
                take_off(owner, was);
            }
            char_equip(owner, item);
        }
    }
    return item;
}

u32 pie_add(u32 owner, int index, u32 state, int equip)
{
    return char_add_item(owner, index, state, equip);
}

/* Engine function 184 (silver.exe 0x004F5FE4): f184(item), loads the
 * item's models ahead (0x004F6068: items\<name>, its second model when
 * entry +0x48 is set). Ours loads a model when it is first drawn: only
 * the check is done. */
static s32 native_item_preload(s32 index, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (index < 0 || index >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. (index < NUM_ITEM_INDEX)\n");
    }
    return 0;
}

/* Engine function 6 (silver.exe 0x004E3A50
 * script_add_item_to_char_inventory): f6(character, item, state,
 * equip), the item object. Not done: when a hero's backpack or keys
 * are full, the original drops the first named item there (0x005003B4,
 * 0x00500D94) to make room. */
static s32 native_add_item(s32 owner, s32 index, s32 state, s32 equip)
{
    u32 item = char_add_item((u32)owner, (int)index, (u32)state, (int)equip);

    if (item == 0) {
        slv_log("'script_add_item_to_char_inventory' Trying To Return NULL (%s)\n", items_name((int)index));
    }
    return (s32)item;
}

u32 pie_item_in_global(int index)
{
    u32 entry = items_entry(index);
    int node, octant, fixed, last, i;

    if (entry == 0 || index >= ITEM_INDEX_MAX) {
        slv_log("Passed 'item_in_global_inventory' An Item Index > NUM_ITEM_INDEX\n");
        return 0;
    }
    fixed = item_place(entry, &node, &octant);
    if (fixed < 0) {
        return 0;
    }
    last = fixed ? octant : PIE_OCTANTS - 1;
    for (; octant <= last; octant++) {
        for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
            u32 item = s_global.nodes[node].octants[octant].items[i];

            if (item != 0 && entry_of(item) == entry) {
                return item;
            }
        }
    }
    return 0;
}

/* Engine function 48 (silver.exe 0x0050358C item_in_global_inventory):
 * f48(item). */
static s32 native_item_in_global(s32 index, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    return (s32)pie_item_in_global((int)index);
}

/* Engine function 84 (silver.exe 0x00436498): f84(character, item)
 * gives and equips an item when ITEMS_FOR_TESTING is set (the item
 * there, else a new one, 0x00504128, 0x00503294), else does nothing:
 * 0. David's script asks for his short sword this way. */
static s32 native_give_tested_item(s32 owner, s32 index, s32 c, s32 d)
{
    (void)owner;
    (void)c;
    (void)d;
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
    }
    return 0;
}

/* silver.exe 0x004E37CC char_items, after a new character's script: the
 * items its script lists (SCRIPT_VAR_CHARACTER_ITEMS), the two named by
 * SCRIPT_VAR_EQUIP_ITEM_1 and _2 equipped, last. */
void pie_character_items(u32 owner)
{
    u32 at, equip_1 = 0, equip_2 = 0;
    u32 model = get(owner + OBJECT_MODEL);

    if (script_variable(SCRIPT_VAR_NO_CHARACTER_ITEMS) != 0) {
        /* The original also skips them while loading a save. */
        script_set_variable(SCRIPT_VAR_NO_CHARACTER_ITEMS, 0);
        return;
    }
    if (model != 0 && get(model) != 0) {
        script_set_variable(SCRIPT_VAR_EQUIP_ITEM_1, 0);
        script_set_variable(SCRIPT_VAR_EQUIP_ITEM_2, 0);
    }
    at = (u32)script_variable(SCRIPT_VAR_CHARACTER_ITEMS);
    for (; at != 0 && get(at) != START_END; at += START_ITEM) {
        u32 index = get(at), flags = get(at + START_ITEM_FLAGS);

        if (!ITEMS_FOR_TESTING && (flags & START_ITEM_SKIPPED)) {
            continue;
        }
        if (index == (u32)script_variable(SCRIPT_VAR_EQUIP_ITEM_2)) {
            equip_2 = at;
            script_set_variable(SCRIPT_VAR_EQUIP_ITEM_2, 0);
        } else if (index == (u32)script_variable(SCRIPT_VAR_EQUIP_ITEM_1)) {
            equip_1 = at;
            script_set_variable(SCRIPT_VAR_EQUIP_ITEM_1, 0);
        } else {
            char_add_item(owner, (int)index, flags, 0);
            if (is_hero(owner)) {
                slv_log("Hero Can't Add Items To The Global Inventory In It's Script\n");
            }
        }
    }
    script_set_variable(SCRIPT_VAR_CHARACTER_ITEMS, 0);
    if (equip_1 != 0) {
        char_add_item(owner, (int)get(equip_1), get(equip_1 + START_ITEM_FLAGS), 1);
    }
    if (equip_2 != 0) {
        char_add_item(owner, (int)get(equip_2), get(equip_2 + START_ITEM_FLAGS), 1);
    }
    script_set_variable(SCRIPT_VAR_EQUIP_ITEM_1, 0);
    script_set_variable(SCRIPT_VAR_EQUIP_ITEM_2, 0);
}

/* silver.exe 0x004E39C0 pie_start_items. Every item of the CD's list
 * is START_ITEM_SKIPPED: the party starts with nothing, unless `all`
 * (the engine's 0x00562D74, set by something not found yet). */
static void start_items(int all)
{
    u32 at = (u32)script_variable(SCRIPT_VAR_START_ITEMS);

    while (at != 0 && get(at) != START_END) {
        u32 flags = get(at + START_ITEM_FLAGS);

        if (flags & START_ITEM_DROPPED) {
            slv_log("Can't Set Item Drop Flag In Global Inventory.\n");
        } else if (all || !(flags & START_ITEM_SKIPPED)) {
            char_add_item(0, (int)get(at), 0, 0);
        }
        at += START_ITEM;
    }
}

/* Part of silver.exe 0x005058C8 char_unequip_item: the slot that holds
 * the item is emptied. Not done: each kind's own routine it calls
 * (0x00505B69 on), the model in the hand. */
static void take_off(u32 owner, u32 item)
{
    static const u32 SLOTS[] = { EQUIPPED_PROF_1, EQUIPPED_PROF_2_3, EQUIPPED_PROF_5, EQUIPPED_PROF_4_6 };
    u32 part = get(owner + OBJECT_PART_70);
    struct octant *o;
    size_t i;

    for (i = 0; part != 0 && i < sizeof(SLOTS) / sizeof(SLOTS[0]); i++) {
        if (get(part + SLOTS[i]) == item) {
            put(part + SLOTS[i], 0);
        }
    }
    if (get(item + ITEM_OBJECT_EQUIPPED_BY) == owner) {
        put(item + ITEM_OBJECT_EQUIPPED_BY, 0);
        if ((o = octant_of(item)) != NULL) {
            o->total++;                 /* char_equip took it off the total */
        }
    }
}

void pie_take_off(u32 character, u32 item)
{
    if (character != 0 && item != 0) {
        take_off(character, item);
    }
}

u32 pie_item_object(int i)
{
    return i >= 0 && i < ITEM_OBJECTS_MAX ? s_item_objects[i] : 0;
}

/* silver.exe 0x00504F54 (weapon.c): f97(character), its equipped
 * items taken off (0x005058C8), in this order. */
static s32 native_unequip_all(s32 character, s32 b, s32 c, s32 d)
{
    static const u32 ORDER[] = { EQUIPPED_PROF_2_3, EQUIPPED_PROF_1, EQUIPPED_PROF_4_6, EQUIPPED_PROF_5 };
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0;
    size_t i;

    (void)b;
    (void)c;
    (void)d;
    for (i = 0; part != 0 && i < sizeof(ORDER) / sizeof(ORDER[0]); i++) {
        u32 item = get(part + ORDER[i]);

        if (item != 0) {
            take_off((u32)character, item);
        }
    }
    return 0;
}

/* silver.exe 0x005058C8: f96(character, item), it takes the item off. */
static s32 native_unequip(s32 character, s32 item, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (character != 0 && item != 0) {
        take_off((u32)character, (u32)item);
    }
    return 0;
}

/* silver.exe 0x00505344 and 0x00505588: f104(character) keeps the item
 * numbers of what it has equipped, f125(character) equips those it
 * still has where nothing is, and forgets them. */
static const struct { u32 slot, kept; } KEPT[] = {
    { EQUIPPED_PROF_2_3, 0x3C0 }, { EQUIPPED_PROF_1, 0x3BC }, { EQUIPPED_PROF_5, 0x3C4 }, { EQUIPPED_PROF_4_6, 0x3C8 }
};
#define KEPT_COUNT ((int)(sizeof(KEPT) / sizeof(KEPT[0])))
#define KEPT_NONE 0xFFFFFFFFu
#define ENTRY_PROF 0x14
#define PROF_BOTH_HANDS 2

static s32 native_keep_equipped(s32 character, s32 b, s32 c, s32 d)
{
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0;
    int i;

    (void)b;
    (void)c;
    (void)d;
    for (i = 0; part != 0 && i < KEPT_COUNT; i++) {
        u32 item = get(part + KEPT[i].slot);

        put(part + KEPT[i].kept, item != 0 ? (u32)items_index(entry_of(item)) : KEPT_NONE);
    }
    return 0;
}

static s32 native_equip_kept(s32 character, s32 b, s32 c, s32 d)
{
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0;
    int i;

    (void)b;
    (void)c;
    (void)d;
    for (i = 0; part != 0 && i < KEPT_COUNT; i++) {
        u32 index = get(part + KEPT[i].kept), held = get(part + EQUIPPED_PROF_2_3), item;

        put(part + KEPT[i].kept, KEPT_NONE);
        if (index >= ITEM_INDEX_MAX || get(part + KEPT[i].slot) != 0
            || (KEPT[i].slot == EQUIPPED_PROF_1 && held != 0 && get(entry_of(held) + ENTRY_PROF) == PROF_BOTH_HANDS)) {
            continue;
        }
        if ((item = free_item_of((u32)character, (int)index)) != 0) {
            char_equip((u32)character, item);
        }
    }
    return 0;
}

/* silver.exe 0x00451D44: f181(item), the item leaves the game: taken
 * off its character (take_off)
 * and out of its pie, then freed. */
static s32 native_remove_item(s32 item, s32 b, s32 c, s32 d)
{
    u32 by;

    (void)b;
    (void)c;
    (void)d;
    if (item == 0) {
        return 0;
    }
    by = get((u32)item + ITEM_OBJECT_EQUIPPED_BY);
    if (by != 0) {
        take_off(by, (u32)item);
        pie_remove_item(by, (u32)item);
    } else {
        pie_remove_item(0, (u32)item);
    }
    item_free((u32)item);
    return 0;
}

/* silver.exe 0x0044E694 pie_take_away: f182(character, item), the
 * item leaves the character's pie and is freed. */
static s32 native_take_away(s32 character, s32 item, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (character == 0 || item == 0) {
        return 0;
    }
    pie_remove_item((u32)character, (u32)item);
    item_free((u32)item);
    return 0;
}

/* silver.exe 0x004F7444 (items.c): f238(item), the item object is
 * freed (item_free). Ours: one still in a pie is taken out first, where
 * the original would leave it there. */
static s32 native_free_item(s32 item, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (item == 0) {
        return 0;
    }
    if (get((u32)item + OBJECT_FLAGS) & ITEM_OBJECT_IN_PIE) {
        u32 by = get((u32)item + ITEM_OBJECT_EQUIPPED_BY);

        if (by != 0) {
            take_off(by, (u32)item);
        }
        pie_remove_item(get((u32)item + ITEM_OBJECT_OWNER), (u32)item);
    }
    item_free((u32)item);
    return 0;
}

/* silver.exe 0x00504128 (weapon.c): f174(character, index), the item
 * object of item `index` the character has equipped, else 0. */
static s32 native_equipped_item(s32 character, s32 index, s32 c, s32 d)
{
    static const u32 SLOTS[] = { EQUIPPED_PROF_1, EQUIPPED_PROF_2_3, EQUIPPED_PROF_5, EQUIPPED_PROF_4_6 };
    u32 part, entry;
    size_t i;

    (void)c;
    (void)d;
    if (index == NO_ITEM_INDEX || character == 0) {
        return 0;
    }
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((item_index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
        return 0;
    }
    part = get((u32)character + OBJECT_PART_70);
    if (part == 0 || get(part + PART_70_118) != 0) {
        return 0;
    }
    entry = items_entry(index);
    for (i = 0; i < sizeof(SLOTS) / sizeof(SLOTS[0]); i++) {
        u32 item = get(part + SLOTS[i]);

        if (item != 0 && get(item + ITEM_OBJECT_ENTRY) == entry) {
            return (s32)item;
        }
    }
    return 0;
}

/* silver.exe 0x004F3730 init_item_at_pos: f154(&x y z, index, angle,
 * state), a new item lying at the point; the item object. Not done: its
 * angle (in 1/256 degree, 0x004BC948), and the items whose entry +0x09
 * has bit 0 (placed by their +0x84, 0x004F455C, 0x004F49BC). */
static s32 native_item_at(s32 point, s32 index, s32 angle, s32 state)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    float at[3];
    u32 item;
    int i;

    (void)angle;
    if ((u32)index >= ITEM_INDEX_MAX) {
        slv_log("Illegal Index In 'init_item_at_pos'\n");
        return 0;
    }
    if (p == NULL || (item = item_new(index, (u32)state)) == 0) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        at[i] = (float)rd_s32(p + 4 * i);
    }
    if (!ground_place(item, at)) {
        item_free(item);
        return 0;
    }
    return (s32)item;
}

/* silver.exe 0x004F3954 item_new_by_name: an object named "i" and an
 * item's name (entry +0x20, case ignored) is that item, lying at the
 * point in `state` (0x004F3C08; the place's word). Not done: as in
 * engine function 154, the angle and the items placed by +0x84. */
u32 pie_item_by_name(const char *name, const float at[3], u32 state)
{
    int index;

    for (index = 0; index < items_count(); index++) {
        const char *n = items_name(index);
        u32 item;

        if (n[0] == '\0' || !slv_same_name(n, name + 1)) {
            continue;
        }
        if ((item = item_new(index, state)) == 0) {
            return 0;
        }
        if (!ground_place(item, at)) {
            item_free(item);
            return 0;
        }
        return item;
    }
    slv_log("Unable To Find Item %s\n", name + 1);
    return 0;
}

/* silver.exe 0x004F6F1C item_slide_to: f155(item, &x y z, speed as a
 * float's bits), the item slides to the point (ground_slide); state 1
 * while it moves. Not done: the heroes walking to pick it up stop
 * (movement +0x104 5, 0x004C45B0). */
static s32 native_item_slide(s32 item, s32 point, s32 speed_bits, s32 d)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    u8 bits[4];
    float to[3];
    int i;

    (void)d;
    if (item == 0 || p == NULL) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_ITEM_SLIDE);
        return 0;
    }
    wr_u32(bits, (u32)speed_bits);
    for (i = 0; i < 3; i++) {
        to[i] = (float)rd_s32(p + 4 * i);
    }
    if (!ground_slide((u32)item, to, rd_f32(bits))) {
        slv_log("item_slide_to: the item is not on the ground\n");
        return 0;
    }
    put((u32)item + OBJECT_STATE, 1);
    return 0;
}

/* silver.exe 0x004F6DC4 item_throw: f156(item, &x y z), the item's
 * velocity (+0x78, whole numbers made floats) and its flight
 * (item_fly 0x004FF4FC as its event routine): WOZROOM's Jeremiah spits
 * the cell key out. */
static s32 native_item_throw(s32 item, s32 vector, s32 c, s32 d)
{
    const u8 *p = vector != 0 ? script_memory((u32)vector, 12) : NULL;
    float velocity[3];
    int i;

    (void)c;
    (void)d;
    if (item == 0 || p == NULL) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_ITEM_THROW);
        return 0;
    }
    for (i = 0; i < 3; i++) {
        velocity[i] = (float)rd_s32(p + 4 * i);
    }
    if (!ground_throw((u32)item, velocity)) {
        slv_log("item_throw: the item is not on the ground\n");
    }
    return 0;
}

/* silver.exe 0x00451AE8: f66(character or 0, index), item_count. */
static s32 native_item_count(s32 character, s32 index, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((item_index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
        return 0;
    }
    return item_count((u32)character, (int)index);
}

/* silver.exe 0x00503294: the first item object of item `index` in the
 * owner's pie that nobody has equipped; 0. An item with an octant of
 * its own is looked for there, one that takes a free octant (a key) in
 * every octant from its first on (0x00503461). */
static u32 free_item_of(u32 owner, int index)
{
    u32 entry = items_entry(index);
    struct pie *p = pie_of(owner, 0);
    int node, octant, last, fixed, i;

    if (p == NULL || entry == 0 || (fixed = item_place(entry, &node, &octant)) < 0) {
        return 0;
    }
    last = fixed ? octant : PIE_OCTANTS - 1;
    for (; octant <= last; octant++) {
        for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
            u32 item = p->nodes[node].octants[octant].items[i];

            if (item != 0 && entry_of(item) == entry && get(item + ITEM_OBJECT_EQUIPPED_BY) == 0) {
                return item;
            }
        }
    }
    return 0;
}

u32 pie_free_item_of(u32 owner, int index)
{
    return free_item_of(owner, index);
}

/* silver.exe 0x004336E4: f85(character, index), 1 when the character
 * has item `index` equipped or now readies one from its pie
 * (0x00502C40); 0 when it has none. */
static s32 native_ready_index(s32 character, s32 index, s32 c, s32 d)
{
    u32 item;

    (void)c;
    (void)d;
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((item_index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
        return 0;
    }
    if (character == 0 || native_equipped_item(character, index, 0, 0) != 0) {
        return character != 0;
    }
    if ((item = free_item_of((u32)character, (int)index)) == 0) {
        return 0;
    }
    pie_ready((u32)character, item);
    return 1;
}

/* silver.exe 0x004338A8: f86(character, item index), engine function
 * 85 but equipped straight (0x00501788; 0x004FE4A0, the model in the
 * hand, not done), not readied: 1 when it has one equipped. */
static s32 native_equip_index(s32 character, s32 index, s32 c, s32 d)
{
    u32 item;

    (void)c;
    (void)d;
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((item_index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
        return 0;
    }
    if (character == 0 || native_equipped_item(character, index, 0, 0) != 0) {
        return character != 0;
    }
    if ((item = free_item_of((u32)character, (int)index)) == 0) {
        return 0;
    }
    char_equip((u32)character, item);
    return 1;
}

/* silver.exe 0x005003B4: f20(character, item index), the character
 * drops one it has not equipped (0x00503294), up at 20 a tick
 * (0x004FE970 item_drop); the item, or 0. */
static s32 native_drop_index(s32 character, s32 index, s32 c, s32 d)
{
    static const float up[3] = { 0.0f, DROP_UP, 0.0f };
    struct object_view v;
    u32 item;
    int i = object_index((u32)character);

    (void)c;
    (void)d;
    if (character == 0 || ((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_DROP_INDEX);
        return 0;
    }
    if ((item = free_item_of((u32)character, (int)index)) == 0) {
        slv_log("Character Does Not Have Item %s To Drop\n", items_name((int)index));
        return 0;
    }
    if (i < 0 || !object_view(i, &v) || !ground_drop((u32)character, item, v.position, up)) {
        return 0;
    }
    return (s32)item;
}

/* silver.exe 0x00500168 char_drop_all: f40(character), the character drops every
 * item that drops (+0x16C bit 0) and every ranged weapon, up at 20 and
 * out at 2 a tick, spread round it in equal turns. char_die (0x004DA110)
 * calls it when 0x004BA63C allows, which is not read yet: ours, always. */
void pie_drop_all(u32 character)
{
    struct pie *p;
    struct object_view v;
    s32 count;
    float turn = 0.0f, step;
    int i = object_index(character), n, o, k;

    if (character == 0 || (count = (s32)get(character + OBJECT_DROP_COUNT)) == 0
        || (p = pie_of(character, 0)) == NULL || p == &s_global || i < 0 || !object_view(i, &v)) {
        return;
    }
    step = DROP_TURN / (float)count;
    for (n = 0; n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            u32 items[PIE_OCTANT_ITEMS];

            memcpy(items, p->nodes[n].octants[o].items, sizeof(items));
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                float velocity[3];

                if (items[k] == 0 || !((get(items[k] + ITEM_OBJECT_STATE) & ITEM_OBJECT_STATE_DROPS)
                                       || get(entry_of(items[k]) + ITEM_KIND) == ITEM_KIND_SHIELD)) {
                    continue;
                }
                velocity[0] = cosf(turn * DEGREES_RADIAN) * DROP_SPEED;
                velocity[1] = DROP_UP;
                velocity[2] = sinf(turn * DEGREES_RADIAN) * DROP_SPEED;
                if (ground_drop(character, items[k], v.position, velocity)) {
                    turn += step;
                }
            }
        }
    }
}

static s32 native_drop_all(s32 character, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (character == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_DROP_ALL);
        return 0;
    }
    pie_drop_all((u32)character);
    return 0;
}

/* silver.exe 0x0052267C: f247(item, value), the item object's +0x154
 * (magic.c; what reads it is not found yet). */
static s32 native_item_154(s32 item, s32 value, s32 c, s32 d)
{
    const u8 *o = item != 0 ? script_memory((u32)item, OBJECT_SIZE) : NULL;

    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC || !(rd_u32(o + OBJECT_FLAGS) & OBJECT_FLAG_ITEM)) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_ITEM_154);
        return 0;
    }
    put((u32)item + ITEM_OBJECT_154, (u32)value);
    return 0;
}

/* silver.exe 0x00502EA4 char_use_item: f253(character, item), it puts
 * away the item it holds (put_away below). */
static int put_away(u32 character, u32 item);
static s32 native_use_item(s32 character, s32 item, s32 c, s32 d)
{
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0;

    (void)c;
    (void)d;
    if (part == 0 || item == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_USE_ITEM);
        return 0;
    }
    put_away((u32)character, (u32)item);
    return 0;
}

/* silver.exe 0x00433A78: f306(character, index), the item of that index
 * it has equipped put away; 0 when it has none equipped, or, as there,
 * no other in its pie. */
static s32 native_put_away_index(s32 character, s32 index, s32 c, s32 d)
{
    s32 item = native_equipped_item(character, index, 0, 0);

    (void)c;
    (void)d;
    return item != 0 && put_away((u32)character, (u32)item);
}

/* silver.exe 0x00503158: f254(character), the weapon in its hand put
 * away (0x004FA2AC). */
static s32 native_put_away_weapon(s32 character, s32 b, s32 c, s32 d)
{
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0, item = part != 0 ? get(part + EQUIPPED_PROF_2_3) : 0;

    (void)b;
    (void)c;
    (void)d;
    return item != 0 && put_away((u32)character, item);
}

/* silver.exe 0x00504E00: f128(character), the kind of the weapon in its
 * hand, 0 none. */
static s32 native_weapon_kind(s32 character, s32 b, s32 c, s32 d)
{
    u32 part = character != 0 ? get((u32)character + OBJECT_PART_70) : 0, item = part != 0 ? get(part + EQUIPPED_PROF_2_3) : 0;

    (void)b;
    (void)c;
    (void)d;
    return item != 0 ? (s32)get(entry_of(item) + ITEM_KIND) : 0;
}

/* silver.exe 0x00451EA0: f224(character, index), its item of that
 * index, not equipped and that it can ready, else the last of a lower
 * id in the same node. */
static s32 native_item_or_less(s32 character, s32 index, s32 c, s32 d)
{
    u32 entry = items_entry(index), items[PIE_OCTANT_ITEMS], less = 0;
    int o, k, node;

    (void)c;
    (void)d;
    if (character == 0 || entry == 0) {
        return 0;
    }
    node = (int)(get(entry) >> 16);
    for (o = 0; o < PIE_OCTANTS; o++) {
        if (!pie_octant((u32)character, node, o, items)) {
            return 0;
        }
        for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
            if (items[k] == 0 || get(items[k] + ITEM_OBJECT_EQUIPPED_BY) != 0
                || !pie_can_ready((u32)character, items[k])) {
                continue;
            }
            if (entry_of(items[k]) == entry) {
                return (s32)items[k];
            }
            if ((s32)get(entry_of(items[k])) < (s32)get(entry)) {
                less = items[k];
            }
        }
    }
    return (s32)less;
}

/* silver.exe 0x0045015C: f142(), the party's pie emptied. */
static s32 native_empty_global(s32 a, s32 b, s32 c, s32 d)
{
    int n, o, k;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (n = 0; n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = PIE_OCTANT_ITEMS - 1; k >= 0; k--) {
                u32 item = s_global.nodes[n].octants[o].items[k];

                if (item != 0) {
                    pie_remove_item(0, item);
                    item_free(item);
                }
            }
        }
    }
    return 0;
}

/* silver.exe 0x004F6310: f107(item, flags), the flags cleared in its
 * ITEM_OBJECT_STATE. */
static s32 native_item_flags_clear(s32 item, s32 flags, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (item != 0) {
        put((u32)item + ITEM_OBJECT_STATE, get((u32)item + ITEM_OBJECT_STATE) & ~(u32)flags);
    }
    return 0;
}

static const struct {
    int id;
    script_native_fn fn;
} HAND_NATIVES[] = {
    { NATIVE_USE_ITEM, native_use_item },
    { NATIVE_PUT_AWAY_INDEX, native_put_away_index },
    { NATIVE_PUT_AWAY_WEAPON, native_put_away_weapon },
    { NATIVE_WEAPON_KIND, native_weapon_kind },
    { NATIVE_ITEM_OR_LESS, native_item_or_less },
    { NATIVE_EMPTY_GLOBAL, native_empty_global },
    { NATIVE_ITEM_FLAGS_CLEAR, native_item_flags_clear }
};

static void hand_natives(int on)
{
    size_t i;

    for (i = 0; i < sizeof(HAND_NATIVES) / sizeof(HAND_NATIVES[0]); i++) {
        script_set_native(HAND_NATIVES[i].id, on ? HAND_NATIVES[i].fn : NULL);
    }
}

/* silver.exe 0x004F61E4: f274(item, flags), the flags set in its
 * ITEM_OBJECT_STATE. */
static s32 native_item_flags(s32 item, s32 flags, s32 c, s32 d)
{
    const u8 *o = item != 0 ? script_memory((u32)item, OBJECT_SIZE) : NULL;

    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_ITEM_FLAGS);
        return 0;
    }
    put((u32)item + ITEM_OBJECT_STATE, get((u32)item + ITEM_OBJECT_STATE) | (u32)flags);
    return 0;
}

/* silver.exe 0x00502C40 (weapon.c): f229(character, item), the
 * character readies the item (char_ready_item): state 0x27 while its
 * event 0x004F90FC changes it in the hand. Ours equips it at once
 * (pie_ready) and keeps the state. */
static s32 native_ready(s32 character, s32 item, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (character == 0 || item == 0) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_READY);
        return 0;
    }
    pie_ready((u32)character, (u32)item);
    return 0;
}

/* silver.exe 0x0042FBC0: f175(index), the first item object (ITEM_L,
 * 0x005D3C78, in the order they were made) of an item, else 0. An item
 * leaves ITEM_L when it is picked up (0x004F5A85, its node at +0x104);
 * ours: one in a pie is not counted. */
static s32 native_item_object(s32 index, s32 b, s32 c, s32 d)
{
    u32 entry, best = 0, order = 0;
    int i;

    (void)b;
    (void)c;
    (void)d;
    if (((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Ensure Failed. ((index & 0x7FFFFFFF) < NUM_ITEM_INDEX)\n");
    }
    entry = items_entry(index);
    for (i = 0; i < ITEM_OBJECTS_MAX && entry != 0; i++) {
        u32 item = s_item_objects[i];

        if (item != 0 && get(item + ITEM_OBJECT_ENTRY) == entry && !(get(item + OBJECT_FLAGS) & ITEM_OBJECT_IN_PIE)
            && (best == 0 || s_item_order[i] < order)) {
            best = item;
            order = s_item_order[i];
        }
    }
    return (s32)best;
}

void pie_free_all(void)
{
    int i;

    for (i = 0; i < ITEM_OBJECTS_MAX; i++) {
        if (s_item_objects[i] != 0) {
            script_heap_free(s_item_objects[i]);
            s_item_objects[i] = 0;
        }
    }
    memset(&s_global, 0, sizeof(s_global));
    memset(s_pies, 0, sizeof(s_pies));
    script_set_native(NATIVE_ADD_ITEM, NULL);
    script_set_native(NATIVE_ITEM_PRELOAD, NULL);
    script_set_native(NATIVE_ITEM_IN_GLOBAL, NULL);
    script_set_native(NATIVE_GIVE_TESTED_ITEM, NULL);
    script_set_native(NATIVE_ITEM_OBJECT, NULL);
    script_set_native(NATIVE_ITEM_COUNT, NULL);
    script_set_native(NATIVE_ITEM_AT, NULL);
    script_set_native(NATIVE_ITEM_SLIDE, NULL);
    script_set_native(NATIVE_ITEM_THROW, NULL);
    script_set_native(NATIVE_READY_INDEX, NULL);
    script_set_native(NATIVE_EQUIP_INDEX, NULL);
    script_set_native(NATIVE_DROP_INDEX, NULL);
    script_set_native(NATIVE_ITEM_FLAGS, NULL);
    script_set_native(NATIVE_ITEM_154, NULL);
    hand_natives(0);
    script_set_native(NATIVE_READY, NULL);
    script_set_native(NATIVE_UNEQUIP_ALL, NULL);
    script_set_native(NATIVE_UNEQUIP, NULL);
    script_set_native(NATIVE_KEEP_EQUIPPED, NULL);
    script_set_native(NATIVE_EQUIP_KEPT, NULL);
    script_set_native(NATIVE_EQUIPPED_ITEM, NULL);
    script_set_native(NATIVE_REMOVE_ITEM, NULL);
    script_set_native(NATIVE_TAKE_AWAY, NULL);
    script_set_native(NATIVE_FREE_ITEM, NULL);
    script_set_native(NATIVE_COUNTER_ADD, NULL);
    script_set_native(NATIVE_COUNTER_FIRST, NULL);
    script_set_native(NATIVE_ITEMS_WITHIN, NULL);
}

/* Engine function 176 (silver.exe 0x00503294): f176(character, index),
 * its first item object of item `index` that nobody has equipped, else
 * 0. The original stops the game on a null or wrong object, or an index
 * past the table. */
static s32 native_free_item_of(s32 owner, s32 index, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (owner == 0 || ((u32)index & 0x7FFFFFFFu) >= ITEM_INDEX_MAX) {
        slv_log("Accessing NULL Object (f%d)\n", NATIVE_FREE_ITEM_OF);
        return 0;
    }
    return (s32)free_item_of((u32)owner, (int)index);
}

static void new_game(int all)
{
    pie_free_all();
    pie_init(&s_global, 0);
    script_set_native(NATIVE_ADD_ITEM, native_add_item);
    script_set_native(NATIVE_ITEM_PRELOAD, native_item_preload);
    script_set_native(NATIVE_ITEM_IN_GLOBAL, native_item_in_global);
    script_set_native(NATIVE_GIVE_TESTED_ITEM, native_give_tested_item);
    script_set_native(NATIVE_ITEM_OBJECT, native_item_object);
    script_set_native(NATIVE_ITEM_COUNT, native_item_count);
    script_set_native(NATIVE_ITEM_AT, native_item_at);
    script_set_native(NATIVE_ITEM_SLIDE, native_item_slide);
    script_set_native(NATIVE_ITEM_THROW, native_item_throw);
    script_set_native(NATIVE_READY_INDEX, native_ready_index);
    script_set_native(NATIVE_EQUIP_INDEX, native_equip_index);
    script_set_native(NATIVE_DROP_INDEX, native_drop_index);
    script_set_native(NATIVE_ITEM_FLAGS, native_item_flags);
    script_set_native(NATIVE_ITEM_154, native_item_154);
    hand_natives(1);
    script_set_native(NATIVE_READY, native_ready);
    script_set_native(NATIVE_UNEQUIP_ALL, native_unequip_all);
    script_set_native(NATIVE_UNEQUIP, native_unequip);
    script_set_native(NATIVE_KEEP_EQUIPPED, native_keep_equipped);
    script_set_native(NATIVE_EQUIP_KEPT, native_equip_kept);
    script_set_native(NATIVE_EQUIPPED_ITEM, native_equipped_item);
    script_set_native(NATIVE_FREE_ITEM_OF, native_free_item_of);
    script_set_native(NATIVE_DROP_ALL, native_drop_all);
    script_set_native(NATIVE_COUNTER_FIRST_SET, native_counter_first_set);
    script_set_native(NATIVE_REMOVE_ITEM, native_remove_item);
    script_set_native(NATIVE_TAKE_AWAY, native_take_away);
    script_set_native(NATIVE_FREE_ITEM, native_free_item);
    script_set_native(NATIVE_COUNTER_ADD, native_counter_add);
    script_set_native(NATIVE_COUNTER_FIRST, native_counter_first);
    script_set_native(NATIVE_ITEMS_WITHIN, native_items_within);
    start_items(all);
}

void pie_new_game(void)
{
    new_game(0);
}

void pie_join_party(u32 character)
{
    u32 part = get(character + OBJECT_PART_70);
    int held[JOIN_SLOTS], i, n, o, k;
    struct pie *p = NULL;

    for (i = 0; i < JOIN_SLOTS; i++) {
        u32 item = part != 0 ? get(part + JOIN_SLOT[i]) : 0;

        held[i] = item != 0 ? pie_item_index(item) : -1;
    }
    for (i = 0; i < PIES_MAX && p == NULL; i++) {
        if (s_pies[i].in_use && s_pies[i].owner == character) {
            p = &s_pies[i];
        }
    }
    if (p == NULL) {
        return;
    }
    for (n = 0; n < PIE_NODES; n++) {               /* 0x005050CC: unequipped */
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                u32 item = p->nodes[n].octants[o].items[k];

                if (item != 0 && get(item + ITEM_OBJECT_EQUIPPED_BY) == character) {
                    put(item + ITEM_OBJECT_EQUIPPED_BY, 0);
                }
            }
        }
    }
    for (i = 0; i < JOIN_SLOTS; i++) {
        if (part != 0) {
            put(part + JOIN_SLOT[i], 0);
        }
    }
    pie_forget(character);                          /* 0x00505878: its pie and items freed */
    for (i = 0; i < JOIN_SLOTS; i++) {
        if (held[i] >= 0) {
            pie_add(character, held[i], 0, 1);      /* 0x0050525C */
        }
    }
}

void pie_forget(u32 owner)
{
    int i, n, o, k;

    for (i = 0; i < PIES_MAX; i++) {
        struct pie *p = &s_pies[i];

        if (!p->in_use || p->owner != owner) {
            continue;
        }
        for (n = 0; n < PIE_NODES; n++) {
            for (o = 0; o < PIE_OCTANTS; o++) {
                for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                    if (p->nodes[n].octants[o].items[k] != 0) {
                        item_free(p->nodes[n].octants[o].items[k]);
                    }
                }
            }
        }
        memset(p, 0, sizeof(*p));
    }
}

u32 pie_first_item(u32 owner)
{
    struct pie *p = pie_of(owner, 0);
    int n, o, k;

    for (n = 0; p != NULL && p->in_use && n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                if (p->nodes[n].octants[o].items[k] != 0) {
                    return p->nodes[n].octants[o].items[k];
                }
            }
        }
    }
    return 0;
}

u32 pie_item_named(u32 owner, const char *model)
{
    struct pie *p = pie_of(owner, 0);
    int n, o, k;

    for (n = 0; p != NULL && p->in_use && n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                u32 item = p->nodes[n].octants[o].items[k];
                const char *name = item != 0 ? items_name(pie_item_index(item)) : NULL;

                if (name != NULL && strcasecmp(name, model) == 0) {
                    return item;
                }
            }
        }
    }
    return 0;
}

/* Whether the pie holds the item. */
static int pie_has(const struct pie *p, u32 item)
{
    int n, o, k;

    for (n = 0; p->in_use && n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                if (p->nodes[n].octants[o].items[k] == item) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* The pie holding the item: the owner's, else any (ours: the original
 * goes straight to the item's octant, +0x108, whoever is named). */
static struct pie *pie_holding(u32 owner, u32 item)
{
    struct pie *first = pie_of(owner, 0);
    int i;

    if (first != NULL && pie_has(first, item)) {
        return first;
    }
    if (pie_has(&s_global, item)) {
        return &s_global;
    }
    for (i = 0; i < PIES_MAX; i++) {
        if (pie_has(&s_pies[i], item)) {
            return &s_pies[i];
        }
    }
    return NULL;
}

/* silver.exe 0x0044E8E4 pie_remove_item. The original keeps the octant
 * at the item's +0x108 and its node at the octant's +0. */
void pie_remove_item(u32 owner, u32 item)
{
    struct pie *p = pie_holding(owner, item);
    u32 by = get(item + ITEM_OBJECT_EQUIPPED_BY);
    int n, o, k;

    for (n = 0; p != NULL && p->in_use && n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            struct octant *oc = &p->nodes[n].octants[o];

            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                if (oc->items[k] != item) {
                    continue;
                }
                p->nodes[n].used--;
                oc->count--;
                if (by != 0) {
                    if (owner != 0 && by != owner) {
                        slv_log("Character '%s' Trying To Remove Item '%s' When Equipped By Another Character.\n",
                                (const char *)script_memory(owner + OBJECT_NAME, 1),
                                (const char *)script_memory(item + OBJECT_NAME, 1));
                    }
                    put(item + ITEM_OBJECT_EQUIPPED_BY, 0);
                } else {
                    oc->total--;
                }
                if (owner != 0 && ((get(item + ITEM_OBJECT_STATE) & ITEM_OBJECT_STATE_DROPS)
                                   || get(entry_of(item) + ITEM_KIND) == ITEM_KIND_SHIELD)) {
                    put(owner + OBJECT_DROP_COUNT, get(owner + OBJECT_DROP_COUNT) - 1);
                }
                oc->items[k] = 0;
                put(item + ITEM_OBJECT_OWNER, 0);
                put(item + OBJECT_FLAGS, get(item + OBJECT_FLAGS) & ~ITEM_OBJECT_IN_PIE);
                return;
            }
        }
    }
    slv_log("Item Not Found in 'remove_item_from_char_pie'\n");
}

/* ---- the ring (piemenu.h) --------------------------------------------- */

#define ITEM_PROF_NONE 7                /* 0x0044F699: never equipped */
#define ITEM_FLAG_100 0x100u            /* 0x0044F6A8: equipped though it has no model; not known */
#define ITEM_INDEX_66 0x66              /* 0x0044F5C9: never readied; not known */
#define PART_70_SWAPPING 0x118          /* the item being changed in the hand (0x004F9162) */
#define PART_64_BC 0xBC                 /* nonzero: nothing is readied (0x0044F645); not known */
#define FLAGS_18_10000000 0x10000000u   /* 0x0044F746: only food is readied; not known */
/* Character states that ready nothing (0x0044F574). */
#define STATE_6 6
#define STATE_1E 0x1E
#define STATE_27 0x27

static const struct octant *octant_at(u32 owner, int node, int octant)
{
    struct pie *p = pie_of(owner, 0);

    if (p == NULL || !p->in_use || node < 0 || node >= PIE_NODES || octant < 0 || octant >= PIE_OCTANTS) {
        return NULL;
    }
    return &p->nodes[node].octants[octant];
}

int pie_octant_view(u32 owner, int node, int octant, int *child, u32 *icon, int *count)
{
    const struct octant *o = octant_at(owner, node, octant);

    if (o == NULL) {
        return 0;
    }
    *child = o->child;
    *icon = o->icon;
    *count = o->count;
    return 1;
}

int pie_node_parent(int node)
{
    int i;

    for (i = 0; i < LINK_COUNT; i++) {
        if (LINKS[i].child == node) {
            return LINKS[i].node;
        }
    }
    return -1;
}

/* silver.exe 0x004507B8: the item of an octant the ring offers the
 * character: the one it has equipped, else the first not equipped, else
 * the first. */
u32 pie_octant_choice(u32 owner, u32 character, int node, int octant)
{
    const struct octant *o = octant_at(owner, node, octant);
    u32 first = 0, free_one = 0, mine = 0;
    int i;

    if (o == NULL || o->count == 0) {
        return 0;
    }
    for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
        u32 item = o->items[i];

        if (item == 0) {
            continue;
        }
        if (first == 0) {
            first = item;
        }
        if (free_one == 0 && get(item + ITEM_OBJECT_EQUIPPED_BY) == 0) {
            free_one = item;
        }
        if (mine == 0 && get(item + ITEM_OBJECT_EQUIPPED_BY) == character) {
            mine = item;
        }
    }
    return mine != 0 ? mine : free_one != 0 ? free_one : first;
}

/* silver.exe 0x00452488: what an octant that leads on shows, the item
 * the character has equipped from the node it leads to, or 0. */
u32 pie_child_equipped(u32 owner, u32 character, int node, int octant)
{
    const struct octant *o = octant_at(owner, node, octant);
    u32 part = get(character + OBJECT_PART_70);
    int i;

    if (o == NULL || o->child == NO_CHILD || part == 0) {
        return 0;
    }
    for (i = 0; i < PIE_OCTANTS; i++) {
        u32 item = pie_octant_choice(owner, character, o->child, i), entry, held;

        if (item == 0) {
            continue;
        }
        entry = entry_of(item);
        if (get(entry + ITEM_FLAGS) & ITEM_FLAG_THREE) {
            held = get(part + (get(entry + ITEM_KIND) == ITEM_KIND_SCROLL ? EQUIPPED_PROF_5 : EQUIPPED_PROF_2_3));
            if (held != 0 && entry_of(held) == entry) {
                return item;
            }
        } else if (get(item + ITEM_OBJECT_EQUIPPED_BY) == character) {
            return item;
        }
    }
    return 0;
}

u32 pie_item_icon(u32 item)
{
    return item != 0 ? get(entry_of(item) + ITEM_ICON) : 0;
}

int pie_item_shade(u32 item)
{
    return item != 0 ? (int)get(entry_of(item) + ITEM_SHADE) : 0;
}

int pie_item_kind(u32 item)
{
    return item != 0 ? (int)get(entry_of(item) + ITEM_KIND) : -1;
}

/* Part of silver.exe 0x0044F304: whether the character may ready the
 * item. Not done: 0x0068D634 (0 in the game so far), the item's +0x40
 * link, 0x0050818C and, for kinds 4 and 5, 0x00524610. */
int pie_can_ready(u32 character, u32 item)
{
    u32 entry = entry_of(item), state = get(character + OBJECT_STATE), part = get(character + OBJECT_PART_70);
    struct octant *o = octant_of(item);

    if (state == STATE_6 || state == STATE_1E || state == STATE_27 || part == 0) {
        return 0;
    }
    if (entry == items_entry(ITEM_INDEX_66) || get(part + PART_70_SWAPPING) != 0) {
        return 0;
    }
    if (get(get(character + OBJECT_MODEL) + PART_64_BC) != 0) {
        return 0;
    }
    if (get(entry + ITEM_FLAGS) & ITEM_FLAG_THREE) {
        if (get(item + ITEM_OBJECT_EQUIPPED_BY) != character && o != NULL && o->count == 0) {
            return 0;
        }
    } else {
        if (get(entry + ITEM_PROF) == ITEM_PROF_NONE
            || (!(get(entry + ITEM_FLAGS) & ITEM_FLAG_100) && get(entry + ITEM_NAME) == 0)) {
            return 0;
        }
        if (get(item + ITEM_OBJECT_EQUIPPED_BY) != character && o != NULL && o->total == 0) {
            return 0;
        }
    }
    if ((get(character + OBJECT_FLAGS_18) & FLAGS_18_10000000) && get(entry + ITEM_KIND) != ITEM_KIND_FOOD) {
        return 0;
    }
    return 1;
}

/* What food and potions do (silver.exe 0x004F973C char_init_equip_left,
 * kinds 8 and 4). */
#define STATS_HIT_POINTS 0x1C           /* the character's statistics (OBJECT_STATS) */
#define STATS_MAGIC_POINTS 0x20
#define STATS_HIT_POINTS_MOST 0x24
#define STATS_MAGIC_POINTS_MOST 0x28
#define ITEM_EFFECT 0x34                /* the entry's: what it does, also its icon */
#define ITEM_AMOUNT 0x50                /* the entry's: the hit points food gives */
#define EFFECT_HEALTH 0xB0              /* potwhite, hit points to the most */
#define EFFECT_MAGIC 0xB2               /* potblue, magic to the most */
#define SOUND_EAT 0x58                  /* 0x00500CF7 */
#define SOUND_DRINK 0xB4                /* 0x00524D46 */

/* silver.exe 0x0048A0D8 char_heal (and 0x0048A1EC for the magic): n
 * more, up to the most. */
static void stat_add(u32 stats, u32 now, u32 most, s32 n)
{
    s32 v = (s32)get(stats + now) + n, top = (s32)get(stats + most);

    put(stats + now, (u32)(v > top ? top : v < 0 ? 0 : v));
}

/* What food or a potion gives (0x00524B54); 0 for one not done. */
static int take_effect(u32 character, u32 entry)
{
    u32 stats = get(character + OBJECT_STATS), effect = get(entry + ITEM_EFFECT);

    if (get(entry + ITEM_KIND) == ITEM_KIND_FOOD) {
        floatnum_healed(object_index(character), (int)SLV_MIN(get(entry + ITEM_AMOUNT),
                        get(stats + STATS_HIT_POINTS_MOST) - get(stats + STATS_HIT_POINTS)));
        stat_add(stats, STATS_HIT_POINTS, STATS_HIT_POINTS_MOST, (s32)get(entry + ITEM_AMOUNT));
    } else if (effect == EFFECT_HEALTH) {
        stat_add(stats, STATS_HIT_POINTS, STATS_HIT_POINTS_MOST, (s32)get(stats + STATS_HIT_POINTS_MOST));
        floatnum_healed(object_index(character), (int)get(stats + STATS_HIT_POINTS));
    } else if (effect == EFFECT_MAGIC) {
        stat_add(stats, STATS_MAGIC_POINTS, STATS_MAGIC_POINTS_MOST, (s32)get(stats + STATS_MAGIC_POINTS_MOST));
        floatnum_magic(object_index(character), (int)get(stats + STATS_MAGIC_POINTS));
    } else if (!potion_drink(character, entry)) {
        slv_log("pie: the potion %s is not done\n", items_name(items_index(entry)));
        return 0;
    }
    slv_log("pie: %s used up, hit points %d of %d, magic %d of %d\n", items_name(items_index(entry)),
            (int)get(stats + STATS_HIT_POINTS), (int)get(stats + STATS_HIT_POINTS_MOST),
            (int)get(stats + STATS_MAGIC_POINTS), (int)get(stats + STATS_MAGIC_POINTS_MOST));
    return 1;
}

/* A meal under way: whose, of what, and what it put away for it. */
#define GEN_DRINK 41                    /* "drink", state 29 */
#define GEN_EAT 120                     /* "eat", state 30 */
#define STATE_DRINK 29
#define STATE_EAT 30
#define PROF_TWO_HANDS 2
static struct meal {
    u32 character, entry, state, shield, weapon;
    u32 away;                           /* an item it puts away instead */
    u32 held;                           /* what it eats or drinks, in its left hand */
} s_meals[OBJECT_VIEW_MAX];

/* silver.exe 0x004F943C, 0x004FA2AC: the item goes from the hand at the
 * end of general animation 40, or 87 for one held in both; another kind
 * than a weapon at once (ours: 0x004FC424, 0x004FBFEC, 0x00502B80 are
 * not read). 1 when it had it. */
#define GEN_AWAY 40
#define GEN_AWAY_BOTH 87
#define STATE_AWAY 39
static int put_away(u32 character, u32 item)
{
    int index = object_index(character);

    if (index < 0 || get(item + ITEM_OBJECT_EQUIPPED_BY) != character) {
        return 0;
    }
    if (get(get(character + OBJECT_PART_70) + EQUIPPED_PROF_2_3) == item && !combat_busy(index)
        && combat_play_general(index, get(entry_of(item) + ITEM_PROF) == PROF_TWO_HANDS ? GEN_AWAY_BOTH : GEN_AWAY,
                               STATE_AWAY)) {
        memset(&s_meals[index], 0, sizeof(s_meals[index]));
        s_meals[index].character = character;
        s_meals[index].state = STATE_AWAY;
        s_meals[index].away = item;
    } else {
        take_off(character, item);
    }
    return 1;
}

/* silver.exe 0x005008E8 char_eat and 0x0052478C char_drink: refused when
 * it would do nothing. The shield, and a weapon for both hands, are put
 * away, the animation plays, and its end gives the effect and the two
 * back (0x005010B8); in a fight food is eaten at once. 1 when used. */
static int use_up(u32 character, u32 item)
{
    u32 entry = entry_of(item), stats = get(character + OBJECT_STATS), effect = get(entry + ITEM_EFFECT);
    u32 owner = get(item + ITEM_OBJECT_OWNER), part = get(character + OBJECT_PART_70), weapon;
    int index = object_index(character), food = get(entry + ITEM_KIND) == ITEM_KIND_FOOD;
    int health = food || effect == EFFECT_HEALTH;

    if (stats == 0 || index < 0 || s_meals[index].character == character
        || (health && (s32)get(stats + STATS_HIT_POINTS) >= (s32)get(stats + STATS_HIT_POINTS_MOST))
        || (!food && effect == EFFECT_MAGIC
            && (s32)get(stats + STATS_MAGIC_POINTS) >= (s32)get(stats + STATS_MAGIC_POINTS_MOST))) {
        return 0;
    }
    if (!food && effect != EFFECT_HEALTH && effect != EFFECT_MAGIC && !potion_lasts(effect)) {
        slv_log("pie: the potion %s is not done\n", items_name(items_index(entry)));
        return 0;
    }
    if ((!food || object_enemy_count() == 0) && !combat_busy(index)
        && combat_play_general(index, food ? GEN_EAT : GEN_DRINK, food ? STATE_EAT : STATE_DRINK)) {
        struct meal *m = &s_meals[index];

        memset(m, 0, sizeof(*m));
        m->character = character;
        m->entry = entry;
        m->state = food ? STATE_EAT : STATE_DRINK;
        weapon = part != 0 ? get(part + EQUIPPED_PROF_2_3) : 0;
        m->weapon = weapon != 0 && get(entry_of(weapon) + ITEM_PROF) == PROF_TWO_HANDS ? weapon : 0;
        m->shield = part != 0 ? get(part + EQUIPPED_PROF_1) : 0;
        if (m->weapon != 0) {
            take_off(character, m->weapon);
        }
        if (m->shield != 0) {
            take_off(character, m->shield);
        }
        pie_remove_item(owner, item);
        if (part != 0) {
            put(part + EQUIPPED_PROF_1, item);
            m->held = item;
        } else {
            item_free(item);
        }
    } else if (take_effect(character, entry)) {
        pie_remove_item(owner, item);
        item_free(item);
    } else {
        return 0;
    }
    sfx_play(food ? SOUND_EAT : SOUND_DRINK);   /* the original places it at the character */
    return 1;
}

void pie_tick(void)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct meal *m = &s_meals[i];
        u32 part;

        if (m->character == 0) {
            continue;
        }
        if (object_address(i) != m->character) {
            if (m->held != 0) {
                item_free(m->held);
                m->held = 0;
            }
            m->character = 0;           /* it left the game */
            continue;
        }
        if (get(m->character + OBJECT_STATE) == m->state && combat_busy(i)) {
            continue;
        }
        if (m->away != 0) {
            if (pie_holds(m->character, m->away)) {
                take_off(m->character, m->away);
            }
            m->character = 0;
            continue;
        }
        /* Its end; a blow that ends it sooner loses nothing (ours). */
        part = get(m->character + OBJECT_PART_70);
        if (m->held != 0) {
            if (get(part + EQUIPPED_PROF_1) == m->held) {
                put(part + EQUIPPED_PROF_1, 0);
            }
            item_free(m->held);
            m->held = 0;
        }
        take_effect(m->character, m->entry);
        if (m->weapon != 0 && pie_holds(m->character, m->weapon) && get(part + EQUIPPED_PROF_2_3) == 0) {
            char_equip(m->character, m->weapon);
        }
        if (m->shield != 0 && pie_holds(m->character, m->shield) && get(part + EQUIPPED_PROF_1) == 0) {
            char_equip(m->character, m->shield);
        }
        m->character = 0;
    }
}

/* silver.exe 0x0050278C char_ready_item keeps the item to equip next by
 * its prof (the slot after its equipped slot), and the event 0x004F90FC
 * changes it in the hand through each prof's animations (0x004F9514,
 * 0x004F973C, 0x004F988C, 0x004F99FC). Ours, until those are done: it
 * is equipped at once, in place of what was there; food and potions
 * are eaten and drunk (use_up). */
int pie_ready(u32 character, u32 item)
{
    u32 slot = equipped_slot(get(entry_of(item) + ITEM_PROF), 1), part = get(character + OBJECT_PART_70), old, kind;

    if (slot == 0 || part == 0) {
        slv_log("Illegal Item Prof In 'char_ready_item'\n");
        return 0;
    }
    kind = get(entry_of(item) + ITEM_KIND);
    if (kind == ITEM_KIND_FOOD || kind == ITEM_KIND_POTION) {
        return use_up(character, item);
    }
    if (kind == ITEM_KIND_GOLEM) {      /* 0x004F9594: used, not worn */
        return summon_golem(character, item);
    }
    old = get(part + slot);
    if (old == item) {
        return 1;
    }
    if (kind == ITEM_KIND_WOLF) {       /* 0x00506988: all else comes off */
        native_unequip_all((s32)character, 0, 0, 0);
        char_equip(character, item);
        summon_wolf(character);
        return 1;
    }
    if (old != 0) {
        take_off(character, old);
    }
    char_equip(character, item);
    return 1;
}

int pie_holds(u32 owner, u32 item)
{
    u32 items[PIE_OCTANT_ITEMS];
    int n, o, k;

    for (n = 0; n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            for (k = 0; pie_octant(owner, n, o, items) && k < PIE_OCTANT_ITEMS; k++) {
                if (item != 0 && items[k] == item) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

u32 pie_first_in_node(u32 owner, int node)
{
    u32 items[PIE_OCTANT_ITEMS];
    int o, k;

    for (o = 0; o < PIE_OCTANTS; o++) {
        if (!pie_octant(owner, node, o, items)) {
            return 0;
        }
        for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
            if (items[k] != 0) {
                return items[k];
            }
        }
    }
    return 0;
}

int pie_octant(u32 owner, int node, int octant, u32 items[PIE_OCTANT_ITEMS])
{
    struct pie *p = pie_of(owner, 0);

    if (p == NULL || !p->in_use || node < 0 || node >= PIE_NODES || octant < 0 || octant >= PIE_OCTANTS) {
        return 0;
    }
    memcpy(items, p->nodes[node].octants[octant].items, sizeof(p->nodes[node].octants[octant].items));
    return 1;
}

const char *pie_node_token(int node)
{
    return node >= 0 && node < PIE_NODES ? NODE_TOKENS[node] : "";
}

void pie_check(void)
{
    int n, o, k, items = 0;

    new_game(0);
    for (n = 0; n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            items += s_global.nodes[n].octants[o].count;
        }
    }
    printf("the party starts with %d items\n", items);
    items = 0;
    new_game(1);
    for (n = 0; n < PIE_NODES; n++) {
        for (o = 0; o < PIE_OCTANTS; o++) {
            const struct octant *oc = &s_global.nodes[n].octants[o];

            for (k = 0; k < PIE_OCTANT_ITEMS; k++) {
                if (oc->items[k] != 0) {
                    printf("party: %s octant %d: %s\n", NODE_TOKENS[n], o,
                           items_name(items_index(entry_of(oc->items[k]))));
                    items++;
                }
            }
        }
    }
    printf("with the whole start list (0x00562D74 set): %d items\n", items);
    pie_free_all();
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_PIES "PIES"

static void save_pie(struct save_out *out, const struct pie *p)
{
    int n, o, i;

    save_u32(out, p->owner);
    save_s32(out, p->in_use);
    for (n = 0; n < PIE_NODES; n++) {
        save_s32(out, p->nodes[n].used);
        for (o = 0; o < PIE_OCTANTS; o++) {
            const struct octant *oc = &p->nodes[n].octants[o];

            save_s32(out, oc->child);
            save_u32(out, oc->icon);
            save_s32(out, oc->count);
            for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
                save_u32(out, oc->items[i]);
            }
            save_s32(out, oc->total);
        }
    }
}

static void load_pie(struct save_in *in, struct pie *p)
{
    int n, o, i;

    p->owner = load_u32(in);
    p->in_use = load_s32(in);
    for (n = 0; n < PIE_NODES; n++) {
        p->nodes[n].used = load_s32(in);
        for (o = 0; o < PIE_OCTANTS; o++) {
            struct octant *oc = &p->nodes[n].octants[o];

            oc->child = load_s32(in);
            oc->icon = load_u32(in);
            oc->count = (int)load_count(in, PIE_OCTANT_ITEMS);
            for (i = 0; i < PIE_OCTANT_ITEMS; i++) {
                oc->items[i] = load_u32(in);
            }
            oc->total = load_s32(in);
            if (oc->child != NO_CHILD && (oc->child < 0 || oc->child >= PIE_NODES)) {
                in->failed = 1;
            }
        }
    }
}

void pie_save(struct save_out *out)
{
    int i;

    save_chunk_begin(out, SAVE_PIES);
    save_pie(out, &s_global);
    save_u32(out, PIES_MAX);
    for (i = 0; i < PIES_MAX; i++) {
        save_pie(out, &s_pies[i]);
    }
    save_u32(out, ITEM_OBJECTS_MAX);
    for (i = 0; i < ITEM_OBJECTS_MAX; i++) {
        save_u32(out, s_item_objects[i]);
        save_u32(out, s_item_order[i]);
    }
    save_u32(out, s_items_made);
    save_chunk_end(out);
}

int pie_load_saved(struct save_in *in)
{
    int i;

    if (!save_chunk(in, SAVE_PIES)) {
        return 0;
    }
    load_pie(in, &s_global);
    if (load_u32(in) != PIES_MAX) {
        return 0;
    }
    for (i = 0; i < PIES_MAX; i++) {
        load_pie(in, &s_pies[i]);
    }
    if (load_u32(in) != ITEM_OBJECTS_MAX) {
        return 0;
    }
    for (i = 0; i < ITEM_OBJECTS_MAX; i++) {
        s_item_objects[i] = load_u32(in);
        s_item_order[i] = load_u32(in);
    }
    s_items_made = load_u32(in);
    return !in->failed;
}
