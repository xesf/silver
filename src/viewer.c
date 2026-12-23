/*
 * viewer.c - the scene viewer: every scene background of the game, with
 * the camera, the wide / 4:3 view and the output shapes. The first step
 * towards the game: it checks the data lookup, the RNC unpacker, the
 * background format and the screen code against all the data.
 *
 * Scenes live in levels/<area>/<scene>/<scene>.PAK. Some scene folders
 * also hold rep1.pak (up to rep3.pak): the same view in another state
 * (NOTES.md). The viewer lists every .PAK.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "credits.h"
#include "anim.h"
#include "background.h"
#include "camera.h"
#include "model.h"
#include "render3d.h"
#include "scenedepth.h"
#include "scenemap.h"
#include "input.h"
#include "platform.h"
#include "screen.h"
#include "util.h"
#include "viewer.h"

#define MAX_SCENES 512
#define NAME_SIZE 96

struct scene_list {
    int count;
    char name[MAX_SCENES][NAME_SIZE]; /* "<area>/<scene>/<file>" */
};

static struct scene_list s_list;

/* --floor: a character at each door, and a mark where it stands. */
#define FLOOR_MODEL "DAVID"
#define FLOOR_ANIM "chars/DAVID/STDSTILL.ANM"
#define FLOOR_FRAME 0.0f
#define FLOOR_DOOR_MARK 4

static struct {
    int on;
    int loaded;
    struct model model;
    struct anim anim;
    render3d_matrix *bones;
} s_floor;

static u8 brightest(const u8 *palette)
{
    int i, best = 0, best_sum = -1;

    for (i = 0; i < 256; i++) {
        int sum = palette[i * 3] + palette[i * 3 + 1] + palette[i * 3 + 2];

        if (sum > best_sum) {
            best_sum = sum;
            best = i;
        }
    }
    return (u8)best;
}

static void mark(int x, int y, int half, u8 colour)
{
    int i;

    for (i = -half; i <= half; i++) {
        if (y >= 0 && y < g_screen.height && x + i >= 0 && x + i < g_screen.width) {
            g_screen.pixels[(size_t)y * (size_t)g_screen.width + (size_t)(x + i)] = colour;
        }
        if (x >= 0 && x < g_screen.width && y + i >= 0 && y + i < g_screen.height) {
            g_screen.pixels[(size_t)(y + i) * (size_t)g_screen.width + (size_t)x] = colour;
        }
    }
}

static void draw_floor(const struct background *bg, int camera_x, int camera_y)
{
    struct camera cam;
    struct scenemap map;
    struct render3d_target t = { 0 };
    u8 colour = brightest(bg->palette);
    int ox, oy, i;

    if (!camera_read(&cam, bg->chunk[BACKGROUND_CHUNK_5], bg->chunk_size[BACKGROUND_CHUNK_5], bg->width,
                     bg->height)
        || !scenemap_read(&map, bg->chunk[BACKGROUND_CHUNK_MAP], bg->chunk_size[BACKGROUND_CHUNK_MAP])) {
        return;
    }
    if (!s_floor.loaded) {
        s_floor.loaded = 1;
        anim_templates_load();
        if (model_load(&s_floor.model, FLOOR_MODEL)) {
            s_floor.bones = slv_alloc((size_t)s_floor.model.bone_count * sizeof(render3d_matrix));
            render3d_pose(&s_floor.model, anim_load(&s_floor.anim, FLOOR_ANIM) == ANIM_OK ? &s_floor.anim : NULL,
                          FLOOR_FRAME, s_floor.bones);
        }
    }
    screen_image_origin(bg->width, bg->height, camera_x, camera_y, &ox, &oy);
    t.pixels = g_screen.pixels;
    t.pitch = g_screen.width;
    t.clip_x0 = g_screen.origin_x;
    t.clip_x1 = g_screen.origin_x + g_screen.view_width;
    t.clip_y0 = 0;
    t.clip_y1 = g_screen.height;
    t.origin_x = ox;
    t.origin_y = oy;
    for (i = 0; i < map.door_count; i++) {
        float p[3] = { map.door[i].x, map.door[i].y, map.door[i].z }, x, y, d;

        if (s_floor.bones != NULL) {
            render3d_matrix place;
            struct scenedepth depth;
            float eye[3];

            render3d_place(place, p, 0.0f);
            render3d_draw(&s_floor.model, (const render3d_matrix *)s_floor.bones, place, &cam, &t);
            camera_to_eye(&cam, p, eye);
            if (scenedepth_read(&depth, bg->chunk[BACKGROUND_CHUNK_3], bg->chunk_size[BACKGROUND_CHUNK_3])) {
                scenedepth_cover(&depth, eye[2], bg->pixels, bg->width, bg->height, t.pixels, t.pitch, ox, oy,
                                 t.drawn_x0, t.drawn_y0, t.drawn_x1, t.drawn_y1);
            }
        }
        if (camera_project(&cam, p, &x, &y, &d)) {
            mark(ox + (int)x, oy + (int)y, FLOOR_DOOR_MARK, colour);
        }
    }
    scenemap_free(&map);
}

struct walk {
    char prefix[NAME_SIZE];
    int depth;
};

static int ends_with_pak(const char *name)
{
    size_t n = strlen(name);

    return n > 4 && strcasecmp(name + n - 4, ".pak") == 0;
}

static void add_entry(const char *entry, int is_dir, void *user)
{
    struct walk *w = user;
    char path[NAME_SIZE];

    if (snprintf(path, sizeof(path), "%s%s%s", w->prefix, w->prefix[0] ? "/" : "", entry)
        >= (int)sizeof(path)) {
        return;
    }
    if (is_dir && w->depth < 2) {
        struct walk inner;
        char folder[NAME_SIZE + 8];

        inner.depth = w->depth + 1;
        snprintf(inner.prefix, sizeof(inner.prefix), "%s", path);
        snprintf(folder, sizeof(folder), "levels/%s", path);
        platform_list_data_dir(folder, add_entry, &inner);
    } else if (!is_dir && w->depth == 2 && ends_with_pak(entry) && s_list.count < MAX_SCENES) {
        snprintf(s_list.name[s_list.count++], NAME_SIZE, "%s", path);
    }
}

static int compare_names(const void *a, const void *b)
{
    return strcasecmp(a, b);
}

static void build_list(void)
{
    struct walk top;

    memset(&top, 0, sizeof(top));
    s_list.count = 0;
    platform_list_data_dir("levels", add_entry, &top);
    qsort(s_list.name, (size_t)s_list.count, NAME_SIZE, compare_names);
}

/* The index of the scene that `want` names: its whole name, or its
 * "<area>/<scene>", any case; -1 if none. */
static int find_scene(const char *want)
{
    size_t n = strlen(want);
    int i;

    for (i = 0; i < s_list.count; i++) {
        if (strcasecmp(s_list.name[i], want) == 0
            || (strncasecmp(s_list.name[i], want, n) == 0 && s_list.name[i][n] == '/')) {
            return i;
        }
    }
    return -1;
}

static int load(struct background *bg, int index)
{
    char path[NAME_SIZE + 8];

    background_free(bg);
    snprintf(path, sizeof(path), "levels/%s", s_list.name[index]);
    if (!background_load_pak(bg, path)) {
        return 0;
    }
    screen_set_palette(bg->palette);
    return 1;
}

static void draw(const struct background *bg, int camera_x, int camera_y)
{
    screen_clear(0);
    screen_draw_image(bg->pixels, bg->width, bg->height, camera_x, camera_y);
    if (s_floor.on) {
        draw_floor(bg, camera_x, camera_y);
    }
    screen_draw_bars();
}

static void centre(const struct background *bg, int *camera_x, int *camera_y)
{
    int max_x, max_y;

    screen_camera_range(bg->width, bg->height, &max_x, &max_y);
    *camera_x = max_x / 2;
    *camera_y = max_y / 2;
}

int viewer_list(void)
{
    struct background bg;
    struct scenemap map;
    int i, k, spots = 0, odd = 0;

    build_list();
    memset(&bg, 0, sizeof(bg));
    for (i = 0; i < s_list.count; i++) {
        char path[NAME_SIZE + 8];

        snprintf(path, sizeof(path), "levels/%s", s_list.name[i]);
        if (background_load_pak(&bg, path)
            && scenemap_read(&map, bg.chunk[BACKGROUND_CHUNK_MAP], bg.chunk_size[BACKGROUND_CHUNK_MAP])) {
            struct scenedepth depth;
            struct camera cam;

            if (!scenedepth_read(&depth, bg.chunk[BACKGROUND_CHUNK_3], bg.chunk_size[BACKGROUND_CHUNK_3])
                || !camera_read(&cam, bg.chunk[BACKGROUND_CHUNK_5], bg.chunk_size[BACKGROUND_CHUNK_5], bg.width,
                                bg.height)) {
                printf("%-40s damaged (depth or camera)\n", s_list.name[i]);
            } else {
                printf("%-40s %5d x %-5d %d doors, %d hotspots, %d zones, %d portals, %d steps, %d depth layers\n",
                       s_list.name[i], bg.width, bg.height, map.door_count, map.spot_count, map.zone_count,
                       map.portal_count, map.link_count, depth.layer_count);
                spots += map.spot_count;
                for (k = 0; k < map.spot_count; k++) {
                    odd += map.spot[k].id < SPOT_ID_FIRST || map.spot[k].id > SPOT_ID_LAST;
                }
            }
            scenemap_free(&map);
        } else {
            printf("%-40s damaged\n", s_list.name[i]);
        }
        background_free(&bg);
    }
    printf("%d hotspots, %d with a number outside %d .. %d\n", spots, odd, SPOT_ID_FIRST, SPOT_ID_LAST);
    return s_list.count > 0 && credits_check() == 0 ? 0 : 1;
}

int viewer_run(const struct viewer_options *opt)
{
    struct background bg;
    int index = 0;
    int camera_x, camera_y;
    float fx, fy;

    s_floor.on = opt->floor;
    build_list();
    if (s_list.count == 0) {
        slv_fatal("No scenes in %s/levels. Copy the game's files into data/, or give "
                  "--data=<folder>.", platform_data_dir());
    }
    if (opt->scene != NULL && (index = find_scene(opt->scene)) < 0) {
        slv_fatal("No scene %s. ./silver --list shows them.", opt->scene);
    }
    memset(&bg, 0, sizeof(bg));
    if (!load(&bg, index)) {
        slv_fatal("Cannot read levels/%s", s_list.name[index]);
    }
    centre(&bg, &camera_x, &camera_y);

    if (opt->shot != NULL) {
        draw(&bg, camera_x, camera_y);
        if (!screen_write_ppm(opt->shot)) {
            slv_fatal("Cannot write %s", opt->shot);
        }
        background_free(&bg);
        return 0;
    }

    if (!platform_video_init("Silver", g_screen.width, g_screen.height)) {
        slv_fatal("Cannot open a window");
    }
    screen_set_palette(bg.palette);
    fx = (float)camera_x;
    fy = (float)camera_y;
    for (;;) {
        u32 start = platform_ticks();
        int max_x, max_y;
        int step = 0;

        input_update();
        if (input_pressed(INPUT_QUIT) || input_pressed(INPUT_CANCEL)) {
            break;
        }
        if (input_pressed(INPUT_TOGGLE_FULLSCREEN)) {
            platform_video_toggle_fullscreen();
        }
        if (input_pressed(INPUT_TOGGLE_VIEW)) {
            screen_toggle_view();
        }
        if (input_pressed(INPUT_PAGE_NEXT)) step = 1;
        if (input_pressed(INPUT_PAGE_PREV)) step = -1;
        if (step != 0) {
            index = (index + step + s_list.count) % s_list.count;
            if (!load(&bg, index)) {
                slv_log("cannot read %s\n", s_list.name[index]);
                continue;
            }
            centre(&bg, &camera_x, &camera_y);
            fx = (float)camera_x;
            fy = (float)camera_y;
            printf("%s (%d x %d)\n", s_list.name[index], bg.width, bg.height);
        }

        /* The camera: the stick or the arrows, and a mouse drag. */
        fx += (g_input.move_x + g_input.camera_x) * 8.0f - (float)g_input.pointer_dx;
        fy += (g_input.move_y + g_input.camera_y) * 8.0f - (float)g_input.pointer_dy;
        screen_camera_range(bg.width, bg.height, &max_x, &max_y);
        fx = SLV_CLAMP(fx, 0.0f, (float)max_x);
        fy = SLV_CLAMP(fy, 0.0f, (float)max_y);
        camera_x = (int)fx;
        camera_y = (int)fy;

        draw(&bg, camera_x, camera_y);
        if (input_pressed(INPUT_SCREENSHOT)) {
            char path[1200];

            snprintf(path, sizeof(path), "%s/shot-%u.ppm", platform_save_dir(), (unsigned)platform_ticks());
            if (screen_write_ppm(path)) {
                printf("saved %s\n", path);
            }
        }
        screen_present();

        /* About 60 frames a second. */
        {
            u32 spent = platform_ticks() - start;

            if (spent < 16) {
                platform_delay(16 - spent);
            }
        }
    }
    background_free(&bg);
    platform_video_shutdown();
    return 0;
}
