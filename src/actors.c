/*
 * actors.c - the characters drawn in their scene (actors.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "actors.h"
#include "charanim.h"
#include "movement.h"
#include "object.h"
#include "util.h"

#define CAST_MAX 48                 /* characters loaded at once */
#define NAME_SIZE 40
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
        slv_log("character %s: no model chars/%s/%s.CHR\n", name, name, name);
        c->loaded = -1;
        return NULL;
    }
    c->loaded = 1;
    anim_templates_load();
    snprintf(path, sizeof(path), "chars/%s/%s.ANM", name, STANDING_ANIM);
    c->have_standing = anim_load(&c->standing, path) == ANIM_OK;
    c->bones = slv_alloc((size_t)c->model.bone_count * sizeof(render3d_matrix));
    return c;
}

struct drawn {
    int index;
    float depth;
};

static int far_first(const void *a, const void *b)
{
    const struct drawn *x = a, *y = b;

    return x->depth < y->depth ? 1 : x->depth > y->depth ? -1 : 0;
}

static struct {
    int x0, y0, x1, y1;
} s_drawn[OBJECT_VIEW_MAX];

int actors_drawn(int index, int *x0, int *y0, int *x1, int *y1)
{
    if (index < 0 || index >= OBJECT_VIEW_MAX || s_drawn[index].x0 >= s_drawn[index].x1) {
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
    static struct drawn order[OBJECT_VIEW_MAX];
    int i, n = 0;

    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        s_drawn[i].x0 = s_drawn[i].x1 = 0;
    }
    for (i = 0; i < OBJECT_VIEW_MAX; i++) {
        struct object_view v;
        float eye[3];

        if (!object_view(i, &v)) {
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

        if (!object_view(order[i].index, &v) || (c = cast_for(v.name)) == NULL) {
            continue;
        }
        if (!charanim_playing(order[i].index, &a, &frame)) {
            a = c->have_standing ? &c->standing : NULL;
            frame = STANDING_FRAME;
        }
        render3d_pose_held(&c->model, a, frame, c->bones, movement_holds_root(order[i].index));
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
