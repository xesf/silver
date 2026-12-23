/*
 * modelview.c - `--model=NAME [--anim=NAME] [--frame=N] [--yaw=D]
 * --shot=x.ppm`: a character in four views, under fixed.pal (the game's
 * fixed colours, which the models' colours index).
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modelview.h"
#include "render3d.h"
#include "util.h"

#define VIEW_SIZE 320
#define VIEWS 4
#define VIEW_MARGIN 0.85f           /* of the cell the model's height takes */
#define VIEW_DISTANCE 2000.0f
#define VIEW_PITCH 10.0f            /* degrees above */
#define DEG_TO_RAD (3.14159265f / 180.0f)
#define BACKGROUND 0
#define FIXED_PALETTE "fixed.pal"
#define PALETTE_SIZE 768
#define PATH_SIZE 160

static const float s_yaws[VIEWS] = { 0.0f, 90.0f, 180.0f, 45.0f };

static int load_model(struct model *m, const char *name)
{
    char path[PATH_SIZE];
    size_t size;
    u8 *data;
    int r;

    if (strchr(name, '/') == NULL) {
        return model_load(m, name);
    }
    snprintf(path, sizeof(path), "%s", name);
    data = slv_load_file(path, &size);
    memset(m, 0, sizeof(*m));
    r = data != NULL ? model_parse(m, data, size) : MODEL_DAMAGED;
    free(data);
    if (r != MODEL_OK) {
        model_free(m);
    }
    return r == MODEL_OK;
}

static int load_anim(struct anim *a, const char *name, const char *model)
{
    char path[PATH_SIZE];
    const char *slash = strrchr(model, '/');

    if (strchr(name, '/') != NULL) {
        return anim_load(a, name) == ANIM_OK;
    }
    snprintf(path, sizeof(path), "chars/anims/%s.ANM", name);
    if (anim_load(a, path) == ANIM_OK) {
        return 1;
    }
    if (slash == NULL) {
        snprintf(path, sizeof(path), "chars/%s/%s.ANM", model, name);
    } else {
        snprintf(path, sizeof(path), "%.*s/%s.ANM", (int)(slash - model), model, name);
    }
    return anim_load(a, path) == ANIM_OK;
}

int modelview_shot(const struct modelview_options *opt)
{
    struct model m;
    struct anim a;
    render3d_matrix *bones;
    u8 palette[PALETTE_SIZE], *pal, *pixels;
    size_t pal_size = 0;
    int have_anim = 0, v, ok;
    float lo[3], hi[3], height;
    const int width = VIEW_SIZE * VIEWS;

    if (!load_model(&m, opt->model)) {
        slv_fatal("Cannot read the model %s", opt->model);
    }
    anim_templates_load();
    if (opt->anim != NULL) {
        if (!load_anim(&a, opt->anim, opt->model)) {
            slv_fatal("Cannot read the animation %s", opt->anim);
        }
        have_anim = 1;
    }
    bones = slv_alloc((size_t)m.bone_count * sizeof(render3d_matrix));
    render3d_pose(&m, have_anim ? &a : NULL, opt->frame, bones);
    render3d_bounds(&m, (const render3d_matrix *)bones, lo, hi);
    height = SLV_MAX(hi[1] - lo[1], SLV_MAX(hi[0] - lo[0], hi[2] - lo[2]));
    if (height <= 0) {
        height = 1;
    }

    memset(palette, 0, sizeof(palette));
    if ((pal = slv_load_file(FIXED_PALETTE, &pal_size)) == NULL) {
        pal = slv_load_file("../" FIXED_PALETTE, &pal_size);   /* the Steam release's */
    }
    if (pal != NULL) {
        memcpy(palette, pal, SLV_MIN(pal_size, sizeof(palette)));
        free(pal);
    }
    pixels = slv_alloc((size_t)width * VIEW_SIZE);
    memset(pixels, BACKGROUND, (size_t)width * VIEW_SIZE);
    for (v = 0; v < VIEWS; v++) {
        struct camera cam;
        struct render3d_target t = { 0 };
        float centre[3], eye[3], a = (s_yaws[v] + opt->yaw) * DEG_TO_RAD, up = VIEW_PITCH * DEG_TO_RAD;
        int j;

        /* The eye in front of the model (+z) for 0, going round to its
         * right side (-x) at 90, a little above. */
        for (j = 0; j < 3; j++) {
            centre[j] = (lo[j] + hi[j]) / 2;
        }
        eye[0] = centre[0] - VIEW_DISTANCE * cosf(up) * sinf(a);
        eye[1] = centre[1] + VIEW_DISTANCE * sinf(up);
        eye[2] = centre[2] + VIEW_DISTANCE * cosf(up) * cosf(a);
        camera_look(&cam, eye, centre, VIEW_SIZE * VIEW_MARGIN * VIEW_DISTANCE / height, VIEW_SIZE, VIEW_SIZE);
        t.origin_x = v * VIEW_SIZE;
        t.origin_y = 0;
        t.pixels = pixels;
        t.pitch = width;
        t.clip_x0 = v * VIEW_SIZE;
        t.clip_x1 = (v + 1) * VIEW_SIZE;
        t.clip_y0 = 0;
        t.clip_y1 = VIEW_SIZE;
        render3d_draw(&m, (const render3d_matrix *)bones, NULL, &cam, &t);
    }
    ok = slv_write_ppm(opt->shot, pixels, width, VIEW_SIZE, width, palette);
    free(pixels);
    free(bones);
    if (have_anim) {
        anim_free(&a);
    }
    model_free(&m);
    if (!ok) {
        slv_fatal("Cannot write %s", opt->shot);
    }
    return 0;
}
