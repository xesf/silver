/*
 * platform.h - the host abstraction layer.
 *
 * silver.exe talks to Win32, DirectDraw, DirectInput, Smacker
 * (smackw32.dll) and the Miles Sound System (mss32.dll) directly. Every one
 * of those touch points goes through here, so the engine stays portable.
 * Each host has a backend in src/platforms/ (macos.m, ...). A backend uses
 * only the libraries that come with its system: no SDL, no third party code.
 *
 * Input arrives in two forms:
 *   - events, for keys, mouse buttons and touches, which must not be lost
 *     between two frames;
 *   - the state of each gamepad, polled once a frame, because sticks and
 *     triggers are continuous.
 * input.c turns both into game actions (input.h). The engine never sees a
 * key code or a pad button directly.
 */

#ifndef SLV_PLATFORM_H
#define SLV_PLATFORM_H

#include "silver.h"

/* ---- keys ------------------------------------------------------------- */

/* Host independent key codes. A backend maps its own codes to these. */
enum key {
    KEY_NONE = 0,
    KEY_A = 'a', /* KEY_A .. KEY_Z are 'a' .. 'z' */
    KEY_Z = 'z',
    KEY_0 = '0', /* KEY_0 .. KEY_9 are '0' .. '9' */
    KEY_9 = '9',
    KEY_SPACE = ' ',
    KEY_ESCAPE = 0x100,
    KEY_RETURN,
    KEY_TAB,
    KEY_BACKSPACE,
    KEY_DELETE,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_SHIFT,
    KEY_CONTROL,
    KEY_ALT,     /* Option on macOS */
    KEY_COMMAND, /* Command on macOS, the Windows key elsewhere */
    KEY_F1,      /* KEY_F1 .. KEY_F12 are consecutive */
    KEY_F12 = KEY_F1 + 11,
    KEY_COUNT
};

/* ---- gamepad ---------------------------------------------------------- */

/* Named by position, as on an Xbox pad: PAD_A is the bottom face button
 * (Cross on a PlayStation pad, B on a Nintendo pad). */
enum pad_button {
    PAD_A,
    PAD_B,
    PAD_X,
    PAD_Y,
    PAD_L1,
    PAD_R1,
    PAD_L2, /* also reported as an axis */
    PAD_R2,
    PAD_L3,
    PAD_R3,
    PAD_START,
    PAD_SELECT, /* Back, View, Share, Minus */
    PAD_UP,
    PAD_DOWN,
    PAD_LEFT,
    PAD_RIGHT,
    PAD_BUTTON_COUNT
};

enum pad_axis {
    PAD_AXIS_LX,
    PAD_AXIS_LY, /* positive is down */
    PAD_AXIS_RX,
    PAD_AXIS_RY,
    PAD_AXIS_L2, /* 0 .. 32767 */
    PAD_AXIS_R2,
    PAD_AXIS_COUNT
};

struct pad_state {
    int connected;
    u32 buttons;                /* bit (1 << enum pad_button) */
    s16 axes[PAD_AXIS_COUNT];   /* -32768 .. 32767 */
};

#define PAD_MAX 4

/* ---- events ----------------------------------------------------------- */

enum platform_event_kind {
    PLATFORM_EVENT_NONE = 0,
    PLATFORM_EVENT_QUIT,
    PLATFORM_EVENT_KEY_DOWN,     /* code: enum key */
    PLATFORM_EVENT_KEY_UP,
    PLATFORM_EVENT_TEXT,         /* code: a Unicode character typed (save names) */
    PLATFORM_EVENT_MOUSE_MOVE,   /* x, y */
    PLATFORM_EVENT_MOUSE_DOWN,   /* code: 1 left, 2 right, 3 middle; x, y */
    PLATFORM_EVENT_MOUSE_UP,
    PLATFORM_EVENT_MOUSE_WHEEL,  /* code: +1 a notch up, -1 down */
    PLATFORM_EVENT_TOUCH_DOWN,   /* code: finger id; x, y */
    PLATFORM_EVENT_TOUCH_MOVE,
    PLATFORM_EVENT_TOUCH_UP,
    PLATFORM_EVENT_FOCUS_LOST    /* release every key and button */
};

struct platform_event {
    enum platform_event_kind kind;
    int code;
    int x, y;   /* frame pixels: the size given to platform_video_set_mode */
    int modifiers; /* PLATFORM_MOD_* held when the event came */
};

enum {
    PLATFORM_MOD_SHIFT = 1 << 0,
    PLATFORM_MOD_CONTROL = 1 << 1,
    PLATFORM_MOD_ALT = 1 << 2,
    PLATFORM_MOD_COMMAND = 1 << 3
};

/* Returns 1 and fills `out` while events are queued, 0 when the queue is
 * empty. Also runs the host's own event loop. Replaces the PeekMessageA
 * pump and the window procedure (_WindowProc@16, exported). */
int platform_poll_event(struct platform_event *out);

/* The state of gamepad `index` (0 .. PAD_MAX - 1) as of the last
 * platform_poll_event. Returns 0, with `out` cleared, when none is there. */
int platform_pad_state(int index, struct pad_state *out);

/* Rumble, strength 0..1 per motor, for `ms` milliseconds. Hosts without
 * it ignore the call. */
void platform_pad_rumble(int index, float low, float high, int ms);

/* ---- video ------------------------------------------------------------ */

/* Opens the window. `width` x `height` is the frame size; the window keeps
 * the frame's shape at any size and fills the rest with black.
 * Replaces the DirectDraw set up of silver.exe. */
int platform_video_init(const char *title, int width, int height);
void platform_video_shutdown(void);

/* Changes the frame size, for the 4:3 / 16:10 / 16:9 toggle. The window
 * keeps its size. */
void platform_video_set_mode(int width, int height);

/* Shows an 8 bit indexed frame of the size last set. `pitch` is the
 * distance between rows in bytes. Replaces the DirectDraw flip. */
void platform_video_present(const u8 *pixels, int pitch);

/* Ours: shows a true colour frame of the size last set, 4 bytes a
 * pixel (red, green, blue, unused), for the movies that decode to more
 * than 256 colours. The next platform_video_present goes back to the
 * indexed frame. */
void platform_video_present_rgb(const u8 *rgbx, int pitch);

/* 256 colours, 3 bytes each, 0..255. Replaces the DirectDraw
 * palette. */
void platform_video_set_palette(const u8 *rgb);

/* The display's size in pixels when the output should follow its shape
 * (a handheld's or phone's screen), else 0 x 0: a desktop's window takes
 * the output's shape instead. */
void platform_display_size(int *width, int *height);

void platform_video_toggle_fullscreen(void);
int platform_video_is_fullscreen(void);

/* Shows or hides the host's own mouse pointer over the window. The game
 * draws its own cursor. */
void platform_show_system_cursor(int show);

/* ---- audio ------------------------------------------------------------ */

/* Fills `frames` frames of 16 bit stereo, interleaved, from the host's
 * audio thread. */
typedef void (*platform_audio_fn)(s16 *out, int frames, void *user);

/* Starts the output at `rate` Hz. Returns 0 when there is none; the game
 * then runs silent. Replaces the Miles Sound System's
 * DirectSound output. */
int platform_audio_open(int rate, platform_audio_fn fn, void *user);
void platform_audio_close(void);

/* Keeps the audio thread out while the engine changes what it mixes. */
void platform_audio_lock(void);
void platform_audio_unlock(void);

/* ---- time ------------------------------------------------------------- */

/* Milliseconds since platform_video_init. Replaces timeGetTime. */
u32 platform_ticks(void);
void platform_delay(u32 ms);

/* ---- files ------------------------------------------------------------ */

/* The folder that holds the game data (levels/, chars/, sprites/, sound/,
 * intro/): SILVER_DATA_DIR if set; else data/ in the app bundle, next to
 * the program or in the current folder, or a silver/ folder in one of
 * those; else a folder inside data/ (data/Classic, data/Steam/silver),
 * by name; else the Steam install. No trailing separator. */
const char *platform_data_dir(void);

/* Uses `dir` as the data folder (--data=<folder>). */
void platform_set_data_dir(const char *dir);

/* Whether the game is there. Looks again when it was not the last time. */
int platform_data_there(void);

/* Where the player puts the game's files on this host, for the message
 * when they are missing: "in a folder named data next to the program". */
const char *platform_data_place(void);

/* `name`, a path relative to the data folder such as
 * "levels/haven/PATH/PATH.PAK", matched one folder at a time without regard
 * to case, written as a full path to `out`. Returns 1 when found. The
 * original asked Windows, which ignores case; the CD release names
 * "levels/haven/PATH/PATH.PAK" where the Steam release has
 * "levels/haven/path/path.pak". */
int platform_find_data_file(const char *name, char *out, size_t out_size);

/* The game's languages (ours). Index 0 is the data folder's own (its
 * language file: "English" for the Steam release, "Dutch" for the Dutch
 * CD); then, by folder name, the Steam release's languages/<folder>/
 * silver beside the data folder, each named by its own language file.
 * A CD has its one language only. With a language set,
 * platform_find_data_file looks in its folder first: it holds the texts
 * (.eng), the speech, the intro and, for some, fonts, the menu's
 * parchment and level sounds; the rest comes from the data folder. */
#define PLATFORM_LANGUAGES_MAX 16
#define PLATFORM_LANGUAGE_NAME_MAX 32
int platform_language_count(void);
const char *platform_language_name(int index);
const char *platform_language_folder(int index);    /* "" for index 0 */
int platform_language(void);                        /* the index in use */
/* Whether the system keeps Ctrl with a click for itself (a Mac's right
 * click), so that the player is told of Shift. */
int platform_ctrl_is_taken(void);

/* By folder name ("" or the data folder's own for index 0, "french",
 * any case). Returns 0, and keeps the language, when there is none. */
int platform_set_language(const char *folder);

/* Calls `fn` for each entry of the folder `name` in the data folder (any
 * case), in no set order, without "." and "..". `is_dir` is 1 for a
 * folder. Returns 0 when the folder is missing. For the scene viewer and
 * the tools; the game itself opens files by name. */
typedef void (*platform_dir_fn)(const char *entry, int is_dir, void *user);
int platform_list_data_dir(const char *name, platform_dir_fn fn, void *user);

/* The folder for saves and settings, created if needed:
 * SILVER_SAVE_DIR if set, else "Silver" in the folder the
 * backend gives (backend_user_data_dir: ~/Library/Application Support
 * on macOS). */
const char *platform_save_dir(void);

/* ---- messages --------------------------------------------------------- */

void platform_error_box(const char *title, const char *message);

#endif /* SLV_PLATFORM_H */
