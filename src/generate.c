/*
 * generate.c - the generators (generate.h): silver.exe generate.c.
 *
 * Engine function 164 (0x0050D8A8) makes a generator from a table of
 * tokens in the script's memory and starts its tick (0x0050DFF8) after a
 * delay. The generator puts characters from the templates into the
 * scene in waves: at doors, at points, or around a target; it sends them
 * toward a hero, a door or a point, gives some of them an item, and can
 * hold their AI until a hero comes near. Engine function 290 says
 * whether waves are still to come, 10 whether all are out, 9 whether all
 * its characters are gone.
 *
 * The original keeps a generator in an object (0x0050D6E4, object flag
 * 0x10000000) with a block of 0x59C bytes at +0x64; the offsets below
 * are that block's. Ours keeps the block in C and gives the scripts a
 * handle of our own.
 */

#include <math.h>
#include <string.h>

#include "ai.h"
#include "clock.h"
#include "generate.h"
#include "movement.h"
#include "object.h"
#include "pie.h"
#include "scenemap.h"
#include "script.h"

#define NATIVE_GENERATE 164             /* 0x0050D8A8 */
#define NATIVE_WAVES_TO_COME 290        /* 0x0050EF3C */
#define NATIVE_ALL_OUT 10               /* 0x00511C30 */
#define NATIVE_ALL_GONE 9               /* 0x00511AE4 */
#define NATIVE_HERO_PAST_LINE 138       /* 0x004301A4 */
#define NATIVE_HERO_NEAR 171            /* 0x00435724 */
#define NATIVE_WANDER_GOES_ON 291       /* 0x00510278 */
#define NATIVE_WANDER 165               /* 0x005103D4 */
#define NATIVE_START_BEHAVIOUR 79       /* 0x0048CF24 */
#define NATIVE_SET_LIST 263             /* 0x004A8BE0 */
#define NATIVE_LIST_ENDED 166           /* 0x004A984C */

#define GENERATORS_MAX 32               /* ours: at once in a scene */
#define HANDLE_BASE 0x47450000          /* ours: a handle is this + the generator's id */
#define ID_FIRST 1                      /* 0x005687E0's first value */

/* The tokens of a table (0x0050D944), each a word whose low byte counts,
 * followed by its words; the table ends with -1. */
enum {
    TOKEN_PLACE,            /* +0x18 where they appear, then its words */
    TOKEN_WAVES,            /* +0x358 how many waves, then the templates to -1 */
    TOKEN_PER_WAVE,         /* +0x354 characters in a wave (else one of each template) */
    TOKEN_TYPE_ORDER,       /* +0x368 the template a wave starts with */
    TOKEN_TARGET,           /* +0x1C0 where they go, then its words */
    TOKEN_DELAY,            /* +0x378 the wait between two characters */
    TOKEN_BEHAVIOUR,        /* +0x38C behaviour 1's value (ai_generated), -1 none */
    TOKEN_WAVE_START,       /* +0x0C when a wave starts, then its words */
    TOKEN_PLACE_PICK,       /* +0x1C which door or point */
    TOKEN_TARGET_PICK,      /* +0x1C4 which target */
    TOKEN_DROPS,            /* +0x390 the items some of them carry, to -1 */
    TOKEN_HOLD,             /* +0x49C, +0x498 their AI held until woken */
    TOKEN_COUNT
};
#define TABLE_END (-1)

/* TOKEN_PLACE (+0x18). */
enum { PLACE_DOORS, PLACE_POINTS, PLACE_AROUND };
/* TOKEN_PLACE_PICK (+0x1C). */
enum { PICK_FIRST, PICK_NEXT, PICK_RANDOM };
/* TOKEN_TARGET_PICK (+0x1C4; TOKEN_TARGET sets random). */
enum { AIM_NEAREST, AIM_RANDOM, AIM_NEXT };
/* TOKEN_TARGET (+0x1C0). */
enum { TARGET_HERO, TARGET_DOOR, TARGET_POINTS };
/* TOKEN_TYPE_ORDER (+0x368). */
enum { TYPES_GO_ON, TYPES_RANDOM, TYPES_NEXT_WAVE };
/* TOKEN_DELAY (+0x378). */
enum { DELAY_FIXED, DELAY_RANDOM };
/* TOKEN_WAVE_START (+0x0C). */
enum { WAVE_AT_ONCE, WAVE_FEW_ENEMIES, WAVE_ON_FLAG };
/* TOKEN_HOLD's resume delay: none, they wait for the wake conditions. */
#define HOLD_UNTIL_WOKEN (-2)
/* The wake conditions (+0x4A8, 0x1C bytes each, 0x0050EAE8). */
enum {
    WAKE_HERO_NEAR_THEM,    /* a hero within a distance of one of them */
    WAKE_HERO_NEAR_POINT,   /* x, y, z, reach: engine function 171 */
    WAKE_HERO_PAST_LINE,    /* two points: engine function 138 */
    WAKE_ONE_HIT            /* one of them hit */
};
/* TOKEN_DROPS: two items take a second word (0x0050DCD0); one of them
 * is not given (0x0050F193). */
#define DROP_ITEM_83 0x53
#define DROP_ITEM_85 0x55
#define DROP_NONE (-1)

/* The tick's states (+0x04, 0x0050E198). */
enum { GEN_START, GEN_PUT, GEN_WAIT, GEN_NEXT_WAVE, GEN_ALL_OUT, GEN_GONE };

#define POINTS_MAX 32       /* "Too many generate waypoints, max = 32" */
#define TYPES_MAX 8         /* "Too many characters in wave." */
#define DROPS_MAX 32        /* 0x0050F444's 0x100 bytes */
#define WAKES_MAX 8         /* +0x4A8 to +0x588 */
#define WAKE_WORDS 6

#define CLEAR_REACH 100.0f              /* 0x0050E669: no one this near a point */
#define DOOR_KEPT_REACH 400.0f          /* 0x0050FDF7: a hero this near the door they came by */
#define FAR_AWAY 2147483647.0f          /* 0x005865E8: a search's first distance */
#define TURN_STEP_DEGREES 30.0f         /* 0x00487409 */
#define TURN_DEGREES 360

/* A character's id (OBJECT_ID) once a generator put it there
 * (0x005119A8): the flag, the generator's id, and its number. */
#define TAG_FLAG 0x8000u
#define TAG_ID_SHIFT 5
#define TAG_ID_MASK 0x3FE0u

/* Its state (+0x14) and +0x1C flags, for the wake conditions. */
#define STATE_5 5                       /* 0x0050ECE2: not named yet */
#define STATE_FLYING 16                 /* 0x0050F273: it flies to its target */
#define FLAGS_1C_HIT 0x4u               /* 0x0050ECEB: cleared when it wakes them */
#define PART_70_HIT_BY 0x140            /* 0x0050ECF7: who hit it */
#define PART_70_130 0x130               /* 0x00511266: set when it is hit, not named yet */
#define STATE_DYING 0x1B                /* 0x00511272 */

struct drop {
    s32 item, value;
};

struct wake {
    s32 kind;
    u32 words;                          /* their script address */
    s32 reach;
};

struct generator {
    int used;
    int id;                             /* +0x00, from 0x005687E0 */
    int wait_first;                     /* ours: ticks to its first tick */
    int state;                          /* +0x04 */
    int put_any;                        /* +0x08 */
    int sent;                           /* ours: how many came */
    int wave_start;                     /* +0x0C */
    int enemies_below;                  /* +0x10 */
    u32 flag;                           /* +0x14: a script address */
    int place, place_pick;              /* +0x18, +0x1C */
    int door_count, door_next;          /* +0x20, +0x24 */
    u32 doors;                          /* +0x28: letters to -1, a script address */
    float radius_min, radius_max;       /* +0x2C, +0x30 */
    int point_next, point_count;        /* +0x34, +0x38 */
    float points[POINTS_MAX][3];        /* +0x3C */
    u32 target_hero;                    /* +0x1BC */
    int target, target_pick;            /* +0x1C0, +0x1C4 */
    int target_next, target_count;      /* +0x1C8, +0x1CC */
    float targets[POINTS_MAX][3];       /* +0x1D0 */
    int type_next, per_wave;            /* +0x350, +0x354 */
    int waves, waves_done;              /* +0x358, +0x35C */
    u8 types[TYPES_MAX];                /* +0x360 */
    int type_order, type_start;         /* +0x368, +0x36C */
    int type_count, left;               /* +0x370, +0x374 */
    int delay_kind, delay;              /* +0x378, +0x37C */
    int delay_min, delay_max, wait;     /* +0x380, +0x384, +0x388 */
    s32 behaviour;                      /* +0x38C */
    int drop_count;                     /* +0x390 */
    u32 drop_mask;                      /* +0x394 */
    struct drop drops[DROPS_MAX];       /* +0x398 */
    s32 hold_resume;                    /* +0x498 */
    u32 hold_mask;                      /* +0x49C */
    int woken;                          /* +0x4A0 */
    int wake_count;                     /* +0x4A4 */
    struct wake wakes[WAKES_MAX];       /* +0x4A8 */
    int members[OBJECT_VIEW_MAX];       /* +0x588: its characters there, pool indexes */
    int member_count;
};

/* A held character's resume after a delay (0x0050E96D: a timed event). */
#define RESUMES_MAX 64                  /* ours */
struct resume {
    u32 object;
    int ticks;
};

static struct generator s_gen[GENERATORS_MAX];
static struct resume s_resumes[RESUMES_MAX];
static int s_next_id = ID_FIRST;
static const struct scenemap *s_map;
static int s_arrival_door = -1;

static s32 word_at(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? (s32)rd_u32(p) : TABLE_END;
}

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

static float distance(const float a[3], const float b[3])
{
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];

    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static int position_of(int index, float out[3])
{
    struct object_view v;

    if (!object_view(index, &v)) {
        return 0;
    }
    memcpy(out, v.position, sizeof(v.position));
    return 1;
}

/* silver.exe 0x0050F088: whole-number points made floats. */
static void read_points(u32 address, float out[][3], int count)
{
    int i, k;

    for (i = 0; i < count && i < POINTS_MAX; i++) {
        for (k = 0; k < 3; k++) {
            out[i][k] = (float)word_at(address + (u32)(12 * i + 4 * k));
        }
    }
}

static struct generator *by_handle(s32 handle)
{
    int i;

    for (i = 0; i < GENERATORS_MAX; i++) {
        if (s_gen[i].used && HANDLE_BASE + s_gen[i].id == handle) {
            return &s_gen[i];
        }
    }
    return NULL;
}

/* ---- the table ---------------------------------------------------- */

/* silver.exe 0x0050D8A8: the tokens. 0 when one is unknown. */
static int read_table(struct generator *g, u32 at)
{
    for (;;) {
        s32 token = (s8)(word_at(at) & 0xFF);
        int i;

        at += 4;
        if (token == TABLE_END) {
            return 1;
        }
        switch (token) {
        case TOKEN_PLACE:
            g->place = word_at(at);
            at += 4;
            if (g->place == PLACE_AROUND) {
                g->radius_min = (float)word_at(at);
                g->radius_max = (float)word_at(at + 4);
                at += 8;
            } else if (g->place == PLACE_POINTS) {
                g->point_count = word_at(at);
                g->point_next = 0;
                read_points(get(at + 4), g->points, g->point_count);
                at += 8;
                if (g->point_count >= POINTS_MAX) {
                    slv_log("Too many generate waypoints, max = 32\n");
                    g->point_count = POINTS_MAX - 1;
                }
            } else if (g->place == PLACE_DOORS) {
                g->door_count = 0;
                g->door_next = 0;
                g->doors = at;
                while (word_at(at) != TABLE_END) {
                    g->door_count++;
                    at += 4;
                }
                at += 4;
                if (g->door_count == 1) {
                    g->place_pick = PICK_FIRST;
                }
            }
            break;
        case TOKEN_PLACE_PICK:
            g->place_pick = word_at(at);
            at += 4;
            break;
        case TOKEN_WAVES:
            g->per_wave = 0;
            g->waves = word_at(at);
            for (at += 4; word_at(at) != TABLE_END; at += 4) {
                if (g->per_wave < TYPES_MAX) {
                    g->types[g->per_wave] = (u8)word_at(at);
                }
                if (++g->per_wave > TYPES_MAX) {
                    slv_log("Too many characters in wave.\n");
                }
            }
            at += 4;
            if (g->per_wave > TYPES_MAX) {
                g->per_wave = TYPES_MAX;
            }
            g->type_count = g->per_wave;
            break;
        case TOKEN_PER_WAVE:
            g->per_wave = word_at(at);
            at += 4;
            break;
        case TOKEN_TYPE_ORDER:
            g->type_order = word_at(at);
            at += 4;
            break;
        case TOKEN_TARGET:
            g->target = word_at(at);
            at += 4;
            if (g->target == TARGET_POINTS) {
                g->target_count = word_at(at);
                g->target_next = 0;
                if (g->target_count >= POINTS_MAX) {
                    slv_log("Too many target waypoints, max=32\n");
                    g->target_count = POINTS_MAX - 1;
                }
                read_points(get(at + 4), g->targets, g->target_count);
                at += 8;
            }
            g->target_pick = AIM_RANDOM;
            break;
        case TOKEN_TARGET_PICK:
            g->target_pick = word_at(at);
            at += 4;
            break;
        case TOKEN_DELAY:
            g->delay_kind = word_at(at);
            at += 4;
            if (g->delay_kind == DELAY_FIXED) {
                g->delay = word_at(at);
                at += 4;
            } else if (g->delay_kind == DELAY_RANDOM) {
                g->delay_min = word_at(at);
                g->delay_max = word_at(at + 4);
                at += 8;
            }
            break;
        case TOKEN_BEHAVIOUR:
            g->behaviour = word_at(at);
            at += 4;
            break;
        case TOKEN_WAVE_START:
            g->wave_start = word_at(at);
            at += 4;
            if (g->wave_start == WAVE_FEW_ENEMIES) {
                g->enemies_below = word_at(at);
                at += 4;
            } else if (g->wave_start == WAVE_ON_FLAG) {
                g->flag = get(at);
                at += 4;
            }
            break;
        case TOKEN_DROPS:
            g->drop_count = 0;
            for (; word_at(at) != TABLE_END; at += 4) {
                struct drop d;

                d.item = word_at(at);
                d.value = DROP_NONE;
                if (d.item == DROP_ITEM_83 || d.item == DROP_ITEM_85) {
                    at += 4;
                    d.value = word_at(at);
                }
                if (g->drop_count < DROPS_MAX) {
                    g->drops[g->drop_count++] = d;
                }
            }
            at += 4;
            break;
        case TOKEN_HOLD:
            g->hold_mask = (u32)word_at(at);
            g->hold_resume = word_at(at + 4);
            at += 8;
            if (g->hold_resume != HOLD_UNTIL_WOKEN) {
                break;
            }
            for (i = 0; word_at(at) != TABLE_END; i++) {
                struct wake w;
                int words;

                w.kind = word_at(at);
                w.words = at + 4;
                w.reach = 0;
                at += 4;
                switch (w.kind) {
                case WAKE_HERO_NEAR_THEM: words = 1; w.reach = word_at(at); break;
                case WAKE_HERO_NEAR_POINT: words = 4; w.reach = word_at(at + 12); break;
                case WAKE_HERO_PAST_LINE: words = WAKE_WORDS; break;
                default: words = 0; break;
                }
                at += 4 * (u32)words;
                if (i < WAKES_MAX) {
                    g->wakes[i] = w;
                }
            }
            at += 4;
            g->wake_count = i < WAKES_MAX ? i : WAKES_MAX;
            break;
        default:
            slv_log("Unknown token %d in generator.\n", (int)token);
            return 0;
        }
    }
}

/* ---- where and toward what ---------------------------------------- */

static const struct scenemap_door *door_of(u32 doors, int i)
{
    return s_map != NULL ? scenemap_door(s_map, (int)word_at(doors + 4 * (u32)i)) : NULL;
}

/* silver.exe 0x0050FE64: the hero nearest a point, or -1. */
static int nearest_hero(const float from[3])
{
    float best = FAR_AWAY, at[3];
    int i, found = -1;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) == 'H' && position_of(i, at) && distance(at, from) < best) {
            best = distance(at, from);
            found = i;
        }
    }
    return found;
}

/* silver.exe 0x0050FEEC: a hero at random, or -1. The original counts
 * along its hero list; ours along the pool. */
static int random_hero(void)
{
    int count = 0, i, pick;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        count += object_kind(i) == 'H';
    }
    if (count == 0) {
        return -1;
    }
    pick = (int)clock_random_range(0, count);
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) == 'H' && pick-- == 0) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x0050FD20: of the generator's doors, the one whose standing
 * point is nearest a point. */
static int nearest_door(const struct generator *g, const float from[3])
{
    float best = FAR_AWAY;
    int i, found = 0;

    for (i = 0; i < g->door_count; i++) {
        const struct scenemap_door *door = door_of(g->doors, i);
        float at[3];

        if (door == NULL) {
            continue;
        }
        at[0] = door->x;
        at[1] = door->y;
        at[2] = door->z;
        if (distance(at, from) < best) {
            best = distance(at, from);
            found = i;
        }
    }
    return found;
}

/* silver.exe 0x0050FCA0: the target point nearest a point. */
static int nearest_point(float points[][3], int count, const float from[3])
{
    float best = FAR_AWAY;
    int i, found = 0;

    for (i = 0; i < count; i++) {
        if (distance(points[i], from) < best) {
            best = distance(points[i], from);
            found = i;
        }
    }
    return found;
}

/* silver.exe 0x0050F5E0: where a character appearing at `from` goes. 0
 * when there is nowhere. */
static int pick_target(struct generator *g, const float from[3], float out[3])
{
    int around = g->place == PLACE_AROUND;

    switch (g->target) {
    case TARGET_HERO: {
        int hero = !around && g->target_pick == AIM_NEAREST ? nearest_hero(from) : random_hero();

        if (hero < 0 || !position_of(hero, out)) {
            slv_log("generator %d: no hero to go to\n", g->id);
            return 0;
        }
        g->target_hero = object_address(hero);
        return 1;
    }
    case TARGET_DOOR: {
        int i = !around && g->target_pick == AIM_NEAREST ? nearest_door(g, from)
                : (int)clock_random_range(0, g->door_count);
        const struct scenemap_door *door = door_of(g->doors, i);

        if (door == NULL) {
            return 0;
        }
        memcpy(out, door->near_point, sizeof(door->near_point));
        return 1;
    }
    case TARGET_POINTS:
        if (g->target_count <= 0) {
            return 0;
        }
        memcpy(out, g->targets[g->target_next], sizeof(g->targets[0]));
        if (!around && g->target_pick == AIM_NEAREST) {
            g->target_next = nearest_point(g->targets, g->target_count, from);
            memcpy(out, g->targets[g->target_next], sizeof(g->targets[0]));
        } else if (!around && g->target_pick == AIM_NEXT) {
            g->target_next = (g->target_next + 1) % g->target_count;
        } else {
            g->target_next = (int)clock_random_range(0, g->target_count);
            memcpy(out, g->targets[g->target_next], sizeof(g->targets[0]));
        }
        return 1;
    default:
        return 0;
    }
}

/* silver.exe 0x0050EE6C: no hero, enemy or NPC within reach of a point. */
static int point_clear(const float point[3], float reach)
{
    float at[3];
    int i, kind;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        kind = object_kind(i);
        if ((kind == 'H' || kind == 'F' || kind == 'N') && position_of(i, at) && distance(at, point) < reach) {
            return 0;
        }
    }
    return 1;
}

/* silver.exe 0x0050FDA8: a hero near the door the party came in by. The
 * original measures to the door slot's +0x04 (not read); ours to where
 * a character put there stands. The original finds the door's slot
 * (scene_door_find's polygon +0x2B >> 4) and compares it with the
 * arrival door; ours compares the letters. */
static int hero_at_arrival(void)
{
    const struct scenemap_door *door = s_map != NULL ? scenemap_door(s_map, s_arrival_door) : NULL;
    float at[3], stand[3];
    int i;

    if (door == NULL) {
        return 0;
    }
    stand[0] = door->x;
    stand[1] = door->y;
    stand[2] = door->z;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) == 'H' && position_of(i, at) && distance(at, stand) < DOOR_KEPT_REACH) {
            return 1;
        }
    }
    return 0;
}

/* silver.exe 0x00487288: a point at `radius` from `center` on the floor,
 * starting at a random angle and turning 30 degrees at a time. The
 * original walks the floor's zones from the center (0x00484E00); ours
 * takes the first point inside a zone. */
static int point_around(const float center[3], int radius, float out[3])
{
    float angle = (float)clock_random_range(0, TURN_DEGREES), turned;
    const float to_radians = 3.14159265f / 180.0f;

    if (s_map == NULL) {
        return 0;
    }
    for (turned = 0.0f; turned < (float)TURN_DEGREES; turned += TURN_STEP_DEGREES) {
        float a = (angle + turned) * to_radians;
        float x = center[0] + cosf(a) * (float)radius, z = center[2] + sinf(a) * (float)radius;
        int zone = scenemap_zone_at(s_map, x, z);

        if (zone >= 0) {
            out[0] = x;
            out[1] = scenemap_floor(s_map, zone, x, z);
            out[2] = z;
            return 1;
        }
    }
    return 0;
}

/* ---- putting a character there ------------------------------------ */

/* silver.exe 0x005120B0: whether a template's character
 * may come: its list is not full. The original also counts the
 * character memory's slots (0x00442AA4); ours finds out on making it. */
static int can_come(int type)
{
    int kind = object_template_kind(type), full = object_list_full(kind);

    if (full < 0) {
        slv_log("generator: template %d is no character\n", type);
        return 0;
    }
    return !full;
}

/* silver.exe 0x0050F0F8 (at a point) and 0x0050F2BC (at a door): the
 * character made, its item given, behaviour 1 set, and sent toward the
 * target. Not done: 0x0047B768's turn, 0x004307B0. Its pool index, or
 * -1. */
static int put_there(s32 behaviour, int type, const float at[3], int letter,
                     const float target[3], const struct drop *drop)
{
    s32 whole[3];
    int index;
    u32 object;

    if (at != NULL) {
        whole[0] = (s32)at[0];
        whole[1] = (s32)at[1];
        whole[2] = (s32)at[2];
        index = object_new_from_template(type, whole);
    } else {
        index = object_new_at_door(type, letter);
    }
    if (index < 0) {
        return -1;
    }
    object = object_address(index);
    if (drop != NULL && drop->item != DROP_NONE && drop->item != DROP_ITEM_85) {
        pie_add(object, (int)drop->item, 1, 0);
    }
    if (behaviour != -1) {
        ai_generated(object, behaviour);
    }
    if (target != NULL) {
        u32 state = get(object + OBJECT_STATE);

        if (state == OBJECT_STANDING) {
            movement_walk_to(index, target);
        } else if (state == STATE_FLYING) {
            movement_fly_to(index, target);
        }
    }
    return index;
}

/* silver.exe 0x0050F444: the items shuffled, and which characters carry
 * one marked (+0x394, a bit by their number). */
static void shuffle_drops(struct generator *g)
{
    struct drop shuffled[DROPS_MAX];
    int n = g->drop_count, total = g->per_wave * g->waves, i, r;

    for (i = 0; i < DROPS_MAX; i++) {
        shuffled[i].item = DROP_NONE;
        shuffled[i].value = DROP_NONE;
    }
    for (i = 0; i < n; i++) {
        r = (int)clock_random_range(0, n);
        while (shuffled[r].item != DROP_NONE) {
            r = (r + 1) % n;
        }
        shuffled[r] = g->drops[i];
    }
    if (n > total) {
        slv_log("generator %d: more items than characters\n", g->id);
        n = g->drop_count = total;
    }
    memcpy(g->drops, shuffled, sizeof(shuffled[0]) * (size_t)n);
    for (i = 0; i < n; i++) {
        r = (int)clock_random_range(0, total);
        while (g->drop_mask & (1u << (r & 31))) {
            r = (r + 1) % total;
        }
        g->drop_mask |= 1u << (r & 31);
    }
}

/* silver.exe 0x0050FF54: the wait before the next character. */
static void reset_wait(struct generator *g)
{
    if (g->delay_kind == DELAY_FIXED) {
        g->wait = g->delay;
    } else if (g->delay_kind == DELAY_RANDOM) {
        g->wait = (int)clock_random_range(g->delay_min, g->delay_max);
    }
}

/* silver.exe 0x0050E218: the template a wave starts with. */
static void pick_first_type(struct generator *g)
{
    if (g->type_order == TYPES_RANDOM) {
        g->type_start = (int)clock_random_range(0, g->per_wave);
    } else if (g->type_order == TYPES_NEXT_WAVE && g->type_count > 0) {
        g->type_start = (g->type_start + g->per_wave) % g->type_count;
    }
    /* Ours: the original reads past its templates when a wave has more
     * characters than templates. */
    g->type_next = g->type_count > 0 ? g->type_start % g->type_count : 0;
}

/* silver.exe 0x0050E435: one character of the wave, when it can come. */
static void put_one(struct generator *g)
{
    int ordinal = g->per_wave * g->waves_done + g->left - 1;
    static const struct drop no_drop = { DROP_NONE, DROP_NONE };
    const struct drop *drop = &no_drop;
    float at[3], target[3];
    int type, index = -1, came = 0;

    if (g->left == 0) {
        g->waves_done++;
        g->state = g->waves_done >= g->waves ? GEN_ALL_OUT : GEN_NEXT_WAVE;
        return;
    }
    type = g->types[g->type_next];
    if (!can_come(type)) {
        return;
    }
    if (g->drop_count > 0 && (g->drop_mask & (1u << (ordinal & 31)))) {
        drop = &g->drops[g->drop_count - 1];
    }
    switch (g->place) {
    case PLACE_AROUND:
        if (pick_target(g, target, target)) {
            float center[3];
            int radius = (int)clock_random_range((s32)g->radius_min, (s32)g->radius_max);

            memcpy(center, target, sizeof(center));
            came = point_around(center, radius, at);
            if (came) {
                index = put_there(g->behaviour, type, at, 0, center, drop);
            }
        }
        break;
    case PLACE_POINTS: {
        int i = g->point_next;

        if (g->point_count <= 0) {
            break;
        }
        if (g->place_pick == PICK_NEXT) {
            g->point_next = (g->point_next + 1) % g->point_count;
        } else if (g->place_pick == PICK_RANDOM) {
            i = g->point_next = (int)clock_random_range(0, g->point_count);
        }
        came = point_clear(g->points[i], CLEAR_REACH);
        if (came && pick_target(g, g->points[i], target)) {
            index = put_there(g->behaviour, type, g->points[i], 0, target, drop);
        }
        break;
    }
    case PLACE_DOORS: {
        int i = g->door_next, letter;
        const struct scenemap_door *door;

        if (g->door_count <= 0) {
            break;
        }
        if (g->place_pick == PICK_NEXT) {
            g->door_next = (g->door_next + 1) % g->door_count;
        } else if (g->place_pick == PICK_RANDOM) {
            i = (int)clock_random_range(0, g->door_count);
        }
        letter = (int)word_at(g->doors + 4 * (u32)i);
        door = door_of(g->doors, i);
        if (door == NULL || (letter == s_arrival_door && hero_at_arrival())) {
            break;
        }
        at[0] = door->x;
        at[1] = door->y;
        at[2] = door->z;
        came = 1;
        if (pick_target(g, at, target)) {
            index = put_there(g->behaviour, type, NULL, letter, target, drop);
        }
        break;
    }
    default:
        break;
    }
    if (!came || index < 0) {
        return;
    }
    {
        u32 object = object_address(index);

        slv_log("generator %d: template %d came, wave %d, %d left\n", g->id, type, g->waves_done + 1, g->left - 1);
        if (g->target == TARGET_HERO) {
            ai_set_target(object, g->target_hero);
        }
        g->put_any = 1;
        g->sent++;
        put(object + OBJECT_ID, get(object + OBJECT_ID) | TAG_FLAG | (u32)g->id << TAG_ID_SHIFT | (u32)ordinal);
        if (g->member_count < OBJECT_VIEW_MAX) {
            g->members[g->member_count++] = index;
        }
        if (drop != &no_drop) {
            g->drop_count--;
        }
        g->type_next = g->type_count > 0 ? (g->type_next + 1) % g->type_count : 0;
        g->left--;
        if (g->hold_mask != 0 && !g->woken) {
            /* Not done: 0x0048953C, which clears its movement's list. */
            g->hold_mask &= ai_running_mask(object);
            ai_pause(object, g->hold_mask);
            if (g->hold_resume != HOLD_UNTIL_WOKEN) {
                int r;

                for (r = 0; r < RESUMES_MAX && s_resumes[r].object != 0; r++) {
                }
                if (r < RESUMES_MAX) {
                    s_resumes[r].object = object;
                    s_resumes[r].ticks = (int)g->hold_resume;
                }
            }
        }
        g->state = GEN_WAIT;
    }
}

/* ---- waking --------------------------------------------------------- */

/* silver.exe 0x00511E78: every held character of the generator goes
 * on. Not done: the routine a character of flags +0x18 0x08000000 keeps
 * at part +0x80's +0x128, run first. */
static void wake_all(struct generator *g)
{
    int i;

    for (i = 0; i < g->member_count; i++) {
        u32 object = object_address(g->members[i]);

        if (ai_paused(object) != 0) {
            ai_resume(object);
        }
    }
    g->woken = 1;
}

/* silver.exe 0x00511D7C: a hero within reach of one of them. */
static int hero_near_them(const struct generator *g, float reach)
{
    float at[3], their[3];
    int i, k;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        if (object_kind(i) != 'H' || !position_of(i, at)) {
            continue;
        }
        for (k = 0; k < g->member_count; k++) {
            if (position_of(g->members[k], their) && distance(at, their) < reach) {
                return 1;
            }
        }
    }
    return 0;
}

/* silver.exe 0x0050EAE8: the wake conditions. */
static void check_wakes(struct generator *g)
{
    int i, k;

    for (i = 0; i < g->wake_count; i++) {
        const struct wake *w = &g->wakes[i];

        switch (w->kind) {
        case WAKE_HERO_NEAR_THEM:
            if (hero_near_them(g, (float)w->reach)) {
                wake_all(g);
            }
            break;
        case WAKE_HERO_NEAR_POINT:
            if (script_call(NATIVE_HERO_NEAR, w->reach, (s32)w->words, 0, 0) != 0) {
                wake_all(g);
            }
            break;
        case WAKE_HERO_PAST_LINE:
            if (script_call(NATIVE_HERO_PAST_LINE, (s32)w->words, 0, 0, 0) != 0) {
                wake_all(g);
            }
            break;
        case WAKE_ONE_HIT:
            for (k = 0; k < g->member_count; k++) {
                u32 object = object_address(g->members[k]);
                u32 part = get(object + OBJECT_PART_70);

                if (get(object + OBJECT_STATE) != STATE_5 && !(get(object + OBJECT_FLAGS_1C) & FLAGS_1C_HIT)) {
                    continue;
                }
                if (part != 0 && get(part + PART_70_HIT_BY) != 0) {
                    ai_set_target(object, get(part + PART_70_HIT_BY));
                }
                put(object + OBJECT_FLAGS_1C, get(object + OBJECT_FLAGS_1C) & ~FLAGS_1C_HIT);
                wake_all(g);
            }
            break;
        default:
            break;
        }
    }
}

/* ---- the tick ------------------------------------------------------- */

/* silver.exe 0x005119E4: its characters there, by the id in their
 * OBJECT_ID. */
static void find_members(struct generator *g)
{
    int i;

    g->member_count = 0;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 object = object_kind(i) != 0 ? object_address(i) : 0;

        if (object != 0 && (int)((get(object + OBJECT_ID) & TAG_ID_MASK) >> TAG_ID_SHIFT) == g->id) {
            g->members[g->member_count++] = i;
        }
    }
}

/* silver.exe 0x0050DFF8 */
static void tick(struct generator *g)
{
    find_members(g);
    switch (g->state) {
    case GEN_START:
        g->put_any = 0;
        shuffle_drops(g);
        g->woken = 0;
        g->waves_done = 0;
        g->state = GEN_NEXT_WAVE;
        break;
    case GEN_NEXT_WAVE:
        if (g->wave_start == WAVE_AT_ONCE) {
            pick_first_type(g);
            g->state = GEN_PUT;
        } else if (g->wave_start == WAVE_FEW_ENEMIES) {
            if (object_enemy_count() < g->enemies_below) {
                reset_wait(g);
                pick_first_type(g);
                g->state = GEN_PUT;
            }
        } else if (g->wave_start == WAVE_ON_FLAG) {
            if (get(g->flag) != 0) {
                reset_wait(g);
                pick_first_type(g);
                g->state = GEN_PUT;
            }
        }
        g->left = g->per_wave;
        break;
    case GEN_PUT:
        put_one(g);
        break;
    case GEN_WAIT:
        if (g->wait-- <= 0) {
            reset_wait(g);
            g->state = GEN_PUT;
        }
        break;
    case GEN_ALL_OUT:
        if (g->member_count == 0) {
            g->state = GEN_GONE;
        }
        break;
    case GEN_GONE:
        g->used = 0;
        return;
    default:
        break;
    }
    if (g->state != GEN_GONE && g->put_any && g->hold_resume == HOLD_UNTIL_WOKEN && !g->woken) {
        int i;

        for (i = 0; i < g->member_count && g->hold_mask != 0; i++) {
            ai_pause(object_address(g->members[i]), g->hold_mask);
        }
        if (g->hold_mask != 0) {
            check_wakes(g);
        }
    }
}


/* ---- the wandering generators ------------------------------------- */

/* Engine function 165 (silver.exe 0x005103D4) makes a wandering
 * generator (0x005100C0: an object with a 0x604 byte block at +0x64,
 * ticked by 0x005109D4 every tick from `delay` on). Its table, tokens
 * of a word each, to -1: */
enum {
    WTOKEN_PLACE = 0,           /* kind, then by kind (WPLACE_) */
    WTOKEN_DELAY = 5,           /* kind: 0 one wait, 1 the least and most */
    WTOKEN_BEHAVIOUR = 6,       /* +0x4E0: behaviour 1's value for ai_generated */
    WTOKEN_PICK = 8,            /* +0x0C: PICK_ */
    WTOKEN_HOLD = 11,           /* +0x5EC: their AI held until woken */
    WTOKEN_TYPES = 12,          /* templates to -1, at most 8 */
    WTOKEN_UNUSED_13 = 13,      /* +0x1F4: read, not used */
    WTOKEN_COUNT = 14,          /* kind: 0 the least and most, 1 one number */
    WTOKEN_LISTS = 15,          /* AI lists (engine function 263) to -1 */
    WTOKEN_LIST_ORDER = 16,     /* +0x240: 0 in turn, 1 at random */
    WTOKEN_WAKES = 17,          /* conditions to -1 (WWAKE_) */
    WTOKEN_CHANCE = 18,         /* +0x328: out of 100, that they come at all */
    WTOKEN_POINT = 19           /* +0x1AC: a point, read, not used */
};
enum { WPLACE_DOORS, WPLACE_POINTS, WPLACE_NONE };
enum { WWAKE_HERO_NEAR_THEM, WWAKE_HERO_NEAR_POINT, WWAKE_HERO_PAST_LINE, WWAKE_ONE_HIT };
/* Its states (+0x04). */
enum { W_START, W_MORE, W_WAIT, W_IDLE, W_GONE, W_WATCH, W_PUT, W_LAST_OUT };

#define WANDERERS_MAX 16                /* ours */
#define WANDER_HANDLE_BASE 0x57410000   /* ours */
#define WTYPES_MAX 8                    /* 0x0051061C: "Too many ..." */
#define WLISTS_MAX 8                    /* +0x220 to +0x240 */
#define WWAKES_MAX 8                    /* +0x248, 0x1C each, to +0x328 */
#define CHANCE_OUT_OF 100               /* 0x00510B6E */
#define ENEMIES_AT_MOST 8               /* 0x00510C15: no more while 8 are there */
#define HOLD_MASK 0xFFFFDFFDu           /* 0x00510FAB: all but behaviours 1 and 13 */
#define BEHAVIOUR_LIST 13               /* 0x00510DF5: walks its AI list */

struct wwake {
    s32 kind;
    u32 words;                          /* the entry's words in the script */
};

struct wanderer {
    int used, id, wait_first, state;
    int place, pick;                    /* +0x08, +0x0C */
    int door_count, door_next;          /* +0x10, +0x14 */
    u32 doors;                          /* +0x18: letters to -1 */
    int point_next, point_count;        /* +0x24, +0x28 */
    float points[POINTS_MAX][3];        /* +0x2C */
    int slot, left, type_count;         /* +0x1B8, +0x1BC, +0x1C0 */
    int count_min, count_max;           /* +0x1C4, +0x1C8 */
    int chosen[WTYPES_MAX];             /* +0x1CC */
    u8 types[WTYPES_MAX];               /* +0x1EC */
    int list_count, list_next;          /* +0x1F8, +0x1FC */
    u32 lists[WLISTS_MAX];              /* +0x220 */
    int list_order;                     /* +0x240 */
    int wake_count;                     /* +0x244 */
    struct wwake wakes[WWAKES_MAX];     /* +0x248 */
    int chance;                         /* +0x328 */
    u32 hero;                           /* +0x338 */
    int delay_kind, delay;              /* +0x4CC, +0x4D0 */
    int delay_min, delay_max, wait;     /* +0x4D4, +0x4D8, +0x4DC */
    s32 behaviour;                      /* +0x4E0 */
    int hold;                           /* +0x5EC */
    int members[OBJECT_VIEW_MAX];       /* +0x5F0: its list */
    int member_count;
    u32 on_list[OBJECT_VIEW_MAX];       /* the AI's +0x938: given a list, by pool index */
};

static struct wanderer s_wander[WANDERERS_MAX];

/* silver.exe 0x005103D4's reading of the table. 0 on an error. */
static int read_wander_table(struct wanderer *w, u32 at)
{
    s32 token, kind, word;

    for (;; at += 4) {
        token = (s32)(s8)(u8)word_at(at);
        if (token == TABLE_END) {
            break;
        }
        switch (token) {
        case WTOKEN_PLACE:
            w->place = word_at(at += 4);
            if (w->place == WPLACE_POINTS) {
                u32 points;

                w->point_count = word_at(at += 4);
                w->point_next = 0;
                points = (u32)word_at(at += 4);
                if (w->point_count > POINTS_MAX) {
                    slv_log("Too many generate waypoints, max = 32\n");
                    w->point_count = POINTS_MAX;
                }
                read_points(points, w->points, w->point_count);
            } else if (w->place == WPLACE_DOORS) {
                w->door_count = 0;
                w->door_next = 0;
                w->doors = at + 4;
                while (word_at(at += 4) != TABLE_END) {
                    w->door_count++;
                }
                if (w->door_count == 1) {
                    w->pick = PICK_FIRST;
                }
            } else if (w->place == WPLACE_NONE) {
                at += 8;                /* +0x1C, +0x20: read, not used */
            }
            break;
        case WTOKEN_PICK:
            w->pick = word_at(at += 4);
            break;
        case WTOKEN_POINT:
            at += 12;
            break;
        case WTOKEN_TYPES:
            w->type_count = 0;
            while ((word = word_at(at += 4)) != TABLE_END) {
                if (w->type_count == WTYPES_MAX) {
                    slv_log("wandering generator %d: too many characters\n", w->id);
                    continue;
                }
                w->types[w->type_count++] = (u8)word;
            }
            break;
        case WTOKEN_UNUSED_13:
        case WTOKEN_BEHAVIOUR:
        case WTOKEN_LIST_ORDER:
        case WTOKEN_CHANCE:
            word = word_at(at += 4);
            if (token == WTOKEN_BEHAVIOUR) {
                w->behaviour = word;
            } else if (token == WTOKEN_LIST_ORDER) {
                w->list_order = word;
            } else if (token == WTOKEN_CHANCE) {
                w->chance = word;
            }
            break;
        case WTOKEN_COUNT:
            kind = word_at(at += 4);
            if (kind == 0) {
                w->count_min = word_at(at += 4);
                w->count_max = word_at(at += 4);
            } else if (kind == 1) {
                w->count_min = w->count_max = word_at(at += 4);
            }
            break;
        case WTOKEN_LISTS:
            w->list_count = 0;
            while ((word = word_at(at += 4)) != TABLE_END) {
                if (w->list_count < WLISTS_MAX) {
                    w->lists[w->list_count++] = (u32)word;
                }
            }
            break;
        case WTOKEN_WAKES:
            w->wake_count = 0;
            while ((kind = word_at(at += 4)) != TABLE_END) {
                static const int WORDS[] = { 1, 4, 6, 0 };
                struct wwake k;

                k.kind = kind;
                k.words = at + 4;
                at += 4 * (u32)(kind >= 0 && kind < 4 ? WORDS[kind] : 0);
                if (w->wake_count < WWAKES_MAX) {
                    w->wakes[w->wake_count++] = k;
                }
            }
            break;
        case WTOKEN_DELAY:
            w->delay_kind = word_at(at += 4);
            if (w->delay_kind == DELAY_FIXED) {
                w->delay = word_at(at += 4);
            } else if (w->delay_kind == DELAY_RANDOM) {
                w->delay_min = word_at(at += 4);
                w->delay_max = word_at(at += 4);
            }
            break;
        case WTOKEN_HOLD:
            w->hold = 1;
            break;
        default:
            slv_log("Unknown token %d in wandering generator.\n", (int)token);
            return 0;
        }
    }
    if (w->place == WPLACE_POINTS && w->list_count > 0 && w->list_count < w->type_count) {
        slv_log("wandering generator %d: fewer AI lists than characters\n", w->id);
    }
    return 1;
}

/* silver.exe 0x0050FFC0: the wait before the next one. */
static void wander_reset_wait(struct wanderer *w)
{
    if (w->delay_kind == DELAY_FIXED) {
        w->wait = w->delay;
    } else if (w->delay_kind == DELAY_RANDOM) {
        w->wait = (int)clock_random_range(w->delay_min, w->delay_max);
    } else {
        w->wait = 0;
    }
}

/* silver.exe 0x00511898: `left` templates chosen, each once. */
static void choose_types(struct wanderer *w)
{
    int i, r;

    for (i = 0; i < w->left && i < w->type_count; i++) {
        r = (int)clock_random_range(0, w->type_count);
        while (w->chosen[r]) {
            r = (r + 1) % w->type_count;
        }
        w->chosen[r] = 1;
    }
}

/* silver.exe 0x00511798: the AI list the next one walks. The original's
 * random pick waits for a list already given (+0x200 set); ours takes
 * any. */
static u32 next_list(struct wanderer *w)
{
    int i = w->list_next;

    if (w->list_count <= 0) {
        return 0;
    }
    if (w->list_order == 0) {
        w->list_next = (w->list_next + 1) % w->list_count;
    } else {
        i = w->list_next = (int)clock_random_range(0, w->list_count);
    }
    return w->lists[i];
}


/* A point of the wanderer's by its pick; NULL when it has none. */
static const float *wander_point(struct wanderer *w)
{
    int i = w->point_next;

    if (w->point_count <= 0) {
        return NULL;
    }
    if (w->pick == PICK_NEXT) {
        w->point_next = (w->point_next + 1) % w->point_count;
    } else if (w->pick == PICK_RANDOM) {
        i = w->point_next = (int)clock_random_range(0, w->point_count);
    }
    return w->points[i];
}

/* A door's letter by its pick; -1 for the door the party came in by
 * (0x0056B7C4) or none. */
static int wander_door(struct wanderer *w)
{
    int i = w->door_next, letter;

    if (w->door_count <= 0) {
        return -1;
    }
    if (w->pick == PICK_NEXT) {
        w->door_next = (w->door_next + 1) % w->door_count;
    } else if (w->pick == PICK_RANDOM) {
        i = (int)clock_random_range(0, w->door_count);
    }
    letter = (int)word_at(w->doors + 4 * (u32)i);
    if (letter == s_arrival_door || door_of(w->doors, i) == NULL) {
        return -1;
    }
    return letter;
}

/* After one came: its tag (0x005119A8), and its AI held when asked. */
static void wander_came(struct wanderer *w, int index, int slot)
{
    u32 object = object_address(index);
    float at[3];

    put(object + OBJECT_ID, get(object + OBJECT_ID) | TAG_FLAG | (u32)w->id << TAG_ID_SHIFT | (u32)slot);
    if (w->member_count < OBJECT_VIEW_MAX) {
        w->members[w->member_count++] = index;
    }
    w->chosen[slot] = 0;
    w->left--;
    if (position_of(index, at)) {
        slv_log("wandering generator %d: template %d came at %.0f %.0f %.0f, %d left\n", w->id, w->types[slot],
                (double)at[0], (double)at[1], (double)at[2], w->left);
    }
}

/* silver.exe 0x00510C44: one chosen template put before they are woken. */
static void wander_put(struct wanderer *w)
{
    int slot, type, index = -1, letter;
    const float *at;
    u32 object;

    if (w->wait-- >= 0 || w->slot >= w->type_count) {
        return;
    }
    slot = w->slot++;
    type = w->types[slot];
    if (!w->chosen[slot] || object_template_sleeps(type)) {
        return;
    }
    switch (w->place) {
    case WPLACE_POINTS:
        if ((at = wander_point(w)) != NULL && point_clear(at, CLEAR_REACH)) {
            index = put_there(w->behaviour, type, at, 0, NULL, NULL);
            if (index >= 0 && w->list_count > 0) {
                object = object_address(index);
                script_call(NATIVE_START_BEHAVIOUR, (s32)object, BEHAVIOUR_LIST, 0, 0);
                script_call(NATIVE_SET_LIST, (s32)object, (s32)next_list(w), 0, 0);
                w->on_list[index] = object;
            }
        }
        break;
    case WPLACE_DOORS:
        /* The original sends it toward the door slot's +0x28 point; ours
         * leaves it at the door. */
        if ((letter = wander_door(w)) >= 0) {
            index = put_there(w->behaviour, type, NULL, letter, NULL, NULL);
        }
        break;
    default:
        break;
    }
    if (index < 0) {
        return;
    }
    if (w->left - 1 != 0) {
        wander_reset_wait(w);
    }
    wander_came(w, index, slot);
    if (w->hold || w->list_count > 0) {
        ai_pause(object_address(index), HOLD_MASK);
    }
}

/* silver.exe 0x00511322: one more, once woken, toward the hero. */
static void wander_more(struct wanderer *w)
{
    int slot, type, index = -1, letter, hero;
    const float *at;
    float target[3], from[3];
    int have_target;

    if (object_enemy_count() >= ENEMIES_AT_MOST) {
        return;
    }
    if (w->left == 0) {
        w->state = W_LAST_OUT;
        return;
    }
    slot = w->left - 1;
    type = w->types[slot];
    if (!w->chosen[slot] || !can_come(type)) {
        return;
    }
    switch (w->place) {
    case WPLACE_POINTS:
        if ((at = wander_point(w)) != NULL && point_clear(at, CLEAR_REACH)) {
            hero = w->hero != 0 ? object_index(w->hero) : -1;
            have_target = hero >= 0 && position_of(hero, target);
            index = put_there(w->behaviour, type, at, 0, have_target ? target : NULL, NULL);
        }
        break;
    case WPLACE_DOORS:
        if ((letter = wander_door(w)) >= 0) {
            const struct scenemap_door *door = scenemap_door(s_map, letter);

            from[0] = door->x;
            from[1] = door->y;
            from[2] = door->z;
            hero = nearest_hero(from);  /* 0x0050FA34 with its target fields 0 */
            have_target = hero >= 0 && position_of(hero, target);
            index = put_there(w->behaviour, type, NULL, letter, have_target ? target : NULL, NULL);
        }
        break;
    default:
        break;
    }
    if (index < 0) {
        return;
    }
    wander_came(w, index, slot);
    w->state = W_WAIT;
}

/* silver.exe 0x00511F1C, 0x00511E78 / 0x00511F70: they all go for the
 * hero, and on. */
static void wander_wake(struct wanderer *w, u32 hero)
{
    int i;

    slv_log("wandering generator %d: woken, %d there\n", w->id, w->member_count);
    for (i = 0; i < w->member_count; i++) {
        u32 object = object_address(w->members[i]);

        if (hero != 0) {
            ai_set_target(object, hero);
        }
        /* One still on its list (+0x938) is let go at the list's end. */
        if (ai_paused(object) != 0 && w->on_list[w->members[i]] != object) {
            ai_resume(object);
        }
    }
    w->state = W_MORE;
}

/* silver.exe 0x00510FD8: the wake conditions; with none, they go for a
 * hero at once. */
static void wander_watch(struct wanderer *w)
{
    int i, k;
    float at[3], their[3];

    for (i = 0; i < w->wake_count; i++) {
        const struct wwake *c = &w->wakes[i];
        s32 hero = 0;

        switch (c->kind) {
        case WWAKE_HERO_NEAR_THEM:
            for (k = 0; k < OBJECT_VIEW_MAX && hero == 0; k++) {
                int m;

                if (object_kind(k) != 'H' || !position_of(k, at)) {
                    continue;
                }
                for (m = 0; m < w->member_count; m++) {
                    if (position_of(w->members[m], their) && distance(at, their) < (float)word_at(c->words)) {
                        hero = (s32)object_address(k);
                        break;
                    }
                }
            }
            break;
        case WWAKE_HERO_NEAR_POINT:
            hero = script_call(NATIVE_HERO_NEAR, word_at(c->words + 12), (s32)c->words, 0, 0);
            break;
        case WWAKE_HERO_PAST_LINE:
            hero = script_call(NATIVE_HERO_PAST_LINE, (s32)c->words, 0, 0, 0);
            break;
        case WWAKE_ONE_HIT:
            for (k = 0; k < w->member_count; k++) {
                u32 object = object_address(w->members[k]);
                u32 part = get(object + OBJECT_PART_70);

                if ((part != 0 && get(part + PART_70_130) != 0) || get(object + OBJECT_STATE) == STATE_DYING) {
                    wander_wake(w, 0);
                    return;
                }
            }
            break;
        default:
            break;
        }
        if (hero != 0) {
            w->hero = (u32)hero;
            wander_wake(w, w->hero);
            return;
        }
    }
    if (w->wake_count == 0) {
        int hero = random_hero();

        w->hero = hero >= 0 ? object_address(hero) : 0;
        wander_wake(w, w->hero);
    }
    if (w->state == W_WATCH && w->member_count == 0 && w->left == 0) {
        w->state = W_GONE;
    }
}

/* silver.exe 0x005119E4: its characters there. */
static void wander_find_members(struct wanderer *w)
{
    int i;

    w->member_count = 0;
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        u32 object = object_kind(i) != 0 ? object_address(i) : 0;

        if (object != 0 && (get(object + OBJECT_ID) & TAG_FLAG)
            && (int)((get(object + OBJECT_ID) & TAG_ID_MASK) >> TAG_ID_SHIFT) == w->id) {
            w->members[w->member_count++] = i;
        } else if (w->on_list[i] != 0 && w->on_list[i] != object) {
            w->on_list[i] = 0;
        }
    }
}

/* silver.exe 0x005109D4 */
static void wander_tick(struct wanderer *w)
{
    int i;

    switch (w->state) {
    case W_START:
        if ((int)clock_random_range(0, CHANCE_OUT_OF) <= w->chance) {
            if (w->count_max != 0) {
                w->left = (int)clock_random_range(w->count_min, w->count_max + 1);
            } else {
                w->left = (int)clock_random_range(1, w->type_count + 1);
            }
            if (w->left > w->type_count) {
                w->left = w->type_count;    /* ours: each template comes once */
            }
            choose_types(w);
            w->slot = 0;
            w->state = W_PUT;
        } else {
            w->state = W_GONE;
        }
        break;
    case W_PUT:
        /* With doors and wake conditions the original puts none here and
         * stays: so does ours. */
        if ((w->place == WPLACE_POINTS || w->wake_count == 0) && object_enemy_count() < ENEMIES_AT_MOST
            && w->slot < w->type_count && can_come(w->types[w->slot])) {
            wander_put(w);
        }
        if (w->slot == w->type_count) {
            w->state = W_WATCH;
        }
        break;
    case W_WATCH:
        wander_watch(w);
        break;
    case W_MORE:
        wander_more(w);
        break;
    case W_WAIT:
        if (w->wait-- <= 0) {
            wander_reset_wait(w);
            w->state = W_MORE;
        }
        break;
    case W_LAST_OUT:
        if (w->member_count == 0) {
            w->state = W_GONE;
        }
        break;
    case W_GONE:
        w->used = 0;
        return;
    default:
        break;
    }
    wander_find_members(w);
    /* silver.exe 0x00511710: one that walked its list to the end goes on. */
    for (i = 0; i < w->member_count; i++) {
        int m = w->members[i];
        u32 object = object_address(m);

        if (w->on_list[m] == object && script_call(NATIVE_LIST_ENDED, (s32)object, 0, 0, 0) != 0
            && ai_paused(object) != 0) {
            ai_resume(object);
            w->on_list[m] = 0;
        }
    }
}

/* Engine function 165 (silver.exe 0x005103D4): f165(&table, delay), a
 * wandering generator that starts `delay` ticks later; its handle. */
static s32 native_wander(s32 table, s32 delay, s32 c, s32 d)
{
    struct wanderer *w = NULL;
    int i;

    (void)c;
    (void)d;
    for (i = 0; i < WANDERERS_MAX && w == NULL; i++) {
        if (!s_wander[i].used) {
            w = &s_wander[i];
        }
    }
    if (w == NULL) {
        slv_log("Wandering Generator Error: Too many baddies.\n");
        return 0;
    }
    memset(w, 0, sizeof(*w));
    w->used = 1;
    w->id = s_next_id++;
    w->behaviour = -1;
    w->wait_first = (int)delay;
    w->state = W_START;
    if (!read_wander_table(w, (u32)table)) {
        w->used = 0;
        return 0;
    }
    slv_log("wandering generator %d: place %d, %d templates, %d-%d of them, chance %d, %d wake conditions (first %d)\n",
            w->id, w->place, w->type_count, w->count_min, w->count_max, w->chance, w->wake_count,
            w->wake_count > 0 ? (int)w->wakes[0].kind : -1);
    return WANDER_HANDLE_BASE + w->id;
}

int generate_group_done(s32 group)
{
    int i;

    for (i = 0; i < GENERATORS_MAX; i++) {
        if (s_gen[i].used && s_gen[i].behaviour == group && s_gen[i].state != GEN_GONE) {
            return 0;
        }
    }
    return 1;
}

void generate_tick(void)
{
    int i;

    for (i = 0; i < RESUMES_MAX; i++) {
        struct resume *r = &s_resumes[i];

        if (r->object != 0 && --r->ticks <= 0) {
            if (object_index(r->object) >= 0) {
                ai_resume(r->object);
            }
            r->object = 0;
        }
    }
    for (i = 0; i < GENERATORS_MAX; i++) {
        struct generator *g = &s_gen[i];

        if (!g->used || (g->wait_first > 0 && --g->wait_first > 0)) {
            continue;
        }
        tick(g);
    }
    for (i = 0; i < WANDERERS_MAX; i++) {
        struct wanderer *w = &s_wander[i];

        if (!w->used || (w->wait_first > 0 && --w->wait_first > 0)) {
            continue;
        }
        wander_tick(w);
    }
}

/* ---- the engine functions ------------------------------------------ */

/* Engine function 164 (silver.exe 0x0050D8A8): f164(&table, delay), a
 * generator that starts `delay` ticks later; its handle. Not done: the
 * check that the points are on the floor (0x0050ED60, 0x0050EDD8). */
int generate_sent(s32 handle)
{
    int i;

    for (i = 0; i < GENERATORS_MAX; i++) {
        if (s_gen[i].used && HANDLE_BASE + s_gen[i].id == handle) {
            return s_gen[i].state == GEN_ALL_OUT || s_gen[i].state == GEN_GONE ? -1 : s_gen[i].sent;
        }
    }
    return -1;
}

static s32 native_generate(s32 table, s32 delay, s32 c, s32 d)
{
    struct generator *g = NULL;
    int i;

    (void)c;
    (void)d;
    for (i = 0; i < GENERATORS_MAX && g == NULL; i++) {
        if (!s_gen[i].used) {
            g = &s_gen[i];
        }
    }
    if (g == NULL) {
        slv_log("generator: too many at once\n");
        return 0;
    }
    memset(g, 0, sizeof(*g));
    g->behaviour = -1;
    g->id = s_next_id++;
    if (!read_table(g, (u32)table)) {
        return 0;
    }
    g->used = 1;
    g->wait_first = delay;
    g->state = GEN_START;
    return HANDLE_BASE + g->id;
}

/* Engine function 290 (silver.exe 0x0050EF3C): f290(generator), whether
 * waves are still to come. */
static s32 native_waves_to_come(s32 handle, s32 b, s32 c, s32 d)
{
    const struct generator *g = by_handle(handle);

    (void)b;
    (void)c;
    (void)d;
    return g != NULL && g->waves_done < g->waves;
}

/* Engine function 10 (silver.exe 0x00511C30): f10(generator), whether
 * all its waves are out. */
static s32 native_all_out(s32 handle, s32 b, s32 c, s32 d)
{
    const struct generator *g = by_handle(handle);

    (void)b;
    (void)c;
    (void)d;
    return g != NULL && g->state == GEN_ALL_OUT;
}

/* Engine function 9 (silver.exe 0x00511AE4): f9(generator), whether all
 * its characters are gone. The original frees a generator then; ours
 * answers 1 for one it no longer has. */
static s32 native_all_gone(s32 handle, s32 b, s32 c, s32 d)
{
    const struct generator *g = by_handle(handle);

    (void)b;
    (void)c;
    (void)d;
    return g == NULL || g->state == GEN_GONE;
}

/* Engine function 291 (silver.exe 0x00510278): f291(wandering
 * generator), 0 once its last is out or all are gone. */
static s32 native_wander_goes_on(s32 handle, s32 b, s32 c, s32 d)
{
    int i;

    (void)b;
    (void)c;
    (void)d;
    for (i = 0; i < WANDERERS_MAX; i++) {
        if (s_wander[i].used && WANDER_HANDLE_BASE + s_wander[i].id == handle) {
            return s_wander[i].state != W_LAST_OUT && s_wander[i].state != W_GONE;
        }
    }
    return 0;
}

void generate_set_scene(const struct scenemap *map, int arrival_door)
{
    s_map = map;
    s_arrival_door = arrival_door;
}

void generate_leave_scene(void)
{
    memset(s_gen, 0, sizeof(s_gen));
    memset(s_wander, 0, sizeof(s_wander));
    memset(s_resumes, 0, sizeof(s_resumes));
}

void generate_init_natives(void)
{
    script_set_native(NATIVE_GENERATE, native_generate);
    script_set_native(NATIVE_WAVES_TO_COME, native_waves_to_come);
    script_set_native(NATIVE_ALL_OUT, native_all_out);
    script_set_native(NATIVE_ALL_GONE, native_all_gone);
    script_set_native(NATIVE_WANDER, native_wander);
    script_set_native(NATIVE_WANDER_GOES_ON, native_wander_goes_on);
}

void generate_free_natives(void)
{
    script_set_native(NATIVE_GENERATE, NULL);
    script_set_native(NATIVE_WAVES_TO_COME, NULL);
    script_set_native(NATIVE_ALL_OUT, NULL);
    script_set_native(NATIVE_ALL_GONE, NULL);
    script_set_native(NATIVE_WANDER, NULL);
    script_set_native(NATIVE_WANDER_GOES_ON, NULL);
    generate_leave_scene();
}
