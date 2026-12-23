/*
 * vita.c - PlayStation Vita and PS TV backend, with VitaSDK's system
 * libraries only. After ../aitd's.
 *
 *   video   the 8 bit frame through the palette into a 960 x 544 buffer,
 *           scaled by area with NEON (vita_core.c) on a thread of its
 *           own, and shown at the next blank. The GPU would need shaders,
 *           which only Sony's compiler makes.
 *   input   the buttons and sticks (vita_pad_map), the front touch
 *           panel; on a PS TV up to four DualShocks
 *   sound   one stereo port at the mixer's rate (the background music
 *           port takes 44100 Hz), else the main port at its 48000 Hz;
 *           mixed on a thread of its own
 *   files   ux0:data/silver, and the same folder on the other cards;
 *           saves and settings in ux0:data/silver/saves
 *
 * The program's main() is here and calls main.c's (built as slv_main).
 */

#include <psp2/apputil.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/backend.h"
#include "platforms/dither.h"
#include "platforms/scale.h"
#include "platforms/vita_core.h"

int slv_main(int argc, char **argv);

#define DATA_DIR "ux0:data/silver"
#define SAVE_DIR DATA_DIR "/saves"
/* Options for a test, one a line, as on the command line; the program's
 * messages then go to a file beside it. */
#define OPTIONS_FILE DATA_DIR "/options.txt"
#define LOG_FILE DATA_DIR "/log.txt"

/* An application gets 256 MB, with the program in it. A scene takes up
 * to 90 MB (docs/platforms.md). */
int _newlib_heap_size_user = 192 * 1024 * 1024;
/* The system's default is 256 KB. */
unsigned int sceUserMainThreadStackSize = 1024 * 1024;

/* vita_core.h's buttons are the system's. */
#define SAME_BUTTON(ours, theirs) SLV_STATIC_ASSERT((int)VITA_##ours == (int)SCE_CTRL_##theirs, vita_##ours)
SAME_BUTTON(SELECT, SELECT);
SAME_BUTTON(START, START);
SAME_BUTTON(UP, UP);
SAME_BUTTON(DOWN, DOWN);
SAME_BUTTON(LEFT, LEFT);
SAME_BUTTON(RIGHT, RIGHT);
SAME_BUTTON(L, LTRIGGER);
SAME_BUTTON(R, RTRIGGER);
SAME_BUTTON(L1, L1);
SAME_BUTTON(R1, R1);
SAME_BUTTON(L3, L3);
SAME_BUTTON(R3, R3);
SAME_BUTTON(CROSS, CROSS);
SAME_BUTTON(CIRCLE, CIRCLE);
SAME_BUTTON(SQUARE, SQUARE);
SAME_BUTTON(TRIANGLE, TRIANGLE);
SLV_STATIC_ASSERT((int)VITA_TOUCHES == SCE_TOUCH_MAX_REPORT, vita_touches);

enum {
    ARM_CLOCK = 444,            /* MHz; 333 without asking */
    PRIORITY_MAIN = 0x10000100, /* the default; lower is more urgent, down to 32 less */
    PRIORITY_VIDEO = PRIORITY_MAIN - 8,
    PRIORITY_AUDIO = PRIORITY_MAIN - 24,
    STACK_THREAD = 64 * 1024
};

/* ---- events ------------------------------------------------------------- */

#define EVENT_QUEUE_SIZE 128
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head, s_event_tail;

static void event_push(const struct platform_event *e)
{
    int next = (s_event_tail + 1) % EVENT_QUEUE_SIZE;

    if (next != s_event_head) {
        s_events[s_event_tail] = *e;
        s_event_tail = next;
    }
}

/* ---- video -------------------------------------------------------------- */

#define FB_BYTES (VITA_SCREEN_W * VITA_SCREEN_H * 4)
#define FB_BLOCK ((FB_BYTES + 0x3FFFF) & ~0x3FFFF)      /* whole 256 KB, as video memory asks */
#define FRAME_BYTES (854 * 480)                         /* the widest view */
#define COL(r, g, b) (0xFF000000u | (u32)(b) << 16 | (u32)(g) << 8 | (u32)(r))

struct frame {
    u8 *pixels;
    u32 palette[256];           /* as the display has it: ABGR */
    int width, height;
};

static u32 *s_fb[2];
static SceUID s_fb_block[2] = { -1, -1 };
static int s_back;
static struct vita_view s_view = { 0, 0, VITA_SCREEN_W, VITA_SCREEN_H, 1, 1 };
static u32 s_palette[256];

/* The frames on their way: the one being scaled, the one that waits (a
 * newer one takes its place) and the one sent last, or -1. Under
 * s_video_lock, but for the pixels of the frame sent last, which nobody
 * changes. */
static struct frame s_frames[2];
static int s_using = -1, s_waiting = -1, s_sent = -1;
static SceKernelLwMutexWork s_video_lock;
static SceUID s_video_sema = -1, s_video_thread = -1;
static volatile int s_video_running;

static int framebuffers(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        void *base = NULL;

        if (s_fb[i] != NULL) {
            continue;
        }
        s_fb_block[i] = sceKernelAllocMemBlock("silver screen", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                               FB_BLOCK, NULL);
        if (s_fb_block[i] < 0 || sceKernelGetMemBlockBase(s_fb_block[i], &base) < 0) {
            return 0;
        }
        s_fb[i] = base;
        memset(base, 0, FB_BYTES);
    }
    return 1;
}

/* Shows the back buffer from the next blank on, and waits for it: only
 * then is the other buffer free to draw in. */
static void flip(void)
{
    SceDisplayFrameBuf fb;

    memset(&fb, 0, sizeof(fb));
    fb.size = sizeof(fb);
    fb.base = s_fb[s_back];
    fb.pitch = VITA_SCREEN_W;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width = VITA_SCREEN_W;
    fb.height = VITA_SCREEN_H;
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
    s_back ^= 1;
}

/* Where a frame goes on the screen. A buffer that held another shape is
 * cleared first. */
static void place(int width, int height, struct vita_view *v)
{
    static int shown[2][2];

    v->frame_w = width;
    v->frame_h = height;
    scale_fit(VITA_SCREEN_W, VITA_SCREEN_H, width, height, &v->x, &v->y, &v->w, &v->h);
    if (shown[s_back][0] != v->w || shown[s_back][1] != v->h) {
        memset(s_fb[s_back], 0, FB_BYTES);
        shown[s_back][0] = v->w;
        shown[s_back][1] = v->h;
    }
}

static int video_thread(SceSize args, void *argp)
{
    static struct vita_scaler scaler;

    (void)args;
    (void)argp;
    while (sceKernelWaitSema(s_video_sema, 1, NULL) >= 0 && s_video_running) {
        const struct frame *f = NULL;
        struct vita_view v;

        sceKernelLockLwMutex(&s_video_lock, 1, NULL);
        if (s_waiting >= 0) {
            s_using = s_waiting;
            s_waiting = -1;
            f = &s_frames[s_using];
        }
        sceKernelUnlockLwMutex(&s_video_lock, 1);
        if (f == NULL) {
            continue;
        }
        place(f->width, f->height, &v);
        if (vita_scaler_set(&scaler, f->width, f->height, v.w, v.h)) {
            vita_scaler_run(&scaler, f->pixels, f->width, f->palette,
                            s_fb[s_back] + v.y * VITA_SCREEN_W + v.x, VITA_SCREEN_W);
        }
        flip();
        sceKernelLockLwMutex(&s_video_lock, 1, NULL);
        s_using = -1;
        sceKernelUnlockLwMutex(&s_video_lock, 1);
    }
    return 0;
}

static void video_stop(void)
{
    if (s_video_thread >= 0) {
        s_video_running = 0;
        sceKernelSignalSema(s_video_sema, 1);
        sceKernelWaitThreadEnd(s_video_thread, NULL, NULL);
        sceKernelDeleteThread(s_video_thread);
        s_video_thread = -1;
    }
}

void platform_display_size(int *width, int *height)
{
    *width = VITA_SCREEN_W;
    *height = VITA_SCREEN_H;
}

int platform_video_init(const char *title, int width, int height)
{
    int i;

    (void)title;
    if (!framebuffers()) {
        return 0;
    }
    for (i = 0; i < 2; i++) {
        s_frames[i].pixels = malloc(FRAME_BYTES);
        if (s_frames[i].pixels == NULL) {
            return 0;
        }
    }
    for (i = 0; i < 256; i++) {
        s_palette[i] = COL(i, i, i);
    }
    platform_video_set_mode(width, height);
    sceKernelCreateLwMutex(&s_video_lock, "silver video", 0, 0, NULL);
    s_video_sema = sceKernelCreateSema("silver video", 0, 0, 1, NULL);
    s_video_running = 1;
    s_video_thread = sceKernelCreateThread("silver video", video_thread, PRIORITY_VIDEO, STACK_THREAD,
                                           0, SCE_KERNEL_CPU_MASK_USER_1, NULL);
    if (s_video_sema < 0 || s_video_thread < 0) {
        return 0;
    }
    sceKernelStartThread(s_video_thread, 0, NULL);
    return 1;
}

void platform_video_shutdown(void)
{
    video_stop();
}

void platform_video_set_mode(int width, int height)
{
    s_view.frame_w = width;
    s_view.frame_h = height;
    scale_fit(VITA_SCREEN_W, VITA_SCREEN_H, width, height, &s_view.x, &s_view.y, &s_view.w, &s_view.h);
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        s_palette[i] = COL(rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]);
    }
}

/* Whether the frame sent last is this one: the world has 18 frames a
 * second, and the loop 60. */
static int same_frame(const u8 *pixels, int pitch)
{
    const struct frame *f = s_sent >= 0 ? &s_frames[s_sent] : NULL;
    int y;

    if (f == NULL || f->width != s_view.frame_w || f->height != s_view.frame_h
        || memcmp(f->palette, s_palette, sizeof(s_palette)) != 0) {
        return 0;
    }
    for (y = 0; y < f->height; y++) {
        if (memcmp(f->pixels + (size_t)y * (size_t)f->width, pixels + (size_t)y * (size_t)pitch,
                   (size_t)f->width) != 0) {
            return 0;
        }
    }
    return 1;
}

/* The screen stays on while the game runs, as on the other handhelds:
 * lines and movies play with no button pressed. */
static void keep_awake(void)
{
    static u32 at;
    u32 now = platform_ticks();

    if (at == 0 || now - at > 5000) {
        at = now | 1;
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
    }
}

void platform_video_present(const u8 *pixels, int pitch)
{
    struct frame *f;
    int to, y;

    keep_awake();
    if (s_video_thread < 0 || s_view.frame_w * s_view.frame_h > FRAME_BYTES || same_frame(pixels, pitch)) {
        return;
    }
    sceKernelLockLwMutex(&s_video_lock, 1, NULL);
    to = s_using >= 0 ? s_using ^ 1 : s_waiting >= 0 ? s_waiting : s_sent ^ 1;
    to &= 1;
    s_waiting = -1;
    sceKernelUnlockLwMutex(&s_video_lock, 1);
    f = &s_frames[to];
    f->width = s_view.frame_w;
    f->height = s_view.frame_h;
    memcpy(f->palette, s_palette, sizeof(s_palette));
    for (y = 0; y < f->height; y++) {
        memcpy(f->pixels + (size_t)y * (size_t)f->width, pixels + (size_t)y * (size_t)pitch, (size_t)f->width);
    }
    sceKernelLockLwMutex(&s_video_lock, 1, NULL);
    s_waiting = s_sent = to;
    sceKernelUnlockLwMutex(&s_video_lock, 1);
    sceKernelSignalSema(s_video_sema, 1);
}

/* The frames go through a palette here: a movie's get their own, with a
 * dither (dither.h), and the game's palette comes back after. */
void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    static u8 *indexed;
    static u8 movie[256 * 3];
    u32 kept[256];

    if (indexed == NULL) {
        indexed = malloc(FRAME_BYTES);
        dither_palette(movie);
    }
    if (indexed == NULL || s_view.frame_w * s_view.frame_h > FRAME_BYTES) {
        return;
    }
    memcpy(kept, s_palette, sizeof(kept));
    platform_video_set_palette(movie);
    dither_frame(rgbx, pitch, s_view.frame_w, s_view.frame_h, indexed);
    platform_video_present(indexed, s_view.frame_w);
    memcpy(s_palette, kept, sizeof(s_palette));
}

void platform_video_toggle_fullscreen(void)
{
}

int platform_video_is_fullscreen(void)
{
    return 1;
}

void platform_show_system_cursor(int show)
{
    (void)show;
}

/* ---- input --------------------------------------------------------------- */

static int s_tv;                /* a PS TV: DualShocks on ports 1 to 4 */
static int s_circle_confirms;
static struct vita_touch s_touch;

static void input_start(void)
{
    SceAppUtilInitParam init;
    SceAppUtilBootParam boot;
    int enter = SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS;

    s_tv = sceKernelGetModel() == SCE_KERNEL_MODEL_VITATV || sceCtrlIsMultiControllerSupported() > 0;
    memset(&init, 0, sizeof(init));
    memset(&boot, 0, sizeof(boot));
    sceAppUtilInit(&init, &boot);
    if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &enter) >= 0) {
        s_circle_confirms = enter == SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE;
    }
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
}

int platform_pad_state(int index, struct pad_state *out)
{
    SceCtrlData data;
    struct vita_pad pad;
    int got;

    memset(out, 0, sizeof(*out));
    memset(&data, 0, sizeof(data));
    if (index < 0 || index >= (s_tv ? PAD_MAX : 1)) {
        return 0;
    }
    got = s_tv ? sceCtrlPeekBufferPositive2(index + 1, &data, 1) : sceCtrlPeekBufferPositive(0, &data, 1);
    if (got < 1) {
        return 0;
    }
    memset(&pad, 0, sizeof(pad));
    pad.buttons = data.buttons;
    pad.lx = data.lx;
    pad.ly = data.ly;
    pad.rx = data.rx;
    pad.ry = data.ry;
    pad.l2 = data.lt;
    pad.r2 = data.rt;
    pad.dualshock = s_tv;
    pad.circle_confirms = s_circle_confirms;
    vita_pad_map(&pad, out);
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}

static void poll_touch(void)
{
    SceTouchData data;
    struct vita_touch now;
    struct platform_event events[2 * VITA_TOUCHES];
    int i, n;

    memset(&data, 0, sizeof(data));
    memset(&now, 0, sizeof(now));
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &data, 1) < 1) {
        return;
    }
    now.count = SLV_MIN((int)data.reportNum, (int)VITA_TOUCHES);
    for (i = 0; i < now.count; i++) {
        now.fingers[i].id = data.report[i].id;
        now.fingers[i].x = data.report[i].x;
        now.fingers[i].y = data.report[i].y;
    }
    n = vita_touch_events(&s_touch, &now, &s_view, events);
    for (i = 0; i < n; i++) {
        event_push(&events[i]);
    }
}

int platform_poll_event(struct platform_event *out)
{
    static int polled;

    /* One look at the panel for each time the engine empties the queue. */
    if (s_event_head == s_event_tail && !polled) {
        poll_touch();
        polled = 1;
    }
    if (s_event_head == s_event_tail) {
        polled = 0;
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

/* ---- time ---------------------------------------------------------------- */

static void clock_speed(void)
{
    scePowerSetArmClockFrequency(ARM_CLOCK);
    scePowerSetBusClockFrequency(ARM_CLOCK / 2);
}

/* After a sleep, or another application: what was held is let go, and
 * the processor's speed is asked for again. The sound's thread stood
 * still with the rest, and goes on where it was. */
static void woke_up(void)
{
    struct platform_event e;

    memset(&e, 0, sizeof(e));
    e.kind = PLATFORM_EVENT_FOCUS_LOST;
    event_push(&e);
    memset(&s_touch, 0, sizeof(s_touch));
    clock_speed();
}

u32 platform_ticks(void)
{
    static struct vita_clock clock;
    int woke = 0;
    u32 ms = vita_clock_ms(&clock, sceKernelGetProcessTimeWide(), &woke);

    if (woke) {
        woke_up();
    }
    return ms;
}

void platform_delay(u32 ms)
{
    sceKernelDelayThread(ms * 1000);
}

/* ---- sound ----------------------------------------------------------------- */

enum {
    AUDIO_FRAMES = 1024,        /* a multiple of 64; 23 ms */
    AUDIO_MAIN_RATE = 48000,    /* the only one the main port takes */
    AUDIO_RETRY_US = 3000000
};

static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static int s_audio_rate, s_port = -1, s_port_rate;
static struct vita_rate s_convert;
static SceKernelLwMutexWork s_audio_lock;
static SceUID s_audio_thread = -1;
static volatile int s_audio_running;

static int open_port(void)
{
    s_port_rate = s_audio_rate;
    s_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, AUDIO_FRAMES, s_port_rate,
                                 SCE_AUDIO_OUT_MODE_STEREO);
    if (s_port < 0) {
        s_port_rate = AUDIO_MAIN_RATE;
        s_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, AUDIO_FRAMES, s_port_rate,
                                     SCE_AUDIO_OUT_MODE_STEREO);
    }
    vita_rate_set(&s_convert, s_audio_rate, s_port_rate);
    return s_port >= 0;
}

/* The game's sound clock (a line's end, which scripts wait for) moves
 * only as buffers are mixed. So a port that fails must not stop this
 * thread: it goes on by the clock, and tries the port again now and then
 * (as linux.c does). */
static int audio_thread(SceSize args, void *argp)
{
    static s16 mixed[2 * AUDIO_FRAMES], out[2][2 * AUDIO_FRAMES];
    SceUInt64 tried = 0;
    int which = 0;

    (void)args;
    (void)argp;
    while (s_audio_running) {
        s16 *buffer = out[which];

        sceKernelLockLwMutex(&s_audio_lock, 1, NULL);
        if (s_port_rate == s_audio_rate) {
            s_audio_fn(buffer, AUDIO_FRAMES, s_audio_user);
        } else {
            s_audio_fn(mixed, vita_rate_needs(&s_convert, AUDIO_FRAMES), s_audio_user);
            vita_rate_run(&s_convert, mixed, buffer, AUDIO_FRAMES);
        }
        sceKernelUnlockLwMutex(&s_audio_lock, 1);
        /* Waits until the buffer before this one has been played. */
        if (s_port < 0 || sceAudioOutOutput(s_port, buffer) < 0) {
            SceUInt64 now = sceKernelGetProcessTimeWide();

            sceKernelDelayThread(AUDIO_FRAMES * 1000 / (s_port_rate / 1000));
            if (now - tried > AUDIO_RETRY_US) {
                tried = now;
                if (s_port >= 0) {
                    sceAudioOutReleasePort(s_port);
                }
                open_port();
            }
        }
        which ^= 1;
    }
    return 0;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    if (s_audio_running) {
        return 1;
    }
    s_audio_rate = rate;
    s_audio_fn = fn;
    s_audio_user = user;
    if (!open_port()) {
        fprintf(stderr, "no sound: %08x\n", (unsigned)s_port);
    }
    sceKernelCreateLwMutex(&s_audio_lock, "silver sound", 0, 0, NULL);
    s_audio_running = 1;
    s_audio_thread = sceKernelCreateThread("silver sound", audio_thread, PRIORITY_AUDIO, STACK_THREAD,
                                           0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
    if (s_audio_thread < 0) {
        s_audio_running = 0;
        sceKernelDeleteLwMutex(&s_audio_lock);
        return 0;
    }
    sceKernelStartThread(s_audio_thread, 0, NULL);
    return 1;
}

void platform_audio_close(void)
{
    if (!s_audio_running) {
        return;
    }
    s_audio_running = 0;
    sceKernelWaitThreadEnd(s_audio_thread, NULL, NULL);
    sceKernelDeleteThread(s_audio_thread);
    sceKernelDeleteLwMutex(&s_audio_lock);
    if (s_port >= 0) {
        sceAudioOutReleasePort(s_port);
        s_port = -1;
    }
}

void platform_audio_lock(void)
{
    sceKernelLockLwMutex(&s_audio_lock, 1, NULL);
}

void platform_audio_unlock(void)
{
    sceKernelUnlockLwMutex(&s_audio_lock, 1);
}

/* ---- files ----------------------------------------------------------------- */

/* newlib reads through a buffer of 1 KB, a system call each. The linker
 * sends the engine's fopen here (--wrap), for a larger one: a graphic of
 * 1 MB is then 32 reads of the card, not 1024. */
FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode);

FILE *__wrap_fopen(const char *path, const char *mode)
{
    enum { FILE_BUFFER = 32 * 1024 };
    FILE *f = __real_fopen(path, mode);

    if (f != NULL) {
        setvbuf(f, NULL, _IOFBF, FILE_BUFFER);
    }
    return f;
}

/* The memory card (or an SD card in its place), a USB stick or the like,
 * the Vita's own storage. */
int backend_data_dir_candidates(char paths[][1024], int max)
{
    static const char *const devices[] = { "ux0", "uma0", "imc0", "ur0", "xmc0" };
    int i;

    for (i = 0; i < (int)SLV_ARRAY_SIZE(devices) && i < max; i++) {
        snprintf(paths[i], 1024, "%s:data/silver", devices[i]);
    }
    return i;
}

void backend_user_data_dir(char *out, size_t size)
{
    snprintf(out, size, "%s", DATA_DIR);    /* main names SAVE_DIR itself */
}

/* No store installs the game here: the player copies it. */
int backend_store_data_dirs(char paths[][1024], int max)
{
    (void)paths;
    (void)max;
    return 0;
}

const char *platform_data_place(void)
{
    return "to " DATA_DIR " on the memory card";
}

int platform_ctrl_is_taken(void)
{
    return 0;
}

/* ---- messages -------------------------------------------------------------- */

static void draw_text(int x, int y, int scale, u32 colour, const char *text, int n)
{
    int i, row, col, dx, dy;

    for (i = 0; i < n; i++, x += (VITA_FONT_W + 1) * scale) {
        int c = (unsigned char)text[i];

        if (c < VITA_FONT_FIRST || c > VITA_FONT_LAST) {
            c = '?';
        }
        for (row = 0; row < VITA_FONT_H * scale; row += scale) {
            for (col = 0; col < VITA_FONT_W; col++) {
                if (!((g_vita_font[c - VITA_FONT_FIRST][row / scale] >> (VITA_FONT_W - 1 - col)) & 1)) {
                    continue;
                }
                for (dy = 0; dy < scale; dy++) {
                    for (dx = 0; dx < scale; dx++) {
                        int px = x + col * scale + dx, py = y + row + dy;

                        if (px >= 0 && px < VITA_SCREEN_W && py >= 0 && py < VITA_SCREEN_H) {
                            s_fb[s_back][py * VITA_SCREEN_W + px] = colour;
                        }
                    }
                }
            }
        }
    }
}

static int draw_lines(int y, u32 colour, const char *text)
{
    enum { LEFT = 60, SCALE = 3, LINE = 32 };
    const char *next;

    for (; text != NULL && y < VITA_SCREEN_H - 90; text = next, y += LINE) {
        int n = vita_text_line(text, (VITA_SCREEN_W - 2 * LEFT) / ((VITA_FONT_W + 1) * SCALE), &next);

        draw_text(LEFT, y, SCALE, colour, text, n);
    }
    return y;
}

/* The game's own fonts are in its data, so the message has its own. */
void platform_error_box(const char *title, const char *message)
{
    SceCtrlData pad;
    unsigned held = ~0u;

    video_stop();
    if (!framebuffers()) {
        return;
    }
    memset(s_fb[s_back], 0, FB_BYTES);
    draw_text(60, 50, 5, COL(236, 170, 80), title, (int)strlen(title));
    draw_lines(120, COL(230, 220, 200), message);
    draw_text(60, VITA_SCREEN_H - 60, 3, COL(150, 140, 120), "Press X or O to quit", 20);
    flip();
    for (;;) {
        memset(&pad, 0, sizeof(pad));
        sceCtrlPeekBufferPositive(0, &pad, 1);  /* the first pad, on a PS TV too */
        if (pad.buttons & ~held & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_START)) {
            break;
        }
        held = pad.buttons;
        sceDisplayWaitVblankStart();
    }
}

/* ---- the start --------------------------------------------------------------- */

struct _reent *__getreent(void);

/* OPTIONS_FILE's lines after argv[0]; how many arguments there are. */
static int read_options(char **argv, int max)
{
    static char lines[32][256];
    FILE *f = fopen(OPTIONS_FILE, "r");
    int n = 1;

    if (f == NULL) {
        return n;
    }
    while (n < max && n < (int)SLV_ARRAY_SIZE(lines) && fgets(lines[n], sizeof(lines[n]), f) != NULL) {
        lines[n][strcspn(lines[n], "\r\n")] = 0;
        if (lines[n][0] == '-') {
            argv[n] = lines[n];
            n++;
        }
    }
    fclose(f);
    setenv("SLV_DEBUG", "1", 1);        /* what the engine loads and does */
    if ((f = fopen(LOG_FILE, "w")) != NULL) {
        /* newlib has the streams twice: the thread's, which printf uses,
         * set by the first use, and the ones the names stand for. (Its
         * freopen of stdout loses the output.) */
        struct _reent *own = __getreent();

        fflush(stdout);
        setvbuf(f, NULL, _IOLBF, 1024);
        stdout = own->_stdout = f;
        stderr = own->_stderr = f;
    }
    return n;
}

int main(void)
{
    static char name[] = "silver";
    static char *argv[40] = { name };
    int argc;

    clock_speed();
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir(DATA_DIR, 0777);
    setenv("SILVER_SAVE_DIR", SAVE_DIR, 1);
    input_start();
    argc = read_options(argv, (int)SLV_ARRAY_SIZE(argv) - 1);
    argv[argc] = NULL;
    argc = slv_main(argc, argv);
    sceKernelExitProcess(argc);
    return argc;
}
