/*
 * android.c - Android backend, through the NDK: a NativeActivity
 * (android_native_app_glue) with no Java code, as ../sanitarium's.
 *
 *   video   the 8 bit frame expanded to 32 bit and scaled, keeping its
 *           shape, into the window's own buffer (ANativeWindow_lock)
 *   input   the gamepad's buttons, d-pad, sticks and triggers (also a
 *           handheld's built-in controls) as pad 0; the touch screen as
 *           touches; a keyboard's keys; Back is Escape
 *   sound   one stereo 16 bit AAudio stream, pulled on its own thread
 *
 * android_main runs on the glue's thread and calls main.c's main (built
 * as slv_main), so the engine's loops run there unchanged; polling for
 * events drains the looper. While the app is in the background it has no
 * window: presenting waits until it comes back, with the sound paused.
 *
 * The game data goes in the app's folder on shared storage,
 * Android/data/<package>/files/ (`make android-data`); the saves and
 * settings in the app's private files folder.
 */

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/window.h>
#include <android_native_app_glue.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/backend.h"

#define LOG_TAG "silver"

int slv_main(int argc, char **argv);

static struct android_app *s_app;

/* ---- events ----------------------------------------------------------- */

#define EVENT_QUEUE_SIZE 128
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head, s_event_tail;

static void event_push(enum platform_event_kind kind, int code, int x, int y)
{
    int next = (s_event_tail + 1) % EVENT_QUEUE_SIZE;

    if (next == s_event_head) {
        return;
    }
    s_events[s_event_tail].kind = kind;
    s_events[s_event_tail].code = code;
    s_events[s_event_tail].x = x;
    s_events[s_event_tail].y = y;
    s_events[s_event_tail].modifiers = 0;
    s_event_tail = next;
}

/* ---- video state ------------------------------------------------------ */

static int s_width, s_height, s_pitch;  /* the engine's frame */
static const u8 *s_frame;               /* its last presented pixels */
static u32 s_palette[256];              /* RGBX in memory: 0xXXBBGGRR */
/* Where the frame was put in the window, for the touches. */
static int s_out_x, s_out_y, s_out_w = 1, s_out_h = 1;

#define COL(r, g, b) (0xff000000u | (u32)(b) << 16 | (u32)(g) << 8 | (u32)(r))

/* ---- the gamepad ------------------------------------------------------ */

static u32 s_pad_keys;      /* PAD_* bits from key events */
static u32 s_pad_tapped;    /* pressed since the last poll */
static u32 s_pad_hat;       /* the d-pad, when it comes as a hat */
static float s_axes[PAD_AXIS_COUNT];
static int s_pad_seen;      /* a gamepad event came: pad 0 is there */
#define TRIGGER_DOWN 0.25f  /* a trigger pulled this far is down */

static int pad_button(int32_t code)
{
    switch (code) {
    case AKEYCODE_DPAD_UP: return PAD_UP;
    case AKEYCODE_DPAD_DOWN: return PAD_DOWN;
    case AKEYCODE_DPAD_LEFT: return PAD_LEFT;
    case AKEYCODE_DPAD_RIGHT: return PAD_RIGHT;
    case AKEYCODE_DPAD_CENTER: return PAD_A;
    case AKEYCODE_BUTTON_A: return PAD_A;
    case AKEYCODE_BUTTON_B: return PAD_B;
    case AKEYCODE_BUTTON_X: return PAD_X;
    case AKEYCODE_BUTTON_Y: return PAD_Y;
    case AKEYCODE_BUTTON_L1: return PAD_L1;
    case AKEYCODE_BUTTON_R1: return PAD_R1;
    case AKEYCODE_BUTTON_L2: return PAD_L2;
    case AKEYCODE_BUTTON_R2: return PAD_R2;
    case AKEYCODE_BUTTON_THUMBL: return PAD_L3;
    case AKEYCODE_BUTTON_THUMBR: return PAD_R3;
    case AKEYCODE_BUTTON_START: return PAD_START;
    case AKEYCODE_BUTTON_SELECT: return PAD_SELECT;
    case AKEYCODE_BUTTON_MODE: return PAD_SELECT;
    default: return -1;
    }
}

/* A keyboard's keys (enum key). */
static int key_code(int32_t code)
{
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) {
        return KEY_A + (code - AKEYCODE_A);
    }
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9) {
        return KEY_0 + (code - AKEYCODE_0);
    }
    if (code >= AKEYCODE_F1 && code <= AKEYCODE_F12) {
        return KEY_F1 + (code - AKEYCODE_F1);
    }
    switch (code) {
    case AKEYCODE_BACK: return KEY_ESCAPE;
    case AKEYCODE_ESCAPE: return KEY_ESCAPE;
    case AKEYCODE_ENTER: return KEY_RETURN;
    case AKEYCODE_NUMPAD_ENTER: return KEY_RETURN;
    case AKEYCODE_SPACE: return KEY_SPACE;
    case AKEYCODE_TAB: return KEY_TAB;
    case AKEYCODE_DEL: return KEY_BACKSPACE;
    case AKEYCODE_FORWARD_DEL: return KEY_DELETE;
    case AKEYCODE_SHIFT_LEFT: return KEY_SHIFT;
    case AKEYCODE_SHIFT_RIGHT: return KEY_SHIFT;
    case AKEYCODE_CTRL_LEFT: return KEY_CONTROL;
    case AKEYCODE_CTRL_RIGHT: return KEY_CONTROL;
    case AKEYCODE_ALT_LEFT: return KEY_ALT;
    case AKEYCODE_ALT_RIGHT: return KEY_ALT;
    case AKEYCODE_MOVE_HOME: return KEY_HOME;
    case AKEYCODE_MOVE_END: return KEY_END;
    case AKEYCODE_PAGE_UP: return KEY_PAGE_UP;
    case AKEYCODE_PAGE_DOWN: return KEY_PAGE_DOWN;
    default: return KEY_NONE;
    }
}

/* The character a key types, for save names (no IME: letters, digits,
 * space), or 0. */
static int key_text(int32_t code, int32_t meta)
{
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) {
        return ((meta & AMETA_SHIFT_ON) ? 'A' : 'a') + (code - AKEYCODE_A);
    }
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9) {
        return '0' + (code - AKEYCODE_0);
    }
    return code == AKEYCODE_SPACE ? ' ' : 0;
}

static int frame_x(float x)
{
    return (int)((x - (float)s_out_x) * (float)s_width / (float)s_out_w);
}

static int frame_y(float y)
{
    return (int)((y - (float)s_out_y) * (float)s_height / (float)s_out_h);
}

static void on_touch(AInputEvent *e)
{
    int32_t action = AMotionEvent_getAction(e);
    int kind = action & AMOTION_EVENT_ACTION_MASK;
    size_t index = (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)
                            >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
    size_t i, count = AMotionEvent_getPointerCount(e);

    switch (kind) {
    case AMOTION_EVENT_ACTION_DOWN:
    case AMOTION_EVENT_ACTION_POINTER_DOWN:
        event_push(PLATFORM_EVENT_TOUCH_DOWN, AMotionEvent_getPointerId(e, index),
                   frame_x(AMotionEvent_getX(e, index)), frame_y(AMotionEvent_getY(e, index)));
        break;
    case AMOTION_EVENT_ACTION_UP:
    case AMOTION_EVENT_ACTION_POINTER_UP:
        event_push(PLATFORM_EVENT_TOUCH_UP, AMotionEvent_getPointerId(e, index),
                   frame_x(AMotionEvent_getX(e, index)), frame_y(AMotionEvent_getY(e, index)));
        break;
    case AMOTION_EVENT_ACTION_CANCEL:
        for (i = 0; i < count; i++) {
            event_push(PLATFORM_EVENT_TOUCH_UP, AMotionEvent_getPointerId(e, i), 0, 0);
        }
        break;
    case AMOTION_EVENT_ACTION_MOVE:
        for (i = 0; i < count; i++) {
            event_push(PLATFORM_EVENT_TOUCH_MOVE, AMotionEvent_getPointerId(e, i),
                       frame_x(AMotionEvent_getX(e, i)), frame_y(AMotionEvent_getY(e, i)));
        }
        break;
    default:
        break;
    }
}

static void on_joystick(AInputEvent *e)
{
    float hx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_X, 0);
    float hy = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_Y, 0);
    float l2 = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_LTRIGGER, 0);
    float r2 = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RTRIGGER, 0);

    /* Some pads report the triggers as brake and gas. */
    l2 = SLV_MAX(l2, AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_BRAKE, 0));
    r2 = SLV_MAX(r2, AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_GAS, 0));
    s_axes[PAD_AXIS_LX] = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_X, 0);
    s_axes[PAD_AXIS_LY] = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Y, 0);
    s_axes[PAD_AXIS_RX] = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Z, 0);
    s_axes[PAD_AXIS_RY] = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RZ, 0);
    s_axes[PAD_AXIS_L2] = l2;
    s_axes[PAD_AXIS_R2] = r2;
    s_pad_hat = (hx < -0.5f ? 1u << PAD_LEFT : 0) | (hx > 0.5f ? 1u << PAD_RIGHT : 0)
                | (hy < -0.5f ? 1u << PAD_UP : 0) | (hy > 0.5f ? 1u << PAD_DOWN : 0);
    s_pad_seen = 1;
}

static int32_t on_input(struct android_app *app, AInputEvent *e)
{
    int32_t source = AInputEvent_getSource(e);

    (void)app;
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_KEY) {
        int32_t code = AKeyEvent_getKeyCode(e), action = AKeyEvent_getAction(e);
        int button = pad_button(code), key;

        if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) {
            return button >= 0 || key_code(code) != KEY_NONE;
        }
        /* The pad's buttons and every d-pad (a keyboard's arrows too). */
        if (button >= 0) {
            if (action == AKEY_EVENT_ACTION_DOWN) {
                s_pad_keys |= 1u << button;
                s_pad_tapped |= 1u << button;
            } else {
                s_pad_keys &= ~(1u << button);
            }
            /* From the built-in controls (an X-box 360 pad to the
             * system on handhelds), a pad, or a keyboard's arrows. */
            s_pad_seen = 1;
            return 1;
        }
        key = key_code(code);
        if (key == KEY_NONE) {
            return 0;
        }
        if (action == AKEY_EVENT_ACTION_UP) {
            event_push(PLATFORM_EVENT_KEY_UP, key, 0, 0);
        } else if (AKeyEvent_getRepeatCount(e) == 0) {
            int text = key_text(code, AKeyEvent_getMetaState(e));

            event_push(PLATFORM_EVENT_KEY_DOWN, key, 0, 0);
            if (text != 0) {
                event_push(PLATFORM_EVENT_TEXT, text, 0, 0);
            }
        }
        return 1;
    }
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_MOTION) {
        if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
            on_joystick(e);
            return 1;
        }
        if ((source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN) {
            on_touch(e);
            return 1;
        }
    }
    return 0;
}

static s16 to_axis(float v)
{
    v = SLV_CLAMP(v, -1.0f, 1.0f);
    return (s16)(v * 32767.0f);
}

int platform_pad_state(int index, struct pad_state *out)
{
    int a;

    memset(out, 0, sizeof(*out));
    if (index != 0 || !s_pad_seen) {
        return 0;
    }
    /* A tap shorter than a frame still reaches one poll. */
    out->buttons = s_pad_keys | s_pad_tapped | s_pad_hat;
    s_pad_tapped = 0;
    for (a = 0; a < PAD_AXIS_COUNT; a++) {
        out->axes[a] = to_axis(s_axes[a]);
    }
    if (s_axes[PAD_AXIS_L2] > TRIGGER_DOWN) {
        out->buttons |= 1u << PAD_L2;
    }
    if (s_axes[PAD_AXIS_R2] > TRIGGER_DOWN) {
        out->buttons |= 1u << PAD_R2;
    }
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

static void release_all(void)
{
    s_pad_keys = s_pad_tapped = s_pad_hat = 0;
    memset(s_axes, 0, sizeof(s_axes));
    event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0);
}

/* ---- the activity ----------------------------------------------------- */

static AAudioStream *s_stream;

static void on_command(struct android_app *app, int32_t cmd)
{
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        ANativeActivity_setWindowFlags(app->activity,
                                       AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
        if (s_stream != NULL) {
            AAudioStream_requestStart(s_stream);
        }
        break;
    case APP_CMD_TERM_WINDOW:
        if (s_stream != NULL) {
            AAudioStream_requestPause(s_stream);
        }
        release_all();
        break;
    case APP_CMD_LOST_FOCUS:
        release_all();
        break;
    default:
        break;
    }
}

/* Handles what the looper has; waits up to `ms` for the first event (-1:
 * forever). The system closing the activity ends the process. */
static void poll_looper(int ms)
{
    struct android_poll_source *source;
    int events;

    while (ALooper_pollOnce(ms, NULL, &events, (void **)&source) >= 0) {
        if (source != NULL) {
            source->process(s_app, source);
        }
        if (s_app->destroyRequested) {
            exit(0);
        }
        ms = 0;
    }
}

/* Blocks while the app has no window (in the background). */
static void wait_window(void)
{
    while (s_app->window == NULL) {
        poll_looper(-1);
    }
}

/* The engine leaves with exit() or by returning. Exiting while the
 * activity is still up makes the system start it again, so finish it
 * first and wait until the system has taken it down. */
static void finish_activity(void)
{
    int waited;

    if (s_app == NULL || s_app->destroyRequested) {
        return;
    }
    if (s_stream != NULL) {
        AAudioStream_requestStop(s_stream);
    }
    ANativeActivity_finish(s_app->activity);
    for (waited = 0; !s_app->destroyRequested && waited < 100; waited++) {
        struct android_poll_source *source;
        int events;

        while (ALooper_pollOnce(50, NULL, &events, (void **)&source) >= 0) {
            if (source != NULL) {
                source->process(s_app, source);
            }
        }
    }
}

int platform_poll_event(struct platform_event *out)
{
    if (s_event_head == s_event_tail) {
        poll_looper(0);
    }
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

/* ---- video ------------------------------------------------------------ */

void platform_display_size(int *width, int *height)
{
    wait_window();
    *width = ANativeWindow_getWidth(s_app->window);
    *height = ANativeWindow_getHeight(s_app->window);
}

int platform_video_init(const char *title, int width, int height)
{
    int i;

    (void)title;
    s_width = width;
    s_height = height;
    for (i = 0; i < 256; i++) {
        s_palette[i] = COL(i, i, i);
    }
    wait_window();
    return 1;
}

void platform_video_shutdown(void)
{
    s_frame = NULL;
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
        s_palette[i] = COL(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
    }
}

/* Locks the window's buffer and places the output in it, keeping the
 * frame's shape, black around. Returns 0 when nothing can be shown. */
static int present_begin(ANativeWindow_Buffer *buf)
{
    int win_w, win_h, out_w, out_h;

    poll_looper(0);
    wait_window();
    win_w = ANativeWindow_getWidth(s_app->window);
    win_h = ANativeWindow_getHeight(s_app->window);
    if (win_w <= 0 || win_h <= 0 || win_w > 8192 || s_width <= 0 || s_height <= 0) {
        return 0;
    }
    ANativeWindow_setBuffersGeometry(s_app->window, win_w, win_h, WINDOW_FORMAT_RGBX_8888);
    if (ANativeWindow_lock(s_app->window, buf, NULL) != 0) {
        return 0;
    }
    out_h = buf->height;
    out_w = out_h * s_width / s_height;
    if (out_w > buf->width) {
        out_w = buf->width;
        out_h = out_w * s_height / s_width;
    }
    s_out_x = (buf->width - out_w) / 2;
    s_out_y = (buf->height - out_h) / 2;
    s_out_w = SLV_MAX(out_w, 1);
    s_out_h = SLV_MAX(out_h, 1);
    return 1;
}

/* The frame scaled into the window, keeping its shape, black around. */
void platform_video_present(const u8 *pixels, int pitch)
{
    ANativeWindow_Buffer buf;
    static int columns[8192];
    int x, y;

    s_frame = pixels;
    s_pitch = pitch;
    if (!present_begin(&buf)) {
        return;
    }
    for (x = 0; x < s_out_w; x++) {
        columns[x] = x * s_width / s_out_w;
    }
    for (y = 0; y < buf.height; y++) {
        u32 *row = (u32 *)buf.bits + (size_t)y * (size_t)buf.stride;
        const u8 *src;

        if (y < s_out_y || y >= s_out_y + s_out_h) {
            memset(row, 0, (size_t)buf.width * 4);
            continue;
        }
        src = pixels + (size_t)((y - s_out_y) * s_height / s_out_h) * (size_t)pitch;
        memset(row, 0, (size_t)s_out_x * 4);
        for (x = 0; x < s_out_w; x++) {
            row[s_out_x + x] = s_palette[src[columns[x]]];
        }
        memset(row + s_out_x + s_out_w, 0, (size_t)(buf.width - s_out_x - s_out_w) * 4);
    }
    ANativeWindow_unlockAndPost(s_app->window);
}

/* A true colour frame (red, green, blue, unused bytes) of the frame's
 * size, scaled the same way to the nearest pixel. */
void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    ANativeWindow_Buffer buf;
    static int columns[8192];
    int x, y;

    if (!present_begin(&buf)) {
        return;
    }
    for (x = 0; x < s_out_w; x++) {
        columns[x] = x * s_width / s_out_w;
    }
    for (y = 0; y < buf.height; y++) {
        u32 *row = (u32 *)buf.bits + (size_t)y * (size_t)buf.stride;
        const u8 *src;

        if (y < s_out_y || y >= s_out_y + s_out_h) {
            memset(row, 0, (size_t)buf.width * 4);
            continue;
        }
        src = rgbx + (size_t)((y - s_out_y) * s_height / s_out_h) * (size_t)pitch;
        memset(row, 0, (size_t)s_out_x * 4);
        for (x = 0; x < s_out_w; x++) {
            const u8 *c = src + (size_t)columns[x] * 4;

            row[s_out_x + x] = COL(c[0], c[1], c[2]);
        }
        memset(row + s_out_x + s_out_w, 0, (size_t)(buf.width - s_out_x - s_out_w) * 4);
    }
    ANativeWindow_unlockAndPost(s_app->window);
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

/* ---- audio ------------------------------------------------------------ */

static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static pthread_mutex_t s_audio_mutex = PTHREAD_MUTEX_INITIALIZER;

static aaudio_data_callback_result_t audio_cb(AAudioStream *stream, void *user, void *data,
                                              int32_t frames)
{
    (void)stream;
    (void)user;
    pthread_mutex_lock(&s_audio_mutex);
    s_audio_fn((s16 *)data, frames, s_audio_user);
    pthread_mutex_unlock(&s_audio_mutex);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    AAudioStreamBuilder *b;

    if (s_stream != NULL) {
        return 1;
    }
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) {
        return 0;
    }
    s_audio_fn = fn;
    s_audio_user = user;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setSampleRate(b, rate);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
    if (AAudioStreamBuilder_openStream(b, &s_stream) != AAUDIO_OK) {
        AAudioStreamBuilder_delete(b);
        s_stream = NULL;
        return 0;
    }
    AAudioStreamBuilder_delete(b);
    if (AAudioStream_getSampleRate(s_stream) != rate) {
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "audio at %d Hz, not %d",
                            AAudioStream_getSampleRate(s_stream), rate);
    }
    AAudioStream_requestStart(s_stream);
    return 1;
}

void platform_audio_close(void)
{
    if (s_stream != NULL) {
        AAudioStream_requestStop(s_stream);
        AAudioStream_close(s_stream);
        s_stream = NULL;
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
    struct timespec now;

    if (start.tv_sec == 0 && start.tv_nsec == 0) {
        clock_gettime(CLOCK_MONOTONIC, &start);
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (u32)((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
}

void platform_delay(u32 ms)
{
    /* The looper keeps running while the engine waits. */
    u32 end = platform_ticks() + ms;

    for (;;) {
        u32 now = platform_ticks();

        if ((s32)(end - now) <= 0) {
            break;
        }
        poll_looper((int)(end - now));
    }
}

/* ---- files and messages ----------------------------------------------- */

static const char *external_dir(void)
{
    const char *dir = s_app->activity->externalDataPath;

    return dir != NULL ? dir : s_app->activity->internalDataPath;
}

/* The app's folder on removable storage (an SD card): the same path as
 * on shared storage, under /storage/<volume>/ in place of
 * /storage/emulated/<user>/. The app may read it without a permission.
 * Returns how many were written. */
static int removable_dirs(char paths[][1024], int max)
{
    const char *own = external_dir(), *tail = strstr(own, "/Android/data/");
    DIR *d;
    struct dirent *e;
    int count = 0;

    if (tail == NULL || (d = opendir("/storage")) == NULL) {
        return 0;
    }
    while (count < max && (e = readdir(d)) != NULL) {
        struct stat st;

        if (e->d_name[0] == '.' || strcmp(e->d_name, "emulated") == 0 || strcmp(e->d_name, "self") == 0) {
            continue;
        }
        snprintf(paths[count], 1024, "/storage/%s%s", e->d_name, tail);
        if (stat(paths[count], &st) == 0 && S_ISDIR(st.st_mode)) {
            count++;
        }
    }
    closedir(d);
    return count;
}

/* An SD card first: a handheld's own storage may be short. */
int backend_data_dir_candidates(char paths[][1024], int max)
{
    int count = removable_dirs(paths, max > 2 ? max - 2 : 0);

    if (count < max) {
        snprintf(paths[count++], 1024, "%s", external_dir());
    }
    if (count < max) {
        snprintf(paths[count++], 1024, "%s/data", external_dir());
    }
    return count;
}

/* No store installs the game on Android: the player copies it. */
int backend_store_data_dirs(char paths[][1024], int max)
{
    (void)paths;
    (void)max;
    return 0;
}

void backend_user_data_dir(char *out, size_t size)
{
    const char *dir = s_app->activity->internalDataPath;

    snprintf(out, size, "%s", dir != NULL ? dir : ".");
    mkdir(out, 0700);
}

const char *platform_data_place(void)
{
    return "to Android/data/io.github.xesf.silver/files/silver on the device";
}

void platform_error_box(const char *title, const char *message)
{
    char path[1024];
    FILE *f;

    __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "%s: %s", title, message);
    snprintf(path, sizeof(path), "%s/error.txt", external_dir());
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "%s: %s\n", title, message);
        fclose(f);
    }
}

/* ---- the start -------------------------------------------------------- */

/* stdout and stderr go to logcat. */
static void *log_thread(void *arg)
{
    int *fds = arg;
    char line[512];
    FILE *in = fdopen(fds[0], "r");

    while (in != NULL && fgets(line, sizeof(line), in) != NULL) {
        __android_log_write(ANDROID_LOG_INFO, LOG_TAG, line);
    }
    return NULL;
}

int platform_ctrl_is_taken(void)
{
    return 0;
}

void android_main(struct android_app *app)
{
    static int fds[2];
    static char *argv[] = { "silver", NULL };
    pthread_t t;

    s_app = app;
    app->onAppCmd = on_command;
    app->onInputEvent = on_input;
    if (pipe(fds) == 0) {
        setvbuf(stdout, NULL, _IOLBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        pthread_create(&t, NULL, log_thread, fds);
    }
    mkdir(external_dir(), 0777);
    atexit(finish_activity);
    slv_main(1, argv);
    /* The engine keeps its state in globals: a new start needs a new
     * process. */
    exit(0);
}
