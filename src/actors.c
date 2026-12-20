/*
 * actors.c - the characters drawn in their scene (actors.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "actors.h"
#include "charanim.h"
#include "ground.h"
#include "movement.h"
#include "object.h"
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
    return c;
}

struct drawn {
    int index;                      /* an object's pool index, or GROUND_FIRST + its ground slot */
    float depth;
};

#define GROUND_FIRST OBJECT_VIEW_MAX
#define DRAWN_MAX (OBJECT_VIEW_MAX + GROUND_MAX)

static int far_first(const void *a, const void *b)
{
    const struct drawn *x = a, *y = b;

    return x->depth < y->depth ? 1 : x->depth > y->depth ? -1 : 0;
}

static struct {
    int x0, y0, x1, y1;
} s_drawn[DRAWN_MAX];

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
    if (!ground_view(index - GROUND_FIRST, &g)) {
        return 0;
    }
    snprintf(name, size, ITEM_MODELS "%s", g.model);
    v->name = name;
    memcpy(v->position, g.position, sizeof(v->position));
    v->angle = 0;
    v->hero = 0;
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

void actors_draw(const struct actors_scene *scene, struct render3d_target *target)
{
    const struct camera *cam = scene->camera;
    static struct drawn order[DRAWN_MAX];
    char name[NAME_SIZE];
    int i, n = 0;

    for (i = 0; i < DRAWN_MAX; i++) {
        s_drawn[i].x0 = s_drawn[i].x1 = 0;
    }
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

        if (!view_of(order[i].index, &v, name, sizeof(name)) || (c = cast_for(v.name)) == NULL) {
            continue;
        }
        if (order[i].index >= GROUND_FIRST) {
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
                           order[i].index < GROUND_FIRST && movement_holds_root(order[i].index));
        render3d_place(place, v.position, v.angle);
        render3d_draw(&c->model, c->bones, place, cam, target);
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
}

void actors_free(void)
{
    int i;

    for (i = 0; i < s_cast_count; i++) {
        if (s_cast[i].loaded > 0) {
            model_free(&s_cast[i].model);
            free(s_cast[i].bones);
            if (s_cast[i].have_standing) {
                anim_free(&s_cast[i].standing);
            }
        }
    }
    memset(s_cast, 0, sizeof(s_cast));
    s_cast_count = 0;
}
