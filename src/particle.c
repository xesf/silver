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
 * that the scripts holding the handle see what they expect. Not done:
 * the emitters, the particles and their drawing.
 */

#include <string.h>

#include "object.h"
#include "particle.h"
#include "script.h"

#define NATIVE_NEW_EFFECT 244           /* 0x00415010 */
#define NATIVE_STOP 303                 /* 0x0045E154 */

/* The parent object (0x00456694, 0x00415450). */
#define PARENT_KIND 0x20                /* the object's flags word */
#define P_PARENT 0x100u                 /* 0x004566F8 */
#define PARENT_EMITTING 0x110           /* a byte: 1 while it makes particles */
#define PARENT_LEFT 0xB4                /* particles still to make, -1 for ever */
#define PARENT_PLACE 0x130              /* three floats */
#define PARENT_TARGET 0x13C             /* ours: the second point, as floats */
#define PARENT_ARGUMENT 0x148           /* ours: the 4th argument */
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

#define EFFECTS_MAX 64                  /* ours: the most a scene starts is 8 */

static u32 s_parent[EFFECTS_MAX];
static int s_count;

static void put_point(u8 *parent, u32 at, u32 from)
{
    const u8 *p = from != 0 ? script_memory(from, 12) : NULL;
    int i;

    for (i = 0; i < 3; i++) {
        wr_f32(parent + at + 4 * (u32)i, p != NULL ? (float)(s32)rd_u32(p + 4 * (u32)i) : 0.0f);
    }
}

/* silver.exe 0x00415010 particle_new_effect: (name, place or 0, target
 * or 0, a number the effect reads); the parent, or 0 for a name it does
 * not know. */
static s32 native_new_effect(s32 a, s32 b, s32 c, s32 d)
{
    const char *name = script_string((u32)a);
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
    if (i == EFFECT_COUNT || s_count == EFFECTS_MAX) {
        slv_log("particle: no effect %s\n", name);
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
    memcpy(parent + OBJECT_NAME, EFFECTS[i].name, strlen(EFFECTS[i].name) + 1);
    parent[PARENT_EMITTING] = 1;
    wr_u32(parent + PARENT_LEFT, FOR_EVER);
    put_point(parent, PARENT_PLACE, (u32)b);
    put_point(parent, PARENT_TARGET, (u32)c);
    wr_u32(parent + PARENT_ARGUMENT, (u32)d);
    s_parent[s_count++] = address;
    slv_log("particle: %s (0x%08X) at %.0f %.0f %.0f, %d\n", EFFECTS[i].name, (unsigned)EFFECTS[i].routine,
            (double)rd_f32(parent + PARENT_PLACE), (double)rd_f32(parent + PARENT_PLACE + 4),
            (double)rd_f32(parent + PARENT_PLACE + 8), (int)d);
    return (s32)address;
}

/* silver.exe 0x0045E154 particle_stop: the parent makes no more. */
static s32 native_stop(s32 a, s32 b, s32 c, s32 d)
{
    u8 *parent = a != 0 ? script_memory((u32)a, OBJECT_SIZE) : NULL;

    (void)b; (void)c; (void)d;
    if (parent == NULL || rd_u32(parent) != OBJECT_MAGIC || !(rd_u32(parent + PARENT_KIND) & P_PARENT)) {
        slv_log("Object Type Mismatch (f%d)\n", NATIVE_STOP);
        return 0;
    }
    parent[PARENT_EMITTING] = 0;
    wr_u32(parent + PARENT_LEFT, 0);
    return 0;
}

void particle_init_natives(void)
{
    script_set_native(NATIVE_NEW_EFFECT, native_new_effect);
    script_set_native(NATIVE_STOP, native_stop);
}

void particle_leave_scene(void)
{
    int i;

    for (i = 0; i < s_count; i++) {
        script_heap_free(s_parent[i]);
    }
    s_count = 0;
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
}
