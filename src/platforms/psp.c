/*
 * psp.c - PlayStation Portable backend, with the PSPSDK's libraries only
 * (after ../dke's).
 *
 *   video   the 8 bit frame is the GE's texture, with the palette as its
 *           colour table, scaled to the 480 x 272 screen in columns of 64
 *           pixels (a texture is 512 wide at most)
 *   input   the buttons and the stick
 *   sound   one stereo channel at 44.1 kHz, each frame twice, mixed on a
 *           thread of its own
 *   files   next to EBOOT.PBP; saves and settings in SAVES there
 *
 * The engine needs the 64 MB of a PSP-2000 or later. The program's main()
 * is here and calls main.c's (built as slv_main). options.txt next to
 * EBOOT.PBP holds options, one a line, as on a command line.
 */

/* psptypes.h has types of the same names. */
#define u8 psp_u8
#define u16 psp_u16
#define u32 psp_u32
#define u64 psp_u64
#define s8 psp_s8
#define s16 psp_s16
#define s32 psp_s32
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psppower.h>
#include <psprtc.h>
#undef u8
#undef u16
#undef u32
#undef u64
#undef s8
#undef s16
#undef s32
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/backend.h"
#include "platforms/dither.h"

int slv_main(int argc, char **argv);

PSP_MODULE_INFO("Silver", 0, 0, 2);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
PSP_HEAP_SIZE_KB(-1024);                /* all but 1 MB, for the threads */

#define SCREEN_W 480
#define SCREEN_H 272
#define STRIDE 512
#define FB_BYTES (STRIDE * SCREEN_H * 4)
#define COLUMN 64
#define FRAME_W 854                     /* the widest view */
#define FRAME_H 480
#define FRAME_STRIDE 864                /* a whole number of 16 */

static unsigned int __attribute__((aligned(16))) s_list[4096];
static u32 __attribute__((aligned(16))) s_clut[256];    /* ABGR */
static u8 *s_frame;                     /* the texture */
static int s_width, s_height, s_back, s_opened;
static volatile int s_exit;

/* ---- the system --------------------------------------------------------- */

static int exit_callback(int a, int b, void *c)
{
    (void)a;
    (void)b;
    (void)c;
    s_exit = 1;
    return 0;
}

static int callback_thread(SceSize n, void *p)
{
    (void)n;
    (void)p;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("silver exit", exit_callback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

u32 platform_ticks(void)
{
    static u64 start;
    u64 now = (u64)sceKernelGetSystemTimeWide();

    if (start == 0) {
        start = now;
    }
    return (u32)((now - start) / 1000);
}

void platform_delay(u32 ms)
{
    sceKernelDelayThread(ms * 1000);
}

/* ---- video --------------------------------------------------------------- */

int platform_video_init(const char *title, int width, int height)
{
    (void)title;
    s_width = width;
    s_height = height;
    s_frame = memalign(64, FRAME_STRIDE * FRAME_H);
    if (s_frame == NULL) {
        return 0;
    }
    memset(s_frame, 0, FRAME_STRIDE * FRAME_H);
    sceGuInit();
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
    sceGuDispBuffer(SCREEN_W, SCREEN_H, (void *)FB_BYTES, STRIDE);
    sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClearColor(0);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    s_opened = 1;
    return 1;
}

void platform_video_shutdown(void)
{
    if (s_opened) {
        sceGuTerm();
        s_opened = 0;
    }
    free(s_frame);
    s_frame = NULL;
}

void platform_video_set_mode(int width, int height)
{
    s_width = SLV_MIN(width, FRAME_W);
    s_height = SLV_MIN(height, FRAME_H);
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        s_clut[i] = 0xFF000000u | (u32)rgb[i * 3 + 2] << 16 | (u32)rgb[i * 3 + 1] << 8 | rgb[i * 3];
    }
}

void platform_display_size(int *width, int *height)
{
    *width = SCREEN_W;
    *height = SCREEN_H;
}

struct vertex {
    unsigned short u, v;
    short x, y, z;
};

static void show(void)
{
    static u32 last;
    int out_w = SLV_MIN(SCREEN_H * s_width / s_height, SCREEN_W), out_h = out_w * s_height / s_width;
    int out_x = (SCREEN_W - out_w) / 2, out_y = (SCREEN_H - out_h) / 2, x;
    u32 now;

    sceKernelDcacheWritebackAll();      /* the GE reads memory, not the cache */
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBufferList(GU_PSM_8888, (void *)(s_back ? FB_BYTES : 0), STRIDE);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(256 / 8, s_clut);
    sceGuTexMode(GU_PSM_T8, 0, 0, GU_FALSE);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
    for (x = 0; x < s_width; x += COLUMN) {
        struct vertex *v = sceGuGetMemory(2 * sizeof(*v));
        int w = SLV_MIN(COLUMN, s_width - x);

        v[0].u = 0;
        v[0].v = 0;
        v[0].x = (short)(out_x + x * out_w / s_width);
        v[0].y = (short)out_y;
        v[0].z = 0;
        v[1].u = (unsigned short)w;
        v[1].v = (unsigned short)s_height;
        v[1].x = (short)(out_x + (x + w) * out_w / s_width);
        v[1].y = (short)(out_y + out_h);
        v[1].z = 0;
        sceGuTexImage(0, 128, 512, FRAME_STRIDE, s_frame + x);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, NULL, v);
    }
    sceGuFinish();
    sceGuSync(0, 0);
    /* Faster than the screen: wait for it; slower: show it at once. */
    now = platform_ticks();
    if (now - last < 16) {
        sceDisplayWaitVblankStart();
    }
    last = now;
    sceGuSwapBuffers();
    s_back ^= 1;
    scePowerTick(0);                    /* the screen stays on */
}

void platform_video_present(const u8 *pixels, int pitch)
{
    int y;

    if (s_frame == NULL) {
        return;
    }
    for (y = 0; y < s_height; y++) {
        memcpy(s_frame + (size_t)y * FRAME_STRIDE, pixels + (size_t)y * (size_t)pitch, (size_t)s_width);
    }
    show();
}

/* A movie's frame through a palette of its own (dither.h). */
void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    static u8 movie[256 * 3];
    u32 kept[256];
    int y;

    if (s_frame == NULL) {
        return;
    }
    if (movie[3 * 251] == 0) {
        dither_palette(movie);
    }
    memcpy(kept, s_clut, sizeof(kept));
    platform_video_set_palette(movie);
    /* Four rows at a time: the dither's pattern is four high. */
    for (y = 0; y < s_height; y += 4) {
        static u8 rows[4 * FRAME_W];
        int n = SLV_MIN(4, s_height - y), i;

        dither_frame(rgbx + (size_t)y * (size_t)pitch, pitch, s_width, n, rows);
        for (i = 0; i < n; i++) {
            memcpy(s_frame + (size_t)(y + i) * FRAME_STRIDE, rows + i * s_width, (size_t)s_width);
        }
    }
    show();
    memcpy(s_clut, kept, sizeof(s_clut));
}

void platform_video_toggle_fullscreen(void)
{
}

int platform_video_is_fullscreen(void)
{
    return 1;
}

void platform_show_system_cursor(int show_it)
{
    (void)show_it;
}

/* ---- input ---------------------------------------------------------------- */

int platform_poll_event(struct platform_event *out)
{
    memset(out, 0, sizeof(*out));
    if (s_exit == 1) {                  /* Home, Exit: once */
        s_exit = 2;
        out->kind = PLATFORM_EVENT_QUIT;
        return 1;
    }
    return 0;
}

static s16 axis(int v)
{
    int a = (v - 128) * 256;

    return (s16)(a + (a > 0 ? 255 : 0));
}

/* No second stick, no L2 or R2: L and R are L1 and R1 (the stance and the
 * shield, input.c), and in the stance the d-pad makes the moves. */
int platform_pad_state(int index, struct pad_state *out)
{
    static const struct {
        unsigned psp;
        enum pad_button pad;
    } MAP[] = {
        { PSP_CTRL_CROSS, PAD_A }, { PSP_CTRL_CIRCLE, PAD_B }, { PSP_CTRL_SQUARE, PAD_X },
        { PSP_CTRL_TRIANGLE, PAD_Y }, { PSP_CTRL_LTRIGGER, PAD_L1 }, { PSP_CTRL_RTRIGGER, PAD_R1 },
        { PSP_CTRL_START, PAD_START }, { PSP_CTRL_SELECT, PAD_SELECT }, { PSP_CTRL_UP, PAD_UP },
        { PSP_CTRL_DOWN, PAD_DOWN }, { PSP_CTRL_LEFT, PAD_LEFT }, { PSP_CTRL_RIGHT, PAD_RIGHT }
    };
    SceCtrlData data;
    size_t i;

    memset(out, 0, sizeof(*out));
    memset(&data, 0, sizeof(data));
    if (index != 0 || sceCtrlPeekBufferPositive(&data, 1) < 1) {
        return 0;
    }
    for (i = 0; i < SLV_ARRAY_SIZE(MAP); i++) {
        if (data.Buttons & MAP[i].psp) {
            out->buttons |= 1u << MAP[i].pad;
        }
    }
    out->axes[PAD_AXIS_LX] = axis(data.Lx);
    out->axes[PAD_AXIS_LY] = axis(data.Ly);
    out->connected = 1;
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}

/* ---- sound ----------------------------------------------------------------- */

#define AUDIO_RATE 44100
#define AUDIO_FRAMES 1024

static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static int s_audio_rate, s_channel = -1;
static SceUID s_audio_thread = -1, s_audio_lock = -1;
static volatile int s_audio_running;

static int audio_thread(SceSize n, void *arg)
{
    static s16 __attribute__((aligned(64))) buffers[2][AUDIO_FRAMES * 2];
    static s16 mixed[AUDIO_FRAMES * 2];
    int which = 0;
    u32 at = 0, step = ((u32)s_audio_rate << 14) / AUDIO_RATE;

    (void)n;
    (void)arg;
    while (s_audio_running) {
        s16 *out = buffers[which];
        int i, frames = (int)((at + step * AUDIO_FRAMES) >> 14);

        platform_audio_lock();
        s_audio_fn(mixed, frames, s_audio_user);
        platform_audio_unlock();
        for (i = 0; i < AUDIO_FRAMES; i++) {
            u32 from = SLV_MIN((at + step * (u32)i) >> 14, (u32)frames - 1);

            out[i * 2] = mixed[from * 2];
            out[i * 2 + 1] = mixed[from * 2 + 1];
        }
        at = (at + step * AUDIO_FRAMES) & 0x3FFF;
        sceAudioOutputBlocking(s_channel, PSP_AUDIO_VOLUME_MAX, out);
        which ^= 1;
    }
    return 0;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    if (s_channel >= 0) {
        return 1;
    }
    if (rate <= 0 || rate > AUDIO_RATE) {
        return 0;
    }
    s_audio_rate = rate;
    s_audio_fn = fn;
    s_audio_user = user;
    s_audio_lock = sceKernelCreateSema("silver sound", 0, 1, 1, NULL);
    s_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, AUDIO_FRAMES, PSP_AUDIO_FORMAT_STEREO);
    if (s_channel < 0 || s_audio_lock < 0) {
        s_channel = -1;
        return 0;
    }
    s_audio_running = 1;
    s_audio_thread = sceKernelCreateThread("silver audio", audio_thread, 0x12, 0x8000, 0, NULL);
    if (s_audio_thread < 0) {
        s_audio_running = 0;
        sceAudioChRelease(s_channel);
        s_channel = -1;
        return 0;
    }
    sceKernelStartThread(s_audio_thread, 0, NULL);
    return 1;
}

void platform_audio_close(void)
{
    if (s_channel < 0) {
        return;
    }
    s_audio_running = 0;
    sceKernelWaitThreadEnd(s_audio_thread, NULL);
    sceKernelDeleteThread(s_audio_thread);
    sceAudioChRelease(s_channel);
    s_channel = -1;
}

void platform_audio_lock(void)
{
    if (s_audio_lock >= 0) {
        sceKernelWaitSema(s_audio_lock, 1, NULL);
    }
}

void platform_audio_unlock(void)
{
    if (s_audio_lock >= 0) {
        sceKernelSignalSema(s_audio_lock, 1);
    }
}

/* ---- files and messages ----------------------------------------------------- */

static char s_folder[512] = ".";        /* EBOOT.PBP's */

int backend_data_dir_candidates(char paths[][1024], int max)
{
    int count = 0;

    if (count < max) {
        snprintf(paths[count++], 1024, "%s/data", s_folder);
    }
    if (count < max) {
        snprintf(paths[count++], 1024, "%s", s_folder);
    }
    return count;
}

int backend_store_data_dirs(char paths[][1024], int max)
{
    (void)paths;
    (void)max;
    return 0;
}

const char *platform_data_place(void)
{
    return "next to EBOOT.PBP, in PSP/GAME/SILVER";
}

void backend_user_data_dir(char *out, size_t size)
{
    snprintf(out, size, "%s", s_folder);
}

int platform_ctrl_is_taken(void)
{
    return 0;
}

void platform_error_box(const char *title, const char *message)
{
    SceCtrlData data;
    unsigned held = ~0u;

    platform_video_shutdown();
    pspDebugScreenInit();
    pspDebugScreenPrintf("\n  %s\n\n  %s\n\n  Press X to quit.", title, message);
    while (!s_exit) {
        memset(&data, 0, sizeof(data));
        sceCtrlPeekBufferPositive(&data, 1);
        if (data.Buttons & ~held & PSP_CTRL_CROSS) {
            break;
        }
        held = data.Buttons;
        sceDisplayWaitVblankStart();
    }
}

/* ---- the start ---------------------------------------------------------------- */

static int read_options(char **argv, int max)
{
    static char lines[16][128];
    char path[600];
    FILE *f;
    int n = 1;

    snprintf(path, sizeof(path), "%s/options.txt", s_folder);
    if ((f = fopen(path, "r")) == NULL) {
        return n;
    }
    while (n < max && n < 16 && fgets(lines[n], sizeof(lines[n]), f) != NULL) {
        lines[n][strcspn(lines[n], "\r\n")] = 0;
        if (strcmp(lines[n], "--log") == 0) {   /* the console has nowhere else to print */
            snprintf(path, sizeof(path), "%s/log.txt", s_folder);
            setenv("SLV_DEBUG", "1", 1);
            if (freopen(path, "w", stderr) != NULL) {
                setvbuf(stderr, NULL, _IOLBF, 1024);
            }
        } else if (lines[n][0] == '-') {
            argv[n] = lines[n];
            n++;
        }
    }
    fclose(f);
    return n;
}

int main(int argc, char **argv)
{
    static char name[] = "silver";
    static char *args[17] = { name };
    SceUID t;
    int n, result;

    if (argc > 0 && strrchr(argv[0], '/') != NULL) {
        snprintf(s_folder, sizeof(s_folder), "%s", argv[0]);
        *strrchr(s_folder, '/') = 0;
    }
    scePowerSetClockFrequency(333, 333, 166);
    t = sceKernelCreateThread("silver callbacks", callback_thread, 0x11, 0xFA0, 0, NULL);
    if (t >= 0) {
        sceKernelStartThread(t, 0, NULL);
    }
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    n = read_options(args, 16);
    args[n] = NULL;
    result = slv_main(n, args);
    sceKernelExitGame();
    return result;
}
