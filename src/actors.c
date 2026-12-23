/*
 * actors.c - the characters drawn in their scene (actors.h).
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "actors.h"
#include "blend.h"
#include "banks.h"
#include "charanim.h"
#include "charfx.h"
#include "clock.h"
#include "glow.h"
#include "ground.h"
#include "movement.h"
#include "object.h"
#include "items.h"
#include "lift.h"
#include "lightray.h"
#include "pie.h"
#include "projectile.h"
#include "psys.h"
#include "shadow.h"
#include "script.h"
#include "silvorb.h"
#include "sprite.h"
#include "util.h"

#define CAST_MAX 48                 /* characters loaded at once */
#define NAME_SIZE 40
#define ITEM_MODELS "ITEMS/"        /* an item on the ground: chars/ITEMS/<model>.CHR */
#define PATH_SIZE 128
#define STANDING_ANIM "STDSTILL"    /* chars/<name>/STDSTILL.ANM when there is one */
#define STANDING_FRAME 0.0f

struct cast {
    char name[NAME_SIZE];
    int loaded;                     /* 1: the model read, -1: none */
    struct model model;
    struct anim standing;           /* its own STDSTILL, when have_standing */
    int have_standing;
    render3d_matrix *bones;
    render3d_matrix *second;        /* of its twin in the other hand */
};

static struct cast s_cast[CAST_MAX];
static int s_cast_count;

static struct cast *cast_for(const char *name)
{
    struct cast *c;
    char path[PATH_SIZE];
    int i;

    for (i = 0; i < s_cast_count; i++) {
        if (strcasecmp(s_cast[i].name, name) == 0) {
            return s_cast[i].loaded > 0 ? &s_cast[i] : NULL;
        }
    }
    if (s_cast_count == CAST_MAX) {
        return NULL;
    }
    c = &s_cast[s_cast_count++];
    snprintf(c->name, sizeof(c->name), "%s", name);
    if (!model_load(&c->model, name)) {
        slv_log("no model for %s\n", name);
        c->loaded = -1;
        return NULL;
    }
    c->loaded = 1;
    anim_templates_load();
    snprintf(path, sizeof(path), "chars/%s/%s.ANM", name, STANDING_ANIM);
    c->have_standing = strchr(name, '/') == NULL && anim_load(&c->standing, path) == ANIM_OK;
    c->bones = slv_alloc((size_t)c->model.bone_count * sizeof(render3d_matrix));
    c->second = slv_alloc((size_t)c->model.bone_count * sizeof(render3d_matrix));
    return c;
}

struct drawn {
    int index;                      /* an object's pool index, or GROUND_FIRST + its ground slot */
    float depth;
};

#define GROUND_FIRST OBJECT_VIEW_MAX
#define SHOT_FIRST (GROUND_FIRST + GROUND_MAX)  /* then a shot in flight (projectile_view) */
#define LIFT_FIRST (SHOT_FIRST + PROJECTILE_VIEWS)      /* then a lift (lift_view) */
#define DRAWN_MAX (LIFT_FIRST + LIFT_VIEWS)
#define ARROW_LONG 60.0f                /* ours: an arrow, a line this long */
#define ARROW_SHADE 22                  /* ours: its colour, of the fixed 32 */
#define DEGREES_RADIAN 0.017453292f

static int far_first(const void *a, const void *b)
{
    const struct drawn *x = a, *y = b;

    return x->depth < y->depth ? 1 : x->depth > y->depth ? -1 : 0;
}

struct box {
    int x0, y0, x1, y1;
};

static struct box s_drawn[DRAWN_MAX];

int actors_ground_drawn(int slot, int *x0, int *y0, int *x1, int *y1)
{
    return slot >= 0 && slot < GROUND_MAX && actors_drawn(GROUND_FIRST + slot, x0, y0, x1, y1);
}

/* An object or ground item's view as drawing needs it. */
static int view_of(int index, struct object_view *v, char *name, size_t size)
{
    struct ground_view g;

    if (index < GROUND_FIRST) {
        return object_view(index, v);
    }
    if (index >= LIFT_FIRST) {
        const struct anim *a;
        float frame;

        v->angle = 0;
        v->hero = 0;
        v->hidden = 0;
        return lift_view(index - LIFT_FIRST, &v->name, v->position, &a, &frame);
    }
    if (index >= SHOT_FIRST) {
        struct projectile_view p;

        if (!projectile_view(index - SHOT_FIRST, &p)) {
            return 0;
        }
        snprintf(name, size, ITEM_MODELS "%s", p.model != NULL ? p.model : "");
        v->name = name;
        memcpy(v->position, p.position, sizeof(v->position));
        v->angle = p.angle;
        v->hero = 0;
        v->hidden = 0;
        return 1;
    }
    if (!ground_view(index - GROUND_FIRST, &g)) {
        return 0;
    }
    snprintf(name, size, ITEM_MODELS "%s", g.model);
    v->name = name;
    memcpy(v->position, g.position, sizeof(v->position));
    v->angle = 0;
    v->hero = 0;
    v->hidden = 0;
    return 1;
}

/* The items a character holds: each its own model (silver.exe 0x004F455C
 * item_body_new), its root bone hung from one of the holder's bones,
 * the latch point (0x004F51C8 item_latch). item_equip (0x004FE4A0)
 * latches, in the left slot, food being eaten (kind 8) and a shield
 * (kind 3, through 0x004FC344), and the weapons held with proficiency
 * 2 or 3 (0x004FA0A8 item_attach), each from the bone its entry's +0x18
 * names. Not done: the
 * second object of proficiency 2 (+0x10C, from bone +0x1C) and the
 * latch's scale (1 from item_equip, 0 from 0x004F9FB1). */
#define PART_70_LEFT 0xE4           /* EQUIPPED_* of pie.c: a shield, or food being eaten */
#define PART_70_WEAPON 0xF0
#define ITEM_OBJECT_ENTRY 0xE4
#define ENTRY_KIND 0x04
#define ENTRY_PROF 0x14             /* how it is held */
#define ENTRY_LATCH 0x18            /* the holder's bone */
#define ENTRY_LATCH_2 0x1C
#define PROF_TWO 2
#define PROF_THREE 3

static u32 word(u32 address)
{
    const u8 *p = address != 0 ? script_memory(address, 4) : NULL;

    return p != NULL ? rd_u32(p) : 0;
}

/* a = b * c, as 3 x 4 matrices (ours). */
static void matrix_mul(render3d_matrix a, const render3d_matrix b, const render3d_matrix c)
{
    int r, k;

    for (r = 0; r < 3; r++) {
        for (k = 0; k < 4; k++) {
            a[r * 4 + k] = b[r * 4] * c[k] + b[r * 4 + 1] * c[4 + k] + b[r * 4 + 2] * c[8 + k]
                           + (k == 3 ? b[r * 4 + 3] : 0.0f);
        }
    }
}

#define HELD_MAX 3                  /* the left slot's, the weapon and its twin */

/* The held items' models, posed on the holder's bones, as parts to draw
 * with it; how many. */
static int held_parts(int index, const struct cast *holder, const float *place, struct render3d_part *parts)
{
    static const u32 SLOTS[] = { PART_70_LEFT, PART_70_WEAPON };
    u32 part = word(object_address(index) + OBJECT_PART_70);
    size_t s;
    int count = 0;

    for (s = 0; part != 0 && s < sizeof(SLOTS) / sizeof(SLOTS[0]); s++) {
        u32 item = word(part + SLOTS[s]), entry = word(item + ITEM_OBJECT_ENTRY);
        u32 kind = word(entry + ENTRY_KIND), prof = word(entry + ENTRY_PROF);
        int bone = (int)word(entry + ENTRY_LATCH), b, k;
        const char *model = item != 0 ? pie_item_model(item) : NULL;
        char name[NAME_SIZE];
        struct cast *c;

        if (entry == 0 || model == NULL || bone < 0 || bone >= holder->model.bone_count
            || !(kind == ITEM_KIND_SHIELD || kind == ITEM_KIND_FOOD || kind == ITEM_KIND_POTION || prof == PROF_TWO || prof == PROF_THREE)) {
            continue;
        }
        snprintf(name, sizeof(name), ITEM_MODELS "%s", model);
        if ((c = cast_for(name)) == NULL) {
            continue;
        }
        /* One held in both hands has a second, the same, from another
         * bone (item_new 0x004F3C08, item_attach 0x004FA0A8). */
        for (k = 0; k < (prof == PROF_TWO && word(entry + ENTRY_LATCH_2) != 0 ? 2 : 1); k++) {
            render3d_matrix *bones = k == 0 ? c->bones : c->second;

            bone = k == 0 ? bone : (int)word(entry + ENTRY_LATCH_2);
            if (bone < 0 || bone >= holder->model.bone_count) {
                break;
            }
            render3d_pose(&c->model, NULL, STANDING_FRAME, bones);
            for (b = 0; b < c->model.bone_count; b++) {
                render3d_matrix m;

                matrix_mul(m, holder->bones[bone], bones[b]);
                memcpy(bones[b], m, sizeof(m));
            }
            parts[count].model = &c->model;
            parts[count].bones = (const render3d_matrix *)bones;
            parts[count].place = place;
            parts[count].flat = 0;
            count++;
        }
    }
    return count;
}

static const struct actors_scene *s_scene;      /* the one drawn, for the masks */

static void cover_from_scene(const struct render3d_target *t, float depth)
{
    scenedepth_cover(s_scene->depth, depth, s_scene->picture, s_scene->picture_width, s_scene->picture_height, t->pixels,
                     t->pitch, t->origin_x, t->origin_y, t->drawn_x0, t->drawn_y0, t->drawn_x1, t->drawn_y1);
}

#define STATS_WIDTH 0x34                /* 0x00425BE8: a character's half width */
#define SHADOW_WIDER 1.5f               /* 0x005787FC: half as much again */
#define SHADOW_RISE 0.0625f             /* 0x00578804: less by the height of its first bone */
#define ENTRY_SHADOW 0x30               /* 0x004F4A54: how large an item's is */
#define ITEM_SHADOW_WIDER 0.625f        /* 0x0057D098, 0x0057D0A8 */
#define ITEM_SHADOW_RISE (1.0f / 12)    /* 0x0057D0A0 */

/* Its shadow, before it is drawn, what of the scene is nearer put back. */
static void shadow_under(const float position[3], float half, int faint, float rise, float up, float depth,
                         const struct camera *cam, struct render3d_target *target)
{
    float at[3];

    memcpy(at, position, sizeof(at));
    if (!ground_floor_under(position, &at[1])) {
        return;                         /* 0x00425CA9: over no floor, none */
    }
    if (shadow_draw(at, half - (up - at[1]) * rise, faint, cam, target) && s_scene->depth != NULL) {
        cover_from_scene(target, depth);
    }
}

/* silver.exe 0x004F455C item_body_new: an item whose entry's flags
 * have ITEM_FLAG_SPRITE lies as a sprite, its bank the flags' low byte
 * and its animation the entry's ITEM_SPRITE_ANIM, run by 0x0044A7D8: a
 * frame every field4 ticks (of 0x005C9AEC, which adds the game's whole
 * ticks, 0x00444ECF). Ours: the sprite's foot on the item's point; a
 * GOTO goes back to the first entry (its argument is not decoded). Its
 * size is the entry's (0x0044A3E4), and what is not an orb has the
 * shine of ORBS' animation 1 under it, as large (0x004FFC3C). The orbs'
 * effects are ground.c's.
 * 0 when the item is not a sprite. */
#define ITEM_LAST_ORB 7                 /* items 0 .. 7: the orbs (0x004F4604), light's the last */
#define ITEM_SIZE 0x3C                  /* the entry's: how large its sprite is */
#define BANK_ORBS 32                    /* 0x004F4612 */
#define ANIM_SHINE 1
#define SHINE_STEP 8                    /* 0x004F4642: ticks a frame */
#define SHINE_SHADE 64                  /* 0x004F4658: its values moved */
static int draw_sprite_item(int slot, const struct camera *cam, struct render3d_target *target)
{
    u32 item = ground_item(slot), entry = item != 0 ? word(item + ITEM_OBJECT_ENTRY) : 0;
    u32 flags = entry != 0 ? word(entry + ITEM_FLAGS) : 0;
    const struct sprite_bank *bank, *shine;
    struct ground_view g;
    float px, py, depth, size;
    int box[4];

    if (!(flags & ITEM_FLAG_SPRITE)) {
        return 0;
    }
    target->drawn_x0 = target->drawn_x1 = 0;
    bank = banks_get((int)(flags & ITEM_FLAG_BANK));
    if (bank == NULL || word(entry + ITEM_SPRITE_ANIM) >= (u32)bank->anim_count || !ground_view(slot, &g)
        || !camera_project(cam, g.position, &px, &py, &depth) || depth <= 1.0f) {
        return 1;
    }
    shadow_under(g.position, (float)(s32)word(entry + ENTRY_SHADOW) * ITEM_SHADOW_WIDER, 0, ITEM_SHADOW_RISE,
                 g.position[1], depth, cam, target);
    size = (float)(s32)word(entry + ITEM_SIZE) * cam->focal / depth;
    px += (float)target->origin_x;
    py += (float)target->origin_y;
    if (items_index(entry) == ITEM_LAST_ORB) {
        lightray_draw(slot, g.position, cam, target);
    }
    if (items_index(entry) > ITEM_LAST_ORB && (shine = banks_get(BANK_ORBS)) != NULL && shine->anim_count > ANIM_SHINE) {
        psys_draw_scaled(target, shine, ANIM_SHINE, SHINE_STEP, g_tick_count, px, py,
                         size * psys_anim_most(shine, ANIM_SHINE) / psys_anim_most(bank, (int)word(entry + ITEM_SPRITE_ANIM)),
                         blend_table(BLEND_ALPHA), SHINE_SHADE, box);
    }
    psys_draw_scaled(target, bank, (int)word(entry + ITEM_SPRITE_ANIM), 0, g_tick_count, px, py, size, NULL, 0, box);
    target->drawn_x0 = SLV_MAX(box[0], target->clip_x0);
    target->drawn_y0 = SLV_MAX(box[1], target->clip_y0);
    target->drawn_x1 = SLV_MIN(box[2], target->clip_x1);
    target->drawn_y1 = SLV_MIN(box[3], target->clip_y1);
    return 1;
}

/* An arrow: a line back along its way. Ours, for the textured one of
 * 0x00467A90. 0 when the shot has a model. */
static int draw_arrow(int slot, const struct camera *cam, struct render3d_target *target)
{
    struct projectile_view p;
    float back[3], d[3], len = 0, x0, y0, x1, y1, depth;
    int i, n;

    if (!projectile_view(slot, &p) || p.model != NULL) {
        return 0;
    }
    target->drawn_x0 = target->drawn_x1 = 0;
    for (i = 0; i < 3; i++) {
        d[i] = p.position[i] - p.was[i];
        len += d[i] * d[i];
    }
    len = sqrtf(len);
    for (i = 0; i < 3; i++) {
        back[i] = p.position[i] - (len > 0 ? d[i] / len * ARROW_LONG : 0);
    }
    if (!camera_project(cam, p.position, &x0, &y0, &depth) || !camera_project(cam, back, &x1, &y1, &depth)) {
        return 1;
    }
    n = (int)SLV_MIN(SLV_MAX(fabsf(x1 - x0), fabsf(y1 - y0)), 640.0f) + 1;
    for (i = 0; i <= n; i++) {
        int x = (int)(x0 + (x1 - x0) * (float)i / (float)n) + target->origin_x;
        int y = (int)(y0 + (y1 - y0) * (float)i / (float)n) + target->origin_y;

        if (x >= target->clip_x0 && x < target->clip_x1 && y >= target->clip_y0 && y < target->clip_y1) {
            target->pixels[(size_t)y * (size_t)target->pitch + (size_t)x] = ARROW_SHADE;
        }
    }
    target->drawn_x0 = SLV_MAX((int)SLV_MIN(x0, x1) + target->origin_x, target->clip_x0);
    target->drawn_y0 = SLV_MAX((int)SLV_MIN(y0, y1) + target->origin_y, target->clip_y0);
    target->drawn_x1 = SLV_MIN((int)SLV_MAX(x0, x1) + target->origin_x + 1, target->clip_x1);
    target->drawn_y1 = SLV_MIN((int)SLV_MAX(y0, y1) + target->origin_y + 1, target->clip_y1);
    return 1;
}

int actors_drawn(int index, int *x0, int *y0, int *x1, int *y1)
{
    if (index < 0 || index >= DRAWN_MAX || s_drawn[index].x0 >= s_drawn[index].x1) {
        return 0;
    }
    *x0 = s_drawn[index].x0;
    *y0 = s_drawn[index].y0;
    *x1 = s_drawn[index].x1;
    *y1 = s_drawn[index].y1;
    return 1;
}

/* The original marks the polygons of the character's model; ours keeps
 * the table by the object. */
static struct { u32 address; int table; } s_fades[OBJECT_VIEW_MAX];
static struct { u32 address; int faint; } s_shadows[OBJECT_VIEW_MAX];
static struct { u32 address; int colour; } s_flats[OBJECT_VIEW_MAX];

#define BONES_KEPT 40                   /* ours: glow.c asks for the 35th at most */
static struct { u32 address; int count; float at[BONES_KEPT][3]; } s_bones[OBJECT_VIEW_MAX];

void actors_set_shadow(int index, int faint)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX) {
        s_shadows[index].address = faint > 0 ? object_address(index) : 0;
        s_shadows[index].faint = faint;
    }
}

static int shadow_of(int index)
{
    return s_shadows[index].address != 0 && s_shadows[index].address == object_address(index) ? s_shadows[index].faint : 0;
}

void actors_set_flat(int index, int colour)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX) {
        s_flats[index].address = colour >= 0 ? object_address(index) : 0;
        s_flats[index].colour = colour;
    }
}

static int flat_of(int index)
{
    return s_flats[index].address != 0 && s_flats[index].address == object_address(index) ? s_flats[index].colour + 1 : 0;
}

/* Its bones' places, as it is drawn. */
static void keep_bones(int index, const struct cast *c, const float *place)
{
    int b, k;

    s_bones[index].address = object_address(index);
    s_bones[index].count = SLV_MIN(c->model.bone_count, BONES_KEPT);
    for (b = 0; b < s_bones[index].count; b++) {
        const float *m = c->bones[b];

        for (k = 0; k < 3; k++) {
            s_bones[index].at[b][k] = place[k * 4] * m[3] + place[k * 4 + 1] * m[7] + place[k * 4 + 2] * m[11] + place[k * 4 + 3];
        }
    }
}

int actors_bone(int index, int bone, float at[3])
{
    struct object_view v;

    if (index < 0 || index >= OBJECT_VIEW_MAX || !object_view(index, &v)) {
        return 0;
    }
    if (s_bones[index].address == object_address(index) && bone >= 0 && bone < s_bones[index].count) {
        memcpy(at, s_bones[index].at[bone], sizeof(s_bones[index].at[bone]));
        return 1;
    }
    memcpy(at, v.position, sizeof(v.position));
    return 0;
}

void actors_set_fade(int index, int table)
{
    if (index >= 0 && index < OBJECT_VIEW_MAX) {
        s_fades[index].address = table < 0 ? 0 : object_address(index);
        s_fades[index].table = table;
    }
}

void actors_leave_scene(void)
{
    memset(s_fades, 0, sizeof(s_fades));
    memset(s_shadows, 0, sizeof(s_shadows));
    memset(s_flats, 0, sizeof(s_flats));
    memset(s_bones, 0, sizeof(s_bones));
}

static const u8 *fade_of(int index)
{
    return index < OBJECT_VIEW_MAX && s_fades[index].address != 0 && s_fades[index].address == object_address(index)
           ? blend_table(s_fades[index].table) : NULL;
}

/* A shot's model, when it is of light. */
static const u8 *shot_light(int index)
{
    struct projectile_view p;

    return index >= SHOT_FIRST && index < LIFT_FIRST && projectile_view(index - SHOT_FIRST, &p) && p.light >= 0
           ? blend_table(p.light) : NULL;
}

void actors_draw(const struct actors_scene *scene, struct render3d_target *target)
{
    const struct camera *cam = scene->camera;
    static struct drawn order[DRAWN_MAX];
    char name[NAME_SIZE];
    int i, n = 0;

    for (i = 0; i < DRAWN_MAX; i++) {
        s_drawn[i].x0 = s_drawn[i].x1 = 0;
    }
    s_scene = scene;
    for (i = 0; i < DRAWN_MAX; i++) {
        struct object_view v;
        float eye[3];

        if (!view_of(i, &v, name, sizeof(name))) {
            continue;
        }
        camera_to_eye(cam, v.position, eye);
        order[n].index = i;
        order[n].depth = eye[2];
        n++;
    }
    qsort(order, (size_t)n, sizeof(order[0]), far_first);
    for (i = 0; i < n; i++) {
        struct object_view v;
        struct cast *c;
        render3d_matrix place;
        const struct anim *a;
        float frame;

        psys_draw_past(order[i].depth);
        if (order[i].index >= LIFT_FIRST ? 0 : order[i].index >= SHOT_FIRST ? draw_arrow(order[i].index - SHOT_FIRST, cam, target)
            : order[i].index >= GROUND_FIRST && draw_sprite_item(order[i].index - GROUND_FIRST, cam, target)) {
            if (target->drawn_x0 < target->drawn_x1) {
                s_drawn[order[i].index].x0 = target->drawn_x0;
                s_drawn[order[i].index].y0 = target->drawn_y0;
                s_drawn[order[i].index].x1 = target->drawn_x1;
                s_drawn[order[i].index].y1 = target->drawn_y1;
                if (scene->depth != NULL) {
                    scenedepth_cover(scene->depth, order[i].depth, scene->picture, scene->picture_width,
                                     scene->picture_height, target->pixels, target->pitch, target->origin_x,
                                     target->origin_y, target->drawn_x0, target->drawn_y0, target->drawn_x1,
                                     target->drawn_y1);
                }
            }
            continue;
        }
        if (!view_of(order[i].index, &v, name, sizeof(name)) || v.hidden || (c = cast_for(v.name)) == NULL) {
            continue;
        }
        if (order[i].index >= LIFT_FIRST) {
            const char *model;
            float at[3];

            lift_view(order[i].index - LIFT_FIRST, &model, at, &a, &frame);
        } else if (order[i].index >= GROUND_FIRST) {
            a = NULL;
            frame = STANDING_FRAME;
        } else if (!charanim_playing(order[i].index, &a, &frame)
            && (c->have_standing || !charanim_held(order[i].index, &a, &frame))) {
            /* Ours: a character stands in its STDSTILL, where the
             * original's state routines play its stand. */
            a = c->have_standing ? &c->standing : NULL;
            frame = STANDING_FRAME;
        }
        render3d_pose_held(&c->model, a, frame, c->bones,
                           order[i].index < GROUND_FIRST && movement_draws_held(order[i].index));
        render3d_place(place, v.position,
                       v.angle - (order[i].index < GROUND_FIRST ? movement_turned(order[i].index) : 0));
        {
            /* The character and what it holds, sorted as one. */
            struct render3d_part parts[1 + HELD_MAX];
            int count = 1;

            parts[0].model = &c->model;
            parts[0].bones = (const render3d_matrix *)c->bones;
            parts[0].place = place;
            parts[0].flat = 0;
            if (order[i].index < GROUND_FIRST) {
                parts[0].flat = flat_of(order[i].index);
                keep_bones(order[i].index, c, place);
                count += held_parts(order[i].index, c, place, parts + 1);
            }
            if (order[i].index < GROUND_FIRST) {    /* 0x00425AE4 */
                u32 stats = word(object_address(order[i].index) + OBJECT_STATS);
                float low, high;

                if (stats != 0 && !charfx_haze(order[i].index, &low, &high)) {
                    shadow_under(v.position, (float)(s32)word(stats + STATS_WIDTH) * SHADOW_WIDER,
                                 shadow_of(order[i].index), SHADOW_RISE,
                                 v.position[1] + c->bones[0][7], order[i].depth, cam, target);
                }
            } else if (order[i].index < SHOT_FIRST) {
                u32 item = ground_item(order[i].index - GROUND_FIRST);

                shadow_under(v.position, (float)(s32)word(word(item + ITEM_OBJECT_ENTRY) + ENTRY_SHADOW) * ITEM_SHADOW_WIDER, 0,
                             ITEM_SHADOW_RISE, v.position[1], order[i].depth, cam, target);
            }
            /* The scene is put back over it part by part. */
            target->cover = scene->depth != NULL ? cover_from_scene : NULL;
            target->masks = order[i].index < GROUND_FIRST ? RENDER3D_MASKS_MAX : 1;
            target->blend = order[i].index < GROUND_FIRST ? fade_of(order[i].index) : shot_light(order[i].index);
            if (order[i].index >= GROUND_FIRST
                || !charfx_haze(order[i].index, &target->haze_low, &target->haze_high)) {
                target->haze_low = target->haze_high = 0;
            }
            render3d_draw_parts(parts, count, cam, target);
            target->blend = NULL;
            target->haze_low = target->haze_high = 0;
            target->cover = NULL;
            if (order[i].index < GROUND_FIRST) {
                int x0 = target->drawn_x0, y0 = target->drawn_y0, x1 = target->drawn_x1, y1 = target->drawn_y1;

                if (glow_draw(order[i].index, cam, target) && scene->depth != NULL) {
                    cover_from_scene(target, order[i].depth);
                }
                target->drawn_x0 = x0;
                target->drawn_y0 = y0;
                target->drawn_x1 = x1;
                target->drawn_y1 = y1;
            }
        }
        s_drawn[order[i].index].x0 = target->drawn_x0;
        s_drawn[order[i].index].y0 = target->drawn_y0;
        s_drawn[order[i].index].x1 = target->drawn_x1;
        s_drawn[order[i].index].y1 = target->drawn_y1;
    }
    psys_draw_past(0);
    silvorb_draw(cam, target);
    lightray_draw_all(cam, target);     /* ours: over the characters, not sorted with them */
}

void actors_free(void)
{
    int i;

    for (i = 0; i < s_cast_count; i++) {
        if (s_cast[i].loaded > 0) {
            model_free(&s_cast[i].model);
            free(s_cast[i].bones);
            free(s_cast[i].second);
            if (s_cast[i].have_standing) {
                anim_free(&s_cast[i].standing);
            }
        }
    }
    memset(s_cast, 0, sizeof(s_cast));
    s_cast_count = 0;
}
