/*
 * linux.c - the Linux backend (desktops and the Steam Deck): Xlib with
 * the MIT-SHM extension, ALSA, and evdev for the gamepads. Only libraries
 * that come with the system.
 *
 *   video   the 8 bit frame turned through the palette into an XImage the
 *           window's size, scaled keeping its shape with black bars (scale.c); in
 *           shared memory (XShm) when the X server allows it, else sent
 *           with XPutImage
 *   input   keys (XLookupKeysym), the mouse, the window's close button;
 *           the gamepads in linux_pads.c (evdev)
 *   sound   one stereo 16 bit ALSA stream ("default", PipeWire's ALSA
 *           plugin on SteamOS), written from its own thread
 *
 * The program's main() is here: it takes the backend's own options
 * (--fullscreen, --window) out and calls main.c's main, built as
 * slv_main.
 *
 * Full screen through _NET_WM_STATE_FULLSCREEN: the default when the
 * screen is the Steam Deck's (1280 x 800), where gamescope shows the
 * window full screen anyway in Game Mode.
 */

#define _DEFAULT_SOURCE /* glibc: POSIX 2008, shm, O_CLOEXEC, nanosleep */

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/keysym.h>
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/backend.h"
#include "platforms/linux.h"
#include "platforms/scale.h"

int slv_main(int argc, char **argv);

/* The Steam Deck's screen: full screen by default there. */
enum { DECK_WIDTH = 1280, DECK_HEIGHT = 800 };

enum { WINDOW_WIDTH_MAX = 8192 };

/* ---- state ------------------------------------------------------------ */

static Display *s_dpy;
static int s_dpy_tried;
static Window s_window;
static Atom s_wm_delete, s_wm_state, s_wm_fullscreen;
static Cursor s_blank_cursor;
static int s_fullscreen;
static int s_option_fullscreen; /* --fullscreen: 1, --window: -1 */

#define EVENT_QUEUE_SIZE 256
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head, s_event_tail;

static void event_push(enum platform_event_kind kind, int code, int x, int y, int modifiers)
{
    int next = (s_event_tail + 1) % EVENT_QUEUE_SIZE;

    if (next == s_event_head) {
        return; /* full: drop rather than block */
    }
    s_events[s_event_tail].kind = kind;
    s_events[s_event_tail].code = code;
    s_events[s_event_tail].x = x;
    s_events[s_event_tail].y = y;
    s_events[s_event_tail].modifiers = modifiers;
    s_event_tail = next;
}

/* The display, opened on first use: platform_display_size comes before
 * the window. NULL without an X server (--shot needs none). */
static Display *display(void)
{
    if (!s_dpy_tried) {
        s_dpy_tried = 1;
        s_dpy = XOpenDisplay(NULL);
    }
    return s_dpy;
}

/* ---- keys ------------------------------------------------------------- */

/* An X keysym (unshifted) to enum key. */
static int x_key(KeySym sym)
{
    if (sym >= XK_a && sym <= XK_z) {
        return KEY_A + (int)(sym - XK_a);
    }
    if (sym >= XK_A && sym <= XK_Z) {
        return KEY_A + (int)(sym - XK_A);
    }
    if (sym >= XK_0 && sym <= XK_9) {
        return KEY_0 + (int)(sym - XK_0);
    }
    if (sym >= XK_F1 && sym <= XK_F12) {
        return KEY_F1 + (int)(sym - XK_F1);
    }
    switch (sym) {
    case XK_space: return KEY_SPACE;
    case XK_Escape: return KEY_ESCAPE;
    case XK_Return: return KEY_RETURN;
    case XK_KP_Enter: return KEY_RETURN;
    case XK_Tab: return KEY_TAB;
    case XK_BackSpace: return KEY_BACKSPACE;
    case XK_Delete: return KEY_DELETE;
    case XK_KP_Delete: return KEY_DELETE;
    case XK_Up: case XK_KP_Up: return KEY_UP;
    case XK_Down: case XK_KP_Down: return KEY_DOWN;
    case XK_Left: case XK_KP_Left: return KEY_LEFT;
    case XK_Right: case XK_KP_Right: return KEY_RIGHT;
    case XK_Home: case XK_KP_Home: return KEY_HOME;
    case XK_End: case XK_KP_End: return KEY_END;
    case XK_Prior: case XK_KP_Prior: return KEY_PAGE_UP;
    case XK_Next: case XK_KP_Next: return KEY_PAGE_DOWN;
    case XK_Shift_L: case XK_Shift_R: return KEY_SHIFT;
    case XK_Control_L: case XK_Control_R: return KEY_CONTROL;
    case XK_Alt_L: case XK_Alt_R: case XK_Meta_L: case XK_Meta_R: return KEY_ALT;
    case XK_Super_L: case XK_Super_R: return KEY_COMMAND;
    default: return KEY_NONE;
    }
}

static int x_modifiers(unsigned int state)
{
    int m = 0;

    if (state & ShiftMask) m |= PLATFORM_MOD_SHIFT;
    if (state & ControlMask) m |= PLATFORM_MOD_CONTROL;
    if (state & Mod1Mask) m |= PLATFORM_MOD_ALT;
    if (state & Mod4Mask) m |= PLATFORM_MOD_COMMAND;
    return m;
}

/* ---- video state ------------------------------------------------------ */

static int s_width = 640, s_height = 480;   /* the engine's frame */
static int s_win_w, s_win_h;                /* the window */
static u32 s_palette_rgb[256];              /* 0x00RRGGBB */
static u32 s_palette[256];                  /* in the visual's pixel format */
static Visual *s_visual;
static int s_depth;
static GC s_gc;
/* Where the frame goes in the window, for the mouse. */
static int s_out_x, s_out_y, s_out_w = 1, s_out_h = 1;

static XImage *s_image;
static XShmSegmentInfo s_shm;
static int s_use_shm;       /* the server takes shared memory images */
static int s_image_shm;     /* s_image is one */
static int s_shm_failed;

/* ---- view ------------------------------------------------------------- */

static int mask_shift(unsigned long mask)
{
    int s = 0;

    if (mask == 0) {
        return 0;
    }
    while (!(mask & 1)) {
        mask >>= 1;
        s++;
    }
    return s;
}

static int mask_bits(unsigned long mask)
{
    int n = 0;

    while (mask != 0) {
        n += (int)(mask & 1);
        mask >>= 1;
    }
    return n;
}

/* One 8 bit channel into the visual's mask. */
static u32 channel(u32 v, unsigned long mask)
{
    int bits = mask_bits(mask);

    if (bits < 8) {
        v >>= 8 - bits;
    } else {
        v <<= bits - 8;
    }
    return (u32)((v << mask_shift(mask)) & mask);
}

static void build_palette(void)
{
    int i;

    for (i = 0; i < 256; i++) {
        u32 c = s_palette_rgb[i];

        if (s_visual == NULL) {
            s_palette[i] = c;
            continue;
        }
        s_palette[i] = channel((c >> 16) & 0xff, s_visual->red_mask)
                       | channel((c >> 8) & 0xff, s_visual->green_mask)
                       | channel(c & 0xff, s_visual->blue_mask);
    }
}

static int s_x_error;

static int trap_errors(Display *dpy, XErrorEvent *e)
{
    (void)dpy;
    (void)e;
    s_x_error = 1;
    return 0;
}

static void image_free(void)
{
    if (s_image == NULL) {
        return;
    }
    if (s_image_shm) {
        XShmDetach(s_dpy, &s_shm);
        XSync(s_dpy, False);
        XDestroyImage(s_image);
        shmdt(s_shm.shmaddr);
    } else {
        XDestroyImage(s_image); /* frees the pixels too */
    }
    s_image = NULL;
    s_image_shm = 0;
}

/* A shared memory image, or NULL (a remote display refuses to attach). */
static XImage *image_shm(int w, int h)
{
    XImage *image;
    int (*old)(Display *, XErrorEvent *);

    image = XShmCreateImage(s_dpy, s_visual, (unsigned)s_depth, ZPixmap, NULL, &s_shm,
                            (unsigned)w, (unsigned)h);
    if (image == NULL) {
        return NULL;
    }
    s_shm.shmid = shmget(IPC_PRIVATE, (size_t)image->bytes_per_line * (size_t)h, IPC_CREAT | 0600);
    if (s_shm.shmid < 0) {
        XDestroyImage(image);
        return NULL;
    }
    s_shm.shmaddr = image->data = shmat(s_shm.shmid, NULL, 0);
    if (s_shm.shmaddr == (char *)-1) {
        shmctl(s_shm.shmid, IPC_RMID, NULL);
        XDestroyImage(image);
        return NULL;
    }
    s_shm.readOnly = False;
    XSync(s_dpy, False);
    s_x_error = 0;
    old = XSetErrorHandler(trap_errors);
    XShmAttach(s_dpy, &s_shm);
    XSync(s_dpy, False);
    XSetErrorHandler(old);
    /* Gone once both sides let go of it. */
    shmctl(s_shm.shmid, IPC_RMID, NULL);
    if (s_x_error) {
        XDestroyImage(image);
        shmdt(s_shm.shmaddr);
        return NULL;
    }
    return image;
}

/* An image the window's size. */
static int image_make(int w, int h)
{
    image_free();
    if (s_use_shm && !s_shm_failed) {
        s_image = image_shm(w, h);
        if (s_image != NULL) {
            s_image_shm = 1;
        } else {
            s_shm_failed = 1;
            fprintf(stderr, "XShm refused: XPutImage instead\n");
        }
    }
    if (s_image == NULL) {
        s_image = XCreateImage(s_dpy, s_visual, (unsigned)s_depth, ZPixmap, 0, NULL, (unsigned)w,
                               (unsigned)h, 32, 0);
        if (s_image == NULL) {
            return 0;
        }
        s_image->data = calloc((size_t)s_image->bytes_per_line, (size_t)h);
        if (s_image->data == NULL) {
            XDestroyImage(s_image);
            s_image = NULL;
            return 0;
        }
    }
    if (s_image->bits_per_pixel != 32 && s_image->bits_per_pixel != 16) {
        fprintf(stderr, "unsupported X visual: %d bits per pixel\n", s_image->bits_per_pixel);
        image_free();
        return 0;
    }
    return 1;
}

/* ---- full screen ------------------------------------------------------ */

static void set_fullscreen(int on)
{
    XEvent e;

    if (s_window == 0 || on == s_fullscreen) {
        return;
    }
    s_fullscreen = on;
    memset(&e, 0, sizeof(e));
    e.xclient.type = ClientMessage;
    e.xclient.window = s_window;
    e.xclient.message_type = s_wm_state;
    e.xclient.format = 32;
    e.xclient.data.l[0] = on ? 1 : 0; /* _NET_WM_STATE_ADD, _REMOVE */
    e.xclient.data.l[1] = (long)s_wm_fullscreen;
    e.xclient.data.l[2] = 0;
    e.xclient.data.l[3] = 1; /* a normal application */
    XSendEvent(s_dpy, DefaultRootWindow(s_dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &e);
    XFlush(s_dpy);
}

/* The window manager may change it too (its own key, gamescope). */
static void read_fullscreen(void)
{
    Atom type;
    int format;
    unsigned long count, after, i;
    unsigned char *data = NULL;

    if (XGetWindowProperty(s_dpy, s_window, s_wm_state, 0, 64, False, XA_ATOM, &type, &format,
                           &count, &after, &data)
            != Success
        || data == NULL) {
        return;
    }
    s_fullscreen = 0;
    for (i = 0; i < count; i++) {
        if (((Atom *)data)[i] == s_wm_fullscreen) {
            s_fullscreen = 1;
        }
    }
    XFree(data);
}

/* ---- video ------------------------------------------------------------ */

void platform_display_size(int *width, int *height)
{
    Display *dpy = display();

    *width = 0;
    *height = 0;
    if (dpy != NULL) {
        *width = DisplayWidth(dpy, DefaultScreen(dpy));
        *height = DisplayHeight(dpy, DefaultScreen(dpy));
    }
}

int platform_video_init(const char *title, int width, int height)
{
    XSetWindowAttributes attr;
    XClassHint *hint;
    XSizeHints *size;
    int screen, sw, sh, w, h, deck, major, minor;
    Bool pixmaps;
    float scale = 2.0f;
    char blank = 0;
    Pixmap bitmap;
    XColor black;

    if (display() == NULL) {
        platform_error_box("Silver", "Cannot open the X display (is DISPLAY set?).");
        return 0;
    }
    platform_ticks(); /* the clock starts here */
    screen = DefaultScreen(s_dpy);
    s_visual = DefaultVisual(s_dpy, screen);
    s_depth = DefaultDepth(s_dpy, screen);
    if (s_visual->class != TrueColor) {
        platform_error_box("Silver", "The X display needs a TrueColor visual.");
        return 0;
    }
    s_use_shm = XShmQueryVersion(s_dpy, &major, &minor, &pixmaps) == True;
    s_width = width;
    s_height = height;
    build_palette();

    /* Twice the original size when it fits the screen, as on macOS. */
    sw = DisplayWidth(s_dpy, screen);
    sh = DisplayHeight(s_dpy, screen);
    while (scale > 1.0f && ((float)width * scale > (float)sw || (float)height * scale > (float)sh - 60)) {
        scale -= 0.5f;
    }
    w = (int)((float)width * scale);
    h = (int)((float)height * scale);
    deck = (sw == DECK_WIDTH && sh == DECK_HEIGHT) || getenv("SteamDeck") != NULL;

    memset(&attr, 0, sizeof(attr));
    attr.background_pixel = BlackPixel(s_dpy, screen);
    attr.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask
                      | PointerMotionMask | StructureNotifyMask | FocusChangeMask | ExposureMask
                      | PropertyChangeMask;
    s_window = XCreateWindow(s_dpy, RootWindow(s_dpy, screen), (sw - w) / 2, (sh - h) / 2,
                             (unsigned)w, (unsigned)h, 0, s_depth, InputOutput, s_visual,
                             CWBackPixel | CWEventMask, &attr);
    s_win_w = w;
    s_win_h = h;
    XStoreName(s_dpy, s_window, title);
    hint = XAllocClassHint();
    if (hint != NULL) {
        hint->res_name = "silver";
        hint->res_class = "Silver";
        XSetClassHint(s_dpy, s_window, hint);
        XFree(hint);
    }
    size = XAllocSizeHints();
    if (size != NULL) {
        size->flags = PMinSize;
        size->min_width = 320;
        size->min_height = 240;
        XSetWMNormalHints(s_dpy, s_window, size);
        XFree(size);
    }
    s_wm_delete = XInternAtom(s_dpy, "WM_DELETE_WINDOW", False);
    s_wm_state = XInternAtom(s_dpy, "_NET_WM_STATE", False);
    s_wm_fullscreen = XInternAtom(s_dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XSetWMProtocols(s_dpy, s_window, &s_wm_delete, 1);

    /* Full screen from the start: the state set before the window maps. */
    if (s_option_fullscreen > 0 || (deck && s_option_fullscreen == 0)) {
        XChangeProperty(s_dpy, s_window, s_wm_state, XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)&s_wm_fullscreen, 1);
        s_fullscreen = 1;
    }

    /* Repeated keys come as presses only. */
    XkbSetDetectableAutoRepeat(s_dpy, True, NULL);

    bitmap = XCreateBitmapFromData(s_dpy, s_window, &blank, 1, 1);
    memset(&black, 0, sizeof(black));
    s_blank_cursor = XCreatePixmapCursor(s_dpy, bitmap, bitmap, &black, &black, 0, 0);
    XFreePixmap(s_dpy, bitmap);

    s_gc = XCreateGC(s_dpy, s_window, 0, NULL);
    XMapRaised(s_dpy, s_window);
    XFlush(s_dpy);
    return 1;
}

void platform_video_shutdown(void)
{
    if (s_dpy == NULL || s_window == 0) {
        return;
    }
    image_free();
    XFreeGC(s_dpy, s_gc);
    XFreeCursor(s_dpy, s_blank_cursor);
    XDestroyWindow(s_dpy, s_window);
    XFlush(s_dpy);
    s_window = 0;
}

void platform_video_set_mode(int width, int height)
{
    s_width = width;
    s_height = height;
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        s_palette_rgb[i] = (u32)rgb[i * 3] << 16 | (u32)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
    }
    build_palette();
}

static void pump_events(void);

/* The output's place in the window, for a frame of the shape set:
 * keeping its shape, black around. Returns 0 when nothing can be shown. */
static int present_begin(int *win_w, int *win_h)
{
    if (s_dpy == NULL || s_window == 0) {
        return 0;
    }
    pump_events();
    *win_w = s_win_w;
    *win_h = s_win_h;
    if (*win_w <= 0 || *win_h <= 0 || *win_w > WINDOW_WIDTH_MAX || s_width <= 0 || s_height <= 0) {
        return 0;
    }
    if (s_image == NULL || s_image->width != *win_w || s_image->height != *win_h) {
        if (!image_make(*win_w, *win_h)) {
            return 0;
        }
    }
    scale_fit(*win_w, *win_h, s_width, s_height, &s_out_x, &s_out_y, &s_out_w, &s_out_h);
    return 1;
}

static void present_end(int win_w, int win_h)
{
    if (s_image_shm) {
        XShmPutImage(s_dpy, s_window, s_gc, s_image, 0, 0, 0, 0, (unsigned)win_w, (unsigned)win_h,
                     False);
    } else {
        XPutImage(s_dpy, s_window, s_gc, s_image, 0, 0, 0, 0, (unsigned)win_w, (unsigned)win_h);
    }
    /* The server is done with the image before the next frame writes it. */
    XSync(s_dpy, False);
}

/* One 0x00RRGGBB pixel in the visual's format. */
static u32 visual_pixel(u32 c)
{
    if (s_visual == NULL) {
        return c;
    }
    return channel((c >> 16) & 0xff, s_visual->red_mask) | channel((c >> 8) & 0xff, s_visual->green_mask)
           | channel(c & 0xff, s_visual->blue_mask);
}

/* The frame scaled into the window (scale.c), in the visual's format. */
static void present_scaled(const struct scale_frame *frame)
{
    static u32 line[WINDOW_WIDTH_MAX];
    int win_w, win_h, x, y, bpp, direct;

    if (frame->width <= 0 || frame->height <= 0 || !present_begin(&win_w, &win_h)
        || !scale_begin(frame, s_out_w, s_out_h)) {
        return;
    }
    bpp = s_image->bits_per_pixel / 8;
    direct = bpp == 4 && s_visual != NULL && s_visual->red_mask == 0xFF0000 && s_visual->green_mask == 0xFF00
             && s_visual->blue_mask == 0xFF;
    for (y = 0; y < win_h; y++) {
        char *row = s_image->data + (size_t)y * (size_t)s_image->bytes_per_line;

        memset(row, 0, (size_t)win_w * (size_t)bpp);
        if (y < s_out_y || y >= s_out_y + s_out_h) {
            continue;
        }
        if (direct) {
            scale_row(y - s_out_y, (u32 *)row + s_out_x);
            continue;
        }
        scale_row(y - s_out_y, line);
        for (x = 0; x < s_out_w; x++) {
            if (bpp == 4) {
                ((u32 *)row)[s_out_x + x] = visual_pixel(line[x]);
            } else {
                ((u16 *)row)[s_out_x + x] = (u16)visual_pixel(line[x]);
            }
        }
    }
    present_end(win_w, win_h);
}

/* The 8 bit frame through the palette. */
void platform_video_present(const u8 *pixels, int pitch)
{
    struct scale_frame frame = { pixels, s_palette_rgb, NULL, s_width, s_height, pitch };

    present_scaled(&frame);
}

/* A true colour frame (a movie). */
void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    struct scale_frame frame = { NULL, NULL, rgbx, s_width, s_height, pitch };

    present_scaled(&frame);
}

void platform_video_toggle_fullscreen(void)
{
    set_fullscreen(!s_fullscreen);
}

int platform_video_is_fullscreen(void)
{
    return s_fullscreen;
}

void platform_show_system_cursor(int show)
{
    if (s_dpy == NULL || s_window == 0) {
        return;
    }
    if (show) {
        XUndefineCursor(s_dpy, s_window);
    } else {
        XDefineCursor(s_dpy, s_window, s_blank_cursor);
    }
    XFlush(s_dpy);
}

/* ---- events ----------------------------------------------------------- */

static void mouse_push(enum platform_event_kind kind, int code, int wx, int wy, unsigned int state)
{
    int x = (wx - s_out_x) * s_width / s_out_w;
    int y = (wy - s_out_y) * s_height / s_out_h;

    x = SLV_CLAMP(x, 0, s_width - 1);
    y = SLV_CLAMP(y, 0, s_height - 1);
    event_push(kind, code, x, y, x_modifiers(state));
}

/* X buttons 1 left, 2 middle, 3 right to ours (1 left, 2 right, 3 middle). */
static int mouse_button(unsigned int button)
{
    switch (button) {
    case Button1: return 1;
    case Button2: return 3;
    case Button3: return 2;
    default: return 0;
    }
}

static void handle_key(XKeyEvent *e)
{
    static unsigned char down[256];
    int mods = x_modifiers(e->state);
    int key = x_key(XLookupKeysym(e, 0));
    unsigned int code = e->keycode & 0xff;

    if (e->type == KeyRelease) {
        down[code] = 0;
        event_push(PLATFORM_EVENT_KEY_UP, key, 0, 0, mods);
        return;
    }
    if (!down[code]) {
        down[code] = 1;
        event_push(PLATFORM_EVENT_KEY_DOWN, key, 0, 0, mods);
    }
    if (!(mods & (PLATFORM_MOD_CONTROL | PLATFORM_MOD_COMMAND))) {
        char text[8];
        KeySym sym;
        int i, n = XLookupString(e, text, (int)sizeof(text), &sym, NULL);

        /* Latin-1 printable characters, for save names. */
        for (i = 0; i < n; i++) {
            unsigned char c = (unsigned char)text[i];

            if ((c >= 0x20 && c < 0x7f) || c >= 0xa0) {
                event_push(PLATFORM_EVENT_TEXT, c, 0, 0, mods);
            }
        }
    }
}

static void pump_events(void)
{
    if (s_dpy == NULL || s_window == 0) {
        return;
    }
    while (XPending(s_dpy) > 0) {
        XEvent e;

        XNextEvent(s_dpy, &e);
        switch (e.type) {
        case KeyPress:
        case KeyRelease:
            handle_key(&e.xkey);
            break;
        case MotionNotify:
            mouse_push(PLATFORM_EVENT_MOUSE_MOVE, 0, e.xmotion.x, e.xmotion.y, e.xmotion.state);
            break;
        case ButtonPress:
            if (e.xbutton.button == Button4 || e.xbutton.button == Button5) {
                event_push(PLATFORM_EVENT_MOUSE_WHEEL, e.xbutton.button == Button4 ? 1 : -1, 0, 0, 0);
            } else if (mouse_button(e.xbutton.button) != 0) {
                mouse_push(PLATFORM_EVENT_MOUSE_DOWN, mouse_button(e.xbutton.button), e.xbutton.x,
                           e.xbutton.y, e.xbutton.state);
            }
            break;
        case ButtonRelease:
            if (mouse_button(e.xbutton.button) != 0) {
                mouse_push(PLATFORM_EVENT_MOUSE_UP, mouse_button(e.xbutton.button), e.xbutton.x,
                           e.xbutton.y, e.xbutton.state);
            }
            break;
        case ConfigureNotify:
            s_win_w = e.xconfigure.width;
            s_win_h = e.xconfigure.height;
            break;
        case FocusIn:
            linux_pads_focus(1);
            break;
        case FocusOut:
            if (e.xfocus.mode != NotifyGrab && e.xfocus.mode != NotifyUngrab) {
                linux_pads_focus(0);
                event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0, 0);
            }
            break;
        case PropertyNotify:
            if (e.xproperty.atom == s_wm_state) {
                read_fullscreen();
            }
            break;
        case ClientMessage:
            if ((Atom)e.xclient.data.l[0] == s_wm_delete) {
                event_push(PLATFORM_EVENT_QUIT, 0, 0, 0, 0);
            }
            break;
        default:
            break;
        }
    }
}

int platform_poll_event(struct platform_event *out)
{
    if (s_event_head == s_event_tail) {
        pump_events();
        linux_pads_update();
    }
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

/* ---- audio ------------------------------------------------------------ */

enum {
    AUDIO_FRAMES = 1024,        /* one write, as macOS's buffers */
    AUDIO_LATENCY_US = 70000    /* about three of them */
};

static snd_pcm_t *s_pcm;
static pthread_t s_audio_thread;
static int s_audio_running;     /* under s_audio_mutex */
static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static pthread_mutex_t s_audio_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ALSA's own messages (no card in a container) stay quiet. */
static void alsa_quiet(const char *file, int line, const char *function, int err, const char *fmt, ...)
{
    (void)file;
    (void)line;
    (void)function;
    (void)err;
    (void)fmt;
}

static int s_audio_rate;

/* (Re)opens the default device, without blocking writes. */
static int audio_open_device(void)
{
    int err = snd_pcm_open(&s_pcm, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);

    if (err < 0) {
        s_pcm = NULL;
        return err;
    }
    err = snd_pcm_set_params(s_pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2,
                             (unsigned)s_audio_rate, 1, AUDIO_LATENCY_US);
    if (err < 0) {
        snd_pcm_close(s_pcm);
        s_pcm = NULL;
    }
    return err;
}

static long audio_now_us(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000L;
}

/* Not in the original. The mixer runs on this thread, one buffer at a
 * time, paced by the device. The game's sound clock (a voice line's end,
 * which scripts wait for) moves only as buffers are mixed, so a device
 * that stops taking samples (PipeWire with no output linked: the Steam
 * Deck when its speaker sink failed to start) must not stop the game: a
 * buffer the device has not taken within twice its own length is
 * dropped, the mixer goes on at the real-time rate, and the device is
 * opened again every few seconds until it plays. */
static void *audio_thread(void *arg)
{
    static s16 buffer[AUDIO_FRAMES * 2];
    long buffer_us = 1000000L * AUDIO_FRAMES / s_audio_rate;
    long stalled_since = 0;
    int warned = 0;

    (void)arg;
    for (;;) {
        snd_pcm_sframes_t done = 0;
        long started = audio_now_us();

        pthread_mutex_lock(&s_audio_mutex);
        if (!s_audio_running) {
            pthread_mutex_unlock(&s_audio_mutex);
            break;
        }
        s_audio_fn(buffer, AUDIO_FRAMES, s_audio_user);
        pthread_mutex_unlock(&s_audio_mutex);
        while (done < AUDIO_FRAMES && s_pcm != NULL) {
            snd_pcm_sframes_t n = snd_pcm_writei(s_pcm, buffer + done * 2,
                                                 (snd_pcm_uframes_t)(AUDIO_FRAMES - done));

            if (n == -EAGAIN) {
                if (audio_now_us() - started > 2 * buffer_us) {
                    break;          /* the device is not taking samples */
                }
                snd_pcm_wait(s_pcm, (int)(buffer_us / 1000) + 1);
                continue;
            }
            if (n < 0) {
                if (snd_pcm_recover(s_pcm, (int)n, 1) < 0) {
                    break;
                }
                continue;
            }
            done += n;
        }
        if (done < AUDIO_FRAMES) {
            long now = audio_now_us();
            long left = started + buffer_us - now;

            if (!warned) {
                fprintf(stderr, "audio: the device is not playing; sound keeps time by the clock\n");
                warned = 1;
            }
            if (stalled_since == 0) {
                stalled_since = now;
            } else if (now - stalled_since > 3000000L) {
                /* Try the device again (an output may have appeared). */
                if (s_pcm != NULL) {
                    snd_pcm_close(s_pcm);
                    s_pcm = NULL;
                }
                audio_open_device();
                stalled_since = now;
            }
            if (left > 0) {
                struct timespec ts;

                ts.tv_sec = left / 1000000L;
                ts.tv_nsec = (left % 1000000L) * 1000L;
                nanosleep(&ts, NULL);
            }
        } else {
            if (warned && stalled_since != 0) {
                fprintf(stderr, "audio: the device plays again\n");
            }
            stalled_since = 0;
        }
    }
    return NULL;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    int err;

    if (s_audio_running) {
        return 1;
    }
    snd_lib_error_set_handler(alsa_quiet);
    s_audio_rate = rate;
    err = audio_open_device();
    if (err < 0) {
        fprintf(stderr, "no audio: %s\n", snd_strerror(err));
        return 0;
    }
    s_audio_fn = fn;
    s_audio_user = user;
    s_audio_running = 1;
    if (pthread_create(&s_audio_thread, NULL, audio_thread, NULL) != 0) {
        s_audio_running = 0;
        snd_pcm_close(s_pcm);
        s_pcm = NULL;
        return 0;
    }
    return 1;
}

void platform_audio_close(void)
{
    int running;

    pthread_mutex_lock(&s_audio_mutex);
    running = s_audio_running;
    s_audio_running = 0;
    pthread_mutex_unlock(&s_audio_mutex);
    if (running) {
        pthread_join(s_audio_thread, NULL);
    }
    if (s_pcm != NULL) {
        snd_pcm_drop(s_pcm);
        snd_pcm_close(s_pcm);
        s_pcm = NULL;
    }
}

void platform_audio_lock(void)
{
    pthread_mutex_lock(&s_audio_mutex);
}

void platform_audio_unlock(void)
{
    pthread_mutex_unlock(&s_audio_mutex);
}

/* ---- time ------------------------------------------------------------- */

u32 platform_ticks(void)
{
    static struct timespec start;
    static int started;
    struct timespec now;

    if (!started) {
        clock_gettime(CLOCK_MONOTONIC, &start);
        started = 1;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (u32)((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
}

void platform_delay(u32 ms)
{
    struct timespec ts;

    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

/* ---- files and messages ----------------------------------------------- */

int backend_data_dir_candidates(char paths[][1024], int max)
{
    char exe[1000];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    int count = 0;

    if (n > 0) {
        char *slash;

        exe[n] = 0;
        slash = strrchr(exe, '/');
        if (slash != NULL) {
            *slash = 0;
        }
        if (count < max) {
            snprintf(paths[count++], 1024, "%s/data", exe);
        }
        if (count < max) {
            snprintf(paths[count++], 1024, "%s", exe);
        }
    }
    return count;
}

/* Steam's own folders, where a Windows game that runs under Proton is. */
int backend_store_data_dirs(char paths[][1024], int max)
{
    static const char *const STEAM[] = { ".local/share/Steam", ".steam/steam", ".var/app/com.valvesoftware.Steam/data/Steam" };
    const char *home = getenv("HOME");
    int i, count = 0;

    for (i = 0; home != NULL && i < (int)SLV_ARRAY_SIZE(STEAM) && count < max; i++) {
        snprintf(paths[count++], 1024, "%.900s/%s/steamapps/common/Silver", home, STEAM[i]);
    }
    return count;
}

/* $XDG_DATA_HOME, else ~/.local/share. */
void backend_user_data_dir(char *out, size_t size)
{
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");

    if (xdg != NULL && xdg[0] == '/') {
        snprintf(out, size, "%s", xdg);
    } else if (home != NULL && home[0] != 0) {
        char local[1024];

        snprintf(local, sizeof(local), "%s/.local", home);
        mkdir(local, 0700);
        snprintf(out, size, "%s/.local/share", home);
    } else {
        snprintf(out, size, ".");
    }
    mkdir(out, 0700);
}

/* Ctrl is the game's own here. */
int platform_ctrl_is_taken(void)
{
    return 0;
}

const char *platform_data_place(void)
{
    return "into a folder named data next to the program";
}

void platform_error_box(const char *title, const char *message)
{
    fprintf(stderr, "%s: %s\n", title, message);
}

/* ---- the start -------------------------------------------------------- */

/* --fullscreen and --window are the backend's; the rest goes to main.c. */
int main(int argc, char **argv)
{
    int i, n = 1;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fullscreen") == 0) {
            s_option_fullscreen = 1;
        } else if (strcmp(argv[i], "--window") == 0) {
            s_option_fullscreen = -1;
        } else {
            argv[n++] = argv[i];
        }
    }
    argv[n] = NULL;
    return slv_main(n, argv);
}
