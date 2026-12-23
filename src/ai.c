/*
 * ai.c - what the characters do on their own (ai.h).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "actors.h"
#include "ai.h"
#include "charanim.h"
#include "fxscript.h"
#include "fxwave.h"
#include "clock.h"
#include "combat.h"
#include "control.h"
#include "dialog.h"
#include "generate.h"
#include "lightray.h"
#include "magic.h"
#include "movement.h"
#include "object.h"
#include "particle.h"
#include "pie.h"
#include "projectile.h"
#include "psys.h"
#include "save.h"
#include "script.h"
#include "sfx.h"
#include "silvorb.h"
#include "use.h"

/* The object (object.h). */
#define OBJECT_STATE_9 9                /* only behaviours 0 and 11 run (0x0048DA99) */
#define FLAGS_FLIES 0x40000u            /* +0x20 (+0x22 bit 4): behaviour 10 flies it (0x0049B5AB) */
#define OBJECT_PART_D8_SIZE 0xA44

/* Flags the runner reads (0x0048DA3B): +0x18 bit 0x100 keeps the AI
 * still; +0x18 bit 0x200000 stops every behaviour unless +0x18 bit
 * 0x2000000 or +0x1C bit 8 is set. Their meaning is not known yet. */
#define FLAGS_18_AI_HELD 0x100u
#define FLAGS_18_AI_STOP 0x200000u
#define FLAGS_18_AI_KEEP 0x2000000u
#define FLAGS_18_ANIM_WAIT 0x8000000u   /* +0x1B bit 8: it waits for its animation (a template's sleeper, 0x0048DD62; the fire boss) */
#define FLAGS_1C_AI_KEEP 0x8u

/* f263 with a list holding action 27 (0x004A8C1F): part +0x80's +0x130
 * keeps +0x1C and +0x1C takes these flags. */
#define PART_80_SAVED_1C 0x130
#define FLAGS_1C_ACTION_27 0x0A007010u

/* The AI block (silver.exe 0x0048BF5C ai_init). */
#define AI_ON 0x00                      /* 1: the behaviours run */
#define AI_CURRENT 0x24                 /* the behaviour running now */
#define AI_VARIANT 0x38                 /* behaviour 2's routine, engine function 83 */
#define AI_PAUSED 0x3C                  /* the behaviours engine function 1 paused */
#define AI_BREAK 0x40                   /* set by a behaviour: no more this tick */
#define AI_RECORDS 0x44
#define AI_TARGET 0x9E4                 /* the foe it fights; behaviour 10's mode 5 */
#define AI_WAYPOINTS_TARGET AI_TARGET
#define AI_WEAKEST 0x9E8                /* the sensed foe of the lowest stats +0x30 */
#define AI_STRONGEST 0x9EC              /* and of the highest */
#define AI_NEAREST 0x9F0
#define AI_WAYPOINTS 0x9F4              /* how many of the room's waypoints it uses */
#define AI_WAYPOINT_GOING 0x9F8         /* the room waypoint it walks to */
#define AI_WAYPOINT_LIST 0x9FC          /* their indices in the room's */
#define AI_WAYPOINTS_MAX 12
#define AI_A2C 0xA2C                    /* 0 at first; not read yet */
#define AI_A30 0xA30                    /* 0 at first; not read yet */

#define AI_BEHAVIOURS 14
#define AI_RECORD_SIZE 0xB0
#define AI_PARAMS 20

/* A behaviour's record. */
#define REC_ROUTINE 0x00                /* the original's routine; ours keeps 0 */
#define REC_RUNNING 0x04
#define REC_STATE 0x08                  /* 0 to start; 0xFFFF tells it to stop */
#define REC_LEVEL 0x0C                  /* engine function 260; 2 at first */
#define REC_PARAMS 0x10                 /* 20 words */
#define REC_PENDING 0x60                /* 20 words: the next start's */
#define REC_LEVEL_FIRST 2
#define STATE_STOPPING 0xFFFFu

/* Behaviour 13's record: the parameters it uses. */
#define REC13_LIST REC_PARAMS           /* the list (parameter 0) */
#define REC13_ACTION 0x14               /* the action now */
#define REC13_WAIT 0x18                 /* a countdown */
#define REC13_OTHER 0x1C                /* the character it talks with */
#define REC13_COUNT 0x20
#define REC13_POINT 0x24                /* action 17's last point; -1 at the start */
#define REC13_ANIM 0x2C                 /* action 3's animation; 0 at the start */
#define TALK_ASKED_WAIT 400             /* 0x004A94C0: REC13_WAIT when the player asks; not read again */

#define BEHAVIOUR_SENSE 0               /* finds the foes it sees or hears (ai_sense.c) */
#define BEHAVIOUR_FIGHT 2               /* its routine is engine function 83's variant */
#define FULL_TURN_DEGREES 360
#define PART_70_HIT_LAST 0x144          /* who hit it last (0x004D8CCC) */
#define BEHAVIOUR_SWAP 4                /* changes weapon by the distance (0x0040DCB0) */
#define BEHAVIOUR_GUARD 5               /* challenges who comes, before it fights (0x004A85A0) */
#define STATE_GUARD 255                 /* the challenge plays */
#define BEHAVIOUR_AREA 6                /* casts its orb about it (0x00495A60) */
#define BEHAVIOUR_BORED 11              /* fidgets (0x0049CC80) */
#define BEHAVIOUR_COMBAT 7              /* fights the target behaviour 0 chose */
#define BEHAVIOUR_WAYPOINTS 10          /* walks or flies between waypoints */
#define BEHAVIOUR_LIST 13               /* plays the script's action list */
#define BEHAVIOUR_8 8                   /* a flier's attack (0x0049F86C) */
#define BEHAVIOUR_9 9                   /* shoots its target (0x004AFD50, ai_missl.c) */
#define SHOOT_WAIT 1                    /* behaviour 9's states: no target yet */
#define SHOOT_CHOOSE 13                 /* with one, it chooses how to fight it */
#define SWOOP_WAIT 1                    /* behaviour 8's states: no target yet */
#define SWOOP_FLY 2                     /* it flies near the target */
#define SWOOP_STRIKE 3                  /* there it attacks */

/* Behaviour 13's states (0x004A8D94). */
enum {
    LIST_TAKE,                          /* takes the list */
    LIST_START,                         /* starts the action */
    LIST_TICK,                          /* waits for it to end */
    LIST_CHAT_READY = 3,                /* a chat: it came, waits to be faced */
    LIST_CHAT_COMES,                    /* is asked, goes to the other */
    LIST_CHAT_WAITS,                    /* asked: waits for the other */
    LIST_CHAT_GOING, LIST_CHAT_SPEAKS, LIST_CHAT_HEARS, LIST_CHAT_FACES, LIST_CHAT_SPEAKS_SOON, LIST_CHAT_SPEAKING,
    LIST_CHAT_NODS_SOON, LIST_CHAT_NODS, LIST_CHAT_NODDED, LIST_CHAT_SPOKE,
    /* 3 .. 15: talking with another character, not done */
    LIST_TALK_ASKED = 16,               /* the player asked to talk with it */
    LIST_TALKING = 17,                  /* it talks with the player (scripts test it) */
    LIST_18 = 18,                       /* goes back to LIST_START; not known */
    LIST_TALK_COMING = 19               /* the talk is about to start */
};

/* The actions (0x00565884): the arguments each takes. */
#define ACTION_KINDS 39
#define ACTION_WALK 0                   /* x y z */
#define ACTION_FACE_OBJECT 1            /* the address of a variable holding it */
#define ACTION_FACE_POINT 2             /* x y z */
#define ACTION_ANIM 3                   /* the name's address, the handle (set by f263) */
#define ACTION_WAIT_WORD 4              /* until the word at the address is set */
#define ACTION_WAIT 5                   /* ticks */
#define ACTION_GOTO 6                   /* a place in the list, turned into +8 at f263 (0x004A96E0) */
#define ACTION_AGAIN 7                  /* the list from its start */
#define ACTION_END 8                    /* the list's end */
#define ACTION_CHAT 9                   /* the address of a variable holding the other */
#define ACTION_FLY 10                   /* x y z */
#define ACTION_WAIT_RANDOM 11           /* from, to */
#define ACTION_MOVE 12                  /* a move (combat.h's kinds) toward ahead */
#define ACTION_FLY_TABLE 13             /* as ACTION_WALK_TABLE, by air */
#define ACTION_F34 14
#define ACTION_F32 15
#define ACTION_SET_WORD 16              /* address, value */
#define ACTION_WALK_TABLE 17            /* count, table, in turn */
#define ACTION_VANISH 19                /* charfx.c's 0x004E7D30: it goes from sight */
#define ACTION_APPEAR 20                /* 0x004E7E7C: it comes back into sight */
#define ACTION_VANISH_FLAG 0x40u        /* the +0x18 bit it sets (FLAGS_18_UNSEEN) */
#define ACTION_SHOOT 23                 /* at its target */
#define ACTION_START_MASK 24
#define ACTION_STOP_MASK 25
#define ACTION_SET_LEVEL 26
#define ACTION_27 27                    /* it drops; changes the object's flags at f263 (0x004A94E0) */
#define ACTION_ANIM_28 28               /* an animation's name turned into +0xC at f263 */
#define ACTION_WALK_TO_OBJECT 29        /* the address of a variable holding it */
#define ACTION_F81 30
#define ACTION_TURN_TABLE 31            /* count, table, in turn */
#define ACTION_F75 32
#define ACTION_F236 33
#define ACTION_SOUND 34                 /* engine function 149 */
#define ACTION_LEAVE 35                 /* the character is freed */
#define ACTION_FACE_TARGET 36
#define ACTION_DROP 38                  /* an item index */
#define ACTION_PICK_UP 37               /* the address of a variable holding an item on the ground */
#define LEAVING_MAX 8                   /* ours: characters freed at the tick's end */
#define ACTION_ANIM_HANDLE 2            /* action 3's argument */
#define ACTION_28_HANDLE 3              /* action 28's */
static const u8 ACTION_ARGS[ACTION_KINDS] = {
    3, 1, 3, 2, 1, 1, 2, 0, 0, 1, 3, 2, 1, 3, 0, 0, 2, 3, 1, 0,
    0, 1, 1, 0, 1, 1, 2, 0, 3, 1, 1, 3, 2, 4, 2, 0, 0, 1, 1
};

/* Behaviour 0's record (0x0049A1E4). */
#define REC0_LIST REC_PARAMS            /* the original's list of the foes sensed, nearest first */
#define REC0_PERIOD (REC_PARAMS + 4)    /* ticks between looks: 10 */
#define REC0_WAIT (REC_PARAMS + 8)      /* to the next; 1 .. 11 at the start */
#define REC0_VIEW (REC_PARAMS + 0xC)    /* nonzero: the stats' field of view takes it */
#define SENSE_PERIOD 10

/* The statistics it reads (part +0x6C). */
#define STATS_POWER 0x30                /* not named: the weakest and strongest go by it */
#define STATS_WIDTH_AI 0x34             /* half its box */
#define STATS_SIGHT 0x3C                /* how far it sees, in its field of view */
#define STATS_HEARING 0x40              /* how far it senses all round */
#define STATS_VIEW 0x90                 /* half its field of view, in degrees */
#define STATE_6 6                       /* a character in it is not sensed (0x00499F9A) */
#define FLAGS_18_NOT_SENSED 0x20200340u /* not sensed either */
#define FLAGS_FIGHTS_HEROES 0x2000000u  /* +0x20: an NPC the enemies sense (0x00499FBA) */
#define SENSE_MAX 32                    /* ours */
#define DEGREES_RADIAN 0.017453292f

/* Behaviour 7's record (0x00495D40); its level (engine function 260)
 * picks the tactics: 0 0x00495F70, 1 and 2 0x00497C90, 3 0x00497344,
 * 4 0x004963A8. */
#define REC7_ENGAGED (REC_PARAMS + 0xC) /* the foe it fights */
#define COMBAT_ENGAGE 1
#define COMBAT_FIGHTING 7
#define HEARS_ALL 0x3FFFFFFFu           /* a fighter's hearing (0x00495EE0) */
#define PART_70_TARGET 0x04             /* the character it attacks */

/* Behaviour 10's record (0x0049B3F0). */
#define REC10_MODE REC_PARAMS           /* how it picks the next waypoint */
#define REC10_GO_ON (REC_PARAMS + 4)    /* state 3 waits for it */
#define REC10_POINT (REC_PARAMS + 0x10) /* the waypoint it picked, -1 at the start */

/* Behaviour 10's states. */
enum {
    WAYPOINT_START,
    WAYPOINT_PICK,                      /* when standing: picks one, goes there */
    WAYPOINT_GOING,                     /* until it arrives */
    WAYPOINT_WAIT_GO_ON,
    WAYPOINT_WAIT_STANDING
};

/* How behaviour 10 picks (0x0049B290). */
enum {
    PICK_NEAREST = 1,                   /* 0x0049B12C: by findpath's length, not done */
    PICK_FIRST = 2,                     /* 0x0049B254: always 1 */
    PICK_IN_TURN = 3,
    PICK_RANDOM = 4,
    PICK_NEAR_TARGET = 5                /* near AI_WAYPOINTS_TARGET, not done */
};

/* The room's waypoints (waypoint.c, 0x00691D90: x y z as floats, the
 * zone, a word; 0x00691F20 the count). */
#define WAYPOINTS_MAX 20

/* Engine functions. */
#define NATIVE_MOVE_AHEAD 226           /* 0x00432A20 */
#define NATIVE_PAUSE 1                  /* 0x00491810 */
#define NATIVE_SENSES 136               /* 0x00499C9C */
#define NATIVE_RESUME 2                 /* 0x004919F0 */
#define NATIVE_STOP 70                  /* 0x0048D564 */
#define NATIVE_STOP_MASK 71             /* 0x0048D3F8 */
#define NATIVE_CLEAR 72                 /* 0x0048D778 */
#define NATIVE_START 79                 /* 0x0048CF24 */
#define NATIVE_START_MASK 80            /* 0x0048D2A4 */
#define NATIVE_STATE 101                /* 0x0048CBF4 */
#define NATIVE_VARIANT 83               /* 0x0048D0E8 */
#define NATIVE_UNFOLLOW 304             /* 0x004C57E4 */
#define NATIVE_FOLLOW 305               /* 0x004C593C */
#define NATIVE_PAUSE_ENEMIES 201        /* 0x00491BA8 */
#define NATIVE_RESUME_ENEMIES 218       /* 0x00491BF4 */
#define PAUSE_ALL 0xFFFFFFFFu
#define PART_70_FOLLOW_KIND 0x0C        /* 14 while it follows (0x004A76E7) */
#define MOVE_MODE 0x104                 /* the movement part's way of moving */
#define NATIVE_FIND_CHARACTER 22        /* 0x0042FE58 */
#define NATIVE_FIGHT 199                /* 0x004E2A40 */
#define NATIVE_SET_STATS_LEVEL 266      /* 0x004C38CC */
#define NATIVE_LIST_ENDED 166           /* 0x004A984C */
#define NATIVE_RUNNING 167              /* 0x0048CD8C */
#define NATIVE_SET_LEVEL 260            /* 0x0048C984 */
#define NATIVE_SET_PARAM 262            /* 0x0048C5F0 */
#define NATIVE_SET_LIST 263             /* 0x004A8BE0 */
#define NATIVE_RESTART_LIST 277         /* 0x004A8C48 */
#define NATIVE_WAYPOINT_ADD 8           /* 0x005087D4 */
#define NATIVE_WAYPOINT_USE 16          /* 0x00508A60 char_use_waypoint */
#define NATIVE_WAYPOINTS_CLEAR 63       /* 0x005087B0 */

/* Engine functions the actions call. */
#define NATIVE_WALK_TO 24               /* 0x0042E5BC */
#define NATIVE_WALK_TO_OBJECT 25        /* 0x0042E350 */
#define NATIVE_32 32                    /* 0x004307B0 */
#define NATIVE_34 34                    /* 0x004308E0 */
#define NATIVE_ARRIVED 37               /* 0x0042FFCC */
#define NATIVE_DROP_ITEM 20             /* 0x005003B4 */
#define NATIVE_FACE_POINT 54            /* 0x0042EDCC */
#define NATIVE_75 75                    /* 0x0042DDE8 */
#define NATIVE_81 81                    /* 0x0048DFC0 */
#define NATIVE_ANIM_CHANGED 92          /* 0x0043112C */
#define NATIVE_SOUND 149                /* 0x00411AEC sfx_play_override */
#define NATIVE_ANIM_LOAD 183            /* 0x004BC654 */
#define NATIVE_FLY_START 197            /* 0x00487F08 */
#define NATIVE_FLY_TO 198               /* 0x00488080 */
#define NATIVE_SOUND_AT 236             /* 0x00436B18 */
#define NATIVE_ANIM_PLAY 300            /* 0x0043794C */

#define AI_OBJECTS_MAX 512
#define LIST_ACTIONS_MAX 4096           /* ours: a list without its end */

typedef void (*behaviour_fn)(u32 object);

/* The objects with an AI, in the order they were made (the original's
 * timed events, 0x00447F4C). */
static u32 s_objects[AI_OBJECTS_MAX];
static int s_count;
static u32 s_missing[AI_BEHAVIOURS];
static u32 s_action_missing[ACTION_KINDS];
static s32 s_waypoint[WAYPOINTS_MAX][3];
static int s_waypoints;
static u32 s_pick_missing;

/* Behaviour 0's lists, by the object's pool index: ours, where the
 * original keeps a list in the script heap (REC0_LIST). */
static struct {
    u32 object;
    int count;
    u32 seen[SENSE_MAX];                /* nearest first */
    float distance[SENSE_MAX];
} s_sense[OBJECT_VIEW_MAX];

/* An address the scripts freed reads 0 and takes no write: the
 * original's freed heap stays readable. */
static u32 rd(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static void wr(u32 address, u32 value)
{
    u8 *p = script_memory(address, 4);

    if (p != NULL) {
        wr_u32(p, value);
    }
}

static u32 block_of(u32 object)
{
    return rd(object + OBJECT_PART_D8);
}

static u32 record_of(u32 object, int fn)
{
    return block_of(object) + AI_RECORDS + (u32)fn * AI_RECORD_SIZE;
}

/* The checks every AI engine function makes first. */
static int valid(u32 object)
{
    const u8 *o;

    if (object == 0) {
        slv_log("Accessing NULL Object\n");
        return 0;
    }
    o = script_memory(object, OBJECT_SIZE);
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {     /* NULL: freed (ours; the original reads the freed slot) */
        slv_log("Missing 'OBJECT_IDENTIFIER'\n");
        return 0;
    }
    return block_of(object) != 0;
}

static int valid_fn(s32 fn)
{
    if (fn < 0 || fn >= AI_BEHAVIOURS) {
        slv_log("Ensure Failed. (ai_func >= 0 && ai_func < NUM_AI_FUNCS)\n");
        return 0;
    }
    return 1;
}

static const char *name_of(u32 object)
{
    return (const char *)script_memory(object + OBJECT_NAME, 1);
}

/* silver.exe 0x0048C918: the parameters set for the next start become
 * the behaviour's. */
static void take_pending(u32 record)
{
    int i;

    for (i = 0; i < AI_PARAMS; i++) {
        u32 v = rd(record + REC_PENDING + 4 * (u32)i);

        if (v != 0) {
            wr(record + REC_PARAMS + 4 * (u32)i, v);
        }
    }
}

/* ---- behaviour 13: the action list (ai_scrpt.c) ---- */

static u32 action_size(u32 action)
{
    u32 kind = rd(action);

    if (kind >= ACTION_KINDS) {
        slv_log("Ensure Failed. (instruction_p->type < NUM_AI_INSTRUCTIONS)\n");
        return 4;
    }
    return 4 + 4 * (u32)ACTION_ARGS[kind];
}

/* An action not done yet: logged once, it never ends. */
static int action_missing(u32 object, u32 action)
{
    u32 kind = rd(action);

    if (kind < ACTION_KINDS && s_action_missing[kind]++ == 0) {
        slv_log("ai: %s: action %u not done yet\n", name_of(object), (unsigned)kind);
    }
    return 0;
}

/* The next action (0x004AC4E8: most kinds' tick). */
static int action_next(u32 object, u32 action)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);

    wr(record + REC13_ACTION, action + action_size(action));
    return 1;
}

static u32 arg(u32 action, int n)
{
    return rd(action + 4 * (u32)n);
}

/* 0x004AAE04: the start of the actions that only tick. */
static int action_start_none(u32 object, u32 action)
{
    (void)object;
    (void)action;
    return 1;
}

/* silver.exe 0x004ACBE0, 0x004E7D30: the character goes from sight:
 * +0x18 bit 0x40, which the senses and the pick pass over, and the
 * others forget it (char_forget_fallen 0x004DA9A8), fading. */
static int action_vanish(u32 object, u32 action)
{
    (void)action;
    wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | ACTION_VANISH_FLAG);
    combat_forget_fallen(object_index(object));
    fxscript_start(FXSCRIPT_TABLE_6, FXSCRIPT_VANISH, NULL, object_index(object));
    return 1;
}

/* silver.exe 0x004ACD80, 0x004E7E7C: the character comes back into
 * sight: +0x18 bit 0x40 cleared, and it fades in. */
static int action_appear(u32 object, u32 action)
{
    (void)action;
    wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~ACTION_VANISH_FLAG);
    fxscript_start(FXSCRIPT_TABLE_6, FXSCRIPT_APPEAR, NULL, object_index(object));
    return 1;
}

/* silver.exe 0x004A9DC8: walks to a point (0x0042E720, engine function
 * 24). */
static int action_walk(u32 object, u32 action)
{
    script_call(NATIVE_WALK_TO, (s32)object, (s32)arg(action, 1), (s32)arg(action, 2), (s32)arg(action, 3));
    return 1;
}

/* silver.exe 0x004A9F6C: on when it has arrived (engine function 37).
 * Not done: a character in state 13 whose walk was cut (part +0x7C's
 * +0x40's +4) starts its walk again. */
static int action_walk_tick(u32 object, u32 action)
{
    if (script_call(NATIVE_ARRIVED, (s32)object, 0, 0, 0)) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AA4D8: turns toward the object a variable holds. The
 * original turns (0x00448658 with 0x004CCF34) and goes on in state 13
 * (0x004AA6C4); here the turn is at once (engine function 54). */
static int action_face_object(u32 object, u32 action)
{
    struct object_view v;
    u32 target = rd(arg(action, 1));

    if (target != 0 && object_view(object_index(target), &v)) {
        movement_face(object_index(object), v.position);
    }
    return 1;
}

/* silver.exe 0x004AA880: turns toward a point. */
static int action_face_point(u32 object, u32 action)
{
    script_call(NATIVE_FACE_POINT, (s32)object, (s32)arg(action, 1), (s32)arg(action, 2), (s32)arg(action, 3));
    return 1;
}

/* silver.exe 0x004AAA54: plays an animation (engine function 300), its
 * handle taken when the list was set. */
static int action_anim(u32 object, u32 action)
{
    u32 handle = arg(action, ACTION_ANIM_HANDLE);

    script_call(NATIVE_ANIM_PLAY, (s32)object, (s32)handle, 0, 0);
    wr(record_of(object, BEHAVIOUR_LIST) + REC13_ANIM, handle);
    return 1;
}

/* silver.exe 0x004AAC08: on when the object plays another animation:
 * one that does not loop has ended (engine function 92 too). */
static int action_anim_tick(u32 object, u32 action)
{
    u32 started = rd(record_of(object, BEHAVIOUR_LIST) + REC13_ANIM);
    int other = (u32)charanim_handle(object_index(object)) != started;

    if (script_call(NATIVE_ANIM_CHANGED, (s32)object, 0, 0, 0) || other) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AE088: action 27, the character drops from its perch
 * (char_drop_down, as engine function 41); 0x004AE228 goes on once it
 * stands. */
static int action_drop(u32 object, u32 action)
{
    (void)action;
    movement_drop(object_index(object));
    return 1;
}

static int action_drop_tick(u32 object, u32 action)
{
    if (rd(object + OBJECT_STATE) == OBJECT_STANDING) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AE3E4: action 28, an animation played so many times
 * (its second argument), started once the character stands (else it
 * waits, 0x004AE5B6: the original's state 18). */
static float s_anim28_frame[OBJECT_VIEW_MAX];   /* ours: the frame a tick before */

static int action_anim_28(u32 object, u32 action)
{
    u32 handle = arg(action, ACTION_28_HANDLE), record = record_of(object, BEHAVIOUR_LIST);
    int index = object_index(object);

    if (rd(object + OBJECT_STATE) != OBJECT_STANDING || index < 0) {
        return 0;
    }
    script_call(NATIVE_ANIM_PLAY, (s32)object, (s32)handle, 0, 0);
    wr(record + REC13_ANIM, handle);
    wr(record + REC13_WAIT, arg(action, 2));
    s_anim28_frame[index] = 0;
    return 1;
}

/* silver.exe 0x004AE5D4: a play counts when another animation plays or
 * this one starts again (ours: its frame goes back); the action ends
 * when the count is out. Ours: one that does not loop counts at its
 * end and starts again. */
static int action_anim_28_tick(u32 object, u32 action)
{
    u32 record = record_of(object, BEHAVIOUR_LIST), handle = rd(record + REC13_ANIM);
    int index = object_index(object), count = 0;
    const struct anim *a;
    float frame;

    if (index < 0) {
        return action_next(object, action);
    }
    if ((u32)charanim_handle(index) != handle) {
        count = 1;
    } else if (charanim_ended(index) && charanim_playing(index, &a, &frame) && frame >= (float)(a->frames - 1)
               && s_anim28_frame[index] >= frame) {
        count = 1;
        script_call(NATIVE_ANIM_PLAY, (s32)object, (s32)handle, 0, 0);
        frame = 0;
    } else if (charanim_playing(index, &a, &frame) && frame < s_anim28_frame[index]) {
        count = 1;
    }
    if (charanim_playing(index, &a, &frame)) {
        s_anim28_frame[index] = frame;
    }
    if (count && rd(record + REC13_WAIT) > 0) {
        wr(record + REC13_WAIT, rd(record + REC13_WAIT) - 1);
    }
    if (rd(record + REC13_WAIT) == 0) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AAE2C: on when the word at the address is set. */
static int action_wait_word_tick(u32 object, u32 action)
{
    if (rd(arg(action, 1)) != 0) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AAFF0: waits so many ticks. */
static int action_wait(u32 object, u32 action)
{
    wr(record_of(object, BEHAVIOUR_LIST) + REC13_WAIT, arg(action, 1));
    return 1;
}

/* silver.exe 0x004ABC60: waits from the first to the second count of
 * ticks, at random. */
static int action_wait_random(u32 object, u32 action)
{
    s32 ticks = clock_random_range((s32)arg(action, 1), (s32)arg(action, 2) + 1);

    wr(record_of(object, BEHAVIOUR_LIST) + REC13_WAIT, (u32)ticks);
    return 1;
}

/* silver.exe 0x004AB194. */
static int action_wait_tick(u32 object, u32 action)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);
    u32 left = rd(record + REC13_WAIT) - 1;

    wr(record + REC13_WAIT, left);
    if (left == 0) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AB4F8: the list again from its start. */
static int action_again_tick(u32 object, u32 action)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);

    (void)action;
    wr(record + REC13_ACTION, rd(record + REC13_LIST));
    return 1;
}

/* silver.exe 0x004AB69C: the list's end stays the action. */
static int action_end_tick(u32 object, u32 action)
{
    (void)object;
    (void)action;
    return 0;
}

/* silver.exe 0x004AA168: flies to a point (engine functions 197 and
 * 198). */
static int action_fly(u32 object, u32 action)
{
    script_call(NATIVE_FLY_START, (s32)object, 0, 0, 0);
    script_call(NATIVE_FLY_TO, (s32)object, 0, (s32)(action + 4), 0);
    return 1;
}

/* silver.exe 0x004AC1A8 and 0x004AC348: engine functions 34 and 32 on
 * the object. */
static int action_f34(u32 object, u32 action)
{
    (void)action;
    script_call(NATIVE_34, (s32)object, 0, 0, 0);
    return 1;
}

static int action_f32(u32 object, u32 action)
{
    (void)action;
    script_call(NATIVE_32, (s32)object, 0, 0, 0);
    return 1;
}

/* silver.exe 0x004AC690: sets the word at an address. */
static int action_set_word(u32 object, u32 action)
{
    (void)object;
    wr(arg(action, 1), arg(action, 2));
    return 1;
}

/* silver.exe 0x004AC844: walks to one of a table of points (count,
 * table of x y z, in turn when the third argument is set, else at
 * random). */
static u32 table_point(u32 object, u32 action)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);
    s32 count = (s32)arg(action, 1);
    s32 i;

    if (count <= 0) {
        return 0;
    }
    if (arg(action, 3) == 0) {
        i = clock_random_range(0, count);
    } else {
        i = ((s32)rd(record + REC13_POINT) + 1) % count;
    }
    wr(record + REC13_POINT, (u32)i);
    return arg(action, 2) + 12 * (u32)i;
}

static int action_walk_table(u32 object, u32 action)
{
    u32 point = table_point(object, action);

    if (point != 0) {
        script_call(NATIVE_WALK_TO, (s32)object, (s32)rd(point), (s32)rd(point + 4), (s32)rd(point + 8));
    }
    return 1;
}

/* silver.exe 0x004ABFB8: the same, flown to (functions 197, 198). */
static int action_fly_table(u32 object, u32 action)
{
    u32 point = table_point(object, action);

    if (point != 0) {
        script_call(NATIVE_FLY_START, (s32)object, 0, 0, 0);
        script_call(NATIVE_FLY_TO, (s32)object, 0, (s32)point, 0);
    }
    return 1;
}

/* silver.exe 0x004AEB88: the same, turned to (function 29); done when
 * it stands (0x004AED6C). */
static int action_turn_table(u32 object, u32 action)
{
    u32 point = table_point(object, action);

    if (point != 0) {
        script_call(NATIVE_FACE_POINT, (s32)object, (s32)rd(point), (s32)rd(point + 4), (s32)rd(point + 8));
    }
    return 1;
}

/* silver.exe 0x004AB354: on at another place of the list. */
static int action_goto_tick(u32 object, u32 action)
{
    if (arg(action, 2) == 0) {
        return action_next(object, action);
    }
    wr(record_of(object, BEHAVIOUR_LIST) + REC13_ACTION, arg(action, 2));
    return 1;
}

/* silver.exe 0x004AD7B0 (it shoots) and 0x004AF5E4 (it turns): at its
 * target (AI +0x9E4), waiting while it has none ("ai_script: ai_fire");
 * done when it stands again (0x004AD9A8). */
static int action_shoot(u32 object, u32 action)
{
    u32 target = rd(block_of(object) + AI_TARGET);
    int them = target != 0 ? object_index(target) : -1;

    (void)action;
    if (them < 0) {
        return 0;
    }
    combat_shoot(object_index(object), them);
    return 1;
}

static int action_face_target(u32 object, u32 action)
{
    struct object_view v;
    u32 target = rd(block_of(object) + AI_TARGET);

    (void)action;
    if (target == 0 || !object_view(object_index(target), &v)) {
        return 0;
    }
    movement_face(object_index(object), v.position);
    return 1;
}

static int action_stands_tick(u32 object, u32 action)
{
    return rd(object + OBJECT_STATE) == OBJECT_STANDING ? action_next(object, action) : 0;
}

/* silver.exe 0x004AFB80: it drops an item it holds (function 20). */
static int action_drop_item(u32 object, u32 action)
{
    script_call(NATIVE_DROP_ITEM, (s32)object, (s32)arg(action, 1), 0, 0);
    return 1;
}

/* silver.exe 0x004ADB94, 0x004ADD38, 0x004ADEDC: behaviours started,
 * stopped, their word set (engine functions 80, 71, 260). */
static int action_start_mask(u32 object, u32 action)
{
    script_call(NATIVE_START_MASK, (s32)object, (s32)arg(action, 1), 0, 0);
    return 1;
}

static int action_stop_mask(u32 object, u32 action)
{
    script_call(NATIVE_STOP_MASK, (s32)object, (s32)arg(action, 1), 0, 0);
    return 1;
}

static int action_set_level(u32 object, u32 action)
{
    script_call(NATIVE_SET_LEVEL, (s32)object, (s32)arg(action, 1), (s32)arg(action, 2), 0);
    return 1;
}

/* silver.exe 0x004ABE10 (start) and 0x004AED6C (tick): the move of the
 * argument (0x00432A20: char_queue_move toward 10000 along the
 * facing), done when the character stands again (state 13). Ours aims
 * by its angle, not part +0x7C's facing vector. */
#define MOVE_AHEAD 10000.0f
#define DEGREES_A_RADIAN_AI 57.29577951308232f
static void move_ahead(u32 object, int move)
{
    struct object_view v;
    int index = object_index(object);
    float at[3];

    if (index < 0 || !object_view(index, &v)) {
        return;
    }
    at[0] = v.position[0] + sinf(v.angle / DEGREES_A_RADIAN_AI) * MOVE_AHEAD;
    at[1] = v.position[1];
    at[2] = v.position[2] + cosf(v.angle / DEGREES_A_RADIAN_AI) * MOVE_AHEAD;
    combat_move_any(index, move, at);
}

static int action_move(u32 object, u32 action)
{
    move_ahead(object, (int)arg(action, 1));
    return 1;
}

/* silver.exe 0x00432A20: f226(character, move, how far ahead). */
static s32 native_move_ahead(s32 object, s32 move, s32 far, s32 d)
{
    (void)far;
    (void)d;
    if (object != 0) {
        move_ahead((u32)object, (int)move);
    }
    return 0;
}

static int action_move_tick(u32 object, u32 action)
{
    if (rd(object + OBJECT_STATE) == OBJECT_STANDING) {
        return action_next(object, action);
    }
    return 0;
}

/* silver.exe 0x004AE838: walks to the object a variable holds (engine
 * function 25). */
static int action_walk_to_object(u32 object, u32 action)
{
    script_call(NATIVE_WALK_TO_OBJECT, (s32)object, (s32)rd(arg(action, 1)), 0, 0);
    return 1;
}

static u32 s_leaving[LEAVING_MAX];
static int s_leaving_count;

/* silver.exe 0x004AF430: the character leaves the game; an event
 * (0x004C68FC, char.c) frees it, after the tick here. */
static int action_leave(u32 object, u32 action)
{
    (void)action;
    if (s_leaving_count < LEAVING_MAX) {
        s_leaving[s_leaving_count++] = object;
    }
    return 1;
}

static int action_wait_forever(u32 object, u32 action)
{
    (void)object;
    (void)action;
    return 0;
}

/* silver.exe 0x004AF7DC ai_pickup_item: the character goes for the
 * item on the ground and takes it (char_pick_up, as engine function
 * 202); its tick (0x004AF9C0) goes on once the item is no longer
 * lying there (0x0042FBC0). WOZROOM's lizard boss takes the Gold Key
 * Jeremiah throws. */
static int action_pick_up(u32 object, u32 action)
{
    u32 item = rd(arg(action, 1));

    if (item == 0) {
        slv_log("ai_script: No item_p in ai_pickup_item\n");
        return 1;
    }
    use_take(object_index(object), item);
    return 1;
}

static int action_pick_up_tick(u32 object, u32 action)
{
    if (use_on_ground(rd(arg(action, 1)))) {
        return 0;
    }
    return action_next(object, action);
}

/* silver.exe 0x004AE9E4, 0x004AEF28, 0x004AF0D0, 0x004AF284: engine
 * functions 81, 75, 236 and 149 (a sound). */
static int action_f81(u32 object, u32 action)
{
    script_call(NATIVE_81, (s32)object, (s32)arg(action, 1), 0, 0);
    return 1;
}

static int action_f75(u32 object, u32 action)
{
    (void)object;
    script_call(NATIVE_75, (s32)arg(action, 1), (s32)arg(action, 2), 0, 0);
    return 1;
}

static int action_f236(u32 object, u32 action)
{
    (void)object;
    script_call(NATIVE_SOUND_AT, (s32)arg(action, 1), (s32)arg(action, 2), (s32)arg(action, 3), (s32)arg(action, 4));
    return 1;
}

static int action_sound(u32 object, u32 action)
{
    script_call(NATIVE_SOUND, (s32)object, (s32)arg(action, 1), (s32)arg(action, 2), 0);
    return 1;
}

typedef int (*action_fn)(u32 object, u32 action);

/* The actions done (0x00565884); the others log once and never end. */
/* silver.exe 0x004AB81C ai_action_chat_start: it asks the character a
 * variable holds, when that one plays a list too, to chat a number of
 * turns, the list's state 5 for it and 4 for the other, who comes. */
#define CHAT_TURNS_END 9
static int action_chat(u32 object, u32 action)
{
    u32 at = arg(action, 1), other = at != 0 ? rd(at) : 0, record = record_of(object, BEHAVIOUR_LIST), theirs;

    wr(record + REC13_COUNT, (u32)clock_random_range(0, CHAT_TURNS_END));
    if (other != 0 && other != object && valid(other) && !combat_dying(object_index(other))
        && rd((theirs = record_of(other, BEHAVIOUR_LIST)) + REC_RUNNING) != 0) {
        wr(theirs + REC_STATE, LIST_CHAT_COMES);
        wr(theirs + REC13_OTHER, object);
        wr(record + REC13_OTHER, other);
        wr(record + REC_STATE, LIST_CHAT_WAITS);
        wr(record + REC13_ACTION, action + action_size(action));
    }
    return 1;
}

static const struct {
    u32 kind;
    action_fn start;
    action_fn tick;
} ACTIONS[] = {
    { ACTION_WALK, action_walk, action_walk_tick },
    { ACTION_FACE_OBJECT, action_face_object, action_next },
    { ACTION_FACE_POINT, action_face_point, action_next },
    { ACTION_ANIM, action_anim, action_anim_tick },
    { ACTION_WAIT_WORD, action_start_none, action_wait_word_tick },
    { ACTION_WAIT, action_wait, action_wait_tick },
    { ACTION_AGAIN, action_start_none, action_again_tick },
    { ACTION_END, action_start_none, action_end_tick },
    { ACTION_FLY, action_fly, action_walk_tick },
    { ACTION_WAIT_RANDOM, action_wait_random, action_wait_tick },
    { ACTION_MOVE, action_move, action_move_tick },
    { ACTION_27, action_drop, action_drop_tick },
    { ACTION_ANIM_28, action_anim_28, action_anim_28_tick },
    { ACTION_F34, action_f34, action_next },
    { ACTION_F32, action_f32, action_next },
    { ACTION_SET_WORD, action_set_word, action_next },
    { ACTION_WALK_TABLE, action_walk_table, action_walk_tick },
    { ACTION_VANISH, action_vanish, action_next },
    { ACTION_APPEAR, action_appear, action_next },
    { ACTION_START_MASK, action_start_mask, action_next },
    { ACTION_STOP_MASK, action_stop_mask, action_next },
    { ACTION_SET_LEVEL, action_set_level, action_next },
    { ACTION_WALK_TO_OBJECT, action_walk_to_object, action_walk_tick },
    { ACTION_F81, action_f81, action_next },
    { ACTION_F75, action_f75, action_next },
    { ACTION_F236, action_f236, action_next },
    { ACTION_SOUND, action_sound, action_next },
    { ACTION_PICK_UP, action_pick_up, action_pick_up_tick },
    { ACTION_LEAVE, action_leave, action_wait_forever },
    { ACTION_GOTO, action_start_none, action_goto_tick },
    { ACTION_CHAT, action_chat, action_next },
    { ACTION_FLY_TABLE, action_fly_table, action_walk_tick },
    { ACTION_TURN_TABLE, action_turn_table, action_stands_tick },
    { ACTION_SHOOT, action_shoot, action_stands_tick },
    { ACTION_FACE_TARGET, action_face_target, action_stands_tick },
    { ACTION_DROP, action_drop_item, action_next }
};
#define ACTION_DONE_COUNT ((int)(sizeof(ACTIONS) / sizeof(ACTIONS[0])))

struct action {
    action_fn start;
    action_fn tick;
};

static struct action action_of(u32 kind)
{
    struct action a;
    int i;

    a.start = action_missing;
    a.tick = action_next;
    for (i = 0; i < ACTION_DONE_COUNT; i++) {
        if (ACTIONS[i].kind == kind) {
            a.start = ACTIONS[i].start;
            a.tick = ACTIONS[i].tick;
        }
    }
    return a;
}

/* silver.exe 0x004A8DE4: behaviour 13. Not done: states 3 .. 15, the
 * talks between two characters, and the selected hero's interruption
 * (0x004A9474). */
static float distance_between(u32 a, u32 b);
static float width_of(u32 object);

/* The chat's states of 0x004A8DE4: one speaks a gesture and the other
 * answers with one, and again, who speaks next at random, until both
 * go on with their lists. */
#define CHAT_GESTURES 10                /* of the twelve names (0x00565820) */
#define CHAT_SPEAK_WAIT 101
#define CHAT_NOD_WAIT 81
#define CHAT_NEAR 3                     /* times both widths */
static void chat_gesture(u32 object)
{
    static const char *const NAMES[CHAT_GESTURES] = {
        "calmdown", "head_sad", "gstqustn", "bravado", "fistshak", "angry", "talk15", "talk15b", "talk15c", "talk15d"
    };
    int handle = charanim_load(NAMES[clock_random_range(0, CHAT_GESTURES)]);

    if (handle != 0) {
        charanim_play(object_index(object), handle, 0);
    }
}

static void list_chat(u32 object, u32 record, u32 state)
{
    u32 other = rd(record + REC13_OTHER), theirs = 0;
    int self = object_index(object), them = other != 0 ? object_index(other) : -1;
    struct object_view v, t;

    if (them < 0 || !valid(other) || combat_dying(them) || !object_view(them, &t) || !object_view(self, &v)) {
        wr(record + REC13_OTHER, 0);
        wr(record + REC_STATE, LIST_START);
        return;
    }
    theirs = record_of(other, BEHAVIOUR_LIST);
    switch (state) {
    case LIST_CHAT_COMES:
        if (distance_between(object, other) >= CHAT_NEAR * (width_of(object) + width_of(other))) {
            float away = distance_between(object, other), near = CHAT_NEAR * (width_of(object) + width_of(other)) / 2;

            t.position[0] += (v.position[0] - t.position[0]) / away * near;     /* ours: beside, not on */
            t.position[2] += (v.position[2] - t.position[2]) / away * near;
            movement_walk_to(self, t.position);
        }
        wr(record + REC_STATE, LIST_CHAT_GOING);
        break;
    case LIST_CHAT_GOING:
        if (!movement_walking(self)) {
            wr(record + REC_STATE, LIST_CHAT_READY);
        }
        break;
    case LIST_CHAT_READY:
        if (rd(theirs + REC_STATE) == LIST_CHAT_SPEAKS || rd(theirs + REC_STATE) == LIST_CHAT_SPEAKS_SOON) {
            wr(record + REC_STATE, LIST_CHAT_HEARS);
        }
        break;
    case LIST_CHAT_WAITS:
        if (rd(theirs + REC_STATE) == LIST_CHAT_READY) {
            movement_face(self, t.position);
            movement_face(them, v.position);
            wr(record + REC_STATE, LIST_CHAT_FACES);
        }
        break;
    case LIST_CHAT_FACES:
        wr(record + REC_STATE, LIST_CHAT_SPEAKS);
        break;
    case LIST_CHAT_SPEAKS:
        wr(record + REC13_WAIT, (u32)clock_random_range(1, CHAT_SPEAK_WAIT));
        wr(record + REC_STATE, LIST_CHAT_SPEAKS_SOON);
        break;
    case LIST_CHAT_SPEAKS_SOON:
    case LIST_CHAT_NODS_SOON:
        wr(record + REC13_WAIT, rd(record + REC13_WAIT) - 1);
        if ((s32)rd(record + REC13_WAIT) <= 0) {
            chat_gesture(object);
            wr(record + REC_STATE, state + 1);
        }
        break;
    case LIST_CHAT_HEARS:
        if (rd(theirs + REC_STATE) == LIST_CHAT_SPEAKING) {
            wr(record + REC13_WAIT, (u32)clock_random_range(1, CHAT_NOD_WAIT));
            wr(record + REC_STATE, LIST_CHAT_NODS_SOON);
        }
        break;
    case LIST_CHAT_SPEAKING:
    case LIST_CHAT_NODS:
        if (charanim_ended(self)) {
            wr(record + REC_STATE, state == LIST_CHAT_NODS ? LIST_CHAT_NODDED : LIST_CHAT_SPOKE);
        }
        break;
    case LIST_CHAT_SPOKE:
        wr(record + REC13_COUNT, rd(record + REC13_COUNT) - 1);
        if ((s32)rd(record + REC13_COUNT) > 0) {        /* 0x004A93AB: as it is there */
            wr(record + REC_STATE, LIST_START);
            wr(theirs + REC_STATE, LIST_START);
        } else if (rd(theirs + REC_STATE) != LIST_CHAT_NODDED) {
            break;
        } else if (clock_random_range(0, 101) <= 50) {
            wr(record + REC_STATE, LIST_CHAT_HEARS);
            wr(theirs + REC_STATE, LIST_CHAT_SPEAKS);
        } else {
            wr(record + REC_STATE, LIST_CHAT_SPEAKS);
            wr(theirs + REC_STATE, LIST_CHAT_HEARS);
        }
        break;
    default:
        break;
    }
}

static void behaviour_list(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);
    u32 state = rd(record + REC_STATE);
    u32 action;
    struct action a;

    switch (state) {
    case LIST_TAKE:
        if (rd(record + REC13_LIST) != 0) {
            wr(record + REC13_POINT, 0xFFFFFFFFu);
            wr(record + REC13_ANIM, 0);
            wr(record + REC13_ACTION, rd(record + REC13_LIST));
            wr(record + REC_STATE, LIST_START);
        }
        take_pending(record);
        break;
    case LIST_START:
        action = rd(record + REC13_ACTION);
        if (action == 0) {
            slv_log("Ensure Failed. (instruction_p != NULL)\n");
            break;
        }
        a = action_of(rd(action));
        if (a.start(object, action) && rd(record + REC_STATE) == LIST_START) {
            wr(record + REC_STATE, LIST_TICK);
        }
        break;
    case LIST_TICK:
        action = rd(record + REC13_ACTION);
        if (action == 0) {
            slv_log("Ensure Failed. (instruction_p != NULL)\n");
            break;
        }
        a = action_of(rd(action));
        if (a.tick(object, action)) {
            wr(record + REC_STATE, LIST_START);
        }
        break;
    case LIST_CHAT_READY: case LIST_CHAT_COMES: case LIST_CHAT_WAITS: case LIST_CHAT_GOING: case LIST_CHAT_SPEAKS:
    case LIST_CHAT_HEARS: case LIST_CHAT_FACES: case LIST_CHAT_SPEAKS_SOON: case LIST_CHAT_SPEAKING:
    case LIST_CHAT_NODS_SOON: case LIST_CHAT_NODS: case LIST_CHAT_NODDED: case LIST_CHAT_SPOKE:
        list_chat(object, record, state);
        break;
    case LIST_TALK_ASKED:
        /* Ours: also on CONTROL_DIALOG, as ours goes to the talk with no
         * CONTROL_2 step between. */
        if (control_mode() == CONTROL_2 || control_mode() == CONTROL_DIALOG) {
            wr(record + REC_STATE, LIST_TALK_COMING);
        } else if (!use_coming_to_talk(object_index(object))) {
            wr(record + REC_STATE, LIST_START);
        }
        break;
    case LIST_TALKING:
        if (control_mode() != CONTROL_DIALOG) {
            wr(record + REC_STATE, LIST_START);
        }
        break;
    case LIST_18:
        wr(record + REC_STATE, LIST_START);
        break;
    case LIST_TALK_COMING:
        if (control_mode() == CONTROL_DIALOG) {
            wr(record + REC_STATE, LIST_TALKING);
        }
        break;
    default:
        break;
    }
    /* silver.exe 0x004A9474: the player clicked it (0x0068D650) while it
     * runs a list; the click is spent either way. */
    if ((u32)script_variable(SCRIPT_VAR_TALKED_TO) == object && rd(record + REC_STATE) != LIST_TAKE) {
        int hero = object_first_selected();

        if (hero >= 0 && dialog_can_talk(object, object_address(hero))) {
            wr(record + REC_STATE, LIST_TALK_ASKED);
            wr(record + REC13_WAIT, TALK_ASKED_WAIT);
        }
        script_set_variable(SCRIPT_VAR_TALKED_TO, 0);
    }
}

/* ---- behaviour 10: between waypoints (waypoint.c) ---- */

/* silver.exe 0x0049B290: picks the next waypoint into REC10_POINT; 0
 * when there is none. Modes 3, 4: a place in the character's list,
 * which 0x0050891C then takes as a room waypoint's index (so does the
 * original, unless the character flies). */
static int waypoint_pick(u32 object, u32 mode)
{
    u32 block = block_of(object);
    u32 record = record_of(object, BEHAVIOUR_WAYPOINTS);
    s32 was = (s32)rd(record + REC10_POINT);
    s32 count = (s32)rd(block + AI_WAYPOINTS);
    s32 i;

    switch (mode) {
    case PICK_FIRST:
        wr(record + REC10_POINT, 1);
        return 1;
    case PICK_IN_TURN:
        if (count == 0) {
            slv_log("ai: %s: no waypoints\n", name_of(object));
            return 0;
        }
        wr(record + REC10_POINT, (u32)((was + 1) % count));
        return 1;
    case PICK_RANDOM:
        do {
            i = clock_random_range(0, count + 1);
        } while (i == was && count > 0);
        wr(record + REC10_POINT, (u32)i);
        return 1;
    case PICK_NEAREST:
    case PICK_NEAR_TARGET:
        if (s_pick_missing++ == 0) {
            slv_log("ai: %s: waypoint mode %u not done yet\n", name_of(object), (unsigned)mode);
        }
        return 0;
    default:
        return 1;
    }
}

/* silver.exe 0x0050891C: walks to a room waypoint. */
static void waypoint_walk(u32 object, s32 index)
{
    wr(block_of(object) + AI_WAYPOINT_GOING, (u32)index);
    if (index < 0 || index >= s_waypoints) {
        slv_log("ai: %s: no waypoint %d\n", name_of(object), (int)index);
        return;
    }
    script_call(NATIVE_WALK_TO, (s32)object, s_waypoint[index][0], s_waypoint[index][1],
                s_waypoint[index][2]);
}

/* silver.exe 0x0049B5B1: a flier flies to its list's waypoint (engine
 * function 198, rounded to whole units). */
static void waypoint_fly(u32 object, s32 place)
{
    u32 block = block_of(object);
    s32 index;
    float at[3];

    if (place < 0 || place >= AI_WAYPOINTS_MAX) {
        slv_log("ai: %s: no waypoint %d\n", name_of(object), (int)place);
        return;
    }
    index = (s32)rd(block + AI_WAYPOINT_LIST + 4 * (u32)place);
    if (index < 0 || index >= s_waypoints) {
        slv_log("ai: %s: no waypoint %d\n", name_of(object), (int)index);
        return;
    }
    at[0] = (float)s_waypoint[index][0];
    at[1] = (float)s_waypoint[index][1];
    at[2] = (float)s_waypoint[index][2];
    movement_fly_to(object_index(object), at);
}

/* silver.exe 0x0049B3F0: behaviour 10. */
static void behaviour_waypoints(u32 object)
{
    u32 block = block_of(object);
    u32 record = record_of(object, BEHAVIOUR_WAYPOINTS);
    int standing = rd(object + OBJECT_STATE) == OBJECT_STANDING;

    switch (rd(record + REC_STATE)) {
    case WAYPOINT_START:
        wr(record + REC10_POINT, 0xFFFFFFFFu);
        take_pending(record);
        wr(record + REC_STATE, WAYPOINT_PICK);
        break;
    case WAYPOINT_PICK:
        if (!standing || !waypoint_pick(object, rd(record + REC10_MODE))) {
            break;
        }
        if (rd(object + OBJECT_FLAGS) & FLAGS_FLIES) {
            waypoint_fly(object, (s32)rd(record + REC10_POINT));
        } else {
            waypoint_walk(object, (s32)rd(record + REC10_POINT));
        }
        wr(record + REC_STATE, WAYPOINT_GOING);
        wr(block + AI_BREAK, 1);
        break;
    case WAYPOINT_GOING:
        /* 0x0047B400: as engine function 37 */
        if (script_call(NATIVE_ARRIVED, (s32)object, 0, 0, 0)) {
            wr(record + REC_STATE, WAYPOINT_PICK);
            wr(block + AI_BREAK, 1);
        }
        break;
    case WAYPOINT_WAIT_GO_ON:
        if (rd(record + REC10_GO_ON) != 0) {
            wr(record + REC_STATE, WAYPOINT_PICK);
            wr(block + AI_BREAK, 1);
        }
        break;
    case WAYPOINT_WAIT_STANDING:
        if (standing) {
            wr(record + REC_STATE, WAYPOINT_PICK);
            wr(block + AI_BREAK, 1);
        }
        break;
    default:
        break;
    }
}

/* silver.exe 0x005087B0: f63(), the room has no waypoints. */
static s32 native_waypoints_clear(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    s_waypoints = 0;
    return 0;
}

/* silver.exe 0x005087D4: f8(x, y, z) adds a waypoint to the room. The
 * original also keeps its zone (0x004DDC38); ours finds it on the walk. */
static s32 native_waypoint_add(s32 x, s32 y, s32 z, s32 d)
{
    (void)d;
    if (s_waypoints >= WAYPOINTS_MAX) {
        slv_log("f8: more than %d waypoints\n", WAYPOINTS_MAX);
        return 0;
    }
    s_waypoint[s_waypoints][0] = x;
    s_waypoint[s_waypoints][1] = y;
    s_waypoint[s_waypoints][2] = z;
    s_waypoints++;
    return 0;
}

/* silver.exe 0x00508A60 char_use_waypoint: f16(object, index) gives a
 * character one of the room's waypoints, up to AI_WAYPOINTS_MAX. */
static s32 native_waypoint_use(s32 object, s32 index, s32 c, s32 d)
{
    u32 block;
    u32 count;

    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    block = block_of((u32)object);
    count = rd(block + AI_WAYPOINTS);
    if (count >= AI_WAYPOINTS_MAX) {
        return 0;
    }
    if (index > s_waypoints) {          /* the original lets index == count through */
        slv_log("char_use_waypoint: waypoint index (%d) is greater than number of waypoints in room\n",
                (int)index);
        return 0;
    }
    wr(block + AI_WAYPOINT_LIST + 4 * count, (u32)index);
    wr(block + AI_WAYPOINTS, count + 1);
    return 0;
}

/* ---- the behaviours ---- */

/* silver.exe 0x0048D8D4: a stopped behaviour's record back to state 0,
 * its parameters and next ones cleared. */
static void record_clear(u32 record)
{
    wr(record + REC_STATE, 0);
    memset(script_memory(record + REC_PARAMS, AI_PARAMS * 4), 0, AI_PARAMS * 4);
    memset(script_memory(record + REC_PENDING, AI_PARAMS * 4), 0, AI_PARAMS * 4);
}

/* ---- behaviour 0: sensing (ai_sense.c) ---- */

static float stat_of(u32 object, u32 at)
{
    return (float)(s32)rd(rd(object + OBJECT_STATS) + at);
}

/* silver.exe 0x00499920: whether `object` senses `other`, `d` away: it
 * hears all round within STATS_HEARING; it sees within STATS_SIGHT, in
 * its field of view (0x00499690: from its head's matrix, within
 * STATS_VIEW degrees), when the room does not hide the other (a ray,
 * 0x004C082C, not done: ours sees through walls). */
static int senses(u32 object, const struct object_view *v, const struct object_view *t, float d)
{
    float dx, dz, n, c;

    if (stat_of(object, STATS_HEARING) > d) {
        return 1;
    }
    if (stat_of(object, STATS_SIGHT) <= d) {
        return 0;
    }
    dx = t->position[0] - v->position[0];
    dz = t->position[2] - v->position[2];
    n = sqrtf(dx * dx + dz * dz);
    c = n > 0 ? (dx * sinf(v->angle * DEGREES_RADIAN) + dz * cosf(v->angle * DEGREES_RADIAN)) / n : 1;
    c = c < -1 ? -1 : c > 1 ? 1 : c;
    return stat_of(object, STATS_VIEW) > acosf(c) / DEGREES_RADIAN;
}

/* silver.exe 0x00499F34: adds the characters of a kind it senses. */
static void sense_kind(u32 object, int self, const struct object_view *v, u32 kind, u32 also)
{
    int i, j;

    for (i = 0; i < OBJECT_VIEW_MAX && s_sense[self].count < SENSE_MAX; i++) {
        struct object_view t;
        u32 other = object_address(i), flags;
        float dx, dy, dz, d;

        if (other == 0 || i == self || combat_dying(i) || !object_view(i, &t)) {
            continue;
        }
        flags = rd(other + OBJECT_FLAGS);
        if (!(flags & kind) || (also != 0 && !(flags & also)) || rd(other + OBJECT_STATE) == STATE_6
            || (rd(other + OBJECT_FLAGS_18) & FLAGS_18_NOT_SENSED)) {
            continue;
        }
        dx = t.position[0] - v->position[0];
        dy = t.position[1] - v->position[1];
        dz = t.position[2] - v->position[2];
        d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (!senses(object, v, &t, d)) {
            continue;
        }
        for (j = s_sense[self].count; j > 0 && s_sense[self].distance[j - 1] > d; j--) {
            s_sense[self].seen[j] = s_sense[self].seen[j - 1];
            s_sense[self].distance[j] = s_sense[self].distance[j - 1];
        }
        s_sense[self].seen[j] = other;
        s_sense[self].distance[j] = d;
        s_sense[self].count++;
    }
}

/* silver.exe 0x00499DF0: the list again. An enemy senses the heroes and
 * the NPCs that fight with them; the others sense the enemies. (Those of
 * behaviour 1's list, while 1 runs and 9 does not, join it: not done.) */
static void sense_all(u32 object, int self)
{
    struct object_view v;

    s_sense[self].object = object;
    s_sense[self].count = 0;
    if (!object_view(self, &v)) {
        return;
    }
    if (rd(object + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) {
        sense_kind(object, self, &v, OBJECT_FLAG_HERO, 0);
        sense_kind(object, self, &v, OBJECT_FLAG_NPC, FLAGS_FIGHTS_HEROES);
    } else {
        sense_kind(object, self, &v, OBJECT_FLAG_ENEMY, 0);
    }
}

/* silver.exe 0x0049A048, 0x0049A168: the sensed foe of the lowest or the
 * highest STATS_POWER. */
static u32 sensed_by_power(int self, int highest)
{
    u32 found = 0;
    float best = highest ? 0 : 1e30f;
    int i;

    for (i = 0; i < s_sense[self].count; i++) {
        float p = stat_of(s_sense[self].seen[i], STATS_POWER);

        if (highest ? p > best : p < best) {
            best = p;
            found = s_sense[self].seen[i];
        }
    }
    return found;
}

/* silver.exe 0x0049A1E4: behaviour 0. Every SENSE_PERIOD ticks it looks
 * again, drops a target that died, notes the nearest, weakest and
 * strongest, and takes a target when it has none. The original picks
 * by behaviour 2's routine (engine function 83) and level: level 0
 * the nearest always, 1 the strongest, 3 the weakest, others the
 * nearest; ours, without behaviour 2, takes the nearest when it has
 * none. */
static void behaviour_sense(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_SENSE), block = block_of(object), target;
    int self = object_index(object);

    switch (rd(record + REC_STATE)) {
    case 0:
        wr(record + REC0_PERIOD, SENSE_PERIOD);
        wr(record + REC0_WAIT, (u32)clock_random_range(1, SENSE_PERIOD + 1));
        take_pending(record);
        wr(record + REC_STATE, 1);
        return;
    case 1:
        break;
    default:
        if (self >= 0) {
            s_sense[self].count = 0;
        }
        return;
    }
    if (rd(record + REC0_VIEW) != 0) {
        wr(rd(object + OBJECT_STATS) + STATS_VIEW, rd(record + REC0_VIEW));
    }
    wr(record + REC0_WAIT, rd(record + REC0_WAIT) - 1);
    if (rd(record + REC0_WAIT) != 0 || self < 0) {
        return;
    }
    wr(record + REC0_WAIT, rd(record + REC0_PERIOD));
    sense_all(object, self);
    target = rd(block + AI_TARGET);
    if (target != 0 && (object_index(target) < 0 || rd(target + OBJECT_STATE) == STATE_6
                        || (rd(target + OBJECT_FLAGS_18) & FLAGS_18_NOT_SENSED))) {
        wr(block + AI_TARGET, 0);
    }
    if (s_sense[self].count == 0) {
        wr(block + AI_NEAREST, 0);
        wr(block + AI_WEAKEST, 0);
        wr(block + AI_STRONGEST, 0);
        return;
    }
    wr(block + AI_NEAREST, s_sense[self].seen[0]);
    wr(block + AI_WEAKEST, sensed_by_power(self, 0));
    wr(block + AI_STRONGEST, sensed_by_power(self, 1));
    if (rd(block + AI_TARGET) == 0) {
        wr(block + AI_TARGET, s_sense[self].seen[0]);
    }
}

static void start(u32 object, int fn);
static void run_behaviour(u32 object, int fn);
static s32 native_set_param(s32 object, s32 fn, s32 slot, s32 value);
static s32 native_set_level(s32 object, s32 fn, s32 value, s32 d);

/* ---- behaviour 7: combat ---- */

/* silver.exe 0x00497C90: levels 1 and 2 (2 is every new character's):
 * no more than parameter 7's low half (1) fight one target at once
 * (0x0049950C); the others keep a ring about it, 7 to 13 of its widths
 * out (12 to 20 with a blade or a wand), and step in when there is a
 * place, or in the place of one farther off when it is within 6 of their
 * own (0x0049941C). Ours: for the enemies only, those who shoot left out,
 * and the way round the ring at random. Not done: the taunts on the way
 * (general animations 25, 26, 29, 30, 129, 130), the blow at the back,
 * the special moves of parameters 5 to 18 (state 29). */
#define REC7_AT_ONCE (REC_PARAMS + 0x1C)
#define AT_ONCE_MASK 0xFFFFu
#define RING_NEAR 7
#define RING_FAR 13
#define RING_NEAR_BLADE 12
#define RING_FAR_BLADE 20
#define RING_OWN 6
#define RING_TURN 60.0f                 /* ours: degrees, at most, round the ring */
#define RING_LOOK 60                    /* ours: ticks between two looks at it */

static float width_of(u32 object)
{
    return (float)(s32)rd(rd(object + OBJECT_STATS) + STATS_WIDTH_AI);
}

/* How many of its side fight `target` hand to hand, but itself; the one
 * farthest from the target into `farthest`. */
static int fighters_on(int self, int target, int *farthest)
{
    struct object_view v, t;
    float most = -1.0f;
    int i, count = 0;

    *farthest = -1;
    if (!object_view(target, &t)) {
        return 0;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        float dx, dz;

        if (i == self || object_address(i) == 0 || combat_target(i) != target || combat_dying(i) || combat_shoots(i)
            || !(rd(object_address(i) + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) || !object_view(i, &v)) {
            continue;
        }
        count++;
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if (dx * dx + dz * dz > most) {
            most = dx * dx + dz * dz;
            *farthest = i;
        }
    }
    return count;
}

/* Whether it waits its turn, on the ring; 0 when it may fight. */
static int waits_its_turn(u32 object, u32 record, u32 target)
{
    int self = object_index(object), them = object_index(target), far_one, near_ring, far_ring;
    s32 at_once = (s32)(rd(record + REC7_AT_ONCE) & AT_ONCE_MASK);
    u32 level = rd(record + REC_LEVEL);
    struct object_view v, t, f;
    float dx, dz, d, w, angle, at[3];

    if ((level != 1 && level != 2) || !(rd(object + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY) || combat_shoots(self)
        || fighters_on(self, them, &far_one) < (at_once > 0 ? at_once : 1)
        || !object_view(self, &v) || !object_view(them, &t)) {
        return 0;
    }
    dx = v.position[0] - t.position[0];
    dz = v.position[2] - t.position[2];
    d = sqrtf(dx * dx + dz * dz);
    if (d < RING_OWN * width_of(object) && object_view(far_one, &f)
        && (f.position[0] - t.position[0]) * (f.position[0] - t.position[0])
            + (f.position[2] - t.position[2]) * (f.position[2] - t.position[2]) > d * d) {
        combat_stop(far_one);
        return 0;
    }
    if (combat_busy(self) || movement_walking(self) || (g_tick_count + (u32)self * 7u) % RING_LOOK != 0) {
        return 1;
    }
    w = width_of(target);
    near_ring = combat_holds_blade(self) ? RING_NEAR_BLADE : RING_NEAR;
    far_ring = combat_holds_blade(self) ? RING_FAR_BLADE : RING_FAR;
    if (d >= (float)near_ring * w && d <= (float)far_ring * w) {
        movement_face(self, t.position);
        return 1;
    }
    angle = atan2f(dx, dz) + (float)clock_random_range(-100, 101) / 100.0f * RING_TURN / DEGREES_A_RADIAN_AI;
    d = ((float)near_ring + (float)clock_random_range(0, 100) / 100.0f * (float)(far_ring - near_ring) / 2) * w;
    at[0] = t.position[0] + sinf(angle) * d;
    at[1] = t.position[1];
    at[2] = t.position[2] + cosf(angle) * d;
    movement_walk_to(self, at);
    return 1;
}

/* Levels 3 (0x00497344) and 4 (0x004963A8), who attack from behind.
 * Level 3 goes round its target, 450 to 650 out (0x00496B68), while it
 * looks its way (0x0048F1E8) or is farther than 800, and goes in once it
 * does not, with a taunt on the way at times; level 4 stands, runs 700
 * away when it is looked at from nearer than 500, and else goes in, 30
 * in 101 a tick. Both leave the fight when it turns to them. Ours: the
 * way round is a point farther round the ring, one at a time, and one
 * hit in the last while, or kept waiting too long, goes in all the
 * same. */
#define LEVEL_FLANKS 3
#define LEVEL_COWARD 4
#define LOOKS_COS 0.35202f              /* 0x0057F074 */
#define FLANK_FAR 800.0f
#define FLANK_NEAR 450
#define FLANK_OUT 650
#define FLANK_LEAVES 650.0f
#define FLANK_STEP 50.0f                /* ours: degrees round, a walk */
#define FLANK_TAUNT_REACH 200.0f
#define FLANK_WAIT_MOST 600             /* ours: ticks */
#define TAUNT_1 30
#define TAUNT_2 37
#define COWARD_REACH 500.0f
#define COWARD_AWAY 700.0f
#define COWARD_CHANCE 30
static struct { u32 object, since; int taunted; } s_flank[AI_OBJECTS_MAX];

/* silver.exe 0x0048F1E8: whether the target looks its way. */
static int looked_at(u32 object, u32 target)
{
    struct object_view v, t;
    float dx, dz, d;

    if (!object_view(object_index(object), &v) || !object_view(object_index(target), &t)) {
        return 0;
    }
    dx = v.position[0] - t.position[0];
    dz = v.position[2] - t.position[2];
    d = SLV_MAX(sqrtf(dx * dx + dz * dz), 1.0f);
    return (dx * sinf(t.angle / DEGREES_A_RADIAN_AI) + dz * cosf(t.angle / DEGREES_A_RADIAN_AI)) / d > LOOKS_COS;
}

static int go_away(int self, float far);

static int waits_for_its_back(u32 object, u32 record, u32 target)
{
    int self = object_index(object), looked;
    u32 level = rd(record + REC_LEVEL);
    struct object_view v, t;
    float away, angle, behind, turn, d, at[3];

    if (level < LEVEL_FLANKS || level > LEVEL_COWARD || !(rd(object + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)
        || combat_shoots(self) || !object_view(self, &v) || !object_view(object_index(target), &t)) {
        return 0;
    }
    if (s_flank[self].object != object) {
        s_flank[self].object = object;
        s_flank[self].since = g_tick_count;
        s_flank[self].taunted = 0;
    }
    away = distance_between(object, target);
    looked = looked_at(object, target);
    if (g_tick_count - s_flank[self].since > FLANK_WAIT_MOST) {
        s_flank[self].object = 0;
        return 0;
    }
    if (combat_busy(self) || movement_walking(self)) {
        return 1;
    }
    if (level == LEVEL_COWARD) {
        if (away >= COWARD_REACH) {
            return 1;
        }
        if (looked) {
            go_away(self, COWARD_AWAY);
            return 1;
        }
        return clock_random_range(0, 101) >= COWARD_CHANCE;
    }
    if (!looked && away <= FLANK_FAR) {
        if (away > FLANK_TAUNT_REACH && !s_flank[self].taunted) {
            s_flank[self].taunted = 1;
            movement_face(self, t.position);
            combat_play_general(self, clock_random_range(0, 3) == 0 ? TAUNT_1 : TAUNT_2, OBJECT_STANDING);
            return 1;
        }
        return 0;
    }
    angle = atan2f(v.position[0] - t.position[0], v.position[2] - t.position[2]) * DEGREES_A_RADIAN_AI;
    behind = t.angle + FULL_TURN_DEGREES / 2 - angle;
    behind -= FULL_TURN_DEGREES * floorf(behind / FULL_TURN_DEGREES + 0.5f);
    turn = SLV_MAX(-FLANK_STEP, SLV_MIN(FLANK_STEP, behind));
    angle = (angle + turn) / DEGREES_A_RADIAN_AI;
    d = (float)clock_random_range(FLANK_NEAR, FLANK_OUT);
    at[0] = t.position[0] + sinf(angle) * d;
    at[1] = t.position[1];
    at[2] = t.position[2] + cosf(angle) * d;
    movement_set_run(self, 1);
    movement_walk_to(self, at);
    return 1;
}

/* It leaves the fight, its target having turned to it. */
static int gives_it_up(u32 object, u32 record, u32 target)
{
    int self = object_index(object);
    u32 level = rd(record + REC_LEVEL);

    if (level < LEVEL_FLANKS || level > LEVEL_COWARD || !(rd(object + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)
        || combat_shoots(self) || combat_busy(self) || s_flank[self].object != object
        || (!looked_at(object, target) && (level == LEVEL_COWARD || distance_between(object, target) <= FLANK_LEAVES))) {
        return 0;
    }
    combat_stop(self);
    s_flank[self].since = g_tick_count;
    s_flank[self].taunted = 1;
    return 1;
}

/* silver.exe 0x00495D40: behaviour 7, with level 0's tactics
 * (0x00495F70), and 1 to 4's waiting (above). A foe it attacks becomes its target; with a target it hears
 * all round. With no target it leaves the fight; a new one while it
 * fights, it turns to; with one, it engages it ("%s engaged combat
 * with %s") and waits while the fight lasts. While it has a target no
 * later behaviour runs this tick. */
static void behaviour_combat(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_COMBAT), block = block_of(object);
    u32 part = rd(object + OBJECT_PART_70), stats = rd(object + OBJECT_STATS), state = rd(record + REC_STATE);
    u32 target, attacked = part != 0 ? rd(part + PART_70_TARGET) : 0;
    int self = object_index(object);

    if (combat_dying(self)) {
        return;
    }
    if (attacked != 0 && (rd(attacked + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER) && attacked != rd(block + AI_TARGET)) {
        wr(block + AI_TARGET, attacked);
    }
    target = rd(block + AI_TARGET);
    if (target != 0 && (s32)rd(stats + STATS_HEARING) > 0) {
        wr(stats + STATS_HEARING, HEARS_ALL);
    }
    if (rd(record + REC7_ENGAGED) == 0) {
        wr(record + REC7_ENGAGED, target);
    }
    if (state != 0 && state != STATE_STOPPING) {
        if (target == 0) {
            if (rd(record + REC7_ENGAGED) != 0) {
                combat_stop(self);
            }
            wr(block + AI_BREAK, 0);
            wr(record + REC_STATE, state = COMBAT_ENGAGE);
        } else if (rd(record + REC7_ENGAGED) != target) {
            if (state != COMBAT_FIGHTING) {
                wr(record + REC7_ENGAGED, target);
                wr(record + REC_STATE, state = COMBAT_ENGAGE);
                combat_stop(self);
            } else {
                combat_fight(self, object_index(target));
                wr(record + REC7_ENGAGED, target);
                wr(block + AI_BREAK, 1);
            }
        } else {
            wr(block + AI_BREAK, 1);
        }
    }
    switch (state) {
    case 0:
        take_pending(record);
        wr(record + REC_STATE, COMBAT_ENGAGE);
        break;
    case COMBAT_ENGAGE:
        if (target != 0 && object_index(target) >= 0 && !waits_its_turn(object, record, target)
            && !waits_for_its_back(object, record, target)) {
            slv_log("%s engaged combat with %s\n", name_of(object), name_of(target));
            combat_fight(self, object_index(target));
            wr(record + REC_STATE, COMBAT_FIGHTING);
        }
        break;
    case COMBAT_FIGHTING:
        if (!combat_fighting(self) || (target != 0 && gives_it_up(object, record, target))) {
            wr(record + REC_STATE, COMBAT_ENGAGE);
        }
        break;
    case STATE_STOPPING:
        combat_stop(self);
        record_clear(record);
        break;
    default:
        break;
    }
}

/* ---- behaviour 2: the variants ---- */

/* Behaviour 2 runs the routine engine function 83 gave it (record 2's
 * +0x00, AI +0x38 its number): the 20 variants at 0x00564144, 0xB0
 * apart: 0 0x004A7A40, 1 0x0049C6B0, 2 0x004A0650, 3 0x004A6420,
 * 4 0x004A7020, 5 0x00495310, 6 0x00493F70, 7 0x00495240,
 * 8 0x00409F3C, 9 0x0040DC80, ... */
#define VARIANTS 20                     /* 0x0048D204: 0 .. 19 */
#define VARIANT_COMPANION 4
#define VARIANT_HOUND 5                 /* 0x00495310, the hounds' (AFTSROAD's "hound2 attacks") */
#define VARIANT_ANGUS 6                 /* 0x00493F70, Angus's in ICECAVE4 */
#define VARIANT_DRAGADE 16              /* 0x004A44BC, the dragade's in the Spires' Window */
#define VARIANT_HERO 17                 /* 0x0040E4F0 (ai_hero.c), every hero's (0x004C4D55) */

/* Variant 4's fields (0x004A7020). */
#define AI_COMPANION_WAIT 0x08          /* ticks standing before it looks again */
#define AI_LEADER 0x10                  /* the leader, character 1 (0x10000) */
#define AI_48 0x48                      /* 1 when it starts, not read yet */
#define AI_4C 0x4C                      /* 0 when it starts, not read yet */
#define AI_60 0x60                      /* 360 when it starts, not read yet */
#define LEADER_ID 0x10000               /* 0x004A722A: f22's character 1 */
#define STATS_LEVEL 0x04                /* part +0x6C's level (engine function 266) */
#define LEVEL_GUARDING 8                /* 0x004A72C2: its leader is down */
#define LEVEL_ALONGSIDE 4               /* 0x004A7397 */
#define LOOK_AFTER 80                   /* 0x004A76A6: ticks standing */
#define FOLLOW_STANDING 800.0f          /* 0x44480000: its leader stands further */
#define FOLLOW_RUNNING 1500.0f          /* 0x44BB8000: its leader runs further */
#define FOLLOW_WALKING 800.0f           /* 0x44480000: its leader walks further */
#define FOLLOW_NEAR 500.0f              /* 0x43FA0000: it stops this near */
#define COMPANION_REPATH 20             /* ours: ticks between new ways to the leader */
#define STATE_WALKING 1                 /* +0x14 of a character walking */
#define STATE_RUNNING 2                 /* and running */

/* Variant 4's states (record 2's +0x08). */
enum { COMPANION_START, COMPANION_WATCH, COMPANION_FIGHT, COMPANION_FOLLOW };

static float distance_between(u32 a, u32 b)
{
    struct object_view va, vb;
    float dx, dz;

    if (!object_view(object_index(a), &va) || !object_view(object_index(b), &vb)) {
        return 0.0f;
    }
    dx = va.position[0] - vb.position[0];
    dz = va.position[2] - vb.position[2];
    return sqrtf(dx * dx + dz * dz);
}

static int enemy_count(void)
{
    return object_enemy_count();
}

/* The enemy nearest the leader but `not`, or 0. The original goes
 * through the companion's sensed list (AI +0x54) by the movement
 * part's distances (+0x12C, 0x1C each); ours through the scene's
 * enemies by their places. */
static u32 nearest_enemy(u32 leader, u32 not)
{
    float best = 0.0f, d;
    u32 found = 0, other;
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) != 'F' || combat_dying(i) || (other = object_address(i)) == not) {
            continue;
        }
        d = distance_between(leader, other);
        if (found == 0 || d < best) {
            best = d;
            found = other;
        }
    }
    return found;
}

static void companion_fight(u32 object, u32 record, u32 foe)
{
    if (foe != 0) {
        script_call(NATIVE_FIGHT, (s32)object, (s32)foe, 0, 0);
        wr(record + REC_STATE, COMPANION_FIGHT);
    }
}

static void companion_level(u32 object, s32 level)
{
    u32 stats = rd(object + OBJECT_STATS);

    if (stats != 0 && (s32)rd(stats + STATS_LEVEL) != level) {
        script_call(NATIVE_SET_STATS_LEVEL, (s32)object, level, 0, 0);
    }
}

/* Walks to the leader when further than `reach`. */
static void companion_follow(u32 object, u32 leader, float reach)
{
    struct object_view v;

    if (distance_between(object, leader) > reach && object_view(object_index(leader), &v)) {
        movement_walk_to(object_index(object), v.position);
    }
}

/* silver.exe 0x004A7020: variant 4, the companion. It follows character
 * 1 (the leader) and fights beside him: the foe that hit him, the one
 * that hit it, the one nearest him when he fights. Not done: its use of
 * 0x0048F36C (movement +0x344, flags +0x1C bit 0x01000000), object
 * flags +0x20 bit 0x00400000 at the start, the hits counters it keeps
 * at 0x0068D3E0 and 0x0068D3E4 (ours: each time someone hit it, and
 * him), running (movement +0xA0) and the leader's way (movement
 * +0x104, 3 and 14: ours walks it to where he stands, again every
 * 20 ticks), 0x00514FC0 in a cutscene, and the stand event
 * 0x004C73A0 after 200 ticks. */
static void variant_companion(u32 object, int hero)
{
    u32 block = block_of(object), record = record_of(object, BEHAVIOUR_FIGHT);
    u32 part = rd(object + OBJECT_PART_70), leader = rd(block + AI_LEADER), lpart, hitter;
    u32 state = rd(object + OBJECT_STATE), lstate;
    int self = object_index(object), mode = control_mode();
    s32 wait;

    if (combat_dying(self) || part == 0) {
        return;
    }
    if (hero) {
        int first = object_first_selected();
        u32 now = first >= 0 ? object_address(first) : 0;

        if (now == object || now == 0 || state == OBJECT_STATE_DOWN) {
            return;                     /* the player leads it */
        }
        if (leader != now && rd(record + REC_STATE) != COMPANION_START) {
            wr(block + AI_LEADER, leader = now);
        }
    }
    if (leader != 0 && object_index(leader) < 0) {
        wr(block + AI_LEADER, leader = 0);
    }
    if (mode == CONTROL_DIALOG || mode == CONTROL_2) {
        if (combat_fighting(self)) {
            combat_stop(self);
        }
        return;
    }
    lpart = leader != 0 ? rd(leader + OBJECT_PART_70) : 0;
    lstate = leader != 0 ? rd(leader + OBJECT_STATE) : 0;
    switch (rd(record + REC_STATE)) {
    case COMPANION_START:
        if (hero) {
            leader = object_first_selected() >= 0 ? object_address(object_first_selected()) : 0;
        } else {
            leader = (u32)script_call(NATIVE_FIND_CHARACTER, LEADER_ID, 0, 0, 0);
        }
        wr(block + AI_LEADER, leader);
        if (leader != 0) {
            slv_log("ai: %s follows %s\n", name_of(object), name_of(leader));
            wr(block + AI_4C, 0);
            wr(block + AI_48, 1);
            take_pending(record);
            wr(block + AI_60, FULL_TURN_DEGREES);
            wr(record + REC_STATE, COMPANION_FOLLOW);
            wr(block + AI_COMPANION_WAIT, 0);
            wr(part + PART_70_HIT_LAST, 0);
            if (lpart != 0) {
                wr(lpart + PART_70_HIT_LAST, 0);
            }
        }
        break;
    case COMPANION_WATCH:
        if (leader != 0 && lstate == OBJECT_STATE_DOWN) {
            companion_level(object, LEVEL_GUARDING);
            if (enemy_count() > 0) {
                companion_fight(object, record, nearest_enemy(leader, 0));
                break;
            }
        } else if (leader != 0) {
            companion_level(object, LEVEL_ALONGSIDE);
            if (lpart != 0 && (hitter = rd(lpart + PART_70_HIT_LAST)) != 0) {
                wr(lpart + PART_70_HIT_LAST, 0);
                if (object_index(hitter) >= 0 && (rd(hitter + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
                    companion_fight(object, record, hitter);
                    break;
                }
            }
            if ((hitter = rd(part + PART_70_HIT_LAST)) != 0) {
                wr(part + PART_70_HIT_LAST, 0);
                if (object_index(hitter) >= 0 && (rd(hitter + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
                    companion_fight(object, record, hitter);
                    break;
                }
            }
            if (lpart != 0 && rd(lpart + PART_70_TARGET) != 0 && combat_fighting(object_index(leader))) {
                u32 his = rd(lpart + PART_70_TARGET), other = enemy_count() > 1 ? nearest_enemy(leader, his) : 0;

                companion_fight(object, record, other != 0 ? other : his);
                break;
            }
        }
        if (enemy_count() == 0 && state == OBJECT_STANDING) {
            wr(record + REC_STATE, COMPANION_FOLLOW);
        }
        break;
    case COMPANION_FIGHT:
        if (leader != 0) {
            companion_level(object, lstate == OBJECT_STATE_DOWN ? LEVEL_GUARDING : LEVEL_ALONGSIDE);
        }
        if (!combat_fighting(self) || rd(part + PART_70_TARGET) == 0) {
            wr(record + REC_STATE, COMPANION_WATCH);
            wr(block + AI_COMPANION_WAIT, 0);
            if (lpart != 0) {
                wr(lpart + PART_70_HIT_LAST, 0);
            }
        }
        break;
    case COMPANION_FOLLOW:
        if (enemy_count() > 0) {
            wr(record + REC_STATE, COMPANION_WATCH);
            break;
        }
        if (leader == 0 || lstate == OBJECT_STATE_DOWN) {
            break;
        }
        wait = (s32)rd(block + AI_COMPANION_WAIT) + 1;
        wr(block + AI_COMPANION_WAIT, (u32)wait);
        if (state == OBJECT_STANDING && !movement_walking(self)) {
            if (lstate == OBJECT_STANDING) {
                if (wait > LOOK_AFTER) {
                    companion_follow(object, leader, FOLLOW_STANDING);
                    wr(block + AI_COMPANION_WAIT, 0);
                }
            } else if (lstate == STATE_RUNNING) {
                companion_follow(object, leader, FOLLOW_RUNNING);
            } else if (lstate == STATE_WALKING) {
                companion_follow(object, leader, FOLLOW_WALKING);
            }
        } else if (movement_walking(self)) {
            if (distance_between(object, leader) < FOLLOW_NEAR) {
                struct object_view v;

                if (object_view(self, &v)) {
                    movement_walk_to(self, v.position);     /* ours: stop here */
                }
            } else if (wait > COMPANION_REPATH && lstate != OBJECT_STANDING) {
                companion_follow(object, leader, FOLLOW_NEAR);
                wr(block + AI_COMPANION_WAIT, 0);
            }
        }
        break;
    case STATE_STOPPING:
        wr(record + REC_STATE, COMPANION_START);
        wr(record + REC_RUNNING, 0);
        break;
    default:
        break;
    }
}

/* silver.exe 0x0040E4F0: variant 17, a hero's (ai_hero.c). A hero the
 * player does not lead follows the first selected hero and takes up
 * his foe (part +0x70's +4, into AI +0x9E4), or the one that hit it.
 * Read only in part: ours runs it as variant 4 with the first selected
 * hero as the leader. Not done: its start (behaviours 0 and 11, stats
 * +0x40 1000000, movement +0xE4 .. +0xEC 30, 360, 120), its states 4,
 * 7 and 8, and 0x004108A8, 0x0040EAB4, 0x0040EFE0, 0x0040FA28. */
static s32 native_variant(s32 object, s32 variant, s32 c, s32 d);

static void variant_hero(u32 object)
{
    variant_companion(object, 1);
}

void ai_hero_start(u32 object)
{
    if (valid(object) && (rd(object + OBJECT_FLAGS) & OBJECT_FLAG_HERO) && !(rd(object + OBJECT_FLAGS) & OBJECT_FLAG_NPC)) {
        native_variant((s32)object, VARIANT_HERO, 0, 0);
    }
}

/* silver.exe 0x00495310: variant 5, a hound's. Its states (record 2
 * +0x08): 0 reads its bite (move 28) and leap (move 29) reaches; 2
 * waits for a target (AI +0x9E4; with none it clears AI +0x40); 14
 * turns to the target when not facing it (0x0048F0B0: the facing
 * within cos 0.707; states 5 and 4), else walks to it (13, 12) or
 * stands (3); 3 bites when the target is within the bite's reach (8),
 * leaps (11: animation 0x80, then move 29 in 9) when the way is clear
 * (0x0048F2FC) and it is within the leap's; 7 waits for the move to
 * end. Ours: while it has a target it fights it as behaviour 7 does
 * (combat_fight walks within our reach and uses the character's
 * moves), as the move reaches (0x0048B920) and the hit points
 * (0x004959C8) are not read. */
static void variant_hound(u32 object)
{
    u32 block = block_of(object), target = rd(block + AI_TARGET);
    int self = object_index(object), other;

    if (combat_dying(self)) {
        return;
    }
    if (target == 0 || (other = object_index(target)) < 0 || combat_dying(other)) {
        wr(block + AI_BREAK, 0);
        return;
    }
    wr(block + AI_BREAK, 1);
    if (!combat_fighting(self)) {
        combat_fight(self, other);
    }
}

/* ---- variant 6: Angus (0x00493F70) ---- */

/* Variant 6's states (record 2's +0x08; 0x00493EE0 sets them). */
enum { ANGUS_START, ANGUS_COMING, ANGUS_TAUNT, ANGUS_FIGHT };
#define ANGUS_ANIM_TAUNT 0x39           /* "Stand" in gen_anim.sct, its own (0x00494961) */
#define SOUND_ANGUS_TAUNT 1             /* 0x0049494F, from its own table (0x00411C30) */

/* silver.exe 0x00493F70, the part done. 0x0049480E: it starts and
 * comes (state 1). 0x0049491B: once standing (13) where it walked to
 * (engine function 37), it taunts: its sound 1 and animation 0x39
 * (state 2, what ICECAVE4's script waits for). 0x0049497A: that done,
 * it fights (state 3). Not done: state 0's flags and waits (by the
 * difficulty, 0x005D3C74), and state 3's own tactics (its sub-states,
 * 0x004941DA): ours fights as the hounds do. */
static void variant_angus(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT);
    int self = object_index(object);

    if (combat_dying(self)) {
        return;
    }
    switch (rd(record + REC_STATE)) {
    case ANGUS_START:
        wr(record + REC_STATE, ANGUS_COMING);
        break;
    case ANGUS_COMING:
        if (rd(object + OBJECT_STATE) == OBJECT_STANDING && script_call(NATIVE_ARRIVED, (s32)object, 0, 0, 0)) {
            wr(record + REC_STATE, ANGUS_TAUNT);
            script_call(NATIVE_SOUND, (s32)object, SOUND_ANGUS_TAUNT, 0, 0);
            combat_play_general(self, ANGUS_ANIM_TAUNT, rd(object + OBJECT_STATE));
        }
        break;
    case ANGUS_TAUNT:
        if (!combat_busy(self)) {
            wr(record + REC_STATE, ANGUS_FIGHT);
        }
        break;
    case ANGUS_FIGHT:
        variant_hound(object);
        break;
    default:
        break;
    }
}

/* ---- variant 16: the dragade ---- */

/* Its states (table 0x004A4804, 29 of them). */
enum {
    DRAGADE_START, DRAGADE_COMING, DRAGADE_LANDED, DRAGADE_ROAR, DRAGADE_ROARED,
    DRAGADE_FIGHT, DRAGADE_WAIT_TALK
};
#define DRAGADE_HIGH 1200.0f            /* 0x00580B88: it starts this far above its place */
#define DRAGADE_DROP 2.0f               /* 0x00580B8C: and comes down this far a tick */
#define DRAGADE_COMING_TICKS 600        /* 0x004A4961 (0x00565700 counts them) */
#define DRAGADE_ANIM_LAND 0x3A          /* its own general animations */
#define DRAGADE_ANIM_ROAR 0x3B
#define DRAGADE_ANIM_ROAR_2 0x39
#define DRAGADE_ANIM_UP 0x00

static int s_dragade_ticks;             /* 0x00565700 */

static void dragade_drop(u32 object, float dy)
{
    struct object_view v;
    int self = object_index(object);

    if (object_view(self, &v)) {
        v.position[1] += dy;
        object_place(self, v.position, v.angle);
    }
}

/* silver.exe 0x004A44BC ai_variant_dragade: variant 16, the dragade, which comes down to
 * Jag in the Window, roars and fights. The Window's script waits for
 * its state 4. Not done: what state 0 sets (flags, its death routine
 * 0x004A5CD0, 0x004DC3C4, 0x00455454), the effects at 0x0046DF18, state
 * 1's test of the animation's frame, and states 5 to 28, its fight:
 * ours fights as the hounds do. */
static void variant_dragade(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT);
    int self = object_index(object);

    if (combat_dying(self)) {
        return;
    }
    switch (rd(record + REC_STATE)) {
    case DRAGADE_START:
        s_dragade_ticks = 0;
        dragade_drop(object, DRAGADE_HIGH);
        wr(record + REC_STATE, DRAGADE_COMING);
        break;
    case DRAGADE_COMING:
        if (s_dragade_ticks > DRAGADE_COMING_TICKS) {
            s_dragade_ticks = 0;
            combat_play_general(self, DRAGADE_ANIM_LAND, rd(object + OBJECT_STATE));
            wr(record + REC_STATE, DRAGADE_LANDED);
        } else {
            s_dragade_ticks++;
            dragade_drop(object, -DRAGADE_DROP);
        }
        break;
    case DRAGADE_LANDED:
        if (!combat_busy(self)) {
            wr(record + REC_STATE, DRAGADE_WAIT_TALK);
        }
        break;
    case DRAGADE_WAIT_TALK:
        if (control_mode() != CONTROL_DIALOG) {
            control_set(CONTROL_2);
            combat_play_general(self, DRAGADE_ANIM_ROAR, rd(object + OBJECT_STATE));
            wr(record + REC_STATE, DRAGADE_ROAR);
        }
        break;
    case DRAGADE_ROAR:
        if (!combat_busy(self)) {
            combat_play_general(self, DRAGADE_ANIM_ROAR_2, rd(object + OBJECT_STATE));
            wr(record + REC_STATE, DRAGADE_ROARED);
        }
        break;
    case DRAGADE_ROARED:
        if (!combat_busy(self)) {
            s_dragade_ticks = 0;
            combat_play_general(self, DRAGADE_ANIM_UP, rd(object + OBJECT_STATE));
            wr(record + REC_STATE, DRAGADE_FIGHT);
        }
        break;
    default:
        /* Ours: the control goes back to the player as state 8 gives it
         * (0x004A4BD2), as states 5 and 7 are not read. */
        if (control_mode() == CONTROL_2) {
            control_set(CONTROL_USER);
        }
        variant_hound(object);
        break;
    }
}

/* ---- variant 19: Apocalypse (ai_apoc.c) ---- */

#define STATS_HEIGHT 0x30               /* the box's height (0x004EDA58) */
#define STATS_NOW_HIT_POINTS 0x1C
#define VARIANT_APOCALYPSE 19           /* 0x0053EA50, in Nether */
#define NATIVE_CONVERSATION_BREAK 109   /* 0x0042D2D8 */
#define NATIVE_CONVERSATION_RESUME 223  /* 0x0042D3AC */
#define CONVERSATION_NONE 0             /* f109's answer when none plays */

/* Its states (AI +0x1A4 +8), the original's numbers. */
enum {
    APOC_START = 0, APOC_INIT = 1, APOC_TAKE_OFF = 2, APOC_RISE = 3, APOC_PATH = 4, APOC_LAND = 5,
    APOC_LANDING = 6, APOC_LANDED = 7, APOC_RESUME = 8, APOC_TALKED = 9, APOC_TO_GROUND = 10,
    APOC_GROUND = 11, APOC_FIGHT = 12, APOC_LEAVES = 14, APOC_BREATH = 15, APOC_TO_PLATFORM = 16,
    APOC_TO_FIRES = 17, APOC_FIRES = 18, APOC_NEXT = 19, APOC_BOLTS = 20, APOC_ALONE = 21,
    APOC_ALONE_DOWN = 22, APOC_FALLS = 24, APOC_FALLEN = 25, APOC_COMES_BACK = 26,
    APOC_DIES = 27, APOC_SHINES = 28, APOC_GONE = 29
};
/* Record 2's parameters it uses, and its steps in a state (+0x1B4 +8). */
#define APOC_PARAM_STEP (REC_PARAMS + 8)
#define APOC_PARAM_COUNT (REC_PARAMS + 12)
enum { BREATH_START, BREATH_TURN, BREATH_BLOWS, BREATH_ENDS, BREATH_DONE, BREATH_HIT };
enum { FIRES_START, FIRES_TURN, FIRES_FLARE, FIRES_WAIT, FIRES_DONE, FIRES_HIT };
enum { BOLTS_START, BOLTS_THROW, BOLTS_FIRST, BOLTS_SECOND, BOLTS_END, BOLTS_WAIT, BOLTS_DONE, BOLTS_HIT };
#define APOC_EFFECT_LIGHTNING 17        /* of FXSCRIPT_TABLE_7 (0x0053F691, 0x0053FE6E) */
#define APOC_EFFECT_FLARE 19
#define APOC_EFFECT_SHINES 30           /* 0x0053EEFA, 0x0053EF60 */
#define APOC_EFFECT_SHINES_2 34
#define APOC_EFFECT_GONE 35             /* 0x0053F02F, 0x0053F098 */
#define APOC_EFFECT_GONE_2 33
#define APOC_BONE 1
#define APOC_ANIM_BREATH 13             /* general animations: 0x0053F63F, 0x0053FD0A */
#define APOC_ANIM_FLY_HIT 0x15          /* "apflyhit" as it flies */
#define APOC_ANIM_DIE 0x26
#define APOC_ANIM_BOLTS 59              /* its own (0x0053F8B0) */
#define APOC_FIGHT_TIME 200             /* the timer's units: on the ground (0x0053F417) */
#define APOC_FLARE_TIME 6               /* 0x0053FDB8 */
#define APOC_FIRES_TIME 15              /* 0x0053FE8C */
#define APOC_BOLTS_TIME 20              /* 0x0053FA81 */
#define APOC_FIRES_TIMES 3              /* 0x0053FEB5 */
#define APOC_BOLT_FRAME_1 33.0f         /* the frames of the throw (0x0053F8D9, 0x0053F98F) */
#define APOC_BOLT_FRAME_2 53.0f
#define APOC_BOLT_FROM 0.75f            /* ours: of its height, for the bones 21 and 16 */
#define APOC_TURN_SLOW 2.0f             /* degrees a tick: 0x200 / 256, and 0x400 */
#define APOC_TURN_FAST 4.0f
#define APOC_TURN_NEAR 10.0f            /* facing: 0xA00 / 256 */
#define APOC_FALL_TICKS 2               /* 0x00540B7F */
#define APOC_BACK_TICKS 90              /* 0x0053FFF5 */
#define APOC_FLAGS_18_FALLEN 0x08800000u /* +0x1A 0x880, while it falls and comes back */
#define APOC_ANIM_TAKE_OFF 57           /* its own general animations */
#define APOC_ANIM_LAND 58
#define APOC_RISE_STEP 1.0f             /* 0x0053EE5F: up a unit a tick as it takes off */
#define APOC_OBJECT_FLYING 0x00040000u  /* object +0x22 bit 4 (0x0054013C) */

/* 0x0056BA4C: the animations a flying Apocalypse plays for its own. */
static const struct {
    int slot;
    const char *name;
} APOC_FLYING[] = {
    { 0x00, "apocfly" }, { 0x15, "apflyhit" }, { 0x26, "apflydie" }
};

/* Its flights (0x005405A4): op 1 the speed (movement +0xF4), op 2 a
 * point to fly to, op 0 the end. */
#define APOC_SPEED 32
#define APOC_MOVE_FLY_SPEED 0xF4        /* movement +0xF4 (movement.c's MOVE_FLY_SPEED) */
#define APOC_STANDS 13                  /* 0x0053ED3B: object state 13 as it lands */
static const s32 APOC_PATH_INTRO[][3] = {       /* 0x0056BB0C */
    { 60, 1912, 7017 }, { -672, 1141, 2400 }, { -2571, 556, -1440 }, { -3072, 472, -2697 },
    { -3438, 376, -3930 }, { -2868, 358, -4668 }, { -1947, 300, -4392 }, { -1587, 444, -3609 }
};
static const s32 APOC_PATH_AWAY[][3] = {        /* 0x0056BC20 */
    { -786, 423, -2532 }, { -303, -414, -762 }, { -36, 579, 1392 }, { 180, 1470, 3177 },
    { 282, 2184, 5379 }, { -402, 843, 3144 }
};
static const s32 APOC_PATH_DOWN[][3] = {        /* 0x0056BDC8 */
    { 126, 90, 1741 }
};

/* The three points between the platforms it throws from (0x0056BC08, in
 * turn by 0x005402BC), and the seven it lands on (0x0056BD88,
 * 0x00540308). */
static const s32 APOC_PATH_PLATFORM[][3] = {
    { 1300, -200, -170 }, { 0, -200, -170 }, { -900, -200, -170 }
};
static const s32 APOC_PATH_LAND[][3] = {
    { 1073, 90, 1872 }, { 357, 90, 2653 }, { 164, 90, 1959 }, { -379, 90, 2699 }, { -559, 90, 2066 },
    { -1177, 90, 1754 }, { -923, 90, 2734 }
};
static const s32 APOC_PATH_BACK[][3] = {        /* 0x0056BDA4: as it comes back */
    { 101, 100, 113 }
};
#define APOC_PLATFORMS ((int)(sizeof(APOC_PATH_PLATFORM) / sizeof(APOC_PATH_PLATFORM[0])))
#define APOC_LANDS ((int)(sizeof(APOC_PATH_LAND) / sizeof(APOC_PATH_LAND[0])))
#define APOC_BREATHS 3
#define APOC_BREATH_WAITS 5
/* 0x0056BDEC: the waits between its breaths, a row in turn, to a 0. */
static const s32 APOC_BREATH_WAIT[APOC_BREATHS][APOC_BREATH_WAITS] = {
    { 5, 10, 8, 15, 0 }, { 4, 15, 12, 7, 0 }, { 3, 10, 10, 15, 0 }
};

static struct {
    const s32 (*path)[3];               /* 0x00693870 */
    int count;
    int then;                           /* AI +0x1B4 +4: the state after the flight */
    int after;                          /* +0x1B4: the state after the landing */
    int platform, land;                 /* 0x00693868, 0x00693874: the next of each */
    int breath, blown;                  /* 0x0069383C, 0x00693820: the row and its place */
    int flares;                         /* 0x00693824 */
    int landings;                       /* 0x00693834 */
    int deaths;                         /* 0x00693840 */
    int light;                          /* 0x00693864 */
    s32 mark;                           /* 0x00693860, the timer */
    u32 hits;                           /* ours: its hits so far (+0x1C bit 4 in the original) */
} s_apoc;

static void apoc_fly(u32 object, const s32 (*path)[3], int count, int then, int after)
{
    s_apoc.path = path;
    s_apoc.count = count;
    s_apoc.then = then;
    s_apoc.after = after;
    wr(record_of(object, BEHAVIOUR_FIGHT) + REC_STATE, APOC_TAKE_OFF);
}

/* silver.exe 0x0054013C: it takes off: flag +0x22 bit 4, its flying
 * animations for its own. Not done: what it clears of the movement. */
static void apoc_take_off(u32 object)
{
    int self = object_index(object);
    size_t i;

    wr(object + OBJECT_FLAGS, rd(object + OBJECT_FLAGS) | APOC_OBJECT_FLYING);
    for (i = 0; i < sizeof(APOC_FLYING) / sizeof(APOC_FLYING[0]); i++) {
        object_set_own_anim(self, APOC_FLYING[i].slot, APOC_FLYING[i].name);
    }
}

/* silver.exe 0x00540224: it lands, its own animations back. */
static void apoc_land(u32 object)
{
    int self = object_index(object);
    size_t i;

    wr(object + OBJECT_FLAGS, rd(object + OBJECT_FLAGS) & ~APOC_OBJECT_FLYING);
    for (i = 0; i < sizeof(APOC_FLYING) / sizeof(APOC_FLYING[0]); i++) {
        object_set_own_anim(self, APOC_FLYING[i].slot, NULL);
    }
}

/* silver.exe 0x00540354 and 0x005405A4: the flight's speed and every
 * point given at once. */
static void apoc_path(u32 object)
{
    u32 move = rd(object + OBJECT_PART_7C);
    int self = object_index(object), i;

    if (move != 0) {
        wr(move + APOC_MOVE_FLY_SPEED, APOC_SPEED);
    }
    for (i = 0; i < s_apoc.count; i++) {
        float p[3];

        p[0] = (float)s_apoc.path[i][0];
        p[1] = (float)s_apoc.path[i][1];
        p[2] = (float)s_apoc.path[i][2];
        movement_fly_to(self, p);
    }
}

/* silver.exe 0x005402BC and 0x00540308: the next point to throw from,
 * and the next to land on. */
static void apoc_to_platform(u32 object, int then)
{
    apoc_fly(object, &APOC_PATH_PLATFORM[s_apoc.platform], 1, then, APOC_START);
    s_apoc.platform = (s_apoc.platform + 1) % APOC_PLATFORMS;
}

static void apoc_to_land(u32 object, int after)
{
    apoc_fly(object, &APOC_PATH_LAND[s_apoc.land], 1, APOC_LAND, after);
    s_apoc.land = (s_apoc.land + 1) % APOC_LANDS;
}

/* silver.exe 0x00540834 and 0x00540864: the timer (g_timer_now). */
static void apoc_mark(void)
{
    s_apoc.mark = dialog_time();
}

static int apoc_past(s32 n)
{
    return dialog_time() - s_apoc.mark >= n;
}

/* silver.exe 0x005406B4: it turns to the hero, `step` degrees a tick;
 * 1 when it faces them. */
static int apoc_turn(int self, int hero, float step)
{
    struct object_view v, h;
    float off;

    if (hero < 0 || !object_view(self, &v) || !object_view(hero, &h)) {
        return 0;
    }
    off = atan2f(h.position[0] - v.position[0], h.position[2] - v.position[2]) / DEGREES_RADIAN - v.angle;
    off -= FULL_TURN_DEGREES * floorf(off / FULL_TURN_DEGREES + 0.5f);
    if (fabsf(off) <= APOC_TURN_NEAR) {
        return 1;
    }
    v.angle += off > 0 ? step : -step;
    v.angle -= FULL_TURN_DEGREES * floorf(v.angle / FULL_TURN_DEGREES);
    object_place(self, v.position, v.angle);
    return 0;
}

/* A bolt at the hero (0x0053F98F). Ours: from its height, not a bone. */
static void apoc_bolt(u32 object, int self, int hero)
{
    struct object_view v;

    if (hero >= 0 && object_view(self, &v)) {
        v.position[1] += (float)(s32)rd(rd(object + OBJECT_STATS) + STATS_HEIGHT) * APOC_BOLT_FROM;
        projectile_fire(PROJECTILE_APOCALYPSE, self, v.position, hero, NULL);
    }
}

/* silver.exe 0x005408A8: the fire nearest the hero. */
static const float *apoc_nearest_fire(int hero)
{
    static const float FIRES[][3] = {   /* 0x0056BE28 */
        { 1530, 0, 1485 }, { -417, 0, 1512 }, { 800, 0, 2583 }, { -1134, 0, 2355 }, { 2028, 0, -360 }
    };
    const float *best = FIRES[0];
    float least = -1;
    struct object_view v;
    size_t i;

    for (i = 0; object_view(hero, &v) && i < sizeof(FIRES) / sizeof(FIRES[0]); i++) {
        float dx = FIRES[i][0] - v.position[0], dy = FIRES[i][1] - v.position[1], dz = FIRES[i][2] - v.position[2];
        float d = dx * dx + dy * dy + dz * dz;

        if (least < 0 || d < least) {
            least = d;
            best = FIRES[i];
        }
    }
    return best;
}

static int apoc_ready(u32 object, int self)
{
    return rd(object + OBJECT_STATE) == OBJECT_STANDING && !combat_busy(self);
}

static int apoc_frame_past(int self, float n)
{
    const struct anim *a;
    float frame;

    return !combat_busy(self) || (charanim_playing(self, &a, &frame) && frame >= n);
}

/* State 15: it turns to the hero and by a row of waits calls lightning
 * down on where they stand then (effect 17: it strikes 60 ticks on). */
static void apoc_breath(u32 object, u32 record, int self, int hero, int hit)
{
    int faces = apoc_turn(self, hero, APOC_TURN_SLOW);

    if (hit) {
        wr(record + APOC_PARAM_STEP, BREATH_HIT);
    }
    switch (rd(record + APOC_PARAM_STEP)) {
    case BREATH_START:
        wr(record + APOC_PARAM_STEP, BREATH_TURN);
        break;
    case BREATH_TURN:
        if (faces) {
            apoc_mark();
            combat_play_general(self, APOC_ANIM_BREATH, OBJECT_STANDING);
            s_apoc.blown = 0;
            wr(record + APOC_PARAM_STEP, BREATH_BLOWS);
        }
        break;
    case BREATH_BLOWS:
        if (apoc_past(APOC_BREATH_WAIT[s_apoc.breath][s_apoc.blown])) {
            struct object_view h;

            if (hero >= 0 && object_view(hero, &h)) {
                fxscript_start(FXSCRIPT_TABLE_7, APOC_EFFECT_LIGHTNING, h.position, self);
            }
            apoc_mark();
            if (APOC_BREATH_WAIT[s_apoc.breath][++s_apoc.blown] == 0) {
                s_apoc.blown = 0;
                s_apoc.breath = (s_apoc.breath + 1) % APOC_BREATHS;
                wr(record + APOC_PARAM_STEP, BREATH_ENDS);
            }
        }
        break;
    case BREATH_ENDS:
    case BREATH_HIT:
        if (!combat_busy(self)) {
            wr(record + APOC_PARAM_STEP, BREATH_DONE);
        }
        break;
    default:
        wr(record + REC_STATE, APOC_NEXT);
        break;
    }
}

/* State 18: three times it has the fire nearest the hero (of the five
 * at 0x0056BE28, 0x005408A8) flare up (effect 19), then lands. Not
 * done: the fires drawn (particle effect 20). */
static void apoc_fires(u32 object, u32 record, int self, int hero, int hit)
{
    int faces = apoc_turn(self, hero, APOC_TURN_FAST);

    if (hit) {
        wr(record + APOC_PARAM_STEP, FIRES_HIT);
    }
    switch (rd(record + APOC_PARAM_STEP)) {
    case FIRES_START:
        wr(record + APOC_PARAM_STEP, FIRES_TURN);
        break;
    case FIRES_TURN:
        if (faces) {
            apoc_mark();
            combat_play_general(self, APOC_ANIM_BREATH, OBJECT_STANDING);
            wr(record + APOC_PARAM_STEP, FIRES_FLARE);
        }
        break;
    case FIRES_FLARE:
        if (apoc_past(APOC_FLARE_TIME)) {
            if (hero >= 0) {
                fxscript_start(FXSCRIPT_TABLE_7, APOC_EFFECT_FLARE, apoc_nearest_fire(hero), self);
            }
            apoc_mark();
            wr(record + APOC_PARAM_STEP, FIRES_WAIT);
        }
        break;
    case FIRES_WAIT:
        if (apoc_past(APOC_FIRES_TIME) && !combat_busy(self)) {
            wr(record + APOC_PARAM_STEP, FIRES_DONE);
        }
        break;
    case FIRES_HIT:
        if (!combat_busy(self)) {
            wr(record + APOC_PARAM_STEP, FIRES_DONE);
        }
        break;
    default:
        if (++s_apoc.flares >= APOC_FIRES_TIMES) {
            apoc_to_land(object, APOC_GROUND);
        } else {
            wr(record + APOC_PARAM_STEP, FIRES_START);
        }
        break;
    }
}

/* State 20: it throws two bolts at the hero, then goes on: after an odd
 * landing it lands again, after an even one or a hit come the fires;
 * once it has come back it only throws. */
static void apoc_bolts(u32 object, u32 record, int self, int hero, int hit)
{
    int was_hit = 0;

    apoc_turn(self, hero, APOC_TURN_FAST);
    if (hit) {
        wr(record + APOC_PARAM_STEP, BOLTS_HIT);
    }
    switch (rd(record + APOC_PARAM_STEP)) {
    case BOLTS_START:
        wr(record + APOC_PARAM_STEP, BOLTS_THROW);
        break;
    case BOLTS_THROW:
        combat_play_general(self, APOC_ANIM_BOLTS, OBJECT_STANDING);
        wr(record + APOC_PARAM_STEP, BOLTS_FIRST);
        break;
    case BOLTS_FIRST:
        if (apoc_frame_past(self, APOC_BOLT_FRAME_1)) {
            apoc_bolt(object, self, hero);
            wr(record + APOC_PARAM_STEP, BOLTS_SECOND);
        }
        break;
    case BOLTS_SECOND:
        if (apoc_frame_past(self, APOC_BOLT_FRAME_2)) {
            apoc_bolt(object, self, hero);
            wr(record + APOC_PARAM_STEP, BOLTS_END);
        }
        break;
    case BOLTS_END:
        if (!combat_busy(self)) {
            apoc_mark();
            wr(record + APOC_PARAM_STEP, BOLTS_WAIT);
        }
        break;
    case BOLTS_WAIT:
        if (s_apoc.deaths != 0 || apoc_past(APOC_BOLTS_TIME)) {
            wr(record + APOC_PARAM_STEP, BOLTS_DONE);
        }
        break;
    case BOLTS_HIT:
        if (combat_busy(self)) {
            break;
        }
        was_hit = 1;
        /* fall through */
    default:
        if (s_apoc.deaths != 0) {
            wr(record + REC_STATE, APOC_NEXT);
        } else if (was_hit) {
            wr(record + REC_STATE, APOC_TO_FIRES);
        } else if (s_apoc.landings & 1) {
            apoc_to_land(object, APOC_GROUND);
        } else {
            apoc_to_platform(object, APOC_TO_PLATFORM);
        }
        break;
    }
}

/* Two effects of the bosses' table at its middle. */
static void apoc_effects(int self, int first, int second)
{
    float at[3];

    actors_bone(self, APOC_BONE, at);
    fxscript_start(FXSCRIPT_TABLE_7, first, at, self);
    fxscript_start(FXSCRIPT_TABLE_7, second, at, self);
}

/* silver.exe 0x005409FC, its death routine: the first time it falls,
 * comes back with one hit point and throws bolts from the middle; the
 * second is its end: it shines (states 27 and 28), and is gone. Ours:
 * nothing hurts it as it comes back. */
static int apoc_death(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), stats = rd(object + OBJECT_STATS);
    u32 state = rd(record + REC_STATE);
    int self = object_index(object);

    if (state >= APOC_FALLS && state <= APOC_GONE) {
        wr(stats + STATS_NOW_HIT_POINTS, 1);
        return 1;
    }
    combat_stop(self);
    movement_forget(self);
    if (s_apoc.deaths++ != 0) {
        slv_log("ai: Apocalypse dies\n");
        wr(object + OBJECT_STATE, OBJECT_STANDING);
        wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | APOC_FLAGS_18_FALLEN);
        wr(stats + STATS_NOW_HIT_POINTS, 1);
        wr(record + REC_STATE, APOC_DIES);
        return 1;
    }
    slv_log("ai: Apocalypse falls, and comes back\n");
    wr(object + OBJECT_STATE, OBJECT_STANDING);
    wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | APOC_FLAGS_18_FALLEN);
    wr(stats + STATS_NOW_HIT_POINTS, 1);
    wr(record + APOC_PARAM_COUNT, APOC_FALL_TICKS);
    wr(record + REC_STATE, APOC_FALLS);
    return 1;
}

/* silver.exe 0x0053EA50 ai_variant_apocalypse: variant 19, Apocalypse in Nether. It
 * flies in by its path, lands, has the conversation go on (state 8) and
 * gives the player control when it ends (state 9), which Nether's
 * script waits for; then it flies off and down to the ground (state
 * 10). It fights there a while (12), takes off and breathes (14, 15),
 * throws bolts from between the platforms (19, 20), has the fires flare
 * (16 to 18), lands and starts again. Not done: state 0's five fires
 * (effect 20 at 0x0056BE28), the music, the sounds and effect scripts,
 * its call after a special move (state 13), and the heroes all down
 * (states 22 and 23, a walk). On the ground ours fights as the hounds
 * do, where the original's other behaviours do. */
static void variant_apocalypse(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT);
    int self = object_index(object), hero = object_first_selected(), hit;
    u32 hits = rd(rd(object + OBJECT_PART_70) + PART_70_HITS), count;
    struct object_view v;

    if (combat_dying(self)) {
        return;
    }
    hit = hits != s_apoc.hits;
    s_apoc.hits = hits;
    if (hit && ai_fights_alone(object) && !(rd(object + OBJECT_FLAGS_18) & APOC_FLAGS_18_FALLEN)
        && rd(record + REC_STATE) >= APOC_BREATH) {
        combat_play_general(self, APOC_ANIM_FLY_HIT, OBJECT_STANDING);
    }
    switch (rd(record + REC_STATE)) {
    case APOC_START:
        wr(record + REC_STATE, APOC_INIT);
        break;
    case APOC_INIT:
        memset(&s_apoc, 0, sizeof(s_apoc));
        s_apoc.hits = hits;
        apoc_fly(object, APOC_PATH_INTRO, (int)(sizeof(APOC_PATH_INTRO) / sizeof(APOC_PATH_INTRO[0])),
                 APOC_LAND, APOC_RESUME);
        break;
    case APOC_TAKE_OFF:
        if (!(rd(object + OBJECT_FLAGS) & APOC_OBJECT_FLYING)) {
            apoc_take_off(object);
            combat_play_general(self, APOC_ANIM_TAKE_OFF, rd(object + OBJECT_STATE));
            wr(record + REC_STATE, APOC_RISE);
        } else {
            apoc_path(object);
            wr(record + REC_STATE, APOC_PATH);
        }
        break;
    case APOC_RISE:
        if (object_view(self, &v)) {
            v.position[1] += APOC_RISE_STEP;
            object_place(self, v.position, v.angle);
        }
        if (!combat_busy(self)) {
            apoc_path(object);
            wr(record + REC_STATE, APOC_PATH);
        }
        break;
    case APOC_PATH:
        if (!movement_flying(self)) {
            wr(record + REC_STATE, (u32)s_apoc.then);
        }
        break;
    case APOC_LAND:
        apoc_land(object);
        combat_play_general(self, APOC_ANIM_LAND, APOC_STANDS);
        wr(record + REC_STATE, APOC_LANDING);
        break;
    case APOC_LANDING:
    case APOC_LANDED:
        if (!combat_busy(self)) {
            wr(record + REC_STATE, (u32)s_apoc.after);
        }
        break;
    case APOC_RESUME:
        script_call(NATIVE_CONVERSATION_RESUME, 0, 0, 0, 0);
        wr(record + REC_STATE, APOC_TALKED);
        break;
    case APOC_TALKED:
        if (script_call(NATIVE_CONVERSATION_BREAK, 0, 0, 0, 0) == CONVERSATION_NONE) {
            control_set(CONTROL_USER);
            apoc_fly(object, APOC_PATH_AWAY, (int)(sizeof(APOC_PATH_AWAY) / sizeof(APOC_PATH_AWAY[0])),
                     APOC_TO_GROUND, APOC_START);
        }
        break;
    case APOC_TO_GROUND:
        apoc_fly(object, APOC_PATH_DOWN, (int)(sizeof(APOC_PATH_DOWN) / sizeof(APOC_PATH_DOWN[0])),
                 APOC_LAND, APOC_GROUND);
        break;
    case APOC_GROUND:
        s_apoc.landings++;
        apoc_mark();
        wr(record + REC_STATE, APOC_FIGHT);
        break;
    case APOC_FIGHT:
        if (hero >= 0 && apoc_past(APOC_FIGHT_TIME) && apoc_ready(object, self)) {
            combat_stop(self);
            movement_forget(self);
            wr(record + REC_STATE, APOC_LEAVES);
            break;
        }
        if (hero >= 0) {
            wr(block_of(object) + AI_TARGET, object_address(hero));
        }
        variant_hound(object);
        return;
    case APOC_LEAVES:
        if (apoc_ready(object, self)) {
            wr(record + APOC_PARAM_STEP, BREATH_START);
            apoc_fly(object, NULL, 0, APOC_BREATH, APOC_START);
        }
        break;
    case APOC_BREATH:
        apoc_breath(object, record, self, hero, hit);
        break;
    case APOC_TO_PLATFORM:
        if (apoc_ready(object, self)) {
            wr(record + APOC_PARAM_STEP, FIRES_START);
            s_apoc.flares = 0;
            apoc_to_platform(object, APOC_FIRES);
        }
        break;
    case APOC_TO_FIRES:
        wr(record + APOC_PARAM_STEP, FIRES_START);
        s_apoc.flares = 0;
        wr(record + REC_STATE, APOC_FIRES);
        break;
    case APOC_FIRES:
        apoc_fires(object, record, self, hero, hit);
        break;
    case APOC_NEXT:
        if (apoc_ready(object, self)) {
            wr(record + APOC_PARAM_STEP, BOLTS_START);
            if (s_apoc.deaths != 0) {
                wr(record + REC_STATE, APOC_BOLTS);
            } else {
                apoc_to_platform(object, APOC_BOLTS);
            }
        }
        break;
    case APOC_BOLTS:
        apoc_bolts(object, record, self, hero, hit);
        break;
    case APOC_FALLS:
        count = rd(record + APOC_PARAM_COUNT);
        wr(record + APOC_PARAM_COUNT, count - 1);
        if (count == 0) {
            combat_play_general(self, rd(object + OBJECT_FLAGS) & APOC_OBJECT_FLYING ? APOC_ANIM_FLY_HIT : APOC_ANIM_DIE,
                                OBJECT_STANDING);
            wr(record + REC_STATE, APOC_FALLEN);
        }
        break;
    case APOC_FALLEN:
        if (!combat_busy(self)) {
            wr(record + APOC_PARAM_COUNT, APOC_BACK_TICKS);
            apoc_fly(object, APOC_PATH_BACK, 1, APOC_COMES_BACK, APOC_START);
        }
        break;
    case APOC_COMES_BACK:
        count = rd(record + APOC_PARAM_COUNT);
        wr(record + APOC_PARAM_COUNT, count - 1);
        if (count == 0) {
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~APOC_FLAGS_18_FALLEN);
            wr(record + REC_STATE, APOC_NEXT);
        }
        break;
    case APOC_DIES:                     /* 0x0053EE0E: what it plays ends first */
        if (!combat_busy(self)) {
            combat_play_general(self, APOC_ANIM_DIE, OBJECT_STANDING);
            s_apoc.light = lightgen_start(LIGHTGEN_APOCALYPSE, NULL, self, 0);
            apoc_effects(self, APOC_EFFECT_SHINES, APOC_EFFECT_SHINES_2);
            wr(record + REC_STATE, APOC_SHINES);
        }
        break;
    case APOC_SHINES:
        if (!combat_busy(self)) {
            lightgen_free(s_apoc.light);
            apoc_effects(self, APOC_EFFECT_GONE, APOC_EFFECT_GONE_2);
            wr(record + REC_STATE, APOC_GONE);
            object_remove(self);
            return;
        }
        break;
    default:
        break;
    }
    /* 0x005400F6: but on the ground, its other behaviours wait. */
    wr(block_of(object) + AI_TARGET, 0);
    wr(block_of(object) + AI_BREAK, 1);
}

/* ---- variant 18: Rend (0x0040B540) ---- */

#define STATS_MOST_HIT_POINTS 0x24
#define FLAGS_18_UNSEEN 0x40u           /* 0x0049DF9E */
#define VARIANT_REND 18                 /* in BLACJOHN */
/* Its states, the original's numbers. */
enum {
    REND_START = 0, REND_WAITS = 1, REND_CHOOSES = 5, REND_WINDS = 6, REND_WIND_UP = 7, REND_SETS_OFF = 8,
    REND_CHARGES = 9, REND_STUNNED = 10, REND_DUELS = 11, REND_CASTS = 12, REND_CASTING = 13, REND_NEARS = 14,
    REND_CRASHED = 15, REND_COMES = 20, REND_ENTERS = 21
};
#define REND_ANIM_CRASH 64              /* its general animations */
#define REND_ANIM_STUNNED 19
#define REND_ANIM_SET_OFF 101
#define REND_ANIM_CHARGE 102
#define REND_ANIM_WIND 103
#define REND_ANIM_CAST 104
#define REND_ANIM_TAUNT 129
#define REND_ENTER_TICKS 240            /* 0x0040BF8F */
#define REND_COME_MOST 1200             /* ours: then it fights from where it is */
#define REND_TAUNT_TICKS 360
#define REND_SHOTS 3
#define REND_REST_TICKS 300             /* before it has its shots again */
#define REND_DUEL_REACH 1000.0f         /* 0x447A0000 */
#define REND_CHARGE_REACH 2200.0f       /* 0x45098000 */
#define REND_CAST_FRAME 29.0f
#define REND_WIND_FRAME 90.0f           /* enough once it has lost half its hit points */
#define REND_TURN 1.0f                  /* degrees a tick as it winds up: 0x100 */
#define REND_STUN_TICKS 210             /* ours: what sets +0x1B4 +8 is not read */
#define REND_CHARGE_STEP 16.0f          /* ours, for its animation's own steps, which quicken */
#define REND_CHARGE_FASTER 0.25f
#define REND_CHARGE_FASTEST 36.0f
#define REND_CHARGE_WIDE 2.0f           /* 0x0040D3C0: twice its width and theirs */
#define PROJECTILE_REND 16
#define STATS_ABSORBS_AI 0x70           /* combat.c's STATS_ABSORBS, _WEAK, _RESISTS */
#define STATS_WEAK_AI 0x74
#define STATS_RESISTS_AI 0xA8
#define REND_ABSORBS 0x8008u            /* 0x0040BF3D: lightning, and 0x8000 */

static const s32 REND_PLACE[3] = { -4946, -436, -883 };     /* 0x0055C8F0 */

static struct {
    int shots, rest, wait;
    float speed;
    u32 struck;                         /* ours: the heroes this charge struck, by pool index */
} s_rend;

/* 0x0040C0A0 and 0x0040C6D5: it resists all but what it absorbs, until
 * its charge ends in a wall: then it is weak to all of it. Not done in
 * combat.c: how much what is resisted (+0xA8, as a golem's blades) still
 * hurts, as the hit routine (0x00543800) is not read. */
static void rend_guard(u32 object, int up)
{
    u32 stats = rd(object + OBJECT_STATS);

    wr(stats + STATS_ABSORBS_AI, REND_ABSORBS);
    wr(stats + STATS_WEAK_AI, up ? 0 : ~REND_ABSORBS);
    wr(stats + STATS_RESISTS_AI, up ? ~REND_ABSORBS : 0);
}

static int rend_sees(u32 hero)
{
    return rd(hero + OBJECT_STATE) != OBJECT_STATE_DOWN && !(rd(hero + OBJECT_FLAGS_18) & FLAGS_18_UNSEEN);
}

/* The hero it goes for: the nearest standing; -1 none. */
static int rend_target(int self, float *away)
{
    struct object_view v, h;
    int i, best = -1;

    *away = 0;
    if (!object_view(self, &v)) {
        return -1;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        float d;

        if (object_kind(i) != 'H' || !object_view(i, &h) || !rend_sees(object_address(i))) {
            continue;
        }
        d = sqrtf((h.position[0] - v.position[0]) * (h.position[0] - v.position[0])
                  + (h.position[2] - v.position[2]) * (h.position[2] - v.position[2]));
        if (best < 0 || d < *away) {
            best = i;
            *away = d;
        }
    }
    return best;
}

/* Straight on; 0 when something stops it. */
static int rend_rushes(u32 object, int self)
{
    struct object_view v, now, h;
    float reach = (float)(s32)rd(rd(object + OBJECT_STATS) + STATS_WIDTH_AI) * REND_CHARGE_WIDE, went;
    int i;

    if (!object_view(self, &v)) {
        return 0;
    }
    movement_root_off(self);
    s_rend.speed = SLV_MIN(s_rend.speed + REND_CHARGE_FASTER, REND_CHARGE_FASTEST);
    went = movement_push(self, sinf(v.angle * DEGREES_RADIAN) * s_rend.speed, cosf(v.angle * DEGREES_RADIAN) * s_rend.speed);
    if (!object_view(self, &now)) {
        return 0;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 hero = object_address(i);
        float dx, dz, near;

        if (object_kind(i) != 'H' || !object_view(i, &h) || !rend_sees(hero) || (s_rend.struck >> (i & 31) & 1)) {
            continue;
        }
        dx = h.position[0] - now.position[0];
        dz = h.position[2] - now.position[2];
        near = reach + (float)(s32)rd(rd(hero + OBJECT_STATS) + STATS_WIDTH_AI);
        if (dx * dx + dz * dz < near * near) {
            s_rend.struck |= 1u << (i & 31);
            combat_hit(self, i);
        }
    }
    return went;
}

/* silver.exe 0x0040B540 ai_variant_rend. It comes, then: near, it duels
 * as its other behaviours do (ours as the hounds); farther it winds up,
 * turning to the hero, and charges until something stops it, and is
 * stunned; or it casts, three shots before a rest. Not done: its band
 * (0x0040CDF8, 0x0040CEE4), its places when it sees nobody
 * (0x0040CFA8), the way's test before a charge (0x0040D138), its sounds
 * and particles. */
static void variant_rend(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), stats = rd(object + OBJECT_STATS), state = rd(record + REC_STATE);
    int self = object_index(object), target, busy = combat_busy(self);
    const struct anim *a;
    struct object_view h;
    float away, frame = 0;

    if (combat_dying(self)) {
        return;
    }
    if (state != REND_START && s_rend.shots <= 0 && --s_rend.rest <= 0) {
        s_rend.shots = REND_SHOTS;
        s_rend.rest = REND_REST_TICKS;
    }
    target = rend_target(self, &away);
    wr(block_of(object) + AI_BREAK, 1);
    if (busy && !charanim_playing(self, &a, &frame)) {
        frame = 0;
    }
    switch (state) {
    case REND_START:
        memset(&s_rend, 0, sizeof(s_rend));
        s_rend.shots = REND_SHOTS;
        s_rend.rest = REND_REST_TICKS;
        s_rend.wait = REND_ENTER_TICKS;
        rend_guard(object, 1);
        control_set(CONTROL_2);
        wr(record + REC_STATE, REND_ENTERS);
        break;
    case REND_ENTERS:
        if (--s_rend.wait < 0) {
            script_call(NATIVE_WALK_TO, (s32)object, REND_PLACE[0], REND_PLACE[1], REND_PLACE[2]);
            s_rend.wait = REND_COME_MOST;
            wr(record + REC_STATE, REND_COMES);
        }
        break;
    case REND_COMES:
        if (script_call(NATIVE_ARRIVED, (s32)object, 0, 0, 0) || --s_rend.wait < 0) {
            control_set(CONTROL_USER);
            combat_play_general(self, REND_ANIM_TAUNT, OBJECT_STANDING);
            s_rend.wait = REND_TAUNT_TICKS;
            wr(record + REC_STATE, REND_WAITS);
        }
        break;
    case REND_WAITS:
        if (--s_rend.wait < 0 && target >= 0) {
            wr(record + REC_STATE, REND_CHOOSES);
        }
        break;
    case REND_CHOOSES:
        rend_guard(object, 1);
        if (target < 0 || busy) {
            break;
        }
        combat_stop(self);
        if (away <= REND_DUEL_REACH) {
            wr(record + REC_STATE, REND_DUELS);
        } else if (away <= REND_CHARGE_REACH) {
            wr(record + REC_STATE, s_rend.shots > 0 && clock_random_range(0, 3) == 1 ? REND_CASTS : REND_WIND_UP);
        } else {
            wr(record + REC_STATE, s_rend.shots > 0 ? REND_CASTS : REND_NEARS);
        }
        break;
    case REND_DUELS:
    case REND_NEARS:
        if (target < 0 || (state == REND_DUELS ? away > REND_DUEL_REACH : away < REND_CHARGE_REACH)) {
            combat_stop(self);
            movement_forget(self);
            wr(record + REC_STATE, REND_CHOOSES);
            break;
        }
        wr(block_of(object) + AI_TARGET, object_address(target));
        variant_hound(object);
        break;
    case REND_CASTS:
        if (target < 0 || s_rend.shots <= 0) {
            wr(record + REC_STATE, REND_CHOOSES);
        } else if (!busy && apoc_turn(self, target, APOC_TURN_FAST)) {
            combat_play_general(self, REND_ANIM_CAST, OBJECT_STANDING);
            s_rend.shots--;
            s_rend.struck = 0;
            wr(record + REC_STATE, REND_CASTING);
        }
        break;
    case REND_CASTING:
        if (s_rend.struck == 0 && (!busy || frame >= REND_CAST_FRAME)) {
            s_rend.struck = 1;
            if (target >= 0 && object_view(self, &h)) {
                h.position[1] += (float)(s32)rd(stats + STATS_HEIGHT) * APOC_BOLT_FROM;
                projectile_fire(PROJECTILE_REND, self, h.position, target, NULL);
            }
        }
        if (!busy) {
            wr(record + REC_STATE, s_rend.shots > 0 && away > REND_DUEL_REACH ? REND_CASTS : REND_CHOOSES);
        }
        break;
    case REND_WIND_UP:
        combat_play_general(self, REND_ANIM_WIND, OBJECT_STANDING);
        wr(record + REC_STATE, REND_WINDS);
        break;
    case REND_WINDS:
        apoc_turn(self, target, REND_TURN);
        if (!busy || (frame >= REND_WIND_FRAME && rd(stats + STATS_NOW_HIT_POINTS) < rd(stats + STATS_MOST_HIT_POINTS) / 2)) {
            combat_play_general(self, REND_ANIM_SET_OFF, OBJECT_STANDING);
            wr(record + REC_STATE, REND_SETS_OFF);
        }
        break;
    case REND_SETS_OFF:
        if (!busy) {
            s_rend.speed = REND_CHARGE_STEP;
            s_rend.struck = 0;
            wr(record + REC_STATE, REND_CHARGES);
        }
        break;
    case REND_CHARGES:
        if (!busy) {
            combat_play_general(self, REND_ANIM_CHARGE, OBJECT_STANDING);
        }
        if (!rend_rushes(object, self)) {
            slv_log("ai: Rend crashes, and is stunned\n");
            rend_guard(object, 0);
            combat_play_general(self, REND_ANIM_CRASH, OBJECT_STANDING);
            wr(record + REC_STATE, REND_CRASHED);
        }
        break;
    case REND_CRASHED:
        if (!busy) {
            s_rend.wait = REND_STUN_TICKS;
            wr(record + REC_STATE, REND_STUNNED);
        }
        break;
    case REND_STUNNED:
        if (--s_rend.wait < 0) {
            rend_guard(object, 1);
            combat_end_move(self);
            wr(record + REC_STATE, REND_CHOOSES);
        } else if (!busy) {
            combat_play_general(self, REND_ANIM_STUNNED, OBJECT_STANDING);
        }
        break;
    default:
        break;
    }
}

/* ---- variant 11: the blue draco (ai_drag.c) ---- */

#define VARIANT_DRACO 11                /* 0x004A1D8C, Glass' draco in PALACE33 */
#define NATIVE_CHARACTER 105            /* 0x0042FC84: f105(id), the character's object */
#define NATIVE_FIRST_HERO 112           /* 0x00435684: f112(), the first hero */
#define NATIVE_NEXT_HERO 126            /* 0x004356CC: f126(), the next */
/* Its states (record 2's +0x08, 26 of them: table 0x004A1FFC). PALACE33
 * gives the control back once it is past DRACO_HEROES. */
enum { DRACO_START, DRACO_WAIT, DRACO_TAKEOFF, DRACO_HEROES, DRACO_FIGHT };
#define DRACO_WAIT_TICKS 100            /* 0x004A2136 */
#define DRACO_HEROES_TICKS 200          /* 0x004A2309 */
#define DRACO_ANIM_TAKEOFF 0x22         /* its own general animations (0x004A214A) */
#define DRACO_ANIM_UP 0x21              /* 0x004A2261 */
/* The heroes' general animations as it rises, by its tick (0x004A2363
 * on): the leader's, the second hero's, the third's. */
#define DRACO_LEADER_ANIM_1 0x0D        /* tick 0 */
#define DRACO_SECOND_ANIM 0x41          /* tick 30 */
#define DRACO_LEADER_ANIM_2 0x40        /* tick 50 */
#define DRACO_THIRD_ANIM 0x43           /* tick 55 */
#define DRACO_LEADER_ANIM_3 0x0E        /* tick 80 */

static u32 s_draco_ticks;               /* its block's +0x1B4 */

static void draco_hero_play(u32 hero, int slot)
{
    if (hero != 0) {
        combat_play_general(object_index(hero), slot, rd(hero + OBJECT_STATE));
    }
}

/* silver.exe 0x004A1D8C: variant 11, the draco that takes off in Glass'
 * throne room while the heroes look up, then fights. The leader is
 * character 1 (f105), the second and third the next heroes (f112,
 * f126) but it. Not done: state 0's flags, its death routine
 * 0x004A3F78 and the enemy panel (0x004A208C), the animation set
 * "dracob" (char_set_anim 0x0046DF18), state 2's wait for its height
 * (ours: its animation's end), the camera (0x005D6FD8) and the effect
 * on the leader (0x004A21EC), 0x004E4764 on the second and third
 * heroes (ticks 70 and 90), the leader's fall (state 6, 0x004A1F74),
 * and states 4 to 25, its flight, swoops and fire: ours fights as the
 * hounds do. */
static void variant_draco(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT);
    int self = object_index(object);
    u32 leader, second, third, n;

    if (combat_dying(self)) {
        return;
    }
    switch (rd(record + REC_STATE)) {
    case DRACO_START:
        s_draco_ticks = 0;
        wr(record + REC_STATE, DRACO_WAIT);
        break;
    case DRACO_WAIT:
        if (s_draco_ticks++ > DRACO_WAIT_TICKS) {
            combat_play_general(self, DRACO_ANIM_TAKEOFF, rd(object + OBJECT_STATE));
            s_draco_ticks = 0;
            wr(record + REC_STATE, DRACO_TAKEOFF);
        }
        break;
    case DRACO_TAKEOFF:
        if (!combat_busy(self)) {
            combat_play_general(self, DRACO_ANIM_UP, rd(object + OBJECT_STATE));
            s_draco_ticks = 0;
            wr(record + REC_STATE, DRACO_HEROES);
        }
        break;
    case DRACO_HEROES:
        leader = (u32)script_call(NATIVE_CHARACTER, LEADER_ID, 0, 0, 0);
        second = (u32)script_call(NATIVE_FIRST_HERO, 0, 0, 0, 0);
        third = 0;
        if (second == leader) {
            second = (u32)script_call(NATIVE_NEXT_HERO, 0, 0, 0, 0);
        }
        if (second != 0) {
            third = (u32)script_call(NATIVE_NEXT_HERO, 0, 0, 0, 0);
            if (third == leader) {
                third = (u32)script_call(NATIVE_NEXT_HERO, 0, 0, 0, 0);
            }
        }
        n = s_draco_ticks++;
        if (n == 0) {
            draco_hero_play(leader, DRACO_LEADER_ANIM_1);
        } else if (n == 30) {
            draco_hero_play(second, DRACO_SECOND_ANIM);
        } else if (n == 50) {
            draco_hero_play(leader, DRACO_LEADER_ANIM_2);
        } else if (n == 55) {
            draco_hero_play(third, DRACO_THIRD_ANIM);
        } else if (n == 80) {
            draco_hero_play(leader, DRACO_LEADER_ANIM_3);
        } else if (n == DRACO_HEROES_TICKS) {
            s_draco_ticks = 0;
            wr(record + REC_STATE, DRACO_FIGHT);
        }
        break;
    default:
        variant_hound(object);
        break;
    }
}

/* ---- variant 2: the demon (ai_demb.c) ---- */

#define VARIANT_DEMON 2
#define NATIVE_DEMON_COMES 301          /* 0x004A15A8 */
#define DEMON_WAIT_FIRST 10             /* 0x004A13D8: ticks before its first attack */
#define DEMON_WAIT_MIN 10               /* 0x004A0C46: and between them, 10 .. 50 */
#define DEMON_WAIT_END 0x33
#define DEMON_STEP 6.0f                 /* 0x00580520: it moves this far a tick to its point */
#define DEMON_THERE 8.0                 /* 0x00580518: and is there this near */
#define DEMON_DODGE_REACH 600.0f        /* 0x005804CC: an ice shot this near is dodged */
#define DEMON_FEW_ENEMIES 2             /* 0x004A0CC6: it strikes the ground with no more about */
#define DEMON_STRIKE_REACH 500          /* 0x004A0FEB: that far about its target */
#define DEMON_HAND 0.75f                /* ours: its shots leave there, as its hand bones
                                         * (model +4's +0x4C and +0x5C) are not read */
#define PART_70_SHOT_KIND 0x134         /* the kind of the last projectile that hit it */
#define PART_70_SHOT_BY 0x130
#define SHOT_NONE ((u32)-1)
#define OBJECT_STATE_DODGING 0x18       /* 0x004A0AD1 */

/* Its sounds (engine function 149's numbers). */
#define SOUND_DEMON_COMES 8             /* 0x004A16DE */
#define SOUND_DEMON_HURT 1              /* 0x004A09C7 */
#define SOUND_DEMON_DODGES 4            /* 0x004A0AEE */
#define SOUND_DEMON_STRIKES 2           /* 0x004A0FBE */
#define SOUND_DEMON_RISES 7             /* 0x004A0F1B */

/* Its general animations (its own: chars/<it>/). */
#define DEMON_ANIM_SHOOT 0x3A           /* "Stand" in gen_anim.sct */
#define DEMON_ANIM_STRIKE 0x27          /* "REquip" */
#define DEMON_ANIM_HANDS 0x3B           /* "Stand" */
#define DEMON_ANIM_HURT 0x39            /* "Stand" */
#define DEMON_ANIM_RISE 0x4A            /* "unc_up" */
#define DEMON_ANIM_DODGE 0x6A           /* "shldup" */

/* The frames things happen at (0x005804D0 ..). */
#define DEMON_FIRE_FRAME 40.0f          /* 0x005804F0: state 4's shot */
#define DEMON_HANDS_FIRST 18.0f         /* 0x005804E8 */
#define DEMON_HANDS_SECOND 25.0f        /* 0x005804EC */
#define DEMON_STRIKE_FRAME 29.0f        /* 0x005804E0, 0x005804E4 */
static const float DEMON_RISE_SOUNDS[] = { 19.0f, 59.0f, 39.0f, 79.0f };  /* 0x005804D0 .. 0x005804DC */

/* Record 2's params. */
#define DEMON_PARAM_4 0x04              /* 0x5A as it has come (0x004A14E8), not read yet */
#define DEMON_PARAM_4_CAME 0x5A
#define DEMON_PARAM_OPEN 0x14           /* 1 while it strikes the ground: an ice shot gets through */
#define OBJECT_STATE_HIT 5              /* 0x004A1712: a character reeling from a hit */

/* 0x00565464: the point it hovers at in SCREEN6. */
static const float DEMON_HOVER[3] = { 545.0f, 640.0f, 7725.0f };

/* 0x00565474: its attacks in turn: 1 shoots, 2 and 3 strike the ground
 * (as 1 with more than two enemies about), -1 starts again. */
static const s32 DEMON_PATTERN[] = { 1, 2, 1, 2, 1, 2, 1, 1, 3, 1, 3, 1, 1, 2, 2, 3, -1 };

/* Variant 2's states (record 2's +0x08, the jump table 0x004A0B2C). */
enum {
    DEMON_START, DEMON_WAIT, DEMON_APPEAR, DEMON_HOVER_STATE, DEMON_SHOOT, DEMON_HANDS_1, DEMON_HANDS_2,
    DEMON_HANDS_END, DEMON_STRIKE_2, DEMON_STRIKE_0, DEMON_STRUCK, DEMON_HURT, DEMON_RISE, DEMON_DODGE
};

/* Its globals (one demon at a time). */
static struct {
    s32 wait;                           /* 0x00565470 */
    s32 turn;                           /* 0x0068D3B4: the place in DEMON_PATTERN */
    s32 volleys;                        /* 0x0068D3B0: the hand shots to go */
    float frame_was;                    /* ours: the frame a tick before, to see one passed */
} s_demon;

/* silver.exe 0x004A1700: it moves on to its point, unless hit (state 5). */
static void demon_hover(u32 object)
{
    struct object_view v;
    float d[3], len;
    int self = object_index(object), i;

    if (rd(object + OBJECT_STATE) == OBJECT_STATE_HIT || !object_view(self, &v)) {
        return;
    }
    for (i = 0; i < 3; i++) {
        d[i] = DEMON_HOVER[i] - v.position[i];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len <= DEMON_THERE) {
        return;
    }
    for (i = 0; i < 3; i++) {
        v.position[i] += d[i] / len * DEMON_STEP;
    }
    object_place(self, v.position, v.angle);
}

static void demon_play(u32 object, int slot)
{
    combat_play_general(object_index(object), slot, rd(object + OBJECT_STATE));
}

/* Whether its animation is done (0x004DCB70); ours: no move plays. */
static int demon_done(u32 object)
{
    return !combat_busy(object_index(object));
}

/* Whether its animation passed `frame` this tick. */
static int demon_passed(u32 object, float frame)
{
    const struct anim *a;
    float now;

    if (!charanim_playing(object_index(object), &a, &now)) {
        return 0;
    }
    return now >= frame && s_demon.frame_was < frame;
}

static void demon_sound(u32 object, int number)
{
    script_call(NATIVE_SOUND, (s32)object, number, 0, 0);
}

static void demon_fire(u32 object, int kind, u32 target)
{
    struct object_view v;
    u32 stats = rd(object + OBJECT_STATS);
    float from[3];

    if (target == 0 || object_index(target) < 0 || !object_view(object_index(object), &v)) {
        return;
    }
    memcpy(from, v.position, sizeof(from));
    from[1] += (float)(s32)rd(stats + STATS_HEIGHT) * DEMON_HAND;
    projectile_fire(kind, object_index(object), from, object_index(target), NULL);
}

/* 0x005654D0: where the floor of SCREEN6 opens. */
static const float DEMON_POINTS[][3] = {
    { 1965, 625, 6450 }, { 765, 625, 6560 }, { 1865, 625, 6910 }, { 585, 625, 6880 }, { 1215, 625, 7350 },
    { 1975, 625, 7420 }, { -280, 625, 7400 }, { 1545, 625, 7710 }, { -1060, 625, 7760 }, { 290, 625, 8385 },
    { 605, 625, 8425 }, { -390, 625, 8375 }, { -205, 625, 7828 }
};
#define DEMON_POINT_COUNT ((int)(sizeof(DEMON_POINTS) / sizeof(DEMON_POINTS[0])))
#define DEMON_POINT_NEAR 100.0f         /* 0x00580538: not under the target's feet */
#define DEMON_CALL_TICKS 80             /* 0x0042390C */
#define DEMON_CALLS_MAX 4               /* ours */
#define DEMON_CALL_WAVE 12              /* 0x0042380C's wave */
#define SOUND_DEMON_CALL 0xF1
#define TEMPLATE_IMP 100                /* 0x00429440: the templates' +0x320, 8 bytes each */
#define TEMPLATE_WINGED_IMP 105         /* 0x004295A0: +0x348 */
#define PARTICLES_CALLED 0x0046EC70u
static struct { int ticks, template; float at[3]; } s_calls[DEMON_CALLS_MAX];

/* States 8 and 9 (0x004A0F97, 0x004A1025), demon_strike_ground
 * (0x0042380C): it strikes the ground, and where the floor opens near
 * its target (0x004A1CA8) an imp, or a winged one (state 8), comes 80
 * ticks on. */
static void demon_strike(u32 object, u32 record, int how)
{
    u32 target = rd(block_of(object) + AI_TARGET);
    struct object_view t;
    float least = 0;
    int i, best = -1;

    demon_sound(object, SOUND_DEMON_STRIKES);
    wr(record + REC_PARAMS + DEMON_PARAM_OPEN, 1);
    wr(record + REC_STATE, DEMON_STRUCK);
    if (target == 0 || object_index(target) < 0 || !object_view(object_index(target), &t)) {
        return;
    }
    for (i = 0; i < DEMON_POINT_COUNT; i++) {
        float dx = DEMON_POINTS[i][0] - t.position[0], dz = DEMON_POINTS[i][2] - t.position[2], d = sqrtf(dx * dx + dz * dz);

        if (d > DEMON_POINT_NEAR && (best < 0 || d < least)) {
            least = d;
            best = i;
        }
    }
    for (i = 0; i < DEMON_CALLS_MAX && s_calls[i].ticks != 0; i++) {
    }
    if (best >= 0 && i < DEMON_CALLS_MAX) {
        s_calls[i].ticks = DEMON_CALL_TICKS;
        s_calls[i].template = how == 2 ? TEMPLATE_WINGED_IMP : TEMPLATE_IMP;
        memcpy(s_calls[i].at, DEMON_POINTS[best], sizeof(s_calls[i].at));
        fxwave_start(DEMON_CALL_WAVE, s_calls[i].at);
        fxwave_pit(s_calls[i].at);
        sfx_play(SOUND_DEMON_CALL);
    }
}

static void demon_calls_tick(void)
{
    s32 at[3];
    int i, k, made;

    for (i = 0; i < DEMON_CALLS_MAX; i++) {
        if (s_calls[i].ticks == 0 || --s_calls[i].ticks > 0) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            at[k] = (s32)s_calls[i].at[k];
        }
        made = object_new_from_template(s_calls[i].template, at);
        psys_start(PARTICLES_CALLED, s_calls[i].at, NULL, 0, 0);
        slv_log("ai: %s comes out of the ground\n", made >= 0 ? name_of(object_address(made)) : "no one");
    }
}

/* silver.exe 0x004A0650 (before its states): the hits and the dodge. A
 * projectile but an ice shot hurts it (state 11); it dodges an ice shot
 * within 600 unless it strikes the ground or is hurt. Not done: its
 * reeling from a hit (state 5, "HitFace", 0x005654B8 and 0x0068D3B8),
 * as ours does not make it reel (ai_fights_alone). */
static void demon_hits(u32 object, u32 record, u32 part)
{
    struct object_view v;
    u32 state = rd(record + REC_STATE), shot = rd(part + PART_70_SHOT_KIND);

    if (state != DEMON_START && shot != SHOT_NONE && shot != PROJECTILE_ICE && state != DEMON_HURT) {
        wr(record + REC_PARAMS + DEMON_PARAM_OPEN, 0);
        wr(part + PART_70_SHOT_BY, 0);
        wr(part + PART_70_SHOT_KIND, SHOT_NONE);
        demon_play(object, DEMON_ANIM_HURT);
        demon_sound(object, SOUND_DEMON_HURT);
        wr(record + REC_STATE, DEMON_HURT);
        return;
    }
    if (projectile_count() == 0 || rd(object + OBJECT_STATE) == OBJECT_STATE_DODGING || !object_view(object_index(object), &v)) {
        return;
    }
    if (projectile_near(PROJECTILE_ICE, v.position, DEMON_DODGE_REACH) && state != DEMON_HURT
        && rd(record + REC_PARAMS + DEMON_PARAM_OPEN) == 0) {
        demon_play(object, DEMON_ANIM_DODGE);
        wr(object + OBJECT_STATE, OBJECT_STATE_DODGING);
        demon_sound(object, SOUND_DEMON_DODGES);
        wr(record + REC_STATE, DEMON_DODGE);
    }
}

/* State 3's choice of attack (0x004A0C41). */
static void demon_choose(u32 object, u32 record)
{
    s32 next = DEMON_PATTERN[s_demon.turn];

    s_demon.wait = clock_random_range(DEMON_WAIT_MIN, DEMON_WAIT_END);
    if (next == 1 || ((next == 2 || next == 3) && object_enemy_count() > DEMON_FEW_ENEMIES)) {
        demon_play(object, DEMON_ANIM_SHOOT);
        wr(record + REC_STATE, DEMON_SHOOT);
        s_demon.turn++;
    } else if (next == 2 || next == 3) {
        demon_play(object, DEMON_ANIM_STRIKE);
        wr(record + REC_STATE, next == 2 ? DEMON_STRIKE_2 : DEMON_STRIKE_0);
        s_demon.turn++;
    } else {
        s_demon.turn = 0;
        demon_play(object, DEMON_ANIM_SHOOT);
        wr(record + REC_STATE, DEMON_SHOOT);
    }
}

/* silver.exe 0x004A0650: variant 2, the demon of SCREEN6. It waits
 * until engine function 301 calls it, hovers at its point, turns to the
 * first selected hero and attacks in turn: a shot (projectile 6), two
 * from its hands (10), strikes on the ground. Not done: its fade in
 * (the model's +0x4C .. +0x54 rising to 1 by 0.008 and 0.035 a tick:
 * ours shows it at once), the turning (0x004A1A2C), the effects of its
 * shots (0x004239BC) and of its rising (0x00465378, 0x004A1D40), and
 * its own death routine 0x004A1808 (ours: the generic one). */
static void variant_demon(u32 object)
{
    u32 block = block_of(object), record = record_of(object, BEHAVIOUR_FIGHT);
    u32 part = rd(object + OBJECT_PART_70), target = rd(block + AI_TARGET);
    int self = object_index(object), hero;
    const struct anim *a;
    struct object_view t;
    size_t k;

    if (combat_dying(self) || part == 0) {
        return;
    }
    if (rd(record + REC_STATE) >= DEMON_HOVER_STATE && rd(record + REC_STATE) != STATE_STOPPING) {
        if ((hero = object_first_selected()) < 0 || rd(object_address(hero) + OBJECT_STATE) == OBJECT_STATE_DOWN) {
            return;
        }
        wr(block + AI_TARGET, target = object_address(hero));
        demon_hits(object, record, part);
    }
    switch (rd(record + REC_STATE)) {
    case DEMON_START:
        wr(part + PART_70_SHOT_BY, 0);
        wr(part + PART_70_SHOT_KIND, SHOT_NONE);
        s_demon.wait = DEMON_WAIT_FIRST;
        s_demon.turn = 0;
        wr(record + REC_PARAMS + DEMON_PARAM_OPEN, 0);
        wr(record + REC_STATE, DEMON_WAIT);
        wr(record + REC_PARAMS, 0);
        break;
    case DEMON_WAIT:
        break;
    case DEMON_APPEAR:
        wr(record + REC_STATE, DEMON_HOVER_STATE);
        wr(record + REC_PARAMS + DEMON_PARAM_4, DEMON_PARAM_4_CAME);
        wr(record + REC_PARAMS, 0);
        break;
    case DEMON_HOVER_STATE:
        wr(record + REC_PARAMS + DEMON_PARAM_OPEN, 0);
        demon_hover(object);
        if (object_view(object_index(target), &t)) {
            movement_face(self, t.position);
        }
        if (s_demon.wait > 0) {
            s_demon.wait--;
        } else if (demon_done(object)) {
            demon_choose(object, record);
        }
        break;
    case DEMON_SHOOT:
        demon_hover(object);
        if (demon_passed(object, DEMON_FIRE_FRAME)) {
            demon_fire(object, PROJECTILE_DEMON_FIRE, target);
            wr(record + REC_STATE, DEMON_HOVER_STATE);
        } else if (demon_done(object)) {
            wr(record + REC_STATE, DEMON_HOVER_STATE);
        }
        break;
    case DEMON_HANDS_1:
        demon_hover(object);
        if (demon_passed(object, DEMON_HANDS_FIRST)) {
            demon_fire(object, PROJECTILE_DEMON_HANDS, target);
            wr(record + REC_STATE, DEMON_HANDS_2);
        } else if (demon_done(object)) {
            wr(record + REC_STATE, DEMON_HANDS_END);
        }
        break;
    case DEMON_HANDS_2:
        demon_hover(object);
        if (demon_passed(object, DEMON_HANDS_SECOND)) {
            demon_fire(object, PROJECTILE_DEMON_HANDS, target);
            wr(record + REC_STATE, DEMON_HANDS_END);
        } else if (demon_done(object)) {
            wr(record + REC_STATE, DEMON_HANDS_END);
        }
        break;
    case DEMON_HANDS_END:
        demon_hover(object);
        if (demon_done(object)) {
            if (--s_demon.volleys <= 0) {
                wr(record + REC_STATE, DEMON_HOVER_STATE);
            } else {
                demon_play(object, DEMON_ANIM_HANDS);
                wr(record + REC_STATE, DEMON_HANDS_1);
            }
        }
        break;
    case DEMON_STRIKE_2:
    case DEMON_STRIKE_0:
        demon_hover(object);
        if (demon_passed(object, DEMON_STRIKE_FRAME)) {
            demon_strike(object, record, rd(record + REC_STATE) == DEMON_STRIKE_2 ? 2 : 0);
        } else if (demon_done(object)) {
            demon_strike(object, record, rd(record + REC_STATE) == DEMON_STRIKE_2 ? 2 : 0);
        }
        break;
    case DEMON_STRUCK:
        if (demon_done(object)) {
            demon_play(object, DEMON_ANIM_RISE);
            wr(record + REC_STATE, DEMON_RISE);
        }
        break;
    case DEMON_RISE:
        for (k = 0; k < sizeof(DEMON_RISE_SOUNDS) / sizeof(DEMON_RISE_SOUNDS[0]); k++) {
            if (demon_passed(object, DEMON_RISE_SOUNDS[k])) {
                demon_sound(object, SOUND_DEMON_RISES);
            }
        }
        if (demon_done(object)) {
            wr(record + REC_PARAMS + DEMON_PARAM_OPEN, 0);
            wr(record + REC_STATE, DEMON_HOVER_STATE);
        }
        break;
    case DEMON_HURT:
        demon_hover(object);
        if (demon_done(object)) {
            demon_play(object, DEMON_ANIM_HANDS);
            wr(record + REC_STATE, DEMON_HANDS_1);
            s_demon.volleys = 2;
        }
        break;
    case DEMON_DODGE:
        if (demon_done(object)) {
            wr(object + OBJECT_STATE, OBJECT_STANDING);
            demon_play(object, DEMON_ANIM_HANDS);
            wr(record + REC_STATE, DEMON_HANDS_1);
            s_demon.volleys = 1;
        }
        break;
    case STATE_STOPPING:
        wr(record + REC_STATE, DEMON_START);
        wr(record + REC_RUNNING, 0);
        break;
    default:
        break;
    }
    s_demon.frame_was = charanim_playing(self, &a, &s_demon.frame_was) ? s_demon.frame_was : -1.0f;
}

/* ---- variant 10: the fire boss (FFIREL in the Verdante Arena) ---- */

/* silver.exe 0x0049D08C ai_variant_fire. It keeps to the holes the Arena's script gives
 * it, sinks into one when its foe comes within 600, and rises from the
 * hole nearest a hero, throwing two fireballs from each. As it loses
 * each quarter of its hit points it wakes the fire sprites about it
 * (0x0049E808) and throws at the points about its foe. */
#define VARIANT_FIRE 10
#define FIRE_NEAR 600.0f                /* 0x0049D3AC (0x44160000): nearer, it sinks */
#define FIRE_PATIENCE_TICKS 0xB4        /* 0x0049D28F: state 2's ticks before it throws */
#define FIRE_LOOK_TICKS 0x78            /* 0x0049D299: state 12's between looks for a hero */
#define FIRE_HOLE_TICKS 0xB4            /* 0x0049D8A3, 0x0049DD1C: ticks in a hole */
#define FIRE_AFTER_CALL_TICKS 0x3C      /* 0x0049D93B */
#define FIRE_REEL_TICKS 0x78            /* 0x0049D133: reeling longer, it throws */
#define FIRE_SHOT_1 13.0f               /* 0x00580150, 0x00580158: the throw's frames */
#define FIRE_SHOT_2 20.0f               /* 0x00580154, 0x0058015C */
#define FIRE_ABOVE 100.0f               /* 0x0049D080: {0, 100, 0} */
#define FIRE_SPRITE_MASK 0x9C0000u      /* 0x0049D730: the sprites' +0x10 bits */
#define FIRE_SPRITE_KIND_MASK 0xFFFFu
#define FIRE_SPRITE_AWAKE 1u            /* +0x10 bit 0: woken */
#define FIRE_SPRITE_ITEM 0x53           /* 0x0049E894: given to a woken sprite, item 83 */
#define FIRE_RACE 0x17                  /* its sounds' list (sfxdefs) */
#define OBJECT_KIND_BITS 0x10           /* an object's +0x10 */
#define STATS_34 0x34                   /* not named: four times it, the far throw's least distance */
#define OBJECT_STATE_STANDS 13
#define OBJECT_STATE_BUSY 0xFF          /* 0x0049D446: set while its animation plays */
#define FLAGS_18_UNDER 0x8800040u       /* 0x0049D77F: in a hole, not sensed */

/* Its general animations. */
#define FIRE_ANIM_RISE 0x39             /* 0x0049DD67 */
#define FIRE_ANIM_SINK 0x3A             /* 0x0049D788 */
#define FIRE_ANIM_THROW 0x3B            /* 0x0049D456 */

/* Its sounds (list FIRE_RACE). */
#define FIRE_SOUND_RISE 1               /* 0x0049DD96 */
#define FIRE_SOUND_BURN 2               /* 0x0049DDB3, for ever */
#define FIRE_SOUND_SINK 3               /* 0x0049DB6A */
#define FIRE_SOUND_HOLE 0x0A            /* 0x0049DCD6 */

#define NATIVE_SFX_STOP 89              /* 0x00412AD4 sfx_stop */
#define NATIVE_SFX_END 293              /* 0x00412514 sfx_end */

/* Record 2's params: 0, 1, 2, 3, 11, 13 and 14 the Arena's script sets. */
#define FIRE_HOLES 0x00                 /* the holes, three words each */
#define FIRE_HOLE_COUNT 0x04
#define FIRE_HOLE 0x08                  /* the hole it goes to */
#define FIRE_HOLE_AT 0x0C               /* the hole it keeps to */
#define FIRE_WAIT 0x10
#define FIRE_GLOW 0x14                  /* the FHOLEUP effect */
#define FIRE_PATIENCE 0x1C
#define FIRE_LOOK 0x20
#define FIRE_CALLS 0x24                 /* sprite wakings to go */
#define FIRE_THROWN 0x28                /* bit 0, bit 1: the throw's shots */
#define FIRE_QUARTER 0x30               /* the next quarter of its hit points */
#define FIRE_POINTS 0x34                /* the points about its foe, three words each */
#define FIRE_POINT_COUNT 0x38
#define FIRE_SOUND 0x3C                 /* the burning sound's handle */
#define FIRE_REELING 0x40

/* Its states (record 2's +0x08). */
enum {
    FIRE_START, FIRE_WAIT_HOLES, FIRE_FIGHT, FIRE_SINK, FIRE_UNDER_FIRST, FIRE_RISE, FIRE_RISING, FIRE_UNDER,
    FIRE_GLOWING, FIRE_THROW, FIRE_THROWING, FIRE_11, FIRE_LOOK_STATE, FIRE_THROWING_FAR, FIRE_THROW_FAR,
    FIRE_CALL, FIRE_SINK_CALLED, FIRE_UNDER_CALLED, FIRE_18, FIRE_WAIT_SPRITES
};
#define FIRE_STOP 0xFFFF

static u32 fire_param(u32 object, u32 at)
{
    return rd(record_of(object, BEHAVIOUR_FIGHT) + REC_PARAMS + at);
}

static void fire_set(u32 object, u32 at, u32 value)
{
    wr(record_of(object, BEHAVIOUR_FIGHT) + REC_PARAMS + at, value);
}

/* Point `i` of a list of three words. */
static void fire_point(u32 list, u32 i, float out[3])
{
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = (float)(s32)rd(list + i * 12 + 4 * (u32)k);
    }
}

static float fire_distance(const float a[3], const float b[3])
{
    float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };

    return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

static int fire_place(u32 object, float out[3])
{
    struct object_view v;

    if (object == 0 || !object_view(object_index(object), &v)) {
        return 0;
    }
    memcpy(out, v.position, sizeof(v.position));
    return 1;
}

/* silver.exe 0x0049E150 ai_fire_keep_to_hole: it stays in the hole it keeps to (the one it
 * goes to, once there). */
static void fire_keep_to_hole(u32 object)
{
    struct object_view v;
    u32 hole = fire_param(object, FIRE_HOLE_AT);
    float at[3];

    if (fire_param(object, FIRE_HOLES) == 0 || !object_view(object_index(object), &v)) {
        return;
    }
    fire_point(fire_param(object, FIRE_HOLES), hole, at);
    object_place(object_index(object), at, v.angle);
}

/* A hero it may choose (0x0049E521): not down, not unseen. */
static int fire_can_choose(u32 hero)
{
    return rd(hero + OBJECT_STATE) != OBJECT_STATE_DOWN && !(rd(hero + OBJECT_FLAGS_18) & FLAGS_18_UNSEEN);
}

/* silver.exe 0x0049E3D0 ai_fire_hero_seen, 0x0049E494 ai_fire_choose_hole: whether a hero is seen from a
 * hole; its foe becomes the hero nearest a hole, its next hole that one.
 * Not done: the ray from the hole (0x0049AF9C, 0x004C082C): ours sees
 * every hero. */
static int fire_choose(u32 object, int choose)
{
    u32 holes = fire_param(object, FIRE_HOLES), count = fire_param(object, FIRE_HOLE_COUNT), i;
    float best = 2147483647.0f, hole[3], at[3];     /* 0x00580170 */
    int index, found = 0;

    for (i = 0; i < count; i++) {
        fire_point(holes, i, hole);
        for (index = 0; index < OBJECT_VIEW_MAX; index++) {
            struct object_view v;
            u32 hero = object_address(index);
            float d;

            if (!object_view(index, &v) || !v.hero || (choose && !fire_can_choose(hero))) {
                continue;
            }
            if (!choose) {
                return 1;
            }
            memcpy(at, v.position, sizeof(at));
            if ((d = fire_distance(at, hole)) < best) {
                best = d;
                ai_set_target(object, hero);
                fire_set(object, FIRE_HOLE, i);
                found = 1;
            }
        }
    }
    return found;
}

/* silver.exe 0x0049E5AC ai_fire_far_point: of the points about its foe, the nearest to
 * the foe that is nearer the boss than the foe and further from the foe
 * than four times its stats +0x34. Not done: the checks 0x0049E770 (no
 * other near it, 160) and 0x004B1158 (seen from its hand). */
static int fire_far_point(u32 object, float out[3])
{
    u32 target = ai_target(object), list = fire_param(object, FIRE_POINTS), i;
    float me[3], foe[3], p[3], reach, best = 2147483647.0f;     /* 0x00580178 */
    int found = 0;

    if (list == 0 || !fire_place(object, me) || !fire_place(target, foe)) {
        return 0;
    }
    reach = fire_distance(me, foe);
    for (i = 0; i < fire_param(object, FIRE_POINT_COUNT); i++) {
        float d;

        fire_point(list, i, p);
        if (fire_distance(me, p) >= reach || (d = fire_distance(foe, p)) >= best
            || (float)((s32)rd(rd(target + OBJECT_STATS) + STATS_34) * 4) >= d) {
            continue;
        }
        best = d;
        memcpy(out, p, sizeof(p));
        found = 1;
    }
    return found;
}

/* silver.exe 0x0049E808 ai_fire_wake_sprites: the fire sprites about (enemies but it with
 * every bit of `mask` in +0x10 and not kind 1) wake: +0x10 bit 0, its
 * foe theirs, and item 83. Whether any did. */
static int fire_wake_sprites(u32 object, u32 mask)
{
    int index, woke = 0;

    for (index = 0; index < OBJECT_VIEW_MAX; index++) {
        u32 sprite = object_address(index), bits;

        if (sprite == 0 || sprite == object || !(rd(sprite + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
            continue;
        }
        bits = rd(sprite + OBJECT_KIND_BITS);
        if ((bits & mask) != mask || (bits & FIRE_SPRITE_KIND_MASK) == FIRE_SPRITE_AWAKE) {
            continue;
        }
        wr(sprite + OBJECT_KIND_BITS, bits | FIRE_SPRITE_AWAKE);
        ai_set_target(sprite, ai_target(object));
        pie_add(sprite, FIRE_SPRITE_ITEM, 1, 0);
        woke = 1;
    }
    return woke;
}

static int fire_stands(u32 object)
{
    return rd(object + OBJECT_STATE) == OBJECT_STATE_STANDS && !combat_busy(object_index(object));
}

/* 0x0049D443 .. 0x0049D470: an animation it waits for. */
static void fire_play(u32 object, int anim, u32 flags)
{
    wr(object + OBJECT_STATE, OBJECT_STATE_BUSY);
    wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | flags);
    combat_play_general(object_index(object), anim, OBJECT_STATE_BUSY);
}

/* The throw's two shots, at frames 13 and 20, at its foe or at `point`
 * (0x0049D4B2 .. 0x0049D71D, 0x0049D94C .. 0x0049DB1B). Ours: from 0.75
 * of its height, as its hand bones (model parts 0x13 and 0x17) are not
 * read. Not done: the second far shot's parameter 11 and flag 0x200000. */
static void fire_throw(u32 object, const float *point)
{
    struct object_view v;
    const struct anim *a;
    float frame, from[3];
    u32 thrown = fire_param(object, FIRE_THROWN);
    int self = object_index(object), bit;

    if (!charanim_playing(self, &a, &frame) || !object_view(self, &v)) {
        return;
    }
    for (bit = 0; bit < 2; bit++) {
        if (frame < (bit == 0 ? FIRE_SHOT_1 : FIRE_SHOT_2) || (thrown & 1u << bit)) {
            continue;
        }
        thrown |= 1u << bit;
        memcpy(from, v.position, sizeof(from));
        from[1] += (float)(s32)rd(rd(object + OBJECT_STATS) + STATS_HEIGHT) * DEMON_HAND;
        if (point != NULL) {
            projectile_fire(PROJECTILE_DEMON_HANDS, self, from, -1, point);
        } else if (ai_target(object) != 0) {
            projectile_fire(PROJECTILE_DEMON_HANDS, self, from, object_index(ai_target(object)), NULL);
        }
    }
    fire_set(object, FIRE_THROWN, thrown);
}

static int fire_tick_down(u32 object, u32 at)
{
    s32 left = (s32)fire_param(object, at);

    fire_set(object, at, (u32)(left - 1));
    return left < 0;
}

/* silver.exe 0x0049D08C ai_variant_fire */
static void variant_fire(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), state = rd(record + REC_STATE), target = ai_target(object);
    u32 stats = rd(object + OBJECT_STATS);
    int self = object_index(object);
    float at[3], me[3], foe[3];

    if (state != FIRE_START && state != FIRE_WAIT_HOLES && state != FIRE_STOP) {
        if (target == 0) {
            wr(record + REC_STATE, FIRE_LOOK_STATE);
        }
        if (rd(object + OBJECT_STATE) == OBJECT_STATE_HIT) {
            u32 reeling = fire_param(object, FIRE_REELING);

            fire_set(object, FIRE_REELING, reeling + 1);
            if ((s32)reeling > FIRE_REEL_TICKS) {
                object_stand(self);
                fire_set(object, FIRE_REELING, 0);
                wr(record + REC_STATE, FIRE_THROW);
            }
        }
        fire_keep_to_hole(object);
    }
    switch (rd(record + REC_STATE)) {
    case FIRE_START:
        fire_set(object, FIRE_HOLES, 0);
        fire_set(object, FIRE_HOLE_COUNT, 0);
        fire_set(object, FIRE_HOLE, 0);
        fire_set(object, FIRE_HOLE_AT, 0);
        fire_set(object, FIRE_PATIENCE, FIRE_PATIENCE_TICKS);
        fire_set(object, FIRE_LOOK, FIRE_LOOK_TICKS);
        fire_set(object, FIRE_QUARTER, 1);
        fire_set(object, FIRE_REELING, 0);
        wr(record + REC_STATE, FIRE_WAIT_HOLES);
        break;
    case FIRE_WAIT_HOLES:
        if (fire_param(object, FIRE_HOLES) != 0) {
            wr(record + REC_STATE, FIRE_LOOK_STATE);
        }
        break;
    case FIRE_FIGHT:
        if (target == 0 || !fire_place(object, me) || !fire_place(target, foe)) {
            ai_set_target(object, 0);
            break;
        }
        if (rd(object + OBJECT_STATE) != OBJECT_STATE_STANDS) {
            break;
        }
        if (fire_distance(me, foe) < FIRE_NEAR) {
            wr(record + REC_STATE, FIRE_SINK);
        } else if (fire_tick_down(object, FIRE_PATIENCE)) {
            wr(record + REC_STATE, FIRE_THROW);
        } else {
            s32 most = (s32)rd(stats + STATS_MOST_HIT_POINTS), quarter = (s32)fire_param(object, FIRE_QUARTER);

            if ((s32)rd(stats + STATS_NOW_HIT_POINTS) < most - most / 4 * quarter) {
                fire_set(object, FIRE_CALLS, (u32)quarter);
                fire_set(object, FIRE_QUARTER, (u32)quarter + 1);
                wr(record + REC_STATE, FIRE_CALL);
            }
        }
        break;
    case FIRE_SINK:
        fire_play(object, FIRE_ANIM_SINK, FLAGS_18_UNDER);
        sfx_play_race(FIRE_SOUND_SINK, 0, FIRE_RACE);
        script_call(NATIVE_SFX_STOP, (s32)fire_param(object, FIRE_SOUND), 0, 0, 0);
        wr(record + REC_STATE, FIRE_UNDER);
        break;
    case FIRE_UNDER_FIRST:
        if (fire_stands(object)) {
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | FLAGS_18_UNSEEN);
            object_hide(self, 1);
            if (fire_tick_down(object, FIRE_WAIT)) {
                wr(record + REC_STATE, FIRE_RISE);
            }
        }
        break;
    case FIRE_RISE:
        if (!fire_tick_down(object, FIRE_WAIT)) {
            break;
        }
        wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_UNDER);
        particle_stop(fire_param(object, FIRE_GLOW));
        fire_point(fire_param(object, FIRE_HOLES), fire_param(object, FIRE_HOLE), at);
        object_place(self, at, 0.0f);
        if (fire_place(target, foe)) {
            movement_face(self, foe);
        }
        object_hide(self, 0);
        wr(object + OBJECT_STATE, OBJECT_STATE_BUSY);
        combat_play_general(self, FIRE_ANIM_RISE, OBJECT_STATE_BUSY);
        sfx_play_race(FIRE_SOUND_RISE, 0, FIRE_RACE);
        fire_set(object, FIRE_SOUND, (u32)sfx_play_race(FIRE_SOUND_BURN, -1, FIRE_RACE));
        fire_set(object, FIRE_HOLE_AT, fire_param(object, FIRE_HOLE));
        wr(record + REC_STATE, FIRE_RISING);
        break;
    case FIRE_RISING:
        if (fire_stands(object)) {
            wr(record + REC_STATE, FIRE_FIGHT);
        }
        break;
    case FIRE_UNDER:
        if (fire_stands(object)) {
            object_hide(self, 1);
            if (fire_tick_down(object, FIRE_WAIT)) {
                fire_set(object, FIRE_WAIT, FIRE_HOLE_TICKS);
                wr(record + REC_STATE, FIRE_GLOWING);
            }
        }
        break;
    case FIRE_GLOWING:
        if (fire_tick_down(object, FIRE_WAIT)) {
            u32 holes = fire_param(object, FIRE_HOLES);

            fire_choose(object, 1);
            fire_set(object, FIRE_GLOW, particle_effect("FHOLEUP", holes + fire_param(object, FIRE_HOLE) * 12, 0x28));
            sfx_play_race(FIRE_SOUND_HOLE, 0, FIRE_RACE);
            fire_set(object, FIRE_WAIT, FIRE_HOLE_TICKS);
            wr(record + REC_STATE, FIRE_RISE);
        }
        break;
    case FIRE_THROW:
        fire_play(object, FIRE_ANIM_THROW, FLAGS_18_ANIM_WAIT);
        fire_set(object, FIRE_PATIENCE, FIRE_PATIENCE_TICKS);
        wr(record + REC_STATE, FIRE_THROWING);
        break;
    case FIRE_THROWING:
        fire_throw(object, NULL);
        if (fire_stands(object)) {
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
            fire_set(object, FIRE_THROWN, 0);
            wr(record + REC_STATE, FIRE_FIGHT);
        }
        break;
    case FIRE_LOOK_STATE:
        if (target != 0) {
            wr(record + REC_STATE, FIRE_FIGHT);
        } else if (fire_tick_down(object, FIRE_LOOK)) {
            fire_set(object, FIRE_LOOK, FIRE_LOOK_TICKS);
            if (fire_choose(object, 0)) {
                fire_choose(object, 1);
                wr(record + REC_STATE, FIRE_SINK);
            }
        }
        break;
    case FIRE_THROWING_FAR:
        if (fire_far_point(object, at)) {
            fire_throw(object, at);
        }
        if (fire_stands(object)) {
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
            fire_set(object, FIRE_THROWN, 0);
            fire_set(object, FIRE_PATIENCE, FIRE_AFTER_CALL_TICKS);
            wr(record + REC_STATE, FIRE_CALL);
        }
        break;
    case FIRE_THROW_FAR:
        if (fire_far_point(object, at)) {
            movement_face(self, at);
            fire_play(object, FIRE_ANIM_THROW, FLAGS_18_ANIM_WAIT);
            fire_set(object, FIRE_PATIENCE, FIRE_PATIENCE_TICKS);
            wr(record + REC_STATE, FIRE_THROWING_FAR);
        }
        break;
    case FIRE_CALL:
        if (fire_param(object, FIRE_CALLS) == 0) {
            wr(record + REC_STATE, FIRE_SINK_CALLED);
            break;
        }
        if (fire_wake_sprites(object, FIRE_SPRITE_MASK)) {
            fire_set(object, FIRE_CALLS, fire_param(object, FIRE_CALLS) - 1);
        }
        if (fire_tick_down(object, FIRE_PATIENCE)) {
            wr(record + REC_STATE, FIRE_THROW_FAR);
        }
        break;
    case FIRE_SINK_CALLED:
        fire_play(object, FIRE_ANIM_SINK, FLAGS_18_UNDER);
        wr(record + REC_STATE, FIRE_UNDER_CALLED);
        break;
    case FIRE_UNDER_CALLED:
        if (fire_stands(object)) {
            object_hide(self, 1);
            wr(record + REC_STATE, FIRE_WAIT_SPRITES);
        }
        break;
    case FIRE_WAIT_SPRITES:
        if (object_enemy_count() == 1) {
            fire_set(object, FIRE_WAIT, FIRE_HOLE_TICKS);
            wr(record + REC_STATE, FIRE_GLOWING);
        }
        break;
    case FIRE_STOP:
        /* Not done: the effect script 0x00592AD8's +0x14 names at its
         * middle (fxscript_new). */
        script_call(NATIVE_SFX_END, (s32)fire_param(object, FIRE_SOUND), 0, 0, 0);
        break;
    default:
        break;
    }
}

int ai_death(u32 object)
{
    return valid(object) && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_RUNNING)
        && rd(block_of(object) + AI_VARIANT) == VARIANT_APOCALYPSE && apoc_death(object);
}

/* silver.exe 0x004A15A8: f301(demon), the demon waiting comes: sound 8,
 * and it fades in. */
static s32 native_demon_comes(s32 object, s32 b, s32 c, s32 d)
{
    u32 record;

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    record = record_of((u32)object, BEHAVIOUR_FIGHT);
    if (rd(record + REC_STATE) == DEMON_WAIT) {
        script_call(NATIVE_SOUND, object, SOUND_DEMON_COMES, 0, 0);
        wr(record + REC_STATE, DEMON_APPEAR);
    }
    return 0;
}

static s32 native_resume(s32 object, s32 b, s32 c, s32 d);
static void pause(u32 object, u32 m);
static void start(u32 object, int fn);

/* ---- variants 14, 8, 13 and 15 ---- */

#define VARIANT_TARASQUE 8              /* 0x00409F3C (ai_tarra.c), in SWAMP3 */
#define VARIANT_RAISER 13               /* 0x004B16B0 (ai_res.c), the samurai imp of SCREEN2 */
#define VARIANT_TELEPORT 14             /* 0x0040AAF0, Fuge, and the palaces' skaven */
#define VARIANT_FOLLOW 15               /* 0x004B2030 (ai_follw.c), Tyronis */

#define PARAM(record, n) ((record) + REC_PARAMS + 4u * (u32)(n))

/* The nearest hero standing (g_hero_list's), and how far; -1 none. */
static int nearest_hero(const float at[3], float *away)
{
    struct object_view h;
    int i, best = -1;

    *away = 0;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        float d;

        if (object_kind(i) != 'H' || !object_view(i, &h) || rd(object_address(i) + OBJECT_STATE) == OBJECT_STATE_DOWN) {
            continue;
        }
        d = sqrtf((h.position[0] - at[0]) * (h.position[0] - at[0]) + (h.position[2] - at[2]) * (h.position[2] - at[2]));
        if (best < 0 || d < *away) {
            best = i;
            *away = d;
        }
    }
    return best;
}

/* silver.exe 0x00490E30: it runs that far from the heroes. Ours: the
 * first way that is open, from straight away on to each side. */
#define AWAY_TURNS 9
static int go_away(int self, float far)
{
    struct object_view v, h;
    float away, angle, at[3];
    int hero, i;

    if (!object_view(self, &v) || (hero = nearest_hero(v.position, &away)) < 0 || !object_view(hero, &h)) {
        return 0;
    }
    angle = atan2f(v.position[0] - h.position[0], v.position[2] - h.position[2]);
    movement_set_run(self, 1);
    for (i = 0; i < AWAY_TURNS; i++) {
        float turn = angle + (float)((i + 1) / 2) * (i & 1 ? 1.0f : -1.0f) * FULL_TURN_DEGREES / (float)AWAY_TURNS / DEGREES_A_RADIAN_AI;

        at[0] = v.position[0] + sinf(turn) * far;
        at[1] = v.position[1];
        at[2] = v.position[2] + cosf(turn) * far;
        if (movement_walk_to(self, at) && movement_walking(self)) {
            return 1;
        }
    }
    return 0;
}

/* The parameters of variant 14; the states of its record. */
enum {
    TELE_KEPT, TELE_POINTS, TELE_POINT, TELE_POINT_COUNT, TELE_LEAVES, TELE_COMES, TELE_REACH, TELE_CHANCE,
    TELE_COUNT_DOWN, TELE_EVERY, TELE_EFFECT, TELE_ANIMATES
};
enum {
    TELE_START, TELE_READY, TELE_LOOKS, TELE_WATCHES, TELE_TURNS, TELE_TURNED, TELE_GOES, TELE_GOING, TELE_ARRIVES,
    TELE_ARRIVING
};
#define TELE_GOES_ANIM 142
#define TELE_COMES_ANIM 141
#define TELE_GOES_TICKS 80              /* ours: its effect's end is by ticks */
#define TELE_FLAGS 0x08800000u          /* +0x1A 0x880: nothing touches it meanwhile */
#define TELE_BUT_FIGHT 0xFFFFFFFBu      /* 0x0040AC96: every behaviour but this */

/* silver.exe 0x0040B430: the point of its list farthest from the hero
 * nearest it. */
static u32 tele_point(u32 record)
{
    u32 list = rd(PARAM(record, TELE_POINTS)), best = list;
    s32 n = (s32)rd(PARAM(record, TELE_POINT_COUNT)), i;
    float most = 0, away;

    for (i = 0; i < n; i++) {
        u32 p = list + 12u * (u32)i;
        float at[3];

        at[0] = (float)(s32)rd(p);
        at[1] = (float)(s32)rd(p + 4);
        at[2] = (float)(s32)rd(p + 8);
        if (nearest_hero(at, &away) >= 0 && away > most) {
            most = away;
            best = p;
        }
    }
    return best;
}

/* silver.exe 0x0040AAF0 ai_variant_teleport: when a foe comes within
 * parameter 6 (looked at every parameter 9 ticks, the chance parameter
 * 7) it goes, with effect 4 of the characters' table, and comes back at
 * the farthest of its points with effect 5. Its other behaviours do the
 * fighting. */
static void variant_teleport(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), block = block_of(object), state = rd(record + REC_STATE);
    u32 target = rd(block + AI_TARGET), foe = rd(block + AI_NEAREST), at;
    int self = object_index(object);
    struct object_view v;

    if (combat_dying(self)) {
        return;
    }
    if (state >= TELE_TURNS) {
        wr(block + AI_BREAK, 1);
    }
    switch (state) {
    case TELE_START:
        wr(PARAM(record, TELE_REACH), 1000);
        wr(PARAM(record, TELE_COMES), FXSCRIPT_APPEAR);
        wr(PARAM(record, TELE_LEAVES), FXSCRIPT_VANISH);
        wr(PARAM(record, TELE_EVERY), 60);
        wr(PARAM(record, TELE_COUNT_DOWN), 60);
        wr(PARAM(record, TELE_ANIMATES), 1);
        take_pending(record);
        wr(record + REC_STATE, TELE_READY);
        break;
    case TELE_READY:
        if (rd(PARAM(record, TELE_POINTS)) != 0) {
            wr(record + REC_STATE, TELE_LOOKS);
        }
        break;
    case TELE_LOOKS:
        if (target != 0) {
            wr(record + REC_STATE, TELE_WATCHES);
        }
        break;
    case TELE_WATCHES:
        if (foe == 0 || object_index(foe) < 0) {
            break;
        }
        if ((s32)rd(PARAM(record, TELE_COUNT_DOWN)) > 0) {
            wr(PARAM(record, TELE_COUNT_DOWN), rd(PARAM(record, TELE_COUNT_DOWN)) - 1);
            break;
        }
        wr(PARAM(record, TELE_COUNT_DOWN), rd(PARAM(record, TELE_EVERY)));
        if (distance_between(object, foe) < (float)(s32)rd(PARAM(record, TELE_REACH))
            && clock_random_range(0, 100) < (int)rd(PARAM(record, TELE_CHANCE))) {
            wr(record + REC_STATE, TELE_GOES);
        }
        break;
    case TELE_GOES:
        if (combat_busy(self)) {
            break;                      /* the original turns to the foe first (states 4, 5) */
        }
        slv_log("ai: %s teleports\n", name_of(object));
        pause(object, TELE_BUT_FIGHT);
        wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | TELE_FLAGS);
        wr(PARAM(record, TELE_POINT), tele_point(record));
        combat_stop(self);
        movement_forget(self);
        if (rd(PARAM(record, TELE_ANIMATES)) == 1) {
            combat_play_general(self, TELE_GOES_ANIM, OBJECT_STATE_DOWN);
        }
        fxscript_start(FXSCRIPT_TABLE_6, (int)rd(PARAM(record, TELE_LEAVES)), NULL, self);
        wr(PARAM(record, TELE_COUNT_DOWN), TELE_GOES_TICKS);
        wr(record + REC_STATE, TELE_GOING);
        break;
    case TELE_GOING:
        if ((s32)rd(PARAM(record, TELE_COUNT_DOWN)) > 0) {
            wr(PARAM(record, TELE_COUNT_DOWN), rd(PARAM(record, TELE_COUNT_DOWN)) - 1);
        } else if (!combat_busy(self)) {
            wr(record + REC_STATE, TELE_ARRIVES);
        }
        break;
    case TELE_ARRIVES:
        if (object_view(self, &v) && (at = rd(PARAM(record, TELE_POINT))) != 0) {
            v.position[0] = (float)(s32)rd(at);
            v.position[1] = (float)(s32)rd(at + 4);
            v.position[2] = (float)(s32)rd(at + 8);
            object_place(self, v.position, v.angle);
        }
        if (rd(PARAM(record, TELE_ANIMATES)) == 1) {
            combat_play_general(self, TELE_COMES_ANIM, OBJECT_STATE_DOWN);
        }
        fxscript_start(FXSCRIPT_TABLE_6, (int)rd(PARAM(record, TELE_COMES)), NULL, self);
        wr(PARAM(record, TELE_COUNT_DOWN), TELE_GOES_TICKS);
        wr(record + REC_STATE, TELE_ARRIVING);
        break;
    case TELE_ARRIVING:
        if (foe != 0 && object_index(foe) >= 0 && object_view(object_index(foe), &v)) {
            movement_face(self, v.position);
        }
        if ((s32)rd(PARAM(record, TELE_COUNT_DOWN)) > 0) {
            wr(PARAM(record, TELE_COUNT_DOWN), rd(PARAM(record, TELE_COUNT_DOWN)) - 1);
        } else if (!combat_busy(self)) {
            native_resume((s32)object, 0, 0, 0);
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~TELE_FLAGS);
            wr(PARAM(record, TELE_COUNT_DOWN), rd(PARAM(record, TELE_EVERY)));
            wr(record + REC_STATE, TELE_WATCHES);
        }
        break;
    case STATE_STOPPING:
        record_clear(record);
        break;
    default:
        break;
    }
}

/* The parameters of variant 8, and its states. */
enum {
    TARA_FIRST_WAIT, TARA_FIGHTS_FOR, TARA_RESTS_FOR, TARA_WEAK_TO, TARA_LOOK, TARA_AFTER, TARA_TICKS, TARA_GLOW,
    TARA_MOVE, TARA_BEAT, TARA_STRUCK, TARA_LANDS, TARA_KEY, TARA_CASTS, TARA_HARM, TARA_HIT_POINTS
};
enum {
    TARA_START, TARA_WAITS, TARA_ROARS, TARA_CALMS, TARA_FIGHTS, TARA_CASTS_NOW, TARA_GATHERS, TARA_GATHERING,
    TARA_CASTING, TARA_RESTS, TARA_STOMPS, TARA_STOMPING, TARA_STOMPED, TARA_REELS, TARA_ALONE
};
#define TARA_ANIM_ROAR 128
#define TARA_ANIM_GATHER 57
#define TARA_ANIM_STOMP 58
#define TARA_BEAT_FIRST 35              /* ticks between two sounds as it gathers, 3 fewer each */
#define TARA_BEAT_LEAST 8
#define TARA_HARM_MOST 0.07             /* 0x00573BB8, 0x00573BC0: of its hit points */
#define TARA_KEY_CHARACTER 0x720000u    /* the one that drops the key: SWAMP3's */
#define TARA_HARM_CHARACTER 0xB20000u   /* the one that casts at once when harmed */
#define KINDS_ALL 0xFFu
#define TARA_SOUND_GATHER 2             /* ours: which of its sounds the originals are is not read */
#define ITEM_BRONZE_KEY 83
#define NATIVE_ITEM_AT_POINT 154
#define OBJECT_ID_KIND 0xFFFF0000u

#define STATS_STRENGTH_AI 0x08          /* the damage's measure */
#define STATS_GUARDED_AI 0x6C           /* combat.c's STATS_IMMUNE */

/* What it is weak to and guarded from. */
static void tara_guard(u32 object, u32 weak, u32 guarded, int sealed)
{
    u32 stats = rd(object + OBJECT_STATS), flags = rd(object + OBJECT_FLAGS_18);

    wr(stats + STATS_WEAK_AI, weak);
    wr(stats + STATS_GUARDED_AI, guarded);
    wr(object + OBJECT_FLAGS_18, sealed ? flags | FLAGS_18_ANIM_WAIT : flags & ~FLAGS_18_ANIM_WAIT);
}

/* Its orb's area spell (0x00515BE4), or, if it cannot, no cast. */
static int tara_cast(u32 object)
{
    u32 orb = pie_first_in_node(object, PIE_INV_ORBS), part = rd(object + OBJECT_PART_70);

    if (orb == 0 || part == 0) {
        return 0;
    }
    if (magic_orb(object) != orb) {
        pie_ready(object, orb);
    }
    return combat_cast_self(object_index(object));
}

/* silver.exe 0x00409F3C ai_variant_tarasque: it fights as its other
 * behaviours do for a time, then in turn gathers its spell, open to its
 * weakness (a blow stops it), and stomps with twice its strength. */
static void variant_tarasque(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), block = block_of(object), state = rd(record + REC_STATE);
    u32 stats = rd(object + OBJECT_STATS), weak;
    int self = object_index(object), busy = combat_busy(self), fights = 0;
    struct object_view v, h;
    float away;
    int hero;
    double harm;

    if (combat_dying(self) || stats == 0) {
        return;
    }
    switch (state) {
    case TARA_START:
        take_pending(record);
        wr(PARAM(record, TARA_MOVE), TARA_GATHERS);
        wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_FIRST_WAIT)));
        wr(record + REC_STATE, TARA_WAITS);
        break;
    case TARA_WAITS:
        if (rd(PARAM(record, TARA_TICKS)) != 0) {
            wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_TICKS)) - 1);
        } else {
            combat_play_general(self, TARA_ANIM_ROAR, OBJECT_STANDING);
            wr(record + REC_STATE, TARA_ROARS);
        }
        break;
    case TARA_ROARS:
        if (!busy) {
            wr(record + REC_STATE, TARA_CALMS);
        }
        break;
    case TARA_CALMS:
        wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_FIGHTS_FOR)));
        wr(PARAM(record, TARA_HARM), 0);
        wr(PARAM(record, TARA_HIT_POINTS), rd(stats + STATS_NOW_HIT_POINTS));
        tara_guard(object, 0, KINDS_ALL, 0);
        wr(record + REC_STATE, TARA_FIGHTS);
        fights = 1;
        break;
    case TARA_FIGHTS:
        if (rd(stats + STATS_NOW_HIT_POINTS) < rd(PARAM(record, TARA_HIT_POINTS))) {
            wr(PARAM(record, TARA_HARM), rd(PARAM(record, TARA_HARM)) + rd(PARAM(record, TARA_HIT_POINTS))
               - rd(stats + STATS_NOW_HIT_POINTS));
        }
        wr(PARAM(record, TARA_HIT_POINTS), rd(stats + STATS_NOW_HIT_POINTS));
        harm = (rd(object + OBJECT_ID) & OBJECT_ID_KIND) == TARA_HARM_CHARACTER
             ? (double)rd(PARAM(record, TARA_HARM)) / (double)SLV_MAX(rd(stats + STATS_MOST_HIT_POINTS), 1u) : 0;
        if (rd(PARAM(record, TARA_TICKS)) != 0 && harm <= TARA_HARM_MOST) {
            if (object_first_selected() < 0) {
                combat_stop(self);
                wr(record + REC_STATE, TARA_ALONE);
            } else {
                wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_TICKS)) - 1);
                fights = 1;
            }
        } else if (!busy) {
            if (harm > TARA_HARM_MOST) {
                wr(PARAM(record, TARA_MOVE), TARA_CASTS_NOW);
            }
            combat_stop(self);
            movement_forget(self);
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) | FLAGS_18_ANIM_WAIT);
            wr(record + REC_STATE, rd(PARAM(record, TARA_MOVE)));
        }
        break;
    case TARA_CASTS_NOW:
        if (!busy) {
            wr(PARAM(record, TARA_MOVE), TARA_STOMPS);
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
            tara_cast(object);
            wr(record + REC_STATE, TARA_CASTING);
        }
        break;
    case TARA_GATHERS:
        if (busy) {
            break;
        }
        slv_log("ai: %s gathers its spell\n", name_of(object));
        wr(PARAM(record, TARA_MOVE), TARA_STOMPS);
        weak = rd(PARAM(record, TARA_WEAK_TO));
        tara_guard(object, weak, ~weak, 0);
        combat_play_general(self, TARA_ANIM_GATHER, OBJECT_STANDING);
        wr(PARAM(record, TARA_TICKS), TARA_BEAT_FIRST);
        wr(PARAM(record, TARA_BEAT), TARA_BEAT_FIRST);
        wr(PARAM(record, TARA_HIT_POINTS), rd(stats + STATS_NOW_HIT_POINTS));
        if ((rd(object + OBJECT_ID) & OBJECT_ID_KIND) == TARA_KEY_CHARACTER) {
            wr(PARAM(record, TARA_CASTS), rd(PARAM(record, TARA_CASTS)) + 1);
            if ((rd(PARAM(record, TARA_CASTS)) & 1) == 0) {
                wr(PARAM(record, TARA_KEY), 1);
            }
        }
        wr(record + REC_STATE, TARA_GATHERING);
        break;
    case TARA_GATHERING:
        if (rd(object + OBJECT_STATE) == OBJECT_STATE_HIT
            || rd(stats + STATS_NOW_HIT_POINTS) < rd(PARAM(record, TARA_HIT_POINTS))) {
            slv_log("ai: %s: its spell is stopped\n", name_of(object));
            if (rd(PARAM(record, TARA_KEY)) != 0 && object_view(self, &v)) {
                u32 at = script_heap_new(12);
                int i;

                for (i = 0; at != 0 && i < 3; i++) {
                    wr(at + 4u * (u32)i, (u32)(s32)v.position[i]);
                }
                if (at != 0) {
                    script_call(NATIVE_ITEM_AT_POINT, (s32)at, ITEM_BRONZE_KEY, 0, 0);
                    script_heap_free(at);
                }
                wr(PARAM(record, TARA_KEY), 0);
            }
            wr(PARAM(record, TARA_AFTER), TARA_CALMS);
            wr(record + REC_STATE, TARA_REELS);
        } else if (busy) {
            wr(PARAM(record, TARA_BEAT), rd(PARAM(record, TARA_BEAT)) + 1);
            if ((s32)rd(PARAM(record, TARA_TICKS)) >= TARA_BEAT_LEAST
                && rd(PARAM(record, TARA_BEAT)) >= rd(PARAM(record, TARA_TICKS))) {
                script_call(NATIVE_SOUND, (s32)object, TARA_SOUND_GATHER, 0, 0);
                wr(PARAM(record, TARA_BEAT), 0);
                wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_TICKS)) - 3);
            }
        } else {
            tara_guard(object, 0, KINDS_ALL, 1);
            tara_cast(object);
            wr(record + REC_STATE, TARA_CASTING);
        }
        break;
    case TARA_CASTING:
        if (!busy) {
            wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_RESTS_FOR)));
            wr(record + REC_STATE, TARA_RESTS);
        }
        break;
    case TARA_RESTS:
        if (rd(PARAM(record, TARA_TICKS)) != 0) {
            wr(PARAM(record, TARA_TICKS), rd(PARAM(record, TARA_TICKS)) - 1);
        } else {
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
            wr(record + REC_STATE, TARA_CALMS);
        }
        break;
    case TARA_STOMPS:
        if (!busy) {
            wr(PARAM(record, TARA_MOVE), TARA_GATHERS);
            combat_play_general(self, TARA_ANIM_STOMP, OBJECT_STANDING);
            wr(record + REC_STATE, TARA_STOMPING);
        }
        break;
    case TARA_STOMPING:
        if (!busy && object_view(self, &v)) {
            wr(stats + STATS_STRENGTH_AI, rd(stats + STATS_STRENGTH_AI) * 2);
            hero = nearest_hero(v.position, &away);
            if (hero >= 0 && object_view(hero, &h)) {
                movement_face(self, h.position);
            }
            combat_move(self, COMBAT_SLOT_TURN_SLICE, hero >= 0 && object_view(hero, &h) ? h.position : v.position);
            wr(record + REC_STATE, TARA_STOMPED);
        }
        break;
    case TARA_STOMPED:
        if (!busy) {
            wr(stats + STATS_STRENGTH_AI, rd(stats + STATS_STRENGTH_AI) / 2);
            wr(object + OBJECT_FLAGS_18, rd(object + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
            wr(record + REC_STATE, TARA_CALMS);
        }
        break;
    case TARA_REELS:
        if (!busy) {
            wr(record + REC_STATE, rd(PARAM(record, TARA_AFTER)));
        }
        break;
    case TARA_ALONE:
        if (object_first_selected() >= 0) {
            wr(record + REC_STATE, TARA_CALMS);
        }
        break;
    default:
        break;
    }
    wr(block + AI_BREAK, fights ? 0 : 1);
}

/* The parameters of variant 13, and its states. */
enum { RAISE_TICKS, RAISE_WHOM };
enum {
    RAISE_START, RAISE_LOOKS, RAISE_GOES, RAISE_TURNS, RAISE_SHOWS, RAISE_CASTS, RAISE_CAST, RAISE_FLEES, RAISE_RESTS,
    RAISE_HIDDEN, RAISE_FLED, RAISE_FIGHTS, RAISE_FOUGHT
};
#define RAISE_EVERY 100
#define RAISE_FLEES_FOR 150
#define RAISE_NEAR 500.0f               /* 0x43FA0000: a hero this near sends it off */
#define RAISE_AWAY 1200.0f
#define RAISE_ANIM 96
#define RAISE_FRAME 22.0f
#define RAISE_ANIM_REST 57
#define RAISE_PARTICLES 0x0046F3B8u
#define RAISE_LIFT 40.0f                /* ours: its particles over the bone's place */
#define FLAGS_BREAKS_AI 0x01000000u     /* +0x20: what it raises (combat.c breaks) */

int ai_raiser(void)
{
    int n, index;

    for (n = 0; (index = object_enemy(n)) >= 0; n++) {
        u32 object = object_address(index);

        if (valid(object) && !combat_dying(index) && rd(block_of(object) + AI_VARIANT) == VARIANT_RAISER
            && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_RUNNING) != 0) {
            return 1;
        }
    }
    return 0;
}

/* silver.exe 0x004B16B0 ai_variant_resurrect: unseen, it keeps away from
 * the heroes and goes to raise what lies broken; once none of those is
 * left it shows itself and fights. */
static void variant_raiser(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), state = rd(record + REC_STATE), whom = rd(PARAM(record, RAISE_WHOM));
    s32 ticks = (s32)rd(PARAM(record, RAISE_TICKS)) - 1;
    int self = object_index(object), them = whom != 0 ? object_index(whom) : -1, lies = them >= 0 && combat_broken(them);
    int n, index, left = 0;
    const struct anim *a;
    struct object_view v;
    float away, frame, least = 0;

    if (combat_dying(self) || !object_view(self, &v)) {
        return;
    }
    if (state != RAISE_FOUGHT) {
        wr(block_of(object) + AI_BREAK, 1);
        wr(PARAM(record, RAISE_TICKS), (u32)ticks);
    }
    switch (state) {
    case RAISE_START:
        action_vanish(object, 0);
        wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
        wr(record + REC_STATE, RAISE_HIDDEN);
        break;
    case RAISE_HIDDEN:
    case RAISE_RESTS:
        if (ticks < 0 && !combat_busy(self)) {
            wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
            wr(record + REC_STATE, RAISE_LOOKS);
        }
        break;
    case RAISE_LOOKS:
        if (nearest_hero(v.position, &away) >= 0 && away < RAISE_NEAR && go_away(self, RAISE_AWAY)) {
            wr(PARAM(record, RAISE_TICKS), RAISE_FLEES_FOR);
            wr(record + REC_STATE, RAISE_FLED);
            break;
        }
        if (ticks >= 0) {
            break;
        }
        wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
        whom = 0;
        for (n = 0; (index = object_enemy(n)) >= 0; n++) {
            u32 other = object_address(index);

            if (index == self || !(rd(other + OBJECT_FLAGS) & FLAGS_BREAKS_AI) || (combat_dying(index) && !combat_broken(index))) {
                continue;
            }
            left++;
            if (combat_broken(index) && (whom == 0 || distance_between(object, other) < least)) {
                whom = other;
                least = distance_between(object, other);
            }
        }
        wr(PARAM(record, RAISE_WHOM), whom);
        if (left == 0) {
            wr(record + REC_STATE, RAISE_FIGHTS);
        } else if (whom != 0 && object_view(object_index(whom), &v)) {
            movement_set_run(self, 1);
            movement_walk_to(self, v.position);
            wr(record + REC_STATE, RAISE_GOES);
        }
        break;
    case RAISE_GOES:
        if (!lies) {
            wr(record + REC_STATE, RAISE_LOOKS);
        } else if (distance_between(object, whom) < RAISE_NEAR / 2 || !movement_walking(self)) {
            movement_forget(self);
            wr(record + REC_STATE, RAISE_TURNS);
        }
        break;
    case RAISE_TURNS:
        if (!lies || !object_view(them, &v)) {
            wr(record + REC_STATE, RAISE_LOOKS);
            break;
        }
        movement_face(self, v.position);
        action_appear(object, 0);
        wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
        wr(record + REC_STATE, RAISE_SHOWS);
        break;
    case RAISE_SHOWS:
        if (ticks < 0) {
            combat_play_general(self, RAISE_ANIM, OBJECT_STANDING);
            wr(record + REC_STATE, RAISE_CASTS);
        }
        break;
    case RAISE_CASTS:
        if (!lies || !object_view(them, &v)) {
            action_vanish(object, 0);
            wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
            wr(record + REC_STATE, RAISE_LOOKS);
        } else if (!combat_busy(self) || (charanim_playing(self, &a, &frame) && frame >= RAISE_FRAME)) {
            slv_log("ai: %s raises %s\n", name_of(object), name_of(whom));
            v.position[1] += RAISE_LIFT;
            psys_start(RAISE_PARTICLES, v.position, NULL, 0, 0);
            combat_mend(them);
            wr(record + REC_STATE, RAISE_CAST);
        }
        break;
    case RAISE_CAST:
        if (!combat_busy(self)) {
            action_vanish(object, 0);
            go_away(self, RAISE_AWAY);
            wr(PARAM(record, RAISE_TICKS), RAISE_FLEES_FOR);
            wr(record + REC_STATE, RAISE_FLEES);
        }
        break;
    case RAISE_FLEES:
        if (!movement_walking(self) || ticks < 0) {
            combat_play_general(self, RAISE_ANIM_REST, OBJECT_STANDING);
            wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
            wr(record + REC_STATE, RAISE_RESTS);
        }
        break;
    case RAISE_FLED:
        if (!movement_walking(self) || ticks < 0) {
            wr(PARAM(record, RAISE_TICKS), RAISE_EVERY);
            wr(record + REC_STATE, RAISE_LOOKS);
        }
        break;
    case RAISE_FIGHTS:
        action_appear(object, 0);
        start(object, BEHAVIOUR_COMBAT);
        wr(record + REC_STATE, RAISE_FOUGHT);
        break;
    default:
        break;
    }
}

/* The parameters of variant 15, and its states. */
enum { FOLLOW_REACH, FOLLOW_TICKS, FOLLOW_AGAIN };
enum { FOLLOW_START, FOLLOW_READY, FOLLOW_WAITS, FOLLOW_WALKS, FOLLOW_FACES, FOLLOW_SETS_OFF };
#define FOLLOW_REACH_FIRST 400
#define FOLLOW_EVERY 150
#define FOLLOW_SET_OFF_TICKS 20

/* silver.exe 0x004B2030 ai_variant_follow: it goes after its leader (AI
 * +0x10) when they walk or are farther than twice parameter 0, running
 * past three times it, and turns to them there. Not done: its use of
 * 0x0048F36C (movement +0x344, flags +0x1C bit 0x01000000). */
static void variant_follow(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT), leader = rd(block_of(object) + AI_LEADER);
    s32 ticks = (s32)rd(PARAM(record, FOLLOW_TICKS));
    int self = object_index(object), mode = control_mode();
    float reach = (float)(s32)rd(PARAM(record, FOLLOW_REACH)), away;
    u32 lstate;
    struct object_view l, v;

    if (mode == CONTROL_DIALOG || mode == CONTROL_2 || combat_dying(self)) {
        return;
    }
    if (leader == 0 || object_index(leader) < 0 || !object_view(object_index(leader), &l) || !object_view(self, &v)) {
        if (rd(record + REC_STATE) == FOLLOW_START) {
            wr(PARAM(record, FOLLOW_REACH), FOLLOW_REACH_FIRST);
            wr(PARAM(record, FOLLOW_TICKS), FOLLOW_EVERY);
        }
        wr(record + REC_STATE, FOLLOW_READY);
        return;
    }
    lstate = rd(leader + OBJECT_STATE);
    away = distance_between(object, leader);
    switch (rd(record + REC_STATE)) {
    case FOLLOW_START:
        wr(PARAM(record, FOLLOW_REACH), FOLLOW_REACH_FIRST);
        wr(PARAM(record, FOLLOW_TICKS), FOLLOW_EVERY);
        wr(record + REC_STATE, FOLLOW_READY);
        break;
    case FOLLOW_READY:
        wr(record + REC_STATE, FOLLOW_WAITS);
        break;
    case FOLLOW_WAITS:
        wr(PARAM(record, FOLLOW_TICKS), (u32)(ticks - 1));
        if (ticks > 0 && rd(PARAM(record, FOLLOW_AGAIN)) == 0) {
            break;
        }
        wr(PARAM(record, FOLLOW_AGAIN), 0);
        if (lstate == STATE_WALKING || lstate == STATE_RUNNING || away > 2 * reach) {
            movement_set_run(self, away > 3 * reach || lstate == STATE_RUNNING);
            wr(PARAM(record, FOLLOW_TICKS), FOLLOW_SET_OFF_TICKS);
            wr(record + REC_STATE, FOLLOW_SETS_OFF);
        } else {
            wr(PARAM(record, FOLLOW_TICKS), FOLLOW_EVERY);
        }
        break;
    case FOLLOW_SETS_OFF:
        wr(PARAM(record, FOLLOW_TICKS), (u32)(ticks - 1));
        if (ticks <= 0) {
            if (away > reach) {
                int i;

                for (i = 0; i < 3; i++) {       /* 0x00486C68: near them, not on them */
                    l.position[i] += (v.position[i] - l.position[i]) / away * reach / 2;
                }
                movement_walk_to(self, l.position);
            }
            wr(PARAM(record, FOLLOW_TICKS), FOLLOW_EVERY);
            wr(record + REC_STATE, FOLLOW_WALKS);
        }
        break;
    case FOLLOW_WALKS:
        wr(PARAM(record, FOLLOW_TICKS), (u32)(ticks - 1));
        if (!movement_walking(self)) {
            movement_face(self, l.position);
            wr(record + REC_STATE, FOLLOW_READY);
        } else if (ticks <= 0) {
            wr(PARAM(record, FOLLOW_AGAIN), 1);
            wr(record + REC_STATE, FOLLOW_WAITS);
        }
        break;
    default:
        break;
    }
}

/* silver.exe 0x00495240: variant 7, Maim by Silver's orb. Once: no
 * target, and only blades and what is blunt hurt it. */
#define VARIANT_MAIM 7
#define STATS_IMMUNE_AI 0x6C            /* combat.c's STATS_IMMUNE */
#define MAIM_HURT_BY 0x00380000u        /* 0x0049529B, the kinds of the weapons in the hand */
static void variant_maim(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_FIGHT);

    if (rd(record + REC_STATE) == 0) {
        take_pending(record);
        wr(block_of(object) + AI_TARGET, 0);
        movement_forget(object_index(object));
        wr(record + REC_STATE, 1);
        wr(rd(object + OBJECT_STATS) + STATS_IMMUNE_AI, ~MAIM_HURT_BY);
    }
}

int ai_fights_alone(u32 object)
{
    if (silvorb_is(object)) {
        return 1;
    }
    return valid(object) && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_RUNNING)
        && (rd(block_of(object) + AI_VARIANT) == VARIANT_DEMON || rd(block_of(object) + AI_VARIANT) == VARIANT_FIRE
            || (rd(block_of(object) + AI_VARIANT) == VARIANT_APOCALYPSE
                && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_STATE) != APOC_FIGHT)
            || rd(block_of(object) + AI_VARIANT) == VARIANT_REND
            || (rd(block_of(object) + AI_VARIANT) == VARIANT_RAISER
                && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_STATE) != RAISE_FOUGHT)
            || (rd(block_of(object) + AI_VARIANT) == VARIANT_TARASQUE
                && rd(record_of(object, BEHAVIOUR_FIGHT) + REC_STATE) != TARA_FIGHTS));
}

/* silver.exe 0x0048DB54: behaviour 2, the variant's routine. */
static void behaviour_fight(u32 object)
{
    u32 variant = rd(block_of(object) + AI_VARIANT);
    static u8 s_variant_missing[VARIANTS];   /* ours: logged once */

    if (variant == VARIANT_COMPANION) {
        variant_companion(object, 0);
    } else if (variant == VARIANT_HERO) {
        variant_hero(object);
    } else if (variant == VARIANT_DEMON) {
        variant_demon(object);
    } else if (variant == VARIANT_HOUND) {
        variant_hound(object);
    } else if (variant == VARIANT_ANGUS) {
        variant_angus(object);
    } else if (variant == VARIANT_DRAGADE) {
        variant_dragade(object);
    } else if (variant == VARIANT_FIRE) {
        variant_fire(object);
    } else if (variant == VARIANT_DRACO) {
        variant_draco(object);
    } else if (variant == VARIANT_APOCALYPSE) {
        variant_apocalypse(object);
    } else if (variant == VARIANT_REND) {
        variant_rend(object);
    } else if (variant == VARIANT_TELEPORT) {
        variant_teleport(object);
    } else if (variant == VARIANT_TARASQUE) {
        variant_tarasque(object);
    } else if (variant == VARIANT_RAISER) {
        variant_raiser(object);
    } else if (variant == VARIANT_FOLLOW) {
        variant_follow(object);
    } else if (variant == VARIANT_MAIM) {
        variant_maim(object);
    } else if (variant < VARIANTS && !s_variant_missing[variant]) {
        s_variant_missing[variant] = 1;
        slv_log("ai: %s: behaviour 2's variant %u is not done yet\n", name_of(object), (unsigned)variant);
    }
}

/* silver.exe 0x0048D0E8 ai_set_variant: f83(character, variant),
 * behaviour 2's routine (record 2 running), run once now. */
static s32 native_variant(s32 object, s32 variant, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    if (variant < 0 || variant >= VARIANTS) {
        slv_log("Invalid Variant %d\n", (int)variant);
        return 0;
    }
    wr(record_of((u32)object, BEHAVIOUR_FIGHT) + REC_RUNNING, 1);
    wr(block_of((u32)object) + AI_VARIANT, (u32)variant);
    run_behaviour((u32)object, BEHAVIOUR_FIGHT);
    return 0;
}

static s32 native_pause(s32 object, s32 mask, s32 c, s32 d);

/* silver.exe 0x004C593C char_follow: f305(character, leader), the
 * leader it follows (AI +0x10). */
static s32 native_follow(s32 object, s32 leader, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (!valid((u32)object) || !valid((u32)leader)) {
        return 0;
    }
    wr(block_of((u32)object) + AI_LEADER, (u32)leader);
    return 0;
}

/* silver.exe 0x00491BA8: f201(), engine function 1 with every
 * behaviour on each enemy. */
static s32 native_pause_enemies(s32 a, s32 b, s32 c, s32 d)
{
    int n, index;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (n = 0; (index = object_enemy(n)) >= 0; n++) {
        native_pause((s32)object_address(index), (s32)PAUSE_ALL, 0, 0);
    }
    return 0;
}

/* silver.exe 0x00491BF4: f218(), engine function 2 on each enemy. */
static s32 native_resume_enemies(s32 a, s32 b, s32 c, s32 d)
{
    int n, index;

    (void)a;
    (void)b;
    (void)c;
    (void)d;
    for (n = 0; (index = object_enemy(n)) >= 0; n++) {
        script_call(NATIVE_RESUME, (s32)object_address(index), 0, 0, 0);
    }
    return 0;
}

/* silver.exe 0x004C57E4 char_unfollow: f304(character), it follows no
 * one: no leader (AI +0x10), no target (part +0x70's +0x04 and +0x0C),
 * movement mode 0. */
static s32 native_unfollow(s32 object, s32 b, s32 c, s32 d)
{
    u32 part, move;

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    wr(block_of((u32)object) + AI_LEADER, 0);
    if ((part = rd((u32)object + OBJECT_PART_70)) != 0) {
        wr(part + PART_70_TARGET, 0);
        wr(part + PART_70_FOLLOW_KIND, 0);
    }
    if ((move = rd((u32)object + OBJECT_PART_7C)) != 0) {
        wr(move + MOVE_MODE, 0);
    }
    return 0;
}

/* silver.exe 0x0048DB70 (its AI part): behaviour 2's variant, {variant,
 * level, {parameter, value} to -1} or -1, then the behaviours, {behaviour,
 * level, {parameter, value} to -1} to -1. Each starts, or, when `held`,
 * waits paused for engine function 2. The variant starts as engine
 * function 83 does (0x0048D0E8). */
u32 ai_template(u32 object, u32 at, int held)
{
    u32 block = block_of(object), word;

    if (!valid(object)) {
        return at;
    }
    if ((s32)(word = rd(at)) != -1) {
        u32 record = record_of(object, BEHAVIOUR_FIGHT);

        at += 4;
        wr(record + REC_LEVEL, rd(at));
        for (at += 4; (s32)rd(at) != -1; at += 8) {
            native_set_param((s32)object, BEHAVIOUR_FIGHT, (s32)rd(at), (s32)rd(at + 4));
        }
        wr(block + AI_VARIANT, word);
        if (held) {
            wr(block + AI_PAUSED, rd(block + AI_PAUSED) | 1u << BEHAVIOUR_FIGHT);
        } else {
            native_variant((s32)object, (s32)word, 0, 0);
        }
    }
    for (at += 4; (s32)(word = rd(at)) != -1;) {
        if (!valid_fn((s32)word)) {
            break;
        }
        wr(record_of(object, (int)word) + REC_LEVEL, rd(at + 4));
        for (at += 8; (s32)rd(at) != -1; at += 8) {
            native_set_param((s32)object, (s32)word, (s32)rd(at), (s32)rd(at + 4));
        }
        at += 4;
        if (held) {
            wr(block + AI_PAUSED, rd(block + AI_PAUSED) | 1u << word);
        } else {
            start(object, (int)word);
        }
    }
    return at + 4;
}

/* The foe behaviour 0 chose, 0 for none. */
u32 ai_target(u32 object)
{
    return valid(object) ? rd(block_of(object) + AI_TARGET) : 0;
}

void ai_set_target(u32 object, u32 target)
{
    if (valid(object)) {
        wr(block_of(object) + AI_TARGET, target);
    }
}

/* silver.exe 0x0051203C */
u32 ai_running_mask(u32 object)
{
    u32 block, mask = 0;
    int fn;

    if (!valid(object)) {
        return 0;
    }
    block = block_of(object);
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        if (rd(record_of(object, fn) + REC_RUNNING) != 0) {
            mask |= 1u << fn;
        }
    }
    return mask | rd(block + AI_PAUSED);
}

/* silver.exe 0x0050F1CD: behaviour 1 at level 2 with parameter 0, then
 * started, or paused when the AI is off. */
#define GENERATED_BEHAVIOUR 1
#define GENERATED_LEVEL 2
#define GENERATED_PARAM 0
void ai_generated(u32 object, s32 value)
{
    if (!valid(object)) {
        return;
    }
    native_set_level((s32)object, GENERATED_BEHAVIOUR, GENERATED_LEVEL, 0);
    native_set_param((s32)object, GENERATED_BEHAVIOUR, GENERATED_PARAM, value);
    if (rd(block_of(object) + AI_ON) == 0) {
        wr(block_of(object) + AI_PAUSED, rd(block_of(object) + AI_PAUSED) | 1u << GENERATED_BEHAVIOUR);
    } else {
        start(object, GENERATED_BEHAVIOUR);
    }
}

/* Engine function 136 (silver.exe 0x00499C9C): f136(object), whether it
 * senses a foe. */
static s32 native_senses(s32 object, s32 b, s32 c, s32 d)
{
    int self = object_index((u32)object);

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object) || self < 0) {
        return 0;
    }
    return s_sense[self].object == (u32)object && s_sense[self].count > 0;
}

/* A behaviour not done yet. */
static void behaviour_missing(u32 object)
{
    u32 fn = rd(block_of(object) + AI_CURRENT);

    if (fn < AI_BEHAVIOURS && s_missing[fn]++ == 0) {
        slv_log("ai: %s: behaviour %u not done yet\n", name_of(object), (unsigned)fn);
    }
}

/* ---- behaviour 1: the group ---- */

/* Behaviour 1's record (0x0049C1C4): its parameters. The original also
 * keeps three lists there (+0x18 the members, +0x1C the foes they
 * sense, +0x28 the levels it changed); ours finds the members when it
 * needs them and keeps the levels in s_group. */
#define BEHAVIOUR_GROUP 1
#define BEHAVIOUR_3 3                   /* AI +0x258: running, it keeps a lone group going */
#define REC1_GROUP REC_PARAMS           /* parameter 0: the group's number */
#define REC1_LEADER (REC_PARAMS + 0x04) /* the member that shares out the foes */
#define REC1_ALONE (REC_PARAMS + 0x10)  /* the last one, and no generator to send more */
#define REC1_NEW (REC_PARAMS + 0x14)    /* set as a new group starts; a lone one stays */
#define REC1_SHARE_LEVEL (REC_PARAMS + 0x1C) /* its level goes to behaviour 7, 9 or 8 */
#define REC1_DONE (REC_PARAMS + 0x20)   /* the whole group stopped */
#define GROUP_MEMBERS_MAX OBJECT_VIEW_MAX

static struct {
    int saved;                          /* a level was saved (0x0049BFBC) */
    int fn;
    u32 level;
} s_group[OBJECT_VIEW_MAX];

static int in_group(u32 object, u32 group)
{
    u32 record = record_of(object, BEHAVIOUR_GROUP);

    return valid(object) && rd(record + REC_RUNNING) != 0 && rd(record + REC1_GROUP) == group;
}

/* The enemies (ENEMY_L, in order) running behaviour 1 in `group`. */
static int group_members(u32 group, u32 *out)
{
    int n, count = 0, index;

    for (n = 0; (index = object_enemy(n)) >= 0 && count < GROUP_MEMBERS_MAX; n++) {
        u32 object = object_address(index);

        if (in_group(object, group)) {
            out[count++] = object;
        }
    }
    return count;
}

/* silver.exe 0x0049BEDC: the leader another member of the group has. */
static u32 group_leader(u32 self, u32 group)
{
    int n, index;

    for (n = 0; (index = object_enemy(n)) >= 0; n++) {
        u32 object = object_address(index);

        if (object != self && in_group(object, group)) {
            return rd(record_of(object, BEHAVIOUR_GROUP) + REC1_LEADER);
        }
    }
    return 0;
}

/* silver.exe 0x0049B91C: the members follow `leader`. A lone member that
 * was not new, with no generator sending more, is the last. */
static void group_gather(u32 leader, u32 group)
{
    u32 members[GROUP_MEMBERS_MAX], record = record_of(leader, BEHAVIOUR_GROUP);
    int count = group_members(group, members), i;

    for (i = 0; i < count; i++) {
        u32 r = record_of(members[i], BEHAVIOUR_GROUP);

        wr(r + REC1_LEADER, leader);
        wr(r + REC1_ALONE, 0);
    }
    if (count != 1) {
        wr(record + REC1_NEW, 0);
    } else if (rd(record + REC1_NEW) == 0 && generate_group_done((s32)group)) {
        wr(record + REC1_ALONE, 1);
    }
}

/* How many members before `member` (in order) fight `foe` (0x0049BCA4). */
static int fighting_before(const u32 *members, int count, u32 member, u32 foe)
{
    int i, n = 0;

    for (i = 0; i < count && members[i] != member; i++) {
        if (rd(block_of(members[i]) + AI_TARGET) == foe) {
            n++;
        }
    }
    return n;
}

/* silver.exe 0x0049BD20: each member, in order, takes the foe it senses
 * (nearest first) that the fewest members before it fight. The pool of
 * every member's foes (0x0049BAAC) is not kept: nothing ours reads it. */
static void group_share_foes(u32 leader)
{
    u32 members[GROUP_MEMBERS_MAX], group = rd(record_of(leader, BEHAVIOUR_GROUP) + REC1_GROUP);
    int count = group_members(group, members), i, j;

    for (i = 0; i < count; i++) {
        int self = object_index(members[i]), least = 0x7FFFFFFF;
        u32 best = 0;

        if (self < 0 || self >= OBJECT_VIEW_MAX || s_sense[self].object != members[i]) {
            continue;
        }
        for (j = 0; j < s_sense[self].count && least != 0; j++) {
            int n = fighting_before(members, count, members[i], s_sense[self].seen[j]);

            if (n < least) {
                least = n;
                best = s_sense[self].seen[j];
            }
        }
        if (best != 0) {
            wr(block_of(members[i]) + AI_TARGET, best);
        }
    }
}

/* silver.exe 0x0049C018: behaviour 1's level goes to the first of
 * behaviours 7, 9 and 8 running, its own saved once. The original's
 * check (0x0049BFBC) answers whether any level is saved, so only one
 * ever is. */
static void group_share_level(u32 object)
{
    static const int fns[] = { BEHAVIOUR_COMBAT, BEHAVIOUR_9, BEHAVIOUR_8 };
    int self = object_index(object), i;
    u32 level = rd(record_of(object, BEHAVIOUR_GROUP) + REC_LEVEL);

    if (self < 0 || self >= OBJECT_VIEW_MAX) {
        return;
    }
    for (i = 0; i < 3; i++) {
        u32 record = record_of(object, fns[i]);

        if (rd(record + REC_RUNNING) != 0 && !s_group[self].saved) {
            s_group[self].saved = 1;
            s_group[self].fn = fns[i];
            s_group[self].level = rd(record + REC_LEVEL);
            wr(record + REC_LEVEL, level);
        }
    }
}

/* silver.exe 0x0049C564: every member of the group is done. */
static void group_done(u32 group)
{
    int i;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 object = object_address(i);

        if (object != 0 && (rd(object + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER) && in_group(object, group)) {
            wr(record_of(object, BEHAVIOUR_GROUP) + REC1_DONE, 1);
        }
    }
}

/* silver.exe 0x0049C1C4: behaviour 1, a group of enemies (parameter 0
 * its number; generators give theirs, ai_generated). The leader shares
 * out the foes each tick; a leader gone, the member that sees it takes
 * over. The last one alone, with no generator sending more and
 * behaviour 3 not running, stops it ("Disable group"). */
static void behaviour_group(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_GROUP), group = rd(record + REC1_GROUP);
    u32 state = rd(record + REC_STATE), leader;
    int self = object_index(object);

    if (state == 0) {
        take_pending(record);
        group = rd(record + REC1_GROUP);
        leader = group_leader(object, group);
        if (leader == 0) {
            wr(record + REC1_LEADER, object);
            wr(record + REC1_NEW, 1);
            group_gather(object, group);
        } else {
            wr(record + REC1_LEADER, leader);
            group_gather(leader, group);
        }
        wr(record + REC1_DONE, 0);
        wr(record + REC1_SHARE_LEVEL, 0);
        if (self >= 0 && self < OBJECT_VIEW_MAX) {
            s_group[self].saved = 0;
        }
        wr(record + REC_STATE, 1);
    } else if (state == STATE_STOPPING) {
        slv_log("Disable group\n");
        wr(record + REC_STATE, 0);
        wr(record + REC_RUNNING, 0);
        if (rd(record + REC1_DONE) == 0) {
            u32 members[GROUP_MEMBERS_MAX];
            int count = group_members(group, members);

            if (rd(record + REC1_ALONE) != 0 || count == 0) {
                wr(record + REC1_DONE, 1);
                group_done(group);
            } else if (rd(record + REC1_LEADER) == object) {
                wr(record + REC1_LEADER, members[0]);
                group_gather(members[0], group);
            }
        }
        if (self >= 0 && self < OBJECT_VIEW_MAX && s_group[self].saved) {    /* 0x0049C160 */
            wr(record_of(object, s_group[self].fn) + REC_LEVEL, s_group[self].level);
            s_group[self].saved = 0;
        }
    } else if (state == 1) {
        if (rd(record + REC1_SHARE_LEVEL) != 0) {
            group_share_level(object);
        }
        leader = rd(record + REC1_LEADER);
        if (leader == 0 || object_index(leader) < 0 || !(rd(leader + OBJECT_FLAGS) & OBJECT_FLAG_ENEMY)) {
            if (leader != 0) {
                wr(record + REC1_NEW, 0);
            }
            wr(record + REC1_LEADER, object);
            group_gather(object, group);
            group_share_foes(object);
        } else if (leader == object) {
            group_gather(object, group);
            group_share_foes(object);
            if (rd(record + REC1_ALONE) != 0
                && rd(record_of(object, BEHAVIOUR_3) + REC_RUNNING) == 0) {
                wr(record + REC_STATE, STATE_STOPPING);
            }
        }
    }
}

/* silver.exe 0x004AFD50 (ai_missl.c): behaviour 9, who shoots: a bow, a
 * wand, magic or what is thrown (state 4, by the weapon's kind:
 * 0x004CE528, 0x004D16B4, 0x004CE0F0, 0x004D1EA0) at its target (AI
 * +0x9E4; the character that hits it, part +0x70 +4, becomes it), from
 * its perches: parameter 5 their points, 6 how many. Every run sets AI
 * +0x40 (no later behaviour); state 1 waits for a target, clearing
 * +0x40 while there is none. An enemy on it holds the doors
 * (0x004BA578). Ours: our combat shoots (combat.c) from where it is.
 * Not done: the walk to a better perch or away from who comes near
 * (states 6, 11, 12: 0x004B0B58, 0x004B0A74), and the way out of state
 * 15 (movement +0x348). */
static void behaviour_shoot(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_9), block = block_of(object);
    u32 part = rd(object + OBJECT_PART_70), state = rd(record + REC_STATE);
    u32 attacked = part != 0 ? rd(part + PART_70_TARGET) : 0, target;
    int self = object_index(object);

    if (combat_dying(self)) {
        return;
    }
    if (attacked != 0 && (rd(attacked + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER) && attacked != rd(block + AI_TARGET)) {
        wr(block + AI_TARGET, attacked);
    }
    target = rd(block + AI_TARGET);
    wr(block + AI_BREAK, 1);
    switch (state) {
    case 0:
        take_pending(record);
        wr(record + REC_STATE, SHOOT_WAIT);
        break;
    case SHOOT_WAIT:
        if (target != 0 && object_index(target) >= 0) {
            combat_fight(self, object_index(target));
            wr(record + REC_STATE, SHOOT_CHOOSE);
        } else {
            wr(block + AI_BREAK, 0);
        }
        break;
    case SHOOT_CHOOSE:
        if (target == 0 || object_index(target) < 0 || combat_dying(object_index(target))) {
            combat_stop(self);
            wr(record + REC_STATE, SHOOT_WAIT);
        } else if (!combat_fighting(self)) {
            combat_fight(self, object_index(target));
        }
        break;
    case STATE_STOPPING:
        combat_stop(self);
        record_clear(record);
        break;
    default:
        break;
    }
}

/* silver.exe 0x0049F86C: behaviour 8, a flier's attack. Every run with
 * a target sets AI +0x40; one it no longer senses (0x00499920) sends it
 * to state 4. State 1 waits for a target; 2 flies to a point near it
 * (0x00486800, within 8 times its reach, at the height of the target's
 * bone 0x1C, by engine function 198's flight 0x00488080); 3 on attack
 * and climb again (states 3 to 7). Ours: it flies to the target, then
 * our combat fights it (combat.c). */
static void behaviour_swoop(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_8), block = block_of(object);
    u32 state = rd(record + REC_STATE), target = rd(block + AI_TARGET);
    int self = object_index(object), them = target != 0 ? object_index(target) : -1;
    struct object_view t;

    if (combat_dying(self)) {
        return;
    }
    if (state != 0 && state != STATE_STOPPING) {
        wr(block + AI_BREAK, them >= 0 ? 1 : 0);
    }
    switch (state) {
    case 0:
        take_pending(record);
        wr(record + REC_STATE, SWOOP_WAIT);
        break;
    case SWOOP_WAIT:
        if (them >= 0) {
            wr(record + REC_STATE, SWOOP_FLY);
        }
        break;
    case SWOOP_FLY:
        if (them < 0 || combat_dying(them) || !object_view(them, &t)) {
            wr(record + REC_STATE, SWOOP_WAIT);
        } else {
            movement_fly_to(self, t.position);
            wr(record + REC_STATE, SWOOP_STRIKE);
        }
        break;
    case SWOOP_STRIKE:
        if (them < 0 || combat_dying(them)) {
            combat_stop(self);
            wr(record + REC_STATE, SWOOP_WAIT);
        } else if (!movement_flying(self) && !combat_fighting(self)) {
            combat_fight(self, them);
        }
        break;
    case STATE_STOPPING:
        combat_stop(self);
        record_clear(record);
        break;
    default:
        break;
    }
}

/* silver.exe 0x0040DCB0 (ai_strat.c): behaviour 4, one with a weapon
 * for afar and one for close by: farther than its statistics' +0x98 it
 * shoots (behaviour 9), nearer than +0x94 it draws the other and fights
 * (7). Parameters 3 and 4 set the two. Ours changes the weapon at once
 * (pie_ready), without the original's states 5 and 7, which wait. */
#define SWAP_CHOOSE 1
#define SWAP_AFAR 2
#define SWAP_CLOSE 3
#define SWAP_FAR (REC_PARAMS + 0x0C)
#define SWAP_NEAR (REC_PARAMS + 0x10)
#define STATS_SWAP_NEAR 0x94
#define STATS_SWAP_FAR 0x98
static void swap_to(u32 object, u32 item, int on, int off)
{
    if (item != 0) {
        pie_ready(object, item);
    }
    combat_stop(object_index(object));
    wr(record_of(object, off) + REC_RUNNING, 0);
    wr(record_of(object, on) + REC_RUNNING, 1);
}

static void behaviour_swap(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_SWAP), st = rd(object + OBJECT_STATS), target;
    u32 state = rd(record + REC_STATE), afar;
    int self = object_index(object), them;
    struct object_view v, t;
    float dx, dz, d;

    if (state == STATE_STOPPING) {
        record_clear(record);
        return;
    }
    if (state == 0) {
        take_pending(record);
        if (st != 0 && rd(record + SWAP_NEAR) != 0) {
            wr(st + STATS_SWAP_NEAR, rd(record + SWAP_NEAR));
        }
        if (st != 0 && rd(record + SWAP_FAR) != 0) {
            wr(st + STATS_SWAP_FAR, rd(record + SWAP_FAR));
        }
        wr(record + REC_STATE, SWAP_CHOOSE);
        return;
    }
    afar = pie_first_in_node(object, PIE_INV_ORBS);
    if (afar == 0) {
        afar = pie_first_in_node(object, PIE_RANGED);
    }
    if (state == SWAP_CHOOSE) {
        if (rd(record_of(object, BEHAVIOUR_COMBAT) + REC_RUNNING) == 0
            || rd(record_of(object, BEHAVIOUR_9) + REC_RUNNING) == 0) {
            return;
        }
        if (afar == 0) {
            slv_log("No Ranged Weapon\n");
            wr(record_of(object, BEHAVIOUR_9) + REC_RUNNING, 0);
            record_clear(record);
            return;
        }
        swap_to(object, afar, BEHAVIOUR_9, BEHAVIOUR_COMBAT);
        wr(record + REC_STATE, SWAP_AFAR);
        return;
    }
    target = rd(block_of(object) + AI_TARGET);
    them = target != 0 ? object_index(target) : -1;
    if (them < 0 || st == 0 || combat_busy(self) || !object_view(self, &v) || !object_view(them, &t)) {
        return;
    }
    dx = t.position[0] - v.position[0];
    dz = t.position[2] - v.position[2];
    d = sqrtf(dx * dx + dz * dz);
    if (state == SWAP_AFAR && d < (float)(s32)rd(st + STATS_SWAP_NEAR)) {
        swap_to(object, pie_first_in_node(object, PIE_SWORDS), BEHAVIOUR_COMBAT, BEHAVIOUR_9);
        wr(record + REC_STATE, SWAP_CLOSE);
    } else if (state == SWAP_CLOSE && afar != 0 && d > (float)(s32)rd(st + STATS_SWAP_FAR)) {
        swap_to(object, afar, BEHAVIOUR_9, BEHAVIOUR_COMBAT);
        wr(record + REC_STATE, SWAP_AFAR);
    }
}

/* silver.exe 0x004A85A0 (ai_guard.c): behaviour 5, a guard: a foe it
 * senses within parameter 2 (1500) it faces and challenges, and the
 * behaviours after this one wait (AI +0x40) until the foe comes within
 * parameter 3 (700); then they have it. Not done: parameters 0 and 1
 * (a word 3 and a character whose death ends it). */
#define GUARD_WATCH 1
#define GUARD_FACE 2
#define GUARD_WEIGH 3
#define GUARD_CHALLENGE 4
#define GUARD_LETS_GO 5
#define GUARD_FAR (REC_PARAMS + 0x08)
#define GUARD_NEAR (REC_PARAMS + 0x0C)
#define GUARD_FAR_FIRST 1500.0f
#define GUARD_NEAR_FIRST 700.0f
#define GEN_CHALLENGE 114
static void behaviour_guard(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_GUARD), block = block_of(object), state = rd(record + REC_STATE);
    u32 foe = rd(block + AI_NEAREST);
    float far_off = (float)(s32)rd(record + GUARD_FAR), near_by = (float)(s32)rd(record + GUARD_NEAR), dx, dz, d;
    int self = object_index(object), them = foe != 0 ? object_index(foe) : -1;
    struct object_view v, t;

    if (state == STATE_STOPPING) {
        record_clear(record);
        return;
    }
    if (state == 0) {
        take_pending(record);
        wr(record + REC_STATE, GUARD_WATCH);
        wr(block + AI_BREAK, 1);
        return;
    }
    if (them < 0 || !object_view(self, &v) || !object_view(them, &t)) {
        wr(record + REC_STATE, GUARD_WATCH);
        return;
    }
    far_off = far_off != 0 ? far_off : GUARD_FAR_FIRST;
    near_by = near_by != 0 ? near_by : GUARD_NEAR_FIRST;
    dx = t.position[0] - v.position[0];
    dz = t.position[2] - v.position[2];
    d = sqrtf(dx * dx + dz * dz);
    wr(block + AI_BREAK, 1);
    switch (state) {
    case GUARD_WATCH:
        wr(record + REC_STATE, GUARD_FACE);
        break;
    case GUARD_FACE:
        if (rd(object + OBJECT_STATE) == OBJECT_STANDING) {
            movement_face(self, t.position);
            wr(record + REC_STATE, GUARD_WEIGH);
        }
        break;
    case GUARD_WEIGH:
    case GUARD_CHALLENGE:
        if (rd(object + OBJECT_STATE) != OBJECT_STANDING) {
            break;
        }
        if (d < near_by) {
            wr(record + REC_STATE, GUARD_LETS_GO);
        } else if (d >= far_off) {
            wr(record + REC_STATE, GUARD_WATCH);
        } else if (state == GUARD_WEIGH) {
            combat_play_general(self, GEN_CHALLENGE, STATE_GUARD);
            wr(record + REC_STATE, GUARD_CHALLENGE);
        }
        break;
    default:
        break;
    }
    if (rd(record + REC_STATE) == GUARD_LETS_GO) {
        wr(block + AI_BREAK, 0);
    }
}

/* silver.exe 0x00495A60: behaviour 6, one with an orb: when a foe is
 * near it casts the orb's area spell (0x00515BE4), at most every
 * parameter 6 ticks (300). Its reach is parameter 2, else by the level
 * (parameter 1, 2 at first). Ours casts at the orb's own level. */
#define AREA_READY 1
#define AREA_WAITS 2
#define AREA_CASTS 3
#define AREA_LEVEL (REC_PARAMS + 0x04)
#define AREA_REACH (REC_PARAMS + 0x08)
#define AREA_COUNT_DOWN (REC_PARAMS + 0x0C)
#define AREA_EVERY (REC_PARAMS + 0x18)
#define AREA_LEVEL_FIRST 2
#define AREA_EVERY_FIRST 300
static int foes_within(int self, u32 object, float reach)
{
    struct object_view v, t;
    int i, count = 0;

    if (!object_view(self, &v)) {
        return 0;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 other = object_address(i);
        float dx, dz;

        if (other == 0 || i == self || combat_dying(i) || !combat_foes(object, other) || !object_view(i, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        count += dx * dx + dz * dz < reach * reach;
    }
    return count;
}

static void behaviour_area(u32 object)
{
    static const u32 REACH[] = { 600, 400, 600, 800 };
    u32 record = record_of(object, BEHAVIOUR_AREA), state = rd(record + REC_STATE), level;
    int self = object_index(object);

    if (state == STATE_STOPPING) {
        record_clear(record);
        return;
    }
    switch (state) {
    case 0:
        level = AREA_LEVEL_FIRST;
        wr(record + AREA_LEVEL, level);
        wr(record + AREA_REACH, REACH[level]);
        wr(record + AREA_EVERY, AREA_EVERY_FIRST);
        take_pending(record);
        wr(record + AREA_COUNT_DOWN, rd(record + AREA_EVERY));
        wr(record + REC_STATE, AREA_READY);
        break;
    case AREA_READY:
        if (magic_orb(object) != 0) {
            wr(record + REC_STATE, AREA_WAITS);
        }
        break;
    case AREA_WAITS:
        if ((s32)rd(record + AREA_COUNT_DOWN) > 0) {
            wr(record + AREA_COUNT_DOWN, rd(record + AREA_COUNT_DOWN) - 1);
        } else if (rd(object + OBJECT_STATE) == OBJECT_STANDING && !combat_busy(self)
                   && foes_within(self, object, (float)(s32)rd(record + AREA_REACH)) > 0) {
            wr(record + AREA_COUNT_DOWN, rd(record + AREA_EVERY));
            if (combat_cast_self(self)) {
                wr(record + REC_STATE, AREA_CASTS);
            }
        }
        break;
    case AREA_CASTS:
        if (rd(object + OBJECT_STATE) == OBJECT_STANDING) {
            wr(record + REC_STATE, AREA_WAITS);
        }
        break;
    default:
        break;
    }
    if (rd(record + REC_STATE) == AREA_CASTS) {
        wr(block_of(object) + AI_BREAK, 1);
    }
}

/* silver.exe 0x0049CC80 (ai_bored.c): behaviour 11, one that stands a
 * while plays one of three animations at times. The numbers are part
 * +0x7C's +0xE4 to +0xEC, which 0x0040E8E7 sets for a hero: ours takes
 * them for all. */
#define BORED_CHANCE 30
#define BORED_WAIT 360
#define BORED_SPREAD 120
#define BORED_FIRST 57                  /* general animations 57 to 59 */
#define BORED_ANIMS 3
#define BORED_START 1
#define BORED_STANDS 2
#define BORED_PLAYS 3
#define REC11_WAIT (REC_PARAMS + 0x10)
#define STATE_BORED 9
static void behaviour_bored(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_BORED), state = rd(record + REC_STATE), left;
    int self = object_index(object);

    if (state == STATE_STOPPING) {
        record_clear(record);
        return;
    }
    if (control_mode() != CONTROL_USER || combat_dying(self)) {
        return;
    }
    switch (state) {
    case 0:
        take_pending(record);
        wr(record + REC_STATE, BORED_START);
        break;
    case BORED_START:
        wr(record + REC11_WAIT, (u32)(clock_random_range(0, 4 * BORED_SPREAD) - BORED_SPREAD + BORED_WAIT));
        wr(record + REC_STATE, BORED_STANDS);
        break;
    case BORED_STANDS:
        if (rd(object + OBJECT_STATE) != OBJECT_STANDING) {
            break;
        }
        left = rd(record + REC11_WAIT) - 1;
        wr(record + REC11_WAIT, left);
        if (left != 0) {
            break;
        }
        wr(record + REC_STATE, BORED_START);
        if (clock_random_range(0, 101) <= BORED_CHANCE && !combat_fighting(self) && !combat_busy(self)
            && combat_play_general(self, BORED_FIRST + (int)clock_random_range(0, BORED_ANIMS), STATE_BORED)) {
            wr(record + REC_STATE, BORED_PLAYS);
        }
        break;
    case BORED_PLAYS:
        if (rd(object + OBJECT_STATE) == OBJECT_STANDING) {
            wr(record + REC_STATE, BORED_START);
        }
        break;
    default:
        break;
    }
}

/* The routines (0x005637A4): 0 0x0049A1E4, 1 0x0049C1C4, 2 0x0048DB54,
 * 3 0x004B1210, 4 0x0040DCB0, 5 0x004A85A0, 6 0x00495A60,
 * 7 0x00495D40, 8 0x0049F86C, 9 0x004AFD50, 10 0x0049B3F0,
 * 11 0x0049CC80, 12 0x004A7FA0, 13 0x004A8DE4. */
/* silver.exe 0x004B1210 ai_summon: behaviour 3, a generator of its own
 * (parameter 1 its table, 2 how near a foe must be), and animation 91
 * for each that comes. Ours: it plays it as they come, where the
 * original sends them after it. */
#define REC3_GENERATOR (REC_PARAMS + 0x00)
#define REC3_TABLE (REC_PARAMS + 0x04)
#define REC3_REACH (REC_PARAMS + 0x08)
#define REC3_SENT (REC_PARAMS + 0x1C)
#define REACH_ANY 0x7FFFFFFFu
#define SUMMON_ANIM 91
#define SUMMON_SENDS 1
#define SUMMON_READY 4
#define NATIVE_GENERATE_AI 164          /* 0x0050D8A8 */
static void behaviour_summon(u32 object)
{
    u32 record = record_of(object, BEHAVIOUR_3), foe = rd(block_of(object) + AI_NEAREST);
    int self = object_index(object);
    s32 sent;

    if (combat_dying(self)) {
        return;
    }
    switch (rd(record + REC_STATE)) {
    case 0:
        wr(record + REC3_REACH, REACH_ANY);
        take_pending(record);
        wr(record + REC_STATE, SUMMON_READY);
        break;
    case SUMMON_READY:
        if (rd(record + REC3_TABLE) != 0
            && (rd(record + REC3_REACH) == REACH_ANY
                || (foe != 0 && object_index(foe) >= 0 && distance_between(object, foe) <= (float)(s32)rd(record + REC3_REACH)))) {
            wr(record + REC3_GENERATOR, (u32)script_call(NATIVE_GENERATE_AI, (s32)rd(record + REC3_TABLE), 0, 0, 0));
            wr(record + REC3_SENT, 0);
            wr(record + REC_STATE, SUMMON_SENDS);
        }
        break;
    case SUMMON_SENDS:
        sent = generate_sent((s32)rd(record + REC3_GENERATOR));
        if (sent > (s32)rd(record + REC3_SENT) && rd(object + OBJECT_STATE) == OBJECT_STANDING && !combat_busy(self)) {
            wr(record + REC3_SENT, (u32)sent);
            slv_log("ai: %s calls for more\n", name_of(object));
            combat_play_general(self, SUMMON_ANIM, OBJECT_STANDING);
        } else if (sent < 0) {
            wr(record + REC_STATE, STATE_STOPPING);
        }
        if (combat_busy(self)) {
            wr(block_of(object) + AI_BREAK, 1);
        }
        break;
    case STATE_STOPPING:
        record_clear(record);
        break;
    default:
        break;
    }
}

static void run_behaviour(u32 object, int fn)
{
    wr(block_of(object) + AI_CURRENT, (u32)fn);
    if (fn == BEHAVIOUR_SENSE) {
        behaviour_sense(object);
    } else if (fn == BEHAVIOUR_FIGHT) {
        behaviour_fight(object);
    } else if (fn == BEHAVIOUR_COMBAT) {
        behaviour_combat(object);
    } else if (fn == BEHAVIOUR_GROUP) {
        behaviour_group(object);
    } else if (fn == BEHAVIOUR_LIST) {
        behaviour_list(object);
    } else if (fn == BEHAVIOUR_WAYPOINTS) {
        behaviour_waypoints(object);
    } else if (fn == BEHAVIOUR_8) {
        behaviour_swoop(object);
    } else if (fn == BEHAVIOUR_9) {
        behaviour_shoot(object);
    } else if (fn == BEHAVIOUR_SWAP) {
        behaviour_swap(object);
    } else if (fn == BEHAVIOUR_GUARD) {
        behaviour_guard(object);
    } else if (fn == BEHAVIOUR_AREA) {
        behaviour_area(object);
    } else if (fn == BEHAVIOUR_BORED) {
        behaviour_bored(object);
    } else if (fn == BEHAVIOUR_3) {
        behaviour_summon(object);
    } else {
        behaviour_missing(object);
    }
}

/* silver.exe 0x0048BF5C ai_init. The original also adds the runner to
 * the object's timed events, each tick at priority 500. */
void ai_init(u32 object)
{
    u32 block = block_of(object);
    int fn;

    if (block == 0) {
        return;
    }
    memset(script_memory(block, OBJECT_PART_D8_SIZE), 0, OBJECT_PART_D8_SIZE);
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        wr(record_of(object, fn) + REC_LEVEL, REC_LEVEL_FIRST);
    }
    wr(block + AI_ON, 1);
    wr(block + AI_A2C, 0);
    wr(block + AI_A30, 0);
    ai_forget(object);
    if (s_count < AI_OBJECTS_MAX) {
        s_objects[s_count++] = object;
    }
}

void ai_forget(u32 object)
{
    int i, j = 0;

    for (i = 0; i < s_count; i++) {
        if (s_objects[i] != object) {
            s_objects[j++] = s_objects[i];
        }
    }
    s_count = j;
}

/* silver.exe 0x004DA6B0, its AI part: `object` forgets `gone`, a
 * character that fell. Behaviour 0's list (when it runs) and its
 * picks, the target, and behaviours 7 and 9's third parameter. */
#define REC9_3 (REC_PARAMS + 0xC)       /* 0x004DA7E8: AI +0x690 */
void ai_forget_character(u32 object, u32 gone)
{
    u32 block;
    int self = object_index(object), i, j;

    if (!valid(object) || gone == 0) {
        return;
    }
    block = block_of(object);
    if (rd(record_of(object, BEHAVIOUR_SENSE) + REC_RUNNING) != 0) {
        if (self >= 0 && s_sense[self].object == object) {
            for (i = j = 0; i < s_sense[self].count; i++) {
                if (s_sense[self].seen[i] != gone) {
                    s_sense[self].seen[j] = s_sense[self].seen[i];
                    s_sense[self].distance[j++] = s_sense[self].distance[i];
                }
            }
            s_sense[self].count = j;
        }
        if (rd(block + AI_NEAREST) == gone) {
            wr(block + AI_NEAREST, 0);
        }
        if (rd(block + AI_WEAKEST) == gone) {
            wr(block + AI_WEAKEST, 0);
        }
        if (rd(block + AI_STRONGEST) == gone) {
            wr(block + AI_STRONGEST, 0);
        }
    }
    if (rd(block + AI_TARGET) == gone) {
        wr(block + AI_TARGET, 0);
    }
    if (rd(record_of(object, BEHAVIOUR_COMBAT) + REC7_ENGAGED) == gone) {
        wr(record_of(object, BEHAVIOUR_COMBAT) + REC7_ENGAGED, 0);
    }
    if (rd(record_of(object, BEHAVIOUR_9) + REC9_3) == gone) {
        wr(record_of(object, BEHAVIOUR_9) + REC9_3, 0);
    }
}

void ai_forget_all(void)
{
    memset(s_calls, 0, sizeof(s_calls));
    s_count = 0;
}

/* silver.exe 0x0048D564: stops a behaviour, which runs once more with
 * its state STATE_STOPPING to clean up; if it leaves that state, it is
 * no longer paused either. */
static void stop(u32 object, int fn)
{
    u32 record = record_of(object, fn);

    if (rd(record + REC_RUNNING) == 0) {
        return;
    }
    wr(record + REC_RUNNING, 0);
    wr(record + REC_STATE, STATE_STOPPING);
    run_behaviour(object, fn);
    if (rd(record + REC_STATE) == STATE_STOPPING) {
        u32 block = block_of(object);

        wr(block + AI_PAUSED, rd(block + AI_PAUSED) & ~(1u << fn));
    }
}

/* silver.exe 0x0048D3F8. */
static void stop_mask(u32 object, u32 mask)
{
    int fn;

    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        if (mask & (1u << fn)) {
            stop(object, fn);
        }
    }
}

void ai_start(u32 object, int fn)
{
    if (fn >= 0 && fn < AI_BEHAVIOURS && block_of(object) != 0) {
        start(object, fn);
    }
}

/* silver.exe 0x0048CF24: starts a behaviour that is not running. */
static void start(u32 object, int fn)
{
    u32 record = record_of(object, fn);

    if (rd(record + REC_RUNNING) == 0) {
        wr(record + REC_RUNNING, 1);
        run_behaviour(object, fn);
    }
}

void ai_sleep(u32 object, int anim)
{
    u8 *o = valid(object) ? script_memory(object, OBJECT_SIZE) : NULL;
    int index = object_index(object);

    if (o == NULL) {
        return;
    }
    if (rd_u32(o + OBJECT_FLAGS) & OBJECT_FLAG_CHARACTER) {
        wr(block_of(object) + AI_ON, 0);
        wr_u32(o + OBJECT_FLAGS_18, rd_u32(o + OBJECT_FLAGS_18) | FLAGS_18_ANIM_WAIT);
    }
    combat_play_general(index, anim, rd_u32(o + OBJECT_STATE));
}

/* silver.exe 0x0048DF2C char_template_wake, the sleeper's state routine: once its
 * animation has ended (the model's +0x2C), behaviour 2's variant (if it
 * was held), the held behaviours started, the AI on, and it stands. Ours
 * checks it with the AI's tick, for a character waiting on its
 * animation with its AI off. */
static void wake(u32 object, u8 *o)
{
    u32 block = block_of(object), held = rd(block + AI_PAUSED);
    int fn;

    if (!charanim_ended(object_index(object))) {
        return;
    }
    wr_u32(o + OBJECT_FLAGS_18, rd_u32(o + OBJECT_FLAGS_18) & ~FLAGS_18_ANIM_WAIT);
    if (held & 1u << BEHAVIOUR_FIGHT) {
        native_variant((s32)object, (s32)rd(block + AI_VARIANT), 0, 0);
    }
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {        /* ai_start_mask 0x0048D2A4 */
        if (held & 1u << fn) {
            start(object, fn);
        }
    }
    wr(block + AI_PAUSED, 0);
    wr(block + AI_ON, 1);
    object_stand(object_index(object));
}

/* silver.exe 0x0048D920 ai_tick. Not done: the AI's debug display of
 * the object at 0x00562C98 (0x0048BCAC). */
static void tick_object(u32 object)
{
    u8 *o = script_memory(object, OBJECT_SIZE);
    u32 flags18;

    if (o != NULL && (rd_u32(o + OBJECT_FLAGS_18) & FLAGS_18_ANIM_WAIT) && block_of(object) != 0
        && rd(block_of(object) + AI_ON) == 0) {
        wake(object, o);
    }
    flags18 = rd_u32(o + OBJECT_FLAGS_18);
    u32 flags1c = rd_u32(o + OBJECT_FLAGS_1C);
    u32 block = block_of(object);
    int fn;

    if (block == 0 || (flags18 & FLAGS_18_AI_HELD)) {
        return;
    }
    wr(block + AI_BREAK, 0);
    if ((flags18 & FLAGS_18_AI_STOP) && !(flags1c & FLAGS_1C_AI_KEEP) && !(flags18 & FLAGS_18_AI_KEEP)) {
        stop_mask(object, 0xFFFFFFFFu);
    }
    if (rd_u32(o + OBJECT_STATE) == OBJECT_STATE_9) {
        run_behaviour(object, 0);
        run_behaviour(object, 11);
        return;
    }
    if (rd(block + AI_ON) == 0) {
        return;
    }
    for (fn = 0; fn < AI_BEHAVIOURS && rd(block + AI_BREAK) == 0; fn++) {
        if (rd(record_of(object, fn) + REC_RUNNING) != 0) {
            run_behaviour(object, fn);
        }
    }
}

void ai_tick(void)
{
    u32 objects[AI_OBJECTS_MAX];
    int i, n = s_count;

    /* A behaviour may free or make characters: run over a copy. */
    memcpy(objects, s_objects, sizeof(objects[0]) * (size_t)n);
    for (i = 0; i < n; i++) {
        int j, alive = 0;

        for (j = 0; j < s_count && !alive; j++) {
            alive = s_objects[j] == objects[i];
        }
        if (alive) {
            tick_object(objects[i]);
        }
    }
    for (i = 0; i < s_leaving_count; i++) {
        int index = object_index(s_leaving[i]);

        if (index >= 0) {
            object_remove(index);
        }
    }
    s_leaving_count = 0;
    demon_calls_tick();
}

/* ---- engine functions ---- */

/* Engine function 79 (silver.exe 0x0048CF24): f79(object, behaviour). */
static s32 native_start(s32 object, s32 fn, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (valid((u32)object) && valid_fn(fn)) {
        start((u32)object, (int)fn);
    }
    return 0;
}

/* Engine function 80 (silver.exe 0x0048D2A4): f80(object, mask). */
static s32 native_start_mask(s32 object, s32 mask, s32 c, s32 d)
{
    int fn;

    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        if ((u32)mask & (1u << fn)) {
            start((u32)object, fn);
        }
    }
    return 0;
}

/* Engine function 70 (silver.exe 0x0048D564): f70(object, behaviour). */
static s32 native_stop(s32 object, s32 fn, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (valid((u32)object) && valid_fn(fn)) {
        stop((u32)object, (int)fn);
    }
    return 0;
}

/* Engine function 71 (silver.exe 0x0048D3F8): f71(object, mask). */
static s32 native_stop_mask(s32 object, s32 mask, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (valid((u32)object)) {
        stop_mask((u32)object, (u32)mask);
    }
    return 0;
}

/* Engine function 72 (silver.exe 0x0048D778): f72(object), every
 * behaviour no longer running, without its last run. */
static s32 native_clear(s32 object, s32 b, s32 c, s32 d)
{
    int fn;

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        wr(record_of((u32)object, fn) + REC_RUNNING, 0);
    }
    return 0;
}

/* Engine function 1 (silver.exe 0x00491810): f1(object, mask) pauses
 * the running behaviours of the mask; engine function 2 resumes them. */
static void pause(u32 object, u32 m)
{
    u32 block = block_of(object);
    int fn;

    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        u32 bit = 1u << fn;
        u32 record = record_of((u32)object, fn);

        if (!(m & bit)) {
            continue;
        }
        if (rd(record + REC_RUNNING) != 0) {
            wr(record + REC_RUNNING, 0);
        } else {
            m &= ~bit;
        }
    }
    wr(block + AI_PAUSED, rd(block + AI_PAUSED) | m);
}

static s32 native_pause(s32 object, s32 mask, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    if (rd(block_of((u32)object) + AI_PAUSED) != 0) {
        slv_log("ai: %s: paused again before a resume\n", name_of((u32)object));
    }
    pause((u32)object, (u32)mask);
    return 0;
}

void ai_pause(u32 object, u32 mask)
{
    if (valid(object)) {
        pause(object, mask);
    }
}

/* Engine function 2 (silver.exe 0x004919F0): f2(object). Each paused
 * behaviour runs again; one that had not started (state 0) and is
 * behaviour 4 takes behaviour 2's variant again (0x0048D0E8, engine
 * function 83, not done). */
static s32 native_resume(s32 object, s32 b, s32 c, s32 d)
{
    u32 block;
    int fn;

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    block = block_of((u32)object);
    for (fn = 0; fn < AI_BEHAVIOURS; fn++) {
        u32 record = record_of((u32)object, fn);

        if (!(rd(block + AI_PAUSED) & (1u << fn)) || rd(record + REC_RUNNING) != 0) {
            continue;
        }
        wr(record + REC_RUNNING, 1);
        if (rd(record + REC_STATE) == 0 && fn == 4) {
            slv_log("ai: %s: behaviour 2's variant again is not done\n", name_of((u32)object));
        }
    }
    wr(block + AI_PAUSED, 0);
    return 0;
}

void ai_resume(u32 object)
{
    native_resume((s32)object, 0, 0, 0);
}

u32 ai_paused(u32 object)
{
    return valid(object) ? rd(block_of(object) + AI_PAUSED) : 0;
}

/* Engine function 101 (silver.exe 0x0048CBF4): f101(object, behaviour),
 * its state. */
static s32 native_state(s32 object, s32 fn, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (!valid((u32)object) || !valid_fn(fn)) {
        return 0;
    }
    return (s32)rd(record_of((u32)object, (int)fn) + REC_STATE);
}

/* Engine function 167 (silver.exe 0x0048CD8C): f167(object, behaviour),
 * whether it runs. */
static s32 native_running(s32 object, s32 fn, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (!valid((u32)object) || !valid_fn(fn)) {
        return 0;
    }
    return (s32)rd(record_of((u32)object, (int)fn) + REC_RUNNING);
}

/* Engine function 260 (silver.exe 0x0048C984): f260(object, behaviour,
 * value). */
static s32 native_set_level(s32 object, s32 fn, s32 value, s32 d)
{
    (void)d;
    if (valid((u32)object) && valid_fn(fn)) {
        wr(record_of((u32)object, (int)fn) + REC_LEVEL, (u32)value);
    }
    return 0;
}

/* Engine function 262 (silver.exe 0x0048C5F0): f262(object, behaviour,
 * parameter, value). A behaviour that has not run takes it now, one
 * that has at its next start. */
static s32 native_set_param(s32 object, s32 fn, s32 slot, s32 value)
{
    u32 record;

    if (!valid((u32)object) || !valid_fn(fn)) {
        return 0;
    }
    if (slot < 0 || slot >= AI_PARAMS) {
        slv_log("Ensure Failed. (param >= 0 && param < NUM_AI_PARAMS)\n");
        return 0;
    }
    record = record_of((u32)object, (int)fn);
    if (rd(record + REC_RUNNING) == 0 && rd(record + REC_STATE) == 0) {
        wr(record + REC_PENDING + 4 * (u32)slot, (u32)value);
    } else {
        wr(record + REC_PARAMS + 4 * (u32)slot, (u32)value);
    }
    return 0;
}

/* silver.exe 0x004A96E0: the n-th action of a list, 0 past its end. */
static u32 list_place(u32 list, u32 n)
{
    u32 action = list;

    for (; n > 0; n--) {
        if (rd(action) == ACTION_END || rd(action) >= ACTION_KINDS) {
            return 0;
        }
        action += action_size(action);
    }
    return action;
}

/* silver.exe 0x004A94E0: readies a list, turning the animations' names
 * (actions 3 and 28) into handles (engine function 183); whether it
 * holds action 27; action 6's place in the list (0x004A96E0). */
static int list_prepare(u32 list)
{
    u32 action = list;
    int n, has_27 = 0;

    for (n = 0; n < LIST_ACTIONS_MAX; n++) {
        u32 kind = rd(action);

        if (kind == ACTION_END) {
            break;
        }
        if (kind >= ACTION_KINDS) {
            slv_log("ai: a list's action %u is unknown\n", (unsigned)kind);
            break;
        }
        if (kind == ACTION_ANIM) {
            wr(action + 4 * ACTION_ANIM_HANDLE, (u32)script_call(NATIVE_ANIM_LOAD, (s32)arg(action, 1), 0, 0, 0));
        } else if (kind == ACTION_ANIM_28) {
            wr(action + 4 * ACTION_28_HANDLE, (u32)script_call(NATIVE_ANIM_LOAD, (s32)arg(action, 1), 0, 0, 0));
        } else if (kind == ACTION_GOTO) {
            wr(action + 8, list_place(list, arg(action, 1)));
        } else if (kind == ACTION_27) {
            has_27 = 1;
        }
        action += action_size(action);
    }
    return has_27;
}

/* silver.exe 0x004A8BE0: behaviour 13's list. */
static void set_list(u32 object, u32 list)
{
    u32 record = record_of(object, BEHAVIOUR_LIST);

    wr(record + REC13_LIST, list);
    if (list != 0 && list_prepare(list)) {
        u32 part80 = rd(object + OBJECT_PART_80);
        u32 flags = rd(object + OBJECT_FLAGS_1C);

        if (part80 != 0) {
            wr(part80 + PART_80_SAVED_1C, flags);
        }
        wr(object + OBJECT_FLAGS_1C, flags | FLAGS_1C_ACTION_27);
    }
}

/* Engine function 263 (silver.exe 0x004A8BE0): f263(object, list). */
static s32 native_set_list(s32 object, s32 list, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (valid((u32)object)) {
        set_list((u32)object, (u32)list);
    }
    return 0;
}

/* Engine function 277 (silver.exe 0x004A8C48): f277(object, list), the
 * list from its start. */
static s32 native_restart_list(s32 object, s32 list, s32 c, s32 d)
{
    (void)c;
    (void)d;
    if (valid((u32)object)) {
        wr(record_of((u32)object, BEHAVIOUR_LIST) + REC_STATE, LIST_TAKE);
        set_list((u32)object, (u32)list);
    }
    return 0;
}

/* Engine function 166 (silver.exe 0x004A984C): f166(object), 1 when its
 * list is at its end. */
static s32 native_list_ended(s32 object, s32 b, s32 c, s32 d)
{
    u32 action;

    (void)b;
    (void)c;
    (void)d;
    if (!valid((u32)object)) {
        return 0;
    }
    action = rd(record_of((u32)object, BEHAVIOUR_LIST) + REC13_ACTION);
    return action != 0 && rd(action) == ACTION_END;
}

static const struct {
    int id;
    script_native_fn fn;
} NATIVES[] = {
    { NATIVE_MOVE_AHEAD, native_move_ahead },
    { NATIVE_PAUSE, native_pause },
    { NATIVE_SENSES, native_senses },
    { NATIVE_RESUME, native_resume },
    { NATIVE_STOP, native_stop },
    { NATIVE_STOP_MASK, native_stop_mask },
    { NATIVE_CLEAR, native_clear },
    { NATIVE_START, native_start },
    { NATIVE_VARIANT, native_variant },
    { NATIVE_DEMON_COMES, native_demon_comes },
    { NATIVE_UNFOLLOW, native_unfollow },
    { NATIVE_FOLLOW, native_follow },
    { NATIVE_PAUSE_ENEMIES, native_pause_enemies },
    { NATIVE_RESUME_ENEMIES, native_resume_enemies },
    { NATIVE_START_MASK, native_start_mask },
    { NATIVE_STATE, native_state },
    { NATIVE_LIST_ENDED, native_list_ended },
    { NATIVE_RUNNING, native_running },
    { NATIVE_SET_LEVEL, native_set_level },
    { NATIVE_SET_PARAM, native_set_param },
    { NATIVE_SET_LIST, native_set_list },
    { NATIVE_RESTART_LIST, native_restart_list },
    { NATIVE_WAYPOINTS_CLEAR, native_waypoints_clear },
    { NATIVE_WAYPOINT_ADD, native_waypoint_add },
    { NATIVE_WAYPOINT_USE, native_waypoint_use }
};
#define NATIVE_COUNT ((int)(sizeof(NATIVES) / sizeof(NATIVES[0])))

void ai_print_missing(void)
{
    int i, n = 0;

    for (i = 0; i < AI_BEHAVIOURS; i++) {
        n += s_missing[i] != 0;
    }
    printf("%d AI behaviours not done:", n);
    for (i = 0; i < AI_BEHAVIOURS; i++) {
        if (s_missing[i] != 0) {
            printf("  %d x%u", i, (unsigned)s_missing[i]);
        }
    }
    for (i = n = 0; i < ACTION_KINDS; i++) {
        n += s_action_missing[i] != 0;
    }
    printf("\n%d list actions not done:", n);
    for (i = 0; i < ACTION_KINDS; i++) {
        if (s_action_missing[i] != 0) {
            printf("  %d x%u", i, (unsigned)s_action_missing[i]);
        }
    }
    printf("\n");
}

void ai_init_natives(void)
{
    int i;

    for (i = 0; i < NATIVE_COUNT; i++) {
        script_set_native(NATIVES[i].id, NATIVES[i].fn);
    }
}

void ai_free_natives(void)
{
    int i;

    for (i = 0; i < NATIVE_COUNT; i++) {
        script_set_native(NATIVES[i].id, NULL);
    }
    s_count = 0;
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_AI "AI  "

void ai_save(struct save_out *out)
{
    int i, j;

    save_chunk_begin(out, SAVE_AI);
    save_u32(out, (u32)s_count);
    for (i = 0; i < s_count; i++) {
        save_u32(out, s_objects[i]);
    }
    save_u32(out, (u32)s_waypoints);
    for (i = 0; i < s_waypoints; i++) {
        for (j = 0; j < 3; j++) {
            save_s32(out, s_waypoint[i][j]);
        }
    }
    save_s32(out, s_dragade_ticks);
    save_s32(out, s_demon.wait);
    save_s32(out, s_demon.turn);
    save_s32(out, s_demon.volleys);
    save_f32(out, s_demon.frame_was);
    save_chunk_end(out);
}

int ai_load_saved(struct save_in *in)
{
    int i, j;

    if (!save_chunk(in, SAVE_AI)) {
        return 0;
    }
    s_count = (int)load_count(in, AI_OBJECTS_MAX);
    for (i = 0; i < s_count; i++) {
        s_objects[i] = load_u32(in);
    }
    s_waypoints = (int)load_count(in, WAYPOINTS_MAX);
    for (i = 0; i < s_waypoints; i++) {
        for (j = 0; j < 3; j++) {
            s_waypoint[i][j] = load_s32(in);
        }
    }
    s_dragade_ticks = load_s32(in);
    s_demon.wait = load_s32(in);
    s_demon.turn = load_s32(in);
    s_demon.volleys = load_s32(in);
    s_demon.frame_was = load_f32(in);
    return !in->failed;
}
