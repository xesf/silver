/*
 * party.c - who goes with David (party.h).
 */
#include "party.h"

#include <string.h>

#include "history.h"
#include "level.h"
#include "object.h"
#include "pie.h"
#include "script.h"

#define ROSTER_SIZE 0x1C
#define ROSTER_ID 0x00
#define ROSTER_PLACE 0x04               /* x, y, z, angle */
#define ROSTER_LEFT_OUT 0x14
#define ROSTER_DOOR 0x18
#define ROSTER_ID_BELOW 0xC70000u       /* "char_handle < MAX_HANDLE" (0x00520271) */
#define ID_HIGH 0xFFFF0000u
#define ID_DAVID 0x10000u               /* not offered (0x0042B11F) */
#define PART_80_ROSTER 0x120
#define STATS_LEVEL 0x04                /* the first selected hero's, the level a new hero gets (0x0042982F) */
#define FLAGS_18_AWAY 0x8800000u        /* +0x1A |= 0x880: not sensed, not touched (0x0051FBDC) */
#define SIDE_HERO 0x4                   /* engine function 15's flags (0x00429A5E) */
#define SIDE_LEFT_OUT 0x20000           /* 0x00429AD6: an NPC */
#define DOOR_LAST 7                     /* "(door_num >= 0) && (door_num <= 7)" */
#define CAMP_LEVEL "haven"              /* 0x00520424 */
#define CAMP_SCENE "h_camptp"

#define NATIVE_KEEP_AT_CAMP 3          /* 0x005204CC */
#define NATIVE_SET_SIDE 15              /* 0x00435254 */
#define NATIVE_ARRIVED 37               /* 0x0042FFCC */
#define NATIVE_WALK_OUT 43              /* 0x00432540 char_walk_out */
#define NATIVE_UNEQUIP_ALL 97           /* 0x00504F54 char_unequip_all */
#define NATIVE_LEFT_OUT 172             /* 0x00520260 */
#define NATIVE_SEND_AWAY 258            /* 0x0051FB0C party_choose */
#define NATIVE_SET_LEVEL 266            /* 0x004C38CC char_set_level */

#define LEAVERS_MAX 8                   /* ours */
static u32 s_leavers[LEAVERS_MAX];      /* walking out (0x0051FF98's event), 0 free */

static u32 get(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

static void put(u32 address, u32 value)
{
    u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    if (p != NULL) {
        wr_u32(p, value);
    }
}

/* The roster's entries end at one whose id's high half is 0
 * (0x0051FB28). */
static u32 entry_at(int n)
{
    u32 first = (u32)script_variable(SCRIPT_VAR_ROSTER), e;
    int i;

    if (first == 0) {
        return 0;
    }
    for (i = 0, e = first; (get(e + ROSTER_ID) & ID_HIGH) != 0; i++, e += ROSTER_SIZE) {
        if (i == n) {
            return e;
        }
    }
    return 0;
}

static u32 entry_of_id(u32 id)
{
    u32 e;
    int n;

    for (n = 0; (e = entry_at(n)) != 0; n++) {
        if ((get(e + ROSTER_ID) & ID_HIGH) == (id & ID_HIGH)) {
            return e;
        }
    }
    return 0;
}

static u32 entry_of(u32 object)
{
    u32 part = get(object + OBJECT_PART_80);

    return part != 0 ? get(part + PART_80_ROSTER) : 0;
}

/* silver.exe 0x0044692C. The original matches the whole first word to
 * the id with its low half cleared, so only a first instance has one. */
void party_character_made(u32 object)
{
    u32 part = get(object + OBJECT_PART_80), id = get(object + OBJECT_ID), e;
    int n;

    for (n = 0; part != 0 && (e = entry_at(n)) != 0; n++) {
        if (get(e + ROSTER_ID) == (id & ID_HIGH)) {
            put(part + PART_80_ROSTER, e);
            return;
        }
    }
    if (part != 0) {
        put(part + PART_80_ROSTER, 0);
    }
}

/* silver.exe 0x0042AFD8: the heroes first, chosen, then the NPCs. */
void party_choice_start(struct party_choice *c)
{
    int i;

    memset(c, 0, sizeof(*c));
    for (i = 0; object_hero(i) >= 0; i++) {
        u32 o = object_address(object_hero(i));

        if (get(o + OBJECT_ID) == ID_DAVID || entry_of(o) == 0 || (get(o + OBJECT_FLAGS) & OBJECT_FLAG_NPC)
            || c->count == PARTY_CHOICE_MAX) {
            continue;
        }
        c->chosen |= 1u << c->count;
        c->chosen_count++;
        c->who[c->count++] = o;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 o = object_address(i);

        if (object_kind(i) == 'N' && entry_of(o) != 0 && c->count < PARTY_CHOICE_MAX) {
            c->who[c->count++] = o;
        }
    }
    for (i = 0; i < c->count; i++) {
        slv_log("party: candidate %d %s (id 0x%x)%s\n", i, (const char *)script_memory(c->who[i] + OBJECT_NAME, 1),
                (unsigned)get(c->who[i] + OBJECT_ID), (c->chosen & (1u << i)) ? ", chosen" : "");
    }
}

/* silver.exe 0x00429947: one at least, two at most. */
#define CHOSEN_LEAST 1
#define CHOSEN_MOST 2
int party_choice_toggle(struct party_choice *c, int i)
{
    u32 bit = 1u << i;

    if (i < 0 || i >= c->count) {
        return 0;
    }
    if (c->chosen & bit) {
        if (c->chosen_count == CHOSEN_LEAST) {
            return 0;
        }
        c->chosen &= ~bit;
        c->chosen_count--;
    } else {
        if (c->chosen_count == CHOSEN_MOST) {
            return 0;
        }
        c->chosen |= bit;
        c->chosen_count++;
    }
    return 1;
}

/* silver.exe 0x004299E6 .. 0x00429AEE. Not done: 0x00455030 after it
 * (the heroes' panel). */
void party_choice_apply(const struct party_choice *c)
{
    u32 e, level = get(get(object_address(object_first_selected()) + OBJECT_STATS) + STATS_LEVEL);
    int n, i;

    for (n = 0; (e = entry_at(n)) != 0; n++) {      /* 0x004468F0 */
        put(e + ROSTER_LEFT_OUT, 0);
    }
    for (i = 0; i < c->count; i++) {
        u32 o = c->who[i];

        if (c->chosen & (1u << i)) {
            put(entry_of(o) + ROSTER_LEFT_OUT, 0);
            if (get(o + OBJECT_FLAGS) & OBJECT_FLAG_NPC) {
                script_call(NATIVE_SET_SIDE, (s32)o, SIDE_HERO, 0, 0);
                pie_join_party(o);
                script_call(NATIVE_SET_LEVEL, (s32)o, (s32)level, 0, 0);
            } else {
                script_call(NATIVE_SET_SIDE, (s32)o, SIDE_HERO, 0, 0);
            }
            slv_log("party: %s comes\n", (const char *)script_memory(o + OBJECT_NAME, 1));
        } else {
            put(entry_of(o) + ROSTER_LEFT_OUT, o);
            if (get(o + OBJECT_FLAGS) & OBJECT_FLAG_HERO) {
                script_call(NATIVE_UNEQUIP_ALL, (s32)o, 0, 0, 0);
            }
            script_call(NATIVE_SET_SIDE, (s32)o, SIDE_LEFT_OUT, 0, 0);
            slv_log("party: %s is left out\n", (const char *)script_memory(o + OBJECT_NAME, 1));
        }
    }
}

/* silver.exe 0x00520310 party_send_to_camp: kept at Haven's camp, at its
 * entry's place. Not done: its AI stopped first (ai_stop 13). */
static void send_to_camp(u32 o)
{
    s32 place[4];
    int level, scene, i;

    if (!level_find(CAMP_LEVEL, CAMP_SCENE, &level, &scene)) {
        return;
    }
    for (i = 0; i < 4; i++) {
        place[i] = (s32)get(entry_of(o) + ROSTER_PLACE + 4 * (u32)i);
    }
    history_keep_at(object_index(o), level, scene, place);
}

/* silver.exe 0x005204CC: f3(), every NPC with a roster entry kept at
 * the camp (g_npc_list: the 'N' list). */
static s32 native_keep_at_camp(s32 a, s32 b, s32 c, s32 d)
{
    int i;

    (void)a; (void)b; (void)c; (void)d;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) == 'N' && entry_of(object_address(i)) != 0) {
            send_to_camp(object_address(i));
        }
    }
    return 0;
}

/* silver.exe 0x00520260: f172(id), whether that character was left out. */
static s32 native_left_out(s32 id, s32 b, s32 c, s32 d)
{
    u32 e;

    (void)b; (void)c; (void)d;
    if ((u32)id >= ROSTER_ID_BELOW) {
        slv_log("Ensure Failed. (char_handle < MAX_HANDLE)\n");
    }
    e = entry_of_id((u32)id);
    return e != 0 && get(e + ROSTER_LEFT_OUT) != 0;
}

/* silver.exe 0x0051FB0C party_choose: f258(door), those left out kept at
 * the camp and walking out by the door (0x0051FF98: char_walk_out, then
 * gone as it arrives, 0x005200FC). Not done: door -1, their walk back
 * to their place here (0x0051FC28); their running (script_char_run). */
static s32 native_send_away(s32 door, s32 b, s32 c, s32 d)
{
    u32 e;
    int n, k;

    (void)b; (void)c; (void)d;
    if (door == -1) {
        slv_log("f%d(-1): the walk back is not done\n", NATIVE_SEND_AWAY);
        return 0;
    }
    if (door < 0 || door > DOOR_LAST) {
        slv_log("Ensure Failed. ((door_num >= 0) && (door_num <= 7))\n");
        return 0;
    }
    for (n = 0; (e = entry_at(n)) != 0; n++) {
        u32 o = get(e + ROSTER_LEFT_OUT);

        if (o == 0 || object_index(o) < 0) {
            continue;
        }
        send_to_camp(o);
        put(o + OBJECT_FLAGS_18, get(o + OBJECT_FLAGS_18) | FLAGS_18_AWAY);
        put(e + ROSTER_DOOR, (u32)door);
        script_call(NATIVE_WALK_OUT, (s32)o, door, 0, 0);
        for (k = 0; k < LEAVERS_MAX; k++) {
            if (s_leavers[k] == 0) {
                s_leavers[k] = o;
                break;
            }
        }
    }
    return 0;
}

/* silver.exe 0x005200FC: once it arrives at the door, it goes. */
void party_tick(void)
{
    int k;

    for (k = 0; k < LEAVERS_MAX; k++) {
        u32 o = s_leavers[k];
        int index = o != 0 ? object_index(o) : -1;

        if (o == 0) {
            continue;
        }
        if (index < 0) {
            s_leavers[k] = 0;
        } else if (script_call(NATIVE_ARRIVED, (s32)o, 0, 0, 0)) {
            slv_log("party: %s has gone\n", (const char *)script_memory(o + OBJECT_NAME, 1));
            put(entry_of(o) + ROSTER_LEFT_OUT, 0);
            object_remove(index);
            s_leavers[k] = 0;
        }
    }
}

void party_init_natives(void)
{
    memset(s_leavers, 0, sizeof(s_leavers));
    script_set_native(NATIVE_KEEP_AT_CAMP, native_keep_at_camp);
    script_set_native(NATIVE_LEFT_OUT, native_left_out);
    script_set_native(NATIVE_SEND_AWAY, native_send_away);
}
