/*
 * route.c - a test route for the player's hero (route.h).
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "combat.h"
#include "control.h"
#include "dialog.h"
#include "object.h"
#include "pie.h"
#include "piemenu.h"
#include "movement.h"
#include "player.h"
#include "fxscript.h"
#include "input.h"
#include "silvorb.h"
#include "items.h"
#include "magic.h"
#include "mapscreen.h"
#include "route.h"
#include "script.h"
#include "silver.h"

#define ROUTE_MAX 16384
#define ROUTE_LINE_MAX 160

enum order_kind { ORDER_WALK, ORDER_DOOR, ORDER_USE, ORDER_PICK_UP, ORDER_RING, ORDER_CHOOSE, ORDER_ATTACK, ORDER_FIGHT, ORDER_WHERE, ORDER_GIVE, ORDER_HEAL, ORDER_SPOT, ORDER_ANSWER, ORDER_CONFIRM, ORDER_STEER, ORDER_HURT, ORDER_PRESS, ORDER_GUARD, ORDER_CLEAR, ORDER_TRAVEL, ORDER_PICK, ORDER_GOTO, ORDER_READY, ORDER_HOLD, ORDER_STICK, ORDER_POINT, ORDER_CLICK, ORDER_EFFECT };
#define ROUTE_NAME_SIZE 32
#define USE_TRIES 8
#define GOTO_WAIT_TICKS 300             /* a goto waits this long for its door to open */

struct order {
    int tick;
    enum order_kind kind;
    float point[3];
    int letter;
    char name[ROUTE_NAME_SIZE];
};

static struct order s_orders[ROUTE_MAX];
static int s_count, s_next;
static float s_steer[2];                /* the steer order's direction, until s_steer_until */
static float s_stick[2];                /* the stick order's push, */
static int s_stick_right;               /* of the right stick (rstick), */
static int s_stick_until;               /* until this tick */
static int s_steer_until;
#define CLEAR_MOST 6000                  /* ours: a clear order gives up after these ticks, unless it says */
static int s_late;                       /* the ticks clear orders held the route back */
#define CLEAR_QUIET 300                  /* ours: and is done after these ticks with no foe (waves come) */
static int s_clearing;                   /* the ticks the clear order has fought */
static int s_quiet;                      /* the ticks since it last had a foe */
static int s_guard;                      /* the guard order was given */
static u32 s_pressed;                   /* the actions a press order holds this tick */
static u32 s_hold;                      /* the hold orders' actions, */
static int s_hold_until[INPUT_ACTION_COUNT]; /* each down until its tick */

static int action_named(const char *name)
{
    static const struct { const char *name; int action; } ACTIONS[] = {
        { "map", INPUT_MAP }, { "confirm", INPUT_CONFIRM }, { "cancel", INPUT_CANCEL },
        { "up", INPUT_UP }, { "down", INPUT_DOWN }, { "left", INPUT_LEFT }, { "right", INPUT_RIGHT },
        { "debug", INPUT_DEBUG }, { "menu", INPUT_MENU }, { "hero_next", INPUT_HERO_NEXT },
        { "hero_prev", INPUT_HERO_PREV }, { "hero_all", INPUT_HERO_ALL }, { "hero_1", INPUT_HERO_1 },
        { "hero_2", INPUT_HERO_2 }, { "hero_3", INPUT_HERO_3 }, { "focus_next", INPUT_PAGE_NEXT },
        { "focus_prev", INPUT_PAGE_PREV }, { "stance", INPUT_STANCE }, { "attack", INPUT_ATTACK },
        { "right_button", INPUT_POINTER_SECONDARY }
    };
    size_t i;

    for (i = 0; i < sizeof(ACTIONS) / sizeof(ACTIONS[0]); i++) {
        if (strcmp(name, ACTIONS[i].name) == 0) {
            return ACTIONS[i].action;
        }
    }
    return -1;
}

/* As a player would: when no foe can be walked to (one that shoots from
 * a perch), the hero takes what shoots (the ranged ring's first), and
 * its own weapon again when one can be, or when the fight is over. */
#define ARM_EVERY 60
#define HERO_IN_HAND 0xF0               /* part +0x70: the weapon, as pie.c's */
static int s_shoots;                    /* it took what shoots, */
static u32 s_put_away;                  /* for this, 0 nothing */

static u32 word_of(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

static u32 in_hand(u32 address)
{
    return word_of(word_of(address + OBJECT_PART_70) + HERO_IN_HAND);
}

/* An orb while there is magic for it, else the ranged ring's first. */
static u32 what_shoots(u32 address)
{
    static const char *const ORBS[] = { "fire", "lightning", "ice", "acid", "earth" };
    size_t i;

    for (i = 0; i < sizeof(ORBS) / sizeof(ORBS[0]); i++) {
        u32 orb = pie_item_named(address, ORBS[i]);

        if (orb != 0 && magic_can_cast(address, orb, MAGIC_COST_CAST)) {
            return orb;
        }
    }
    return pie_first_in_node(address, PIE_RANGED);
}

static int s_unreached;                 /* foes, none to walk to and nothing that shoots */
static void clear_arm(int hero, int fighting)
{
    u32 address = object_address(hero), shoots;
    int n, foe, foes = 0, near = 0;

    for (n = 0; fighting && (foe = object_enemy(n)) >= 0; n++) {
        if (!combat_dying(foe)) {
            foes++;
            near += movement_can_reach(hero, foe);
        }
    }
    if (fighting && combat_busy(hero)) {
        return;
    }
    s_unreached = foes > 0 && near == 0 && what_shoots(address) == 0;
    if (foes > 0 && near == 0 && (shoots = what_shoots(address)) != 0 && in_hand(address) != shoots) {
        if (!s_shoots) {
            s_put_away = in_hand(address);
        }
        combat_stop(hero);
        pie_ready(address, shoots);
        s_shoots = 1;
        slv_log("route: no foe to walk to: it shoots (weapon 0x%x put away)\n", (unsigned)s_put_away);
    } else if (s_shoots && (foes == 0 || near > 0)) {
        combat_stop(hero);
        /* The story may have taken it: another sword. */
        if (s_put_away == 0 || !pie_holds(address, s_put_away)) {
            s_put_away = pie_first_in_node(address, PIE_SWORDS);
        }
        if (s_put_away != 0) {
            pie_ready(address, s_put_away);
        }
        s_put_away = 0;
        s_shoots = 0;
        slv_log("route: its own weapon again\n");
    }
}

/* None to walk to, and nothing that shoots: a scroll's special move, as
 * Falcon in Nether, from the nearest place it can stand at. */
#define LEAP_NEAR 200
#define LEAP_FAR 700
#define LEAP_STEP 100
#define LEAP_WAYS 16
#define LEAP_EVERY 120
static int clear_leap(int hero)
{
    struct object_view v, t;
    int n, foe, way, d;

    if (combat_fighting(hero)) {
        combat_stop(hero);
    }
    if (!object_view(hero, &v) || combat_busy(hero) || movement_walking(hero) || s_clearing % LEAP_EVERY != 0) {
        return 0;
    }
    for (n = 0; (foe = object_enemy(n)) >= 0; n++) {
        if (combat_dying(foe) || !object_view(foe, &t)) {
            continue;
        }
        for (d = LEAP_NEAR; d <= LEAP_FAR; d += LEAP_STEP) {
            float dx = t.position[0] - v.position[0], dz = t.position[2] - v.position[2];

            if (dx * dx + dz * dz <= (float)d * (float)d) {
                return combat_special(hero, t.position);
            }
            for (way = 0; way < LEAP_WAYS; way++) {
                float a = 6.2831853f * (float)way / LEAP_WAYS, at[3];

                at[0] = t.position[0] + sinf(a) * (float)d;
                at[1] = v.position[1];
                at[2] = t.position[2] + cosf(a) * (float)d;
                if (movement_walk_to(hero, at) && movement_walking(hero)) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* With what shoots in hand, it does not fire across the scene at a foe
 * that moves, but walks nearer first, as a player would. */
#define CLOSE_FAR 1200.0f
#define CLOSE_NEAR 700.0f
static int clear_close(int hero)
{
    static int closing;
    struct object_view v, t;
    float best = 0;
    int n, foe, to = -1;

    if (s_shoots || !combat_shoots(hero) || combat_busy(hero) || !object_view(hero, &v)) {
        closing = 0;
        return 0;
    }
    for (n = 0; (foe = object_enemy(n)) >= 0; n++) {
        float dx, dz;

        if (combat_dying(foe) || !object_view(foe, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if (to < 0 || dx * dx + dz * dz < best) {
            best = dx * dx + dz * dz;
            to = foe;
        }
    }
    if (to < 0 || best < CLOSE_NEAR * CLOSE_NEAR || (!closing && best < CLOSE_FAR * CLOSE_FAR)
        || !movement_can_reach(hero, to)) {
        closing = 0;
        return 0;
    }
    if (!closing || !movement_walking(hero)) {
        closing = 1;
        combat_stop(hero);
        object_view(to, &t);
        movement_set_run(hero, 1);
        return movement_walk_to(hero, t.position);
    }
    return 1;
}

/* None near: it goes for the nearest it can walk to. */
static int clear_go(int hero)
{
    struct object_view v, t;
    float best = 0;
    int n, foe, to = -1;

    if (!object_view(hero, &v)) {
        return 0;
    }
    for (n = 0; (foe = object_enemy(n)) >= 0; n++) {
        float dx, dz;

        if (combat_dying(foe) || !object_view(foe, &t)) {
            continue;
        }
        dx = t.position[0] - v.position[0];
        dz = t.position[2] - v.position[2];
        if ((to < 0 || dx * dx + dz * dz < best) && movement_can_reach(hero, foe)) {
            best = dx * dx + dz * dz;
            to = foe;
        }
    }
    if (to >= 0) {
        combat_fight(hero, to);
    }
    return to >= 0;
}

/* What strikes the hardest of what the party has. */
static u32 best_sword(u32 address)
{
    static const char *const BLADES[] = {
        "shrtswrd", "daveswrd", "longswrd", "bastswrd", "bipennis", "hammer", "polearm", "dualswrd"
    };
    u32 best = pie_first_in_node(address, PIE_SWORDS);
    size_t i;

    for (i = 0; i < sizeof(BLADES) / sizeof(BLADES[0]); i++) {
        u32 item = pie_item_named(address, BLADES[i]);

        if (item != 0 && combat_item_stat(address, item) > combat_item_stat(address, best)) {
            best = item;
        }
    }
    return best;
}

/* Silver's orb: the magic orb of the element it is, thrown at it again
 * and again; the magic it lacks is given. Its help first, with a sword.
 * 0 when there is none. */
static int clear_orb(int hero)
{
    int orb, element = silvorb_element(&orb), i, foe;
    u32 address = object_address(hero), item;
    struct object_view v;

    if (element < 0 || !object_view(orb, &v)) {
        return 0;
    }
    if (combat_busy(hero)) {
        return 1;
    }
    for (i = 0; (foe = object_enemy(i)) >= 0; i++) {
        u32 sword = best_sword(address);

        if (foe == orb || combat_dying(foe) || !combat_foes(address, object_address(foe)) || sword == 0) {
            continue;
        }
        if (in_hand(address) != sword) {
            combat_stop(hero);
            pie_ready(address, sword);
            slv_log("route: the strongest sword, %d\n", combat_item_stat(address, sword));
        } else if (!combat_fighting(hero)) {
            combat_fight(hero, foe);
        }
        return 1;
    }
    combat_stop(hero);
    item = pie_item_named(address, items_name(element));
    if (item == 0) {
        pie_add(address, element, 0, 0);
        slv_log("route: the %s orb given\n", items_name(element));
    } else if (in_hand(address) != item) {
        combat_stop(hero);
        pie_ready(address, item);
    } else {
        if (!magic_can_cast(address, item, MAGIC_COST_CAST)) {
            slv_log("route: magic given\n");
            combat_heal(hero);
        }
        combat_move(hero, COMBAT_NORMAL_ATTACK, v.position);
    }
    return 1;
}

int route_load(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[ROUTE_LINE_MAX];
    int n = 0;

    s_guard = 0;
    s_late = 0;
    s_clearing = 0;
    s_quiet = 0;
    s_put_away = 0;
    s_shoots = 0;
    if (f == NULL) {
        slv_log("route: cannot read %s\n", path);
        return 0;
    }
    s_count = s_next = 0;
    while (fgets(line, sizeof(line), f) != NULL) {
        struct order o;
        char word[16], letter;

        n++;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
            continue;
        }
        memset(&o, 0, sizeof(o));
        if (sscanf(line, "%d %15s", &o.tick, word) != 2) {
            slv_log("route: %s:%d not understood\n", path, n);
            fclose(f);
            return 0;
        }
        if (strcmp(word, "walk") == 0
            && sscanf(line, "%*d %*s %f %f %f", &o.point[0], &o.point[1], &o.point[2]) == 3) {
            o.kind = ORDER_WALK;
        } else if (strcmp(word, "door") == 0 && sscanf(line, "%*d %*s %c", &letter) == 1
                   && letter >= 'A' && letter <= 'Z') {
            o.kind = ORDER_DOOR;
            o.letter = letter - 'A';
        } else if (strcmp(word, "goto") == 0 && sscanf(line, "%*d %*s %31s", o.name) == 1) {
            o.kind = ORDER_GOTO;
        } else if (strcmp(word, "use") == 0 && sscanf(line, "%*d %*s %31s", o.name) == 1) {
            o.kind = ORDER_USE;
            if (sscanf(line, "%*d %*s %*s %d", &o.letter) != 1) {
                o.letter = 1;           /* the nth of that name */
            }
        } else if (strcmp(word, "travel") == 0 && sscanf(line, "%*d %*s %31[^\n]", o.name) == 1) {
            o.kind = ORDER_TRAVEL;
        } else if (strcmp(word, "spot") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_SPOT;
        } else if (strcmp(word, "attack") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_ATTACK;
        } else if (strcmp(word, "fight") == 0) {
            o.kind = ORDER_FIGHT;
        } else if (strcmp(word, "dodge") == 0) {
            o.kind = ORDER_ATTACK;
            o.letter = PLAYER_DODGE;
        } else if (strcmp(word, "ring") == 0) {
            o.kind = ORDER_RING;
        } else if (strcmp(word, "choose") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_CHOOSE;
        } else if (strcmp(word, "pick") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_PICK;
        } else if (strcmp(word, "answer") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_ANSWER;
        } else if (strcmp(word, "ready") == 0 && sscanf(line, "%*d %*s %31s", o.name) == 1) {
            o.kind = ORDER_READY;
        } else if (strcmp(word, "pickup") == 0) {
            o.kind = ORDER_PICK_UP;
            if (sscanf(line, "%*d %*s %31s", o.name) != 1) {
                o.name[0] = '\0';
            }
        } else if (strcmp(word, "steer") == 0
                   && sscanf(line, "%*d %*s %f %f %d", &o.point[0], &o.point[1], &o.letter) == 3) {
            o.kind = ORDER_STEER;
        } else if ((strcmp(word, "stick") == 0 || strcmp(word, "rstick") == 0)
                   && sscanf(line, "%*d %*s %f %f %d", &o.point[0], &o.point[1], &o.letter) == 3) {
            /* stick <x> <y> <ticks>: the left stick pushed so, as a pad;
             * rstick the right one */
            snprintf(o.name, sizeof(o.name), "%s", word);
            o.kind = ORDER_STICK;
        } else if ((strcmp(word, "point") == 0 || strcmp(word, "click") == 0)
                   && sscanf(line, "%*d %*s %f %f", &o.point[0], &o.point[1]) == 2) {
            o.kind = strcmp(word, "point") == 0 ? ORDER_POINT : ORDER_CLICK;
        } else if (strcmp(word, "confirm") == 0) {
            o.kind = ORDER_CONFIRM;
        } else if (strcmp(word, "give") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_GIVE;
        } else if (strcmp(word, "heal") == 0) {
            o.kind = ORDER_HEAL;
        } else if (strcmp(word, "clear") == 0) {
            o.kind = ORDER_CLEAR;
            if (sscanf(line, "%*d %*s %d", &o.letter) != 1 || o.letter <= 0) {
                o.letter = CLEAR_MOST;
            }
        } else if (strcmp(word, "guard") == 0) {
            o.kind = ORDER_GUARD;
        } else if (strcmp(word, "hold") == 0 && sscanf(line, "%*d %*s %31s %d", o.name, &o.letter) == 2) {
            /* hold <action> <ticks>: down that long, as a held button */
            o.kind = ORDER_HOLD;
            if (action_named(o.name) < 0) {
                slv_log("route: %s:%d: no action %s\n", path, n, o.name);
                fclose(f);
                return 0;
            }
        } else if (strcmp(word, "press") == 0 && sscanf(line, "%*d %*s %31s", o.name) == 1) {
            o.kind = ORDER_PRESS;
            if (action_named(o.name) < 0) {
                slv_log("route: %s:%d: no action %s\n", path, n, o.name);
                fclose(f);
                return 0;
            }
        } else if (strcmp(word, "hurt") == 0 && sscanf(line, "%*d %*s %d", &o.letter) == 1) {
            o.kind = ORDER_HURT;
        } else if (strcmp(word, "effect") == 0 && sscanf(line, "%*d %*s %31s %d", o.name, &o.letter) == 2) {
            o.kind = ORDER_EFFECT;
        } else if (strcmp(word, "where") == 0) {
            o.kind = ORDER_WHERE;
        } else {
            slv_log("route: %s:%d not understood\n", path, n);
            fclose(f);
            return 0;
        }
        if (s_count == ROUTE_MAX) {
            slv_log("route: more than %d orders\n", ROUTE_MAX);
            fclose(f);
            return 0;
        }
        s_orders[s_count++] = o;
    }
    fclose(f);
    return 1;
}

void route_tick(int tick)
{
    g_input.pressed &= ~s_pressed;
    g_input.down &= ~s_pressed;
    s_pressed = 0;
    if (s_hold != 0) {
        int a;

        for (a = 0; a < INPUT_ACTION_COUNT; a++) {
            if ((s_hold >> a) & 1 && tick >= s_hold_until[a]) {
                s_hold &= ~(1u << a);
            }
        }
        g_input.last_device = INPUT_DEVICE_PAD;
        s_pressed |= s_hold;
        g_input.down |= s_hold;
    }
    if (s_guard && control_mode() == CONTROL_USER) {   /* a story's fights are left to it */
        int i, hero;

        for (i = 0; (hero = object_hero(i)) >= 0; i++) {
            combat_heal_if_low(hero);
        }
    }
    g_input.tapped = 0;
    if (tick < s_stick_until) {
        g_input.last_device = INPUT_DEVICE_PAD;
        g_input.move_analog = 1;
        if (!s_stick_right && s_stick[0] * s_stick[0] + s_stick[1] * s_stick[1] >= 0.72f) {
            g_input.down |= 1u << INPUT_RUN;    /* as input.c: pushed fully */
        }
        if (s_stick_right) {
            g_input.camera_x = s_stick[0];
            g_input.camera_y = s_stick[1];
        } else {
            g_input.move_x = s_stick[0];
            g_input.move_y = s_stick[1];
        }
    } else if (s_stick_until != 0) {
        g_input.move_x = g_input.move_y = g_input.camera_x = g_input.camera_y = 0;
        s_stick_until = 0;
    }
    if (s_steer_until != 0) {
        int hero = object_first_selected();

        if (tick < s_steer_until) {
            movement_steer(hero, s_steer[0], s_steer[1]);
        } else {
            movement_steer(hero, 0, 0);
            s_steer_until = 0;
        }
    }
    while (s_next < s_count && s_orders[s_next].tick + s_late <= tick) {
        const struct order *o = &s_orders[s_next];

        if (o->kind == ORDER_WHERE) {
            player_log_where(tick);
        } else if (o->kind == ORDER_ANSWER) {
            if (!dialog_question(NULL)) {
                return;                 /* it waits for the question */
            }
            dialog_answer(o->letter != 0);
        } else if (o->kind == ORDER_PICK) {
            if (dialog_heroes(NULL) == NULL) {
                return;                 /* it waits for the choice */
            }
            if (!dialog_pick(o->letter)) {
                slv_log("route: tick %d: portrait %d not picked\n", tick, o->letter);
            }
        } else if (o->kind == ORDER_POINT || o->kind == ORDER_CLICK) {
            g_input.last_device = INPUT_DEVICE_MOUSE;
            g_input.pointer_x = (int)o->point[0];
            g_input.pointer_y = (int)o->point[1];
            g_input.tapped = o->kind == ORDER_CLICK;
            if (o->kind == ORDER_CLICK) {
                s_pressed |= 1u << INPUT_POINTER_PRIMARY;
                g_input.pressed |= 1u << INPUT_POINTER_PRIMARY;
            }
        } else if (control_mode() != CONTROL_USER || !player_in_scene()) {
            static int held = -1;

            if (held != s_next) {
                held = s_next;
                slv_log("route: tick %d: order %d (for tick %d) waits for the control\n", tick, s_next, o->tick);
            }
            return;
        } else if (o->kind == ORDER_STICK) {
            s_stick[0] = o->point[0];
            s_stick[1] = o->point[1];
            s_stick_until = tick + o->letter;
            s_stick_right = o->name[0] == 'r';
            g_input.last_device = INPUT_DEVICE_PAD;
            g_input.move_analog = 1;
            if (!s_stick_right) {
                g_input.move_x = s_stick[0];
                g_input.move_y = s_stick[1];
            }
        } else if (o->kind == ORDER_HOLD) {
            u32 bit = 1u << action_named(o->name);

            s_hold |= bit;
            s_hold_until[action_named(o->name)] = tick + o->letter;
            g_input.last_device = INPUT_DEVICE_PAD;
            s_pressed |= bit;
            g_input.pressed |= bit;
            g_input.down |= bit;
        } else if (o->kind == ORDER_PRESS) {
            u32 bit = 1u << action_named(o->name);

            g_input.last_device = INPUT_DEVICE_KEYBOARD;   /* a key's press */
            s_pressed |= bit;
            g_input.pressed |= bit;
            g_input.down |= bit;
        } else if (o->kind == ORDER_WALK) {
            if (!player_walk_to(o->point)) {
                slv_log("route: tick %d: no walk to %.0f %.0f %.0f\n", tick, o->point[0], o->point[1],
                        o->point[2]);
            }
        } else if (o->kind == ORDER_USE) {
            int nth = o->letter, used = player_use_named(o->name, nth);

            /* Their order may differ from one visit to the next: a chest
             * opened before is passed over. */
            for (nth = 1; !used && nth <= USE_TRIES; nth++) {
                used = nth != o->letter && player_use_named(o->name, nth);
            }
            if (!used) {
                slv_log("route: tick %d: %s not used\n", tick, o->name);
            }
        } else if (o->kind == ORDER_TRAVEL) {
            static int s_travel_waited;

            if (!mapscreen_choose_named(o->name)) {
                if (s_travel_waited++ < GOTO_WAIT_TICKS) {
                    return;             /* the map is not open yet */
                }
                slv_log("route: tick %d: no travel to %s\n", tick, o->name);
            }
            s_travel_waited = 0;
        } else if (o->kind == ORDER_SPOT) {
            if (!player_use_spot(o->letter)) {
                slv_log("route: tick %d: hotspot %d not used\n", tick, o->letter);
            }
        } else if (o->kind == ORDER_FIGHT) {
            if (!player_fight()) {
                slv_log("route: tick %d: no foe\n", tick);
            }
        } else if (o->kind == ORDER_ATTACK) {
            if (!player_attack(o->letter)) {
                slv_log("route: tick %d: no move %d\n", tick, o->letter);
            }
        } else if (o->kind == ORDER_RING) {
            if (!player_ring()) {
                slv_log("route: tick %d: no ring\n", tick);
            }
        } else if (o->kind == ORDER_CHOOSE) {
            if (!piemenu_choose(o->letter)) {
                slv_log("route: tick %d: octant %d not chosen\n", tick, o->letter);
            }
        } else if (o->kind == ORDER_CLEAR) {
            int hero = object_first_selected();

            if (hero >= 0 && s_clearing < o->letter) {
                int orb = clear_orb(hero);

                if (!orb && s_clearing % ARM_EVERY == 0) {
                    clear_arm(hero, 1);
                }
                if (orb) {
                    s_quiet = 0;
                } else if (s_unreached) {
                    clear_leap(hero);
                    s_quiet = 0;
                } else if (clear_close(hero) || combat_fighting(hero) || combat_engage(hero) || clear_go(hero)) {
                    s_quiet = 0;
                } else {
                    s_quiet++;
                }
                if (s_quiet < CLEAR_QUIET && !(s_quiet == 1 && s_clearing == 0)) {
                    s_clearing++;
                    s_late++;
                    return;             /* the rest waits for the fight */
                }
            }
            slv_log("route: tick %d: %s after %d ticks\n", tick, s_clearing < o->letter ? "cleared" : "not cleared",
                    s_clearing);
            s_clearing = 0;
            s_quiet = 0;
            if (hero >= 0) {
                clear_arm(hero, 0);
            }
        } else if (o->kind == ORDER_GUARD) {
            s_guard = 1;
        } else if (o->kind == ORDER_EFFECT) {
            struct object_view v;

            if (object_view(object_first_selected(), &v)) {
                fxscript_start(atoi(o->name), o->letter, v.position, object_first_selected());
            }
        } else if (o->kind == ORDER_HEAL || o->kind == ORDER_HURT) {
            int i, hero;

            for (i = 0; (hero = object_hero(i)) >= 0; i++) {
                combat_heal(hero);
                if (o->kind == ORDER_HURT) {
                    combat_hurt(hero, o->letter);
                }
            }
        } else if (o->kind == ORDER_GIVE) {
            int hero = object_first_selected();

            if (hero < 0 || pie_add(object_address(hero), o->letter, 0, 0) == 0) {
                slv_log("route: tick %d: item %d not given\n", tick, o->letter);
            } else {
                slv_log("route: tick %d: item %d given\n", tick, o->letter);
            }
        } else if (o->kind == ORDER_READY) {
            if (!player_ready_named(o->name)) {
                slv_log("route: tick %d: no %s readied\n", tick, o->name);
            }
        } else if (o->kind == ORDER_PICK_UP) {
            if (!player_pick_up(o->name[0] != '\0' ? o->name : NULL)) {
                slv_log("route: tick %d: nothing picked up\n", tick);
            }
        } else if (o->kind == ORDER_STEER) {
            s_steer[0] = o->point[0];
            s_steer[1] = o->point[1];
            s_steer_until = tick + o->letter;
        } else if (o->kind == ORDER_CONFIRM) {
            if (!player_use_focus()) {
                slv_log("route: tick %d: nothing in focus\n", tick);
            }
        } else if (o->kind == ORDER_GOTO) {
            int letter = player_door_to(o->name);   /* the door's place in the map */

            static int s_goto_waited;

            if (letter < 0 || !player_use_door_at(letter)) {
                /* A scene's doors open a moment after it starts (and
                 * after a fight): the order waits for its door. */
                if (letter >= 0 && s_goto_waited++ < GOTO_WAIT_TICKS) {
                    return;
                }
                slv_log("route: tick %d: no door to %s used\n", tick, o->name);
            }
            s_goto_waited = 0;
        } else if (!player_use_door(o->letter)) {
            slv_log("route: tick %d: door %c not used\n", tick, 'A' + o->letter);
        }
        s_next++;
    }
}

int route_left(void)
{
    if (s_next < s_count) {
        slv_log("route: %d orders not given, from tick %d\n", s_count - s_next, s_orders[s_next].tick);
    }
    return s_count - s_next;
}
