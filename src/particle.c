/*
 * particle.c - the particle effects (particle.h).
 *
 * Engine function 244 (silver.exe 0x00415010 particle_new_effect) starts
 * an effect by name: each name has its own routine that makes a parent
 * object in the object pool (0x00456694: the object identifier, +0x20
 * P_PARENT) and sets its emitter fields and its callbacks for new
 * particles, their move and their drawing. Engine function 303
 * (0x0045E154 particle_stop) stops a parent emitting; the particles out
 * die off. Ours makes the parent and keeps its name, place and target so
 * that the scripts holding the handle see what they expect; psys.c has
 * the particles.
 */

#include <stdio.h>
#include <string.h>

#include "object.h"
#include "particle.h"
#include "fxwave.h"
#include "psys.h"
#include "script.h"

#define NATIVE_NEW_EFFECT 244           /* 0x00415010 */
#define NATIVE_PARTICLES_END 180        /* 0x00434A0C: as f<NATIVE_STOP>, its +0xB4 alone */
#define NATIVE_LIGHTNING_AT 240         /* 0x0050C784 */
#define LIGHTNING_UP 90.0f
#define NATIVE_STOP 303                 /* 0x0045E154 */
#define NATIVE_DUST 65                  /* 0x004664D4 */
#define DUST_NAME "dust"                /* 0x0057D7D4 */
#define NATIVE_COMPOSITE 232            /* 0x00425A1C */
#define NATIVE_DOOR_EFFECT 64           /* 0x00434980 */
#define DOOR_EFFECT_NAME "door"         /* ours: 0x00466E68 gives no name */
#define DOORS_MAX 8                     /* 0x0043499D */
#define PARENT_DOOR PARENT_FOLLOWS_OBJECT /* +0x14C: the door's polygon; ours its letter */
#define PARENT_DOOR_COUNT 0xBC          /* f64's second word */
#define NATIVE_COMPOSITE_END 286        /* 0x0042689C */
#define NATIVE_SFX_FADE_IN 127          /* 0x004128E4 */
#define NATIVE_SFX_FADE_OUT 159         /* 0x0041296C */
#define NATIVE_SFX_PLAY 162             /* 0x00410E74 */

/* A composite effect (0x00426444, geffects.c): an object of kind
 * COMPOSITE_KIND named "composite_fx", a light, a sound, and after a
 * while a glow of particles; ticked by 0x00426608. */
#define COMPOSITE_NAME "composite_fx"   /* 0x00578840 */
#define GLOW_NAME "GLOW"                /* 0x0057D448: 0x0045E61C's parent */
#define COMPOSITE_KIND 0x10000000u      /* +0x20 */
#define COMPOSITE_PLACE 0x64            /* three floats */
#define COMPOSITE_LEFT 0x70             /* ticks left, -1 for ever */
#define COMPOSITE_AGE 0x74              /* ticks, from 1 */
#define COMPOSITE_FLASH_EVERY 0x78      /* 30 */
#define COMPOSITE_HUM_TICKS 0x7C
#define COMPOSITE_GLOW 0x88             /* the glow's parent */
#define COMPOSITE_SOUND 0xA8            /* the sound's handle */
#define COMPOSITE_FLASH_TICKS 30        /* 0x00426558 */
#define COMPOSITE_GLOW_AT 50            /* 0x00426629 */
#define COMPOSITE_HUM_EVERY 3           /* 0x00426664 */
#define SOUND_COMPOSITE_LOOP 0xDE       /* 0x00426597 */
#define SOUND_COMPOSITE_START 0xDD      /* 0x004265C7 */
#define SOUND_COMPOSITE_HUM 0xDF        /* 0x00426674 */
#define COMPOSITE_FADE_IN 50            /* 0x004265AA, hundredths */
#define COMPOSITE_FADE_OUT 0x53         /* 0x0042685A */
#define COMPOSITES_MAX 8                /* ours */

/* The parent object (0x00456694, 0x00415450). */
#define PARENT_KIND 0x20                /* the object's flags word */
#define P_PARENT 0x100u                 /* 0x004566F8 */
#define PARENT_EMITTING 0x110           /* a byte: 1 while it makes particles */
#define PARENT_LEFT 0xB4                /* particles still to make, -1 for ever */
#define PARENT_PLACE 0x130              /* three floats */
#define PARENT_TARGET 0x13C             /* ours: the second point, as floats */
#define PARENT_ARGUMENT 0x148           /* ours: the 4th argument */
#define PARENT_FOLLOWS 0x150            /* the model part it follows (0x00466645) */
#define PARENT_FOLLOWS_OBJECT 0x14C     /* ours: that part's character, and its part at +0x150 */
#define PARENT_NAME_SIZE 0x28           /* 0x004154AB */
#define FOR_EVER 0xFFFFFFFFu

/* The names in the order 0x00415010 tries them, each matched on its own
 * length (so FHOLEUP before FHOLE, MUSHGEN and MUSHACT before MUSH),
 * and the routine that makes it. */
static const struct {
    const char *name;
    u32 routine;
} EFFECTS[] = {
    { "FIRE", 0x00415450 }, { "FHOLEUP", 0x00416EC0 }, { "FHOLE", 0x00416C7C },
    { "SPARK", 0x00415670 }, { "CHIM", 0x004158A8 }, { "SJET", 0x00415AE4 },
    { "DRIP", 0x00415D38 }, { "TEST", 0x004160A0 }, { "ROCKFALL", 0x00416298 },
    { "TOMB", 0x00416440 }, { "MUSHGEN", 0x00416A64 }, { "MUSHACT", 0x00416678 },
    { "MUSH", 0x0041687C }, { "RAIN", 0x004170D4 }, { "MRAIN", 0x004175AC },
    { "SNOW", 0x00417368 }, { "WISP", 0x00417840 }, { "ORACLE", 0x00419744 },
    { "SILVORB", 0x00417A98 }, { "EARTHTRAIL", 0x00418528 }, { "NEMDAVE", 0x00419028 },
    { "WOLFSMOKE", 0x004194D8 },
};
#define EFFECT_COUNT ((int)(sizeof(EFFECTS) / sizeof(EFFECTS[0])))

#define ROUTINE_RAIN 0x004170D4u
#define ROUTINE_MRAIN 0x004175ACu
#define ROUTINE_SNOW 0x00417368u

#define EFFECTS_MAX 64                  /* ours: the most a scene starts is 8 */

static u32 s_parent[EFFECTS_MAX];
static u32 s_drawn[EFFECTS_MAX];        /* its particle system (psys.h) */
static int s_count;
static u32 s_composite[COMPOSITES_MAX];

static void particle_tick_one(int slot);

static void put_point(u8 *parent, u32 at, u32 from)
{
    const u8 *p = from != 0 ? script_memory(from, 12) : NULL;
    int i;

    for (i = 0; i < 3; i++) {
        wr_f32(parent + at + 4 * (u32)i, p != NULL ? (float)(s32)rd_u32(p + 4 * (u32)i) : 0.0f);
    }
}

/* silver.exe 0x00456694 particle_new_parent, with a name (at most
 * PARENT_NAME_SIZE - 1 letters), emitting for ever; its address, or 0. */
static u32 new_parent(const char *name)
{
    u32 address;
    u8 *parent;

    if (s_count == EFFECTS_MAX) {
        slv_log("particle: no room for %s\n", name);
        return 0;
    }
    address = script_heap_new(OBJECT_SIZE);
    parent = address != 0 ? script_memory(address, OBJECT_SIZE) : NULL;
    if (parent == NULL) {
        return 0;
    }
    memset(parent, 0, OBJECT_SIZE);
    wr_u32(parent, OBJECT_MAGIC);
    wr_u32(parent + PARENT_KIND, P_PARENT);
    snprintf((char *)parent + OBJECT_NAME, PARENT_NAME_SIZE, "%s", name);
    parent[PARENT_EMITTING] = 1;
    wr_u32(parent + PARENT_LEFT, FOR_EVER);
    s_drawn[s_count] = 0;
    s_parent[s_count++] = address;
    return address;
}

/* silver.exe 0x00415010 particle_new_effect: (name, place or 0, target
 * or 0, a number the effect reads); the parent, or 0 for a name it does
 * not know. */
static u32 new_effect(const char *name, u32 b, u32 c, s32 d);

static s32 native_new_effect(s32 a, s32 b, s32 c, s32 d)
{
    return (s32)new_effect(script_string((u32)a), (u32)b, (u32)c, d);
}

u32 particle_effect(const char *name, u32 place, s32 arg)
{
    return new_effect(name, place, 0, arg);
}

void particle_stop(u32 parent)
{
    script_call(NATIVE_STOP, (s32)parent, 0, 0, 0);
}

/* The particles of the parent just made. The boxes of rain and snow are
 * given with x and z turned (0x00417148). */
static void draw_effect(const u8 *parent, u32 routine)
{
    float at[3], other[3];
    int i, box = routine == ROUTINE_RAIN || routine == ROUTINE_MRAIN || routine == ROUTINE_SNOW;

    for (i = 0; i < 3; i++) {
        at[i] = rd_f32(parent + PARENT_PLACE + 4 * i) * (box && i != 1 ? -1.0f : 1.0f);
        other[i] = rd_f32(parent + PARENT_TARGET + 4 * i) * (box && i != 1 ? -1.0f : 1.0f);
    }
    s_drawn[s_count - 1] = psys_start(routine, at, box ? other : NULL, 0, box ? (int)rd_u32(parent + PARENT_ARGUMENT) : 0);
}

static u32 new_effect(const char *name, u32 b, u32 c, s32 d)
{
    u32 address;
    u8 *parent;
    int i;

    if (name == NULL) {
        return 0;
    }
    for (i = 0; i < EFFECT_COUNT; i++) {
        if (strncmp(name, EFFECTS[i].name, strlen(EFFECTS[i].name)) == 0) {
            break;
        }
    }
    if (i == EFFECT_COUNT) {
        slv_log("particle: no effect %s\n", name);
        return 0;
    }
    if ((address = new_parent(EFFECTS[i].name)) == 0 || (parent = script_memory(address, OBJECT_SIZE)) == NULL) {
        return 0;
    }
    put_point(parent, PARENT_PLACE, (u32)b);
    put_point(parent, PARENT_TARGET, (u32)c);
    wr_u32(parent + PARENT_ARGUMENT, (u32)d);
    draw_effect(parent, EFFECTS[i].routine);
    slv_log("particle: %s (0x%08X) at %.0f %.0f %.0f, %d\n", EFFECTS[i].name, (unsigned)EFFECTS[i].routine,
            (double)rd_f32(parent + PARENT_PLACE), (double)rd_f32(parent + PARENT_PLACE + 4),
            (double)rd_f32(parent + PARENT_PLACE + 8), (int)d);
    return address;
}

/* silver.exe 0x004664D4 (psysdefs.c): f65(character, part), a parent
 * of dust following a part of the character's model (none when the
 * model has fewer parts); the parent. */
static s32 native_dust(s32 character, s32 part, s32 c, s32 d)
{
    const u8 *o = character != 0 ? script_memory((u32)character, OBJECT_SIZE) : NULL;
    u32 address;
    u8 *parent;

    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_DUST);
        return 0;
    }
    if ((address = new_parent(DUST_NAME)) == 0 || (parent = script_memory(address, OBJECT_SIZE)) == NULL) {
        return 0;
    }
    wr_u32(parent + PARENT_FOLLOWS_OBJECT, (u32)character);
    wr_u32(parent + PARENT_FOLLOWS, (u32)part);
    return (s32)address;
}

/* silver.exe 0x00425A1C geffects_composite: f232(&x y z, unused), a
 * composite effect at the point (0x00426444); its handle. The light
 * (0x004239BC, flashing every 30 ticks) is not done. */
static s32 native_composite(s32 point, s32 b, s32 c, s32 d)
{
    u32 address;
    u8 *o;
    int slot;

    (void)b;
    (void)c;
    (void)d;
    for (slot = 0; slot < COMPOSITES_MAX && s_composite[slot] != 0; slot++) {
    }
    if (slot == COMPOSITES_MAX) {
        slv_log("particle: no room for %s\n", COMPOSITE_NAME);
        return 0;
    }
    address = script_heap_new(OBJECT_SIZE);
    if ((o = address != 0 ? script_memory(address, OBJECT_SIZE) : NULL) == NULL) {
        return 0;
    }
    memset(o, 0, OBJECT_SIZE);
    wr_u32(o, OBJECT_MAGIC);
    wr_u32(o + PARENT_KIND, COMPOSITE_KIND);
    snprintf((char *)o + OBJECT_NAME, PARENT_NAME_SIZE, "%s", COMPOSITE_NAME);
    put_point(o, COMPOSITE_PLACE, (u32)point);
    wr_u32(o + COMPOSITE_LEFT, FOR_EVER);
    wr_u32(o + COMPOSITE_FLASH_EVERY, COMPOSITE_FLASH_TICKS);
    wr_u32(o + COMPOSITE_HUM_TICKS, 0);
    wr_u32(o + COMPOSITE_AGE, 1);
    wr_u32(o + COMPOSITE_SOUND, (u32)script_call(NATIVE_SFX_PLAY, SOUND_COMPOSITE_LOOP, 0, 0,
                                                 (s32)(address + COMPOSITE_PLACE)));
    script_call(NATIVE_SFX_FADE_IN, (s32)rd_u32(o + COMPOSITE_SOUND), COMPOSITE_FADE_IN, 0, 0);
    script_call(NATIVE_SFX_PLAY, SOUND_COMPOSITE_START, 0, 0, (s32)(address + COMPOSITE_PLACE));
    s_composite[slot] = address;
    particle_tick_one(slot);
    return (s32)address;
}

/* silver.exe 0x0042689C geffects_composite_end: f286(handle), the
 * composite effect ends at its next tick. */
static s32 native_composite_end(s32 a, s32 b, s32 c, s32 d)
{
    u8 *o = a != 0 ? script_memory((u32)a, OBJECT_SIZE) : NULL;

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC || !(rd_u32(o + PARENT_KIND) & COMPOSITE_KIND)) {
        slv_log("Object Type Mismatch (f%d)\n", NATIVE_COMPOSITE_END);
        return 0;
    }
    wr_u32(o + COMPOSITE_LEFT, 0);
    return 0;
}

/* silver.exe 0x00434980: f64(door, count, kind, life), a particle
 * parent on a door of the scene (0x00466E68 with the door's polygon,
 * 0x004B7C28): its emitter fields by the kind; the parent. The original
 * stops the game for a door past H. */
static s32 native_door_effect(s32 letter, s32 count, s32 kind, s32 life)
{
    u32 address;
    u8 *parent;

    if (letter < 0 || letter >= DOORS_MAX) {
        slv_log("Door out of range (f%d)\n", NATIVE_DOOR_EFFECT);
        return 0;
    }
    if ((address = new_parent(DOOR_EFFECT_NAME)) == 0 || (parent = script_memory(address, OBJECT_SIZE)) == NULL) {
        return 0;
    }
    wr_u32(parent + PARENT_DOOR, (u32)letter);
    wr_u32(parent + PARENT_DOOR_COUNT, (u32)count);
    wr_u32(parent + PARENT_LEFT, (u32)life);
    (void)kind;                         /* the emitter's fields: not done */
    return (s32)address;
}

/* silver.exe 0x0045E154 particle_stop: the parent makes no more. */
static s32 native_stop(s32 a, s32 b, s32 c, s32 d)
{
    u8 *parent = a != 0 ? script_memory((u32)a, OBJECT_SIZE) : NULL;
    int i;

    (void)b; (void)c; (void)d;
    if (parent == NULL || rd_u32(parent) != OBJECT_MAGIC || !(rd_u32(parent + PARENT_KIND) & P_PARENT)) {
        slv_log("Object Type Mismatch (f%d)\n", NATIVE_STOP);
        return 0;
    }
    parent[PARENT_EMITTING] = 0;
    wr_u32(parent + PARENT_LEFT, 0);
    for (i = 0; i < s_count; i++) {
        if (s_parent[i] == (u32)a) {
            psys_stop(s_drawn[i]);
        }
    }
    return 0;
}

/* silver.exe 0x0050C784 (lightnin.c): f240(point, character, width,
 * ticks), a lightning from the point to the character: to its third
 * bone, ours to a man's middle. */
static s32 native_lightning_at(s32 point, s32 character, s32 width, s32 ticks)
{
    const u8 *p = point != 0 ? script_memory((u32)point, 12) : NULL;
    int index = object_index((u32)character), i;
    struct object_view v;
    float from[3];

    if (p == NULL || index < 0 || !object_view(index, &v)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        from[i] = (float)(s32)rd_u32(p + 4 * i);
    }
    v.position[1] += LIGHTNING_UP;
    fxwave_lightning(from, v.position, (int)width, (int)ticks, 0);
    return 0;
}

/* silver.exe 0x00426608: a composite effect's tick. */
static void particle_tick_one(int slot)
{
    u32 address = s_composite[slot], glow;
    u8 *o = script_memory(address, OBJECT_SIZE), *g;
    s32 age;

    if (o == NULL) {
        s_composite[slot] = 0;
        return;
    }
    age = (s32)rd_u32(o + COMPOSITE_AGE);
    glow = rd_u32(o + COMPOSITE_GLOW);
    if (rd_u32(o + COMPOSITE_LEFT) != 0) {
        if (age == COMPOSITE_GLOW_AT && (glow = new_parent(GLOW_NAME)) != 0) {
            wr_u32(o + COMPOSITE_GLOW, glow);
            if ((g = script_memory(glow, OBJECT_SIZE)) != NULL) {
                memcpy(g + PARENT_PLACE, o + COMPOSITE_PLACE, 12);
            }
        }
        if (age > COMPOSITE_GLOW_AT && glow != 0 && (g = script_memory(glow, OBJECT_SIZE)) != NULL
            && g[PARENT_EMITTING] != 0) {
            wr_u32(o + COMPOSITE_HUM_TICKS, rd_u32(o + COMPOSITE_HUM_TICKS) + 1);
            if (rd_u32(o + COMPOSITE_HUM_TICKS) == COMPOSITE_HUM_EVERY) {
                script_call(NATIVE_SFX_PLAY, SOUND_COMPOSITE_HUM, 0, 0, (s32)(address + COMPOSITE_PLACE));
                wr_u32(o + COMPOSITE_HUM_TICKS, 0);
            }
        }
        if (rd_u32(o + COMPOSITE_LEFT) != FOR_EVER) {
            wr_u32(o + COMPOSITE_LEFT, rd_u32(o + COMPOSITE_LEFT) - 1);
        }
        wr_u32(o + COMPOSITE_AGE, (u32)(age + 1));
        return;
    }
    if (glow != 0 && (g = script_memory(glow, OBJECT_SIZE)) != NULL) {
        g[PARENT_EMITTING] = 0;
        wr_u32(g + PARENT_LEFT, 0);
    }
    script_call(NATIVE_SFX_FADE_OUT, (s32)rd_u32(o + COMPOSITE_SOUND), COMPOSITE_FADE_OUT, 0, 0);
    script_heap_free(address);
    s_composite[slot] = 0;
}

void particle_tick(void)
{
    int i;

    for (i = 0; i < COMPOSITES_MAX; i++) {
        if (s_composite[i] != 0) {
            particle_tick_one(i);
        }
    }
}

void particle_init_natives(void)
{
    script_set_native(NATIVE_COMPOSITE, native_composite);
    script_set_native(NATIVE_DOOR_EFFECT, native_door_effect);
    script_set_native(NATIVE_COMPOSITE_END, native_composite_end);
    script_set_native(NATIVE_NEW_EFFECT, native_new_effect);
    script_set_native(NATIVE_STOP, native_stop);
    script_set_native(NATIVE_DUST, native_dust);
    script_set_native(NATIVE_LIGHTNING_AT, native_lightning_at);
    script_set_native(NATIVE_PARTICLES_END, native_stop);
}

void particle_leave_scene(void)
{
    int i;

    for (i = 0; i < s_count; i++) {
        script_heap_free(s_parent[i]);
    }
    s_count = 0;
    for (i = 0; i < COMPOSITES_MAX; i++) {
        if (s_composite[i] != 0) {
            script_heap_free(s_composite[i]);
            s_composite[i] = 0;
        }
    }
}

int particle_count(void)
{
    return s_count;
}

void particle_free(void)
{
    particle_leave_scene();
    script_set_native(NATIVE_NEW_EFFECT, NULL);
    script_set_native(NATIVE_STOP, NULL);
    script_set_native(NATIVE_DUST, NULL);
    script_set_native(NATIVE_COMPOSITE, NULL);
    script_set_native(NATIVE_DOOR_EFFECT, NULL);
    script_set_native(NATIVE_COMPOSITE_END, NULL);
}
