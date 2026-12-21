/*
 * screen.c - the frame, its shape, and the wide / 4:3 view (screen.h).
 */

#include <math.h>
#include <string.h>

#include "platform.h"
#include "screen.h"
#include "util.h"

struct screen g_screen;

static int aspect_width(enum screen_aspect aspect)
{
    switch (aspect) {
    case SCREEN_ASPECT_16_10: return 768;
    case SCREEN_ASPECT_16_9: return 854;
    default: return SCREEN_WIDTH;
    }
}

static void update_view(void)
{
    g_screen.view_width = g_screen.wide ? g_screen.width : SCREEN_WIDTH;
    g_screen.origin_x = (g_screen.width - g_screen.view_width) / 2;
    g_screen.fixed_x = (g_screen.width - SCREEN_WIDTH) / 2;
}

void screen_init(enum screen_aspect aspect, int letterbox)
{
    g_screen.aspect = aspect;
    g_screen.width = aspect_width(aspect);
    g_screen.height = SCREEN_HEIGHT;
    g_screen.wide = !letterbox && g_screen.width > SCREEN_WIDTH;
    update_view();
    memset(g_screen.pixels, 0, sizeof(g_screen.pixels));
}

void screen_toggle_view(void)
{
    if (g_screen.width == SCREEN_WIDTH) {
        return; /* a 4:3 output has only the one view */
    }
    g_screen.wide = !g_screen.wide;
    update_view();
}

int screen_parse_aspect(const char *text, enum screen_aspect *out)
{
    if (strcmp(text, "4:3") == 0) {
        *out = SCREEN_ASPECT_4_3;
    } else if (strcmp(text, "16:10") == 0) {
        *out = SCREEN_ASPECT_16_10;
    } else if (strcmp(text, "16:9") == 0) {
        *out = SCREEN_ASPECT_16_9;
    } else {
        return 0;
    }
    return 1;
}

void screen_clear(u8 colour)
{
    memset(g_screen.pixels, colour, (size_t)g_screen.width * g_screen.height);
}

void screen_camera_range(int width, int height, int *max_x, int *max_y)
{
    *max_x = SLV_MAX(0, width - g_screen.view_width);
    *max_y = SLV_MAX(0, height - g_screen.height);
}

/* Where an image's parts go: the frame's dst, the image's src, w x h. */
static void place(int width, int height, int camera_x, int camera_y, int *dst_x, int *dst_y, int *src_x,
                  int *src_y, int *w, int *h)
{
    int max_x, max_y;

    screen_camera_range(width, height, &max_x, &max_y);
    camera_x = SLV_CLAMP(camera_x, 0, max_x);
    camera_y = SLV_CLAMP(camera_y, 0, max_y);

    /* Along each axis: scroll when the image is larger than the view,
     * centre it when it is smaller. */
    if (width >= g_screen.view_width) {
        *dst_x = g_screen.origin_x;
        *src_x = camera_x;
        *w = g_screen.view_width;
    } else {
        *dst_x = g_screen.origin_x + (g_screen.view_width - width) / 2;
        *src_x = 0;
        *w = width;
    }
    if (height >= g_screen.height) {
        *dst_y = 0;
        *src_y = camera_y;
        *h = g_screen.height;
    } else {
        *dst_y = (g_screen.height - height) / 2;
        *src_y = 0;
        *h = height;
    }
}

void screen_image_origin(int width, int height, int camera_x, int camera_y, int *x, int *y)
{
    int dst_x, dst_y, src_x, src_y, w, h;

    place(width, height, camera_x, camera_y, &dst_x, &dst_y, &src_x, &src_y, &w, &h);
    *x = dst_x - src_x;
    *y = dst_y - src_y;
}

void screen_draw_image(const u8 *pixels, int width, int height, int camera_x, int camera_y)
{
    int dst_x, dst_y, src_x, src_y, w, h, y;

    place(width, height, camera_x, camera_y, &dst_x, &dst_y, &src_x, &src_y, &w, &h);
    for (y = 0; y < h; y++) {
        memcpy(g_screen.pixels + (size_t)(dst_y + y) * g_screen.width + dst_x,
               pixels + (size_t)(src_y + y) * width + src_x, (size_t)w);
    }
}

void screen_draw_bars(void)
{
    int y;
    int right = g_screen.origin_x + g_screen.view_width;

    if (g_screen.view_width == g_screen.width) {
        return;
    }
    for (y = 0; y < g_screen.height; y++) {
        u8 *row = g_screen.pixels + (size_t)y * g_screen.width;

        memset(row, 0, (size_t)g_screen.origin_x);
        memset(row + right, 0, (size_t)(g_screen.width - right));
    }
}

void screen_present(void)
{
    platform_video_present(g_screen.pixels, g_screen.width);
}

/* silver.exe 0x00568780: the brightness' gammas, darkest at 0. */
#define BRIGHTNESS_LEVELS 11
#define BRIGHTNESS_NORMAL 5
static const double BRIGHTNESS_GAMMA[BRIGHTNESS_LEVELS] = {
    1.5, 1.4, 1.3, 1.2, 1.1, 1.0, 0.9, 0.8, 0.7, 0.6, 0.5
};
#define COLOUR_SCALE 255.0      /* 0x005860C4 */
#define COLOUR_ROUND 0.5        /* 0x005860CC */

static u8 s_gamma[256];
static int s_gamma_level = BRIGHTNESS_NORMAL;

static void present_palette(void)
{
    u8 out[768];
    int i;

    if (s_gamma_level == BRIGHTNESS_NORMAL) {
        platform_video_set_palette(g_screen.palette);
        return;
    }
    for (i = 0; i < 768; i++) {
        out[i] = s_gamma[g_screen.palette[i]];
    }
    platform_video_set_palette(out);
}

/* silver.exe 0x0050A210: one colour, 0 kept black. */
static u8 gamma_colour(int c, double gamma)
{
    double v;

    if (c == 0) {
        return 0;
    }
    v = floor(pow((double)c / COLOUR_SCALE, gamma) * COLOUR_SCALE + COLOUR_ROUND);
    return (u8)(v < 0.0 ? 0 : v > 255.0 ? 255 : v);
}

void screen_set_brightness(int level)
{
    int c;

    if (level < 0 || level >= BRIGHTNESS_LEVELS) {
        return;
    }
    s_gamma_level = level;
    for (c = 0; c < 256; c++) {
        s_gamma[c] = gamma_colour(c, BRIGHTNESS_GAMMA[level]);
    }
    present_palette();
}

void screen_set_palette(const u8 *rgb)
{
    memcpy(g_screen.palette, rgb, sizeof(g_screen.palette));
    present_palette();
}

int screen_write_ppm(const char *path)
{
    return slv_write_ppm(path, g_screen.pixels, g_screen.width, g_screen.height, g_screen.width,
                         g_screen.palette);
}
