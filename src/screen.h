/*
 * screen.h - the frame, its shape, and the wide / 4:3 view.
 *
 * The original draws a 640 x 480 screen at 8 bits a pixel. Here the frame
 * is always 480 lines high, so the art keeps its pixel size, and its width
 * follows the output's shape:
 *
 *   4:3    640 x 480   the default for now; a 4:3 display (handhelds such as the PSP or Vita
 *                      fill their own screen shape instead; see
 *                      docs/widescreen.md)
 *   16:10  768 x 480   desktops and the Steam Deck
 *   16:9   854 x 480
 *
 * The toggle switches the view, never the output: the wide view uses the
 * whole frame, the 4:3 view the 640 middle columns with black at the
 * sides. Code that draws the original's fixed 640 x 480 screens (the
 * menus, the map) draws at `fixed_x`, the left of the 640 middle
 * columns, in either view.
 */

#ifndef SLV_SCREEN_H
#define SLV_SCREEN_H

#include "silver.h"

#define SCREEN_WIDTH 640   /* the original's */
#define SCREEN_HEIGHT 480
#define SCREEN_MAX_WIDTH 854

enum screen_aspect {
    SCREEN_ASPECT_4_3,
    SCREEN_ASPECT_16_10,
    SCREEN_ASPECT_16_9
};

struct screen {
    enum screen_aspect aspect;  /* the output's shape */
    int wide;                   /* 1: the view fills the frame */
    int width, height;          /* the frame */
    int view_width;             /* the view: width, or 640 in the 4:3 view */
    int origin_x;               /* left column of the view in the frame */
    int fixed_x;                /* left column of the 640 middle columns */
    u8 pixels[SCREEN_MAX_WIDTH * SCREEN_HEIGHT]; /* pitch: width */
    u8 palette[768];
};

extern struct screen g_screen;

/* Sets the output's shape; the view starts wide unless `letterbox`. */
void screen_init(enum screen_aspect aspect, int letterbox);

/* Wide view <-> 4:3 view with bars. */
void screen_toggle_view(void);

/* Parses "4:3", "16:10" or "16:9". Returns 0 for anything else. */
int screen_parse_aspect(const char *text, enum screen_aspect *out);

void screen_clear(u8 colour);

/* Draws an image of `width` x `height` (pitch `width`) seen from camera
 * position (`camera_x`, `camera_y`), its top left pixel in view. An image
 * narrower or shorter than the view is centred instead, with black around
 * it. */
void screen_draw_image(const u8 *pixels, int width, int height, int camera_x, int camera_y);

/* Where screen_draw_image puts the image's top left pixel on the frame
 * (off the frame when scrolled). */
void screen_image_origin(int width, int height, int camera_x, int camera_y, int *x, int *y);

/* The camera range for an image: 0 .. max along each axis. */
void screen_camera_range(int width, int height, int *max_x, int *max_y);

/* Blacks out the columns outside the view (the 4:3 view's bars). */
void screen_draw_bars(void);

/* The frame to the host, and the palette. */
void screen_present(void);
void screen_set_palette(const u8 *rgb);

/* The options' brightness, 0 .. 10 (5 as it is): a gamma on every
 * colour the host is given, the palette set last again included.
 * silver.exe 0x0050A078 (ours: on all 256 colours of every palette). */
void screen_set_brightness(int level);

/* The frame as a PPM file. */
int screen_write_ppm(const char *path);

#endif /* SLV_SCREEN_H */
