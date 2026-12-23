/*
 * web.c - browser backend, with Emscripten (after ../dke's).
 *
 *   loops  the engine keeps its own loop: the build uses ASYNCIFY, and
 *          platform_delay (and platform_poll_event, on a slow computer)
 *          give control back to the browser
 *   video  the frame goes to a canvas, which the page scales
 *   input  the page reports keys, the mouse, touches and the gamepad
 *          through web_event and web_pad
 *   sound  the page's audio node asks for blocks (web_audio_read). There
 *          is one thread, so the lock only guards a block asked in between
 *   files  the game is too big for the memory. The page keeps it in the
 *          browser's storage and gives each file as an empty one with its
 *          size; fopen is wrapped and fetches a file before it opens it. A
 *          file written (a save) is stored when it is closed
 *
 * The page is platforms/web/index.html; its side of this is Module.slv*.
 */

#include <emscripten.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/backend.h"

#define YIELD_MS 50.0           /* the longest the page waits for its turn */

int slv_main(int argc, char **argv);

static int s_width, s_height;
static u8 *s_canvas;            /* 4 bytes a pixel */
static u8 s_palette[256][4];
static double s_last_yield;

/* ---- files --------------------------------------------------------------- */

FILE *__real_fopen(const char *path, const char *mode);
int __real_fclose(FILE *f);

EM_JS(int, web_file_absent, (const char *path), {
    return Module.slvFiles.absent(UTF8ToString(path));
});
EM_ASYNC_JS(void, web_file_fetch, (const char *path), {
    await Module.slvFiles.fetch(UTF8ToString(path));
});
EM_JS(void, web_file_written, (const char *path), {
    Module.slvFiles.written(UTF8ToString(path));
});

static struct {
    FILE *f;
    char path[256];
} s_writers[4];

FILE *__wrap_fopen(const char *path, const char *mode)
{
    FILE *f;
    size_t i;

    if (mode[0] != 'w' && web_file_absent(path)) {
        web_file_fetch(path);
    }
    f = __real_fopen(path, mode);
    if (f != NULL && mode[0] != 'r') {
        for (i = 0; i < SLV_ARRAY_SIZE(s_writers); i++) {
            if (s_writers[i].f == NULL) {
                s_writers[i].f = f;
                snprintf(s_writers[i].path, sizeof(s_writers[i].path), "%s", path);
                break;
            }
        }
    }
    return f;
}

int __wrap_fclose(FILE *f)
{
    int result = __real_fclose(f);
    size_t i;

    for (i = 0; i < SLV_ARRAY_SIZE(s_writers); i++) {
        if (s_writers[i].f == f) {
            s_writers[i].f = NULL;
            web_file_written(s_writers[i].path);
        }
    }
    return result;
}

int backend_data_dir_candidates(char paths[][1024], int max)
{
    if (max < 1) {
        return 0;
    }
    snprintf(paths[0], 1024, "/data");
    return 1;
}

int backend_store_data_dirs(char paths[][1024], int max)
{
    (void)paths;
    (void)max;
    return 0;
}

const char *platform_data_place(void)
{
    return "into the page, with Import game folder";
}

void backend_user_data_dir(char *out, size_t size)
{
    snprintf(out, size, "/save");
}

int platform_ctrl_is_taken(void)
{
    return EM_ASM_INT({ return /Mac/.test(navigator.platform) ? 1 : 0; });
}

/* ---- time ------------------------------------------------------------------ */

static void yield(double ms)
{
    emscripten_sleep((unsigned)ms);
    s_last_yield = emscripten_get_now();
}

u32 platform_ticks(void)
{
    return (u32)emscripten_get_now();
}

void platform_delay(u32 ms)
{
    yield(ms);
}

/* ---- video ----------------------------------------------------------------- */

int platform_video_init(const char *title, int width, int height)
{
    (void)title;
    platform_video_set_mode(width, height);
    return s_canvas != NULL;
}

void platform_video_shutdown(void)
{
    free(s_canvas);
    s_canvas = NULL;
}

void platform_video_set_mode(int width, int height)
{
    s_width = width;
    s_height = height;
    free(s_canvas);
    s_canvas = malloc((size_t)width * (size_t)height * 4);
    EM_ASM({ Module.slvVideo($0, $1); }, width, height);
}

static void show(void)
{
    EM_ASM({ Module.slvFrame(HEAPU8.subarray($0, $0 + $1)); }, s_canvas, s_width * s_height * 4);
}

void platform_video_present(const u8 *pixels, int pitch)
{
    u8 *out = s_canvas;
    int x, y;

    if (out == NULL) {
        return;
    }
    for (y = 0; y < s_height; y++, pixels += pitch) {
        for (x = 0; x < s_width; x++, out += 4) {
            memcpy(out, s_palette[pixels[x]], 4);
        }
    }
    show();
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    u8 *out = s_canvas;
    int x, y;

    if (out == NULL) {
        return;
    }
    for (y = 0; y < s_height; y++, rgbx += pitch) {
        for (x = 0; x < s_width; x++, out += 4) {
            memcpy(out, rgbx + x * 4, 3);
            out[3] = 255;
        }
    }
    show();
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        memcpy(s_palette[i], rgb + i * 3, 3);
        s_palette[i][3] = 255;
    }
}

/* A phone's or a tablet's screen, held sideways. */
void platform_display_size(int *width, int *height)
{
    *width = EM_ASM_INT({ return matchMedia("(pointer: coarse)").matches ? Math.max(screen.width, screen.height) : 0; });
    *height = EM_ASM_INT({ return matchMedia("(pointer: coarse)").matches ? Math.min(screen.width, screen.height) : 0; });
}

void platform_video_toggle_fullscreen(void)
{
    EM_ASM({ Module.slvFullscreen(); });
}

int platform_video_is_fullscreen(void)
{
    return EM_ASM_INT({ return document.fullscreenElement ? 1 : 0; });
}

void platform_show_system_cursor(int show_it)
{
    EM_ASM({ Module.canvas.style.cursor = $0 ? "default" : "none"; }, show_it);
}

/* ---- input ------------------------------------------------------------------ */

#define EVENTS_MAX 128

static struct platform_event s_events[EVENTS_MAX];
static int s_event_head, s_event_tail;
static struct pad_state s_pad;

/* `kind` is enum platform_event_kind's; the page has a list of its own,
 * in the same order. */
EMSCRIPTEN_KEEPALIVE void web_event(int kind, int code, int x, int y, int modifiers)
{
    int next = (s_event_tail + 1) % EVENTS_MAX;
    struct platform_event *e = &s_events[s_event_tail];

    if (next == s_event_head) {
        return;
    }
    e->kind = (enum platform_event_kind)kind;
    e->code = code;
    e->x = x;
    e->y = y;
    e->modifiers = modifiers;
    s_event_tail = next;
}

int platform_poll_event(struct platform_event *out)
{
    if (emscripten_get_now() - s_last_yield >= YIELD_MS) {
        yield(0);
    }
    if (s_event_head == s_event_tail) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENTS_MAX;
    return 1;
}

/* `buttons` as in struct pad_state, the axes -1 .. 1. */
EMSCRIPTEN_KEEPALIVE void web_pad(int connected, int buttons, float lx, float ly, float rx, float ry)
{
    memset(&s_pad, 0, sizeof(s_pad));
    s_pad.connected = connected;
    s_pad.buttons = (u32)buttons;
    s_pad.axes[PAD_AXIS_LX] = (s16)(SLV_CLAMP(lx, -1.0f, 1.0f) * 32767.0f);
    s_pad.axes[PAD_AXIS_LY] = (s16)(SLV_CLAMP(ly, -1.0f, 1.0f) * 32767.0f);
    s_pad.axes[PAD_AXIS_RX] = (s16)(SLV_CLAMP(rx, -1.0f, 1.0f) * 32767.0f);
    s_pad.axes[PAD_AXIS_RY] = (s16)(SLV_CLAMP(ry, -1.0f, 1.0f) * 32767.0f);
    s_pad.axes[PAD_AXIS_L2] = s_pad.buttons & (1u << PAD_L2) ? 32767 : 0;
    s_pad.axes[PAD_AXIS_R2] = s_pad.buttons & (1u << PAD_R2) ? 32767 : 0;
}

int platform_pad_state(int index, struct pad_state *out)
{
    if (index != 0 || !s_pad.connected) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    *out = s_pad;
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    (void)index;
    EM_ASM({ Module.slvRumble($0, $1, $2); }, low, high, ms);
}

/* ---- sound ------------------------------------------------------------------- */

static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static int s_audio_locked;

EMSCRIPTEN_KEEPALIVE void web_audio_read(s16 *out, int frames)
{
    if (s_audio_fn == NULL || s_audio_locked) {
        memset(out, 0, (size_t)frames * 4);
        return;
    }
    s_audio_fn(out, frames, s_audio_user);
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    s_audio_user = user;
    s_audio_fn = fn;
    if (!EM_ASM_INT({ return Module.slvAudio($0); }, rate)) {
        s_audio_fn = NULL;
    }
    return s_audio_fn != NULL;
}

void platform_audio_close(void)
{
    s_audio_fn = NULL;
}

void platform_audio_lock(void)
{
    s_audio_locked = 1;
}

void platform_audio_unlock(void)
{
    s_audio_locked = 0;
}

/* ---- messages and the start ---------------------------------------------------- */

void platform_error_box(const char *title, const char *message)
{
    EM_ASM({ alert(UTF8ToString($0) + "\n\n" + UTF8ToString($1)); }, title, message);
}

int main(int argc, char **argv)
{
    int result = slv_main(argc, argv);

    EM_ASM({ Module.slvQuit(); });
    return result;
}
