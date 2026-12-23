/*
 * win9x.c - Windows 95 and 98 backend (Open Watcom), after ../dke's
 * windows.c. The other Windows builds use windows.c, which needs
 * Windows 7.
 *
 *   video  the frame as an 8 bit DIB, blitted 1:1 with GDI; the whole
 *          screen by a change of mode
 *   input  the window's messages, and a joystick (winmm)
 *   sound  waveOut, filled by a thread
 *   files  data and saves next to silver.exe. Every call is the "A" one:
 *          Windows 95 has no others
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/backend.h"

int slv_main(int argc, char **argv);

static HWND s_window;
static int s_width, s_height, s_fullscreen, s_cursor_shown = 1;

/* What the window shows: the last frame, for WM_PAINT too. */
static struct {
    BITMAPINFOHEADER header;
    RGBQUAD colours[256];
} s_info;
static u8 *s_frame;             /* rows of whole 32 bits */
static size_t s_frame_size;
static int s_true_colour;

/* ---- events ------------------------------------------------------------------ */

#define EVENTS_MAX 128

static struct platform_event s_events[EVENTS_MAX];
static int s_event_head, s_event_tail;

static int modifiers(void)
{
    return (GetKeyState(VK_SHIFT) < 0 ? PLATFORM_MOD_SHIFT : 0)
           | (GetKeyState(VK_CONTROL) < 0 ? PLATFORM_MOD_CONTROL : 0)
           | (GetKeyState(VK_MENU) < 0 ? PLATFORM_MOD_ALT : 0);
}

static void event_push(enum platform_event_kind kind, int code, int x, int y)
{
    int next = (s_event_tail + 1) % EVENTS_MAX;

    if (next == s_event_head) {
        return;
    }
    s_events[s_event_tail].kind = kind;
    s_events[s_event_tail].code = code;
    s_events[s_event_tail].x = x;
    s_events[s_event_tail].y = y;
    s_events[s_event_tail].modifiers = modifiers();
    s_event_tail = next;
}

static int win_key(WPARAM vk)
{
    if (vk >= 'A' && vk <= 'Z') {
        return KEY_A + (int)(vk - 'A');
    }
    if (vk >= '0' && vk <= '9') {
        return KEY_0 + (int)(vk - '0');
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        return KEY_F1 + (int)(vk - VK_F1);
    }
    switch (vk) {
    case VK_SPACE: return KEY_SPACE;
    case VK_ESCAPE: return KEY_ESCAPE;
    case VK_RETURN: return KEY_RETURN;
    case VK_TAB: return KEY_TAB;
    case VK_BACK: return KEY_BACKSPACE;
    case VK_DELETE: return KEY_DELETE;
    case VK_UP: return KEY_UP;
    case VK_DOWN: return KEY_DOWN;
    case VK_LEFT: return KEY_LEFT;
    case VK_RIGHT: return KEY_RIGHT;
    case VK_HOME: return KEY_HOME;
    case VK_END: return KEY_END;
    case VK_PRIOR: return KEY_PAGE_UP;
    case VK_NEXT: return KEY_PAGE_DOWN;
    case VK_SHIFT: return KEY_SHIFT;
    case VK_CONTROL: return KEY_CONTROL;
    case VK_MENU: return KEY_ALT;
    default: return KEY_NONE;
    }
}

/* The frame in the middle of the window's inside. */
static void frame_place(int *x, int *y)
{
    RECT r;

    GetClientRect(s_window, &r);
    *x = (r.right - s_width) / 2;
    *y = (r.bottom - s_height) / 2;
}

static void show(HDC dc)
{
    int x, y;

    if (s_frame == NULL) {
        return;
    }
    frame_place(&x, &y);
    SetDIBitsToDevice(dc, x, y, s_width, s_height, 0, 0, 0, s_height, s_frame, (BITMAPINFO *)&s_info, DIB_RGB_COLORS);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    int x, y;

    switch (message) {
    case WM_CLOSE:
        event_push(PLATFORM_EVENT_QUIT, 0, 0, 0);
        return 0;
    case WM_KILLFOCUS:
        event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT || s_cursor_shown) {
            break;
        }
        SetCursor(NULL);
        return TRUE;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
        if (message == WM_SYSKEYDOWN && wp == VK_F4) {
            break;                      /* Alt+F4 */
        }
        if (!(lp & 1L << 30)) {         /* not a repeat */
            event_push(PLATFORM_EVENT_KEY_DOWN, win_key(wp), 0, 0);
        }
        return 0;
    case WM_SYSKEYUP:
    case WM_KEYUP:
        event_push(PLATFORM_EVENT_KEY_UP, win_key(wp), 0, 0);
        return 0;
    case WM_CHAR:
        if (wp >= ' ' && wp != 127) {
            event_push(PLATFORM_EVENT_TEXT, (int)wp, 0, 0);
        }
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        frame_place(&x, &y);
        x = SLV_CLAMP((s16)LOWORD(lp) - x, 0, s_width - 1);
        y = SLV_CLAMP((s16)HIWORD(lp) - y, 0, s_height - 1);
        if (message == WM_MOUSEMOVE) {
            event_push(PLATFORM_EVENT_MOUSE_MOVE, 0, x, y);
        } else if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN) {
            SetCapture(window);         /* a release outside the window still comes */
            event_push(PLATFORM_EVENT_MOUSE_DOWN,
                       message == WM_LBUTTONDOWN ? 1 : message == WM_RBUTTONDOWN ? 2 : 3, x, y);
        } else {
            event_push(PLATFORM_EVENT_MOUSE_UP,
                       message == WM_LBUTTONUP ? 1 : message == WM_RBUTTONUP ? 2 : 3, x, y);
            if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) {
                ReleaseCapture();
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint;

        show(BeginPaint(window, &paint));
        EndPaint(window, &paint);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcA(window, message, wp, lp);
}

int platform_poll_event(struct platform_event *out)
{
    MSG message;

    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    if (s_event_head == s_event_tail) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENTS_MAX;
    return 1;
}

/* ---- a joystick --------------------------------------------------------------- */

static s16 axis(DWORD value)
{
    return (s16)((int)value - 32768);
}

/* winmm does not say what a button looks like: the order here is the one
 * of most pads of the time (ours). */
int platform_pad_state(int index, struct pad_state *out)
{
    static const u8 BUTTONS[] = {
        PAD_A, PAD_B, PAD_X, PAD_Y, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_SELECT, PAD_START, PAD_L3, PAD_R3
    };
    static DWORD retry;
    JOYINFOEX info;
    int i;

    memset(out, 0, sizeof(*out));
    /* Asking for a pad that is not there is slow: once in 3 seconds. */
    if (index != 0 || GetTickCount() < retry) {
        return 0;
    }
    memset(&info, 0, sizeof(info));
    info.dwSize = sizeof(info);
    info.dwFlags = JOY_RETURNALL;
    if (joyGetPosEx(JOYSTICKID1, &info) != JOYERR_NOERROR) {
        retry = GetTickCount() + 3000;
        return 0;
    }
    for (i = 0; i < (int)sizeof(BUTTONS); i++) {
        if (info.dwButtons & 1ul << i) {
            out->buttons |= 1u << BUTTONS[i];
        }
    }
    if (info.dwPOV <= 35900) {          /* hundredths of a degree from up, clockwise */
        int eighth = (int)((info.dwPOV + 2250) / 4500) % 8;

        out->buttons |= (eighth == 7 || eighth <= 1 ? 1u << PAD_UP : 0) | (eighth >= 1 && eighth <= 3 ? 1u << PAD_RIGHT : 0)
                        | (eighth >= 3 && eighth <= 5 ? 1u << PAD_DOWN : 0) | (eighth >= 5 ? 1u << PAD_LEFT : 0);
    }
    out->axes[PAD_AXIS_LX] = axis(info.dwXpos);
    out->axes[PAD_AXIS_LY] = axis(info.dwYpos);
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

/* ---- video -------------------------------------------------------------------------- */

static void place_window(void)
{
    DWORD style = s_fullscreen ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r;

    SetWindowLongA(s_window, GWL_STYLE, (LONG)(style | WS_VISIBLE));
    if (s_fullscreen) {
        SetWindowPos(s_window, HWND_TOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                     SWP_FRAMECHANGED);
        return;
    }
    SetRect(&r, 0, 0, s_width, s_height);
    AdjustWindowRect(&r, style, FALSE);
    SetWindowPos(s_window, HWND_NOTOPMOST, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_FRAMECHANGED);
}

int platform_video_init(const char *title, int width, int height)
{
    WNDCLASSA c;

    memset(&c, 0, sizeof(c));
    c.lpfnWndProc = window_proc;
    c.hInstance = GetModuleHandleA(NULL);
    c.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    c.lpszClassName = "Silver";
    RegisterClassA(&c);
    s_width = width;
    s_height = height;
    timeBeginPeriod(1);
    s_window = CreateWindowA(c.lpszClassName, title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             CW_USEDEFAULT, CW_USEDEFAULT, width, height, NULL, NULL, c.hInstance, NULL);
    if (s_window == NULL) {
        return 0;
    }
    place_window();
    ShowWindow(s_window, SW_SHOW);
    return 1;
}

void platform_video_shutdown(void)
{
    if (s_fullscreen) {
        ChangeDisplaySettingsA(NULL, 0);
        s_fullscreen = 0;
    }
    if (s_window != NULL) {
        DestroyWindow(s_window);
        s_window = NULL;
        timeEndPeriod(1);
    }
}

void platform_video_set_mode(int width, int height)
{
    s_width = width;
    s_height = height;
    if (s_window != NULL) {
        place_window();
        InvalidateRect(s_window, NULL, TRUE);
    }
}

void platform_display_size(int *width, int *height)
{
    *width = 0;
    *height = 0;
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        s_info.colours[i].rgbRed = rgb[i * 3];
        s_info.colours[i].rgbGreen = rgb[i * 3 + 1];
        s_info.colours[i].rgbBlue = rgb[i * 3 + 2];
    }
}

/* The frame's memory, for `bits` a pixel; its rows' length. */
static int frame_begin(int bits)
{
    int row = (s_width * bits / 8 + 3) & ~3;
    size_t size = (size_t)row * (size_t)s_height;

    if (size > s_frame_size) {
        free(s_frame);
        s_frame = malloc(size);
        s_frame_size = s_frame != NULL ? size : 0;
    }
    s_true_colour = bits != 8;
    s_info.header.biSize = sizeof(s_info.header);
    s_info.header.biWidth = s_width;
    s_info.header.biHeight = -s_height;
    s_info.header.biPlanes = 1;
    s_info.header.biBitCount = (WORD)bits;
    s_info.header.biCompression = BI_RGB;
    return s_frame != NULL ? row : 0;
}

static void frame_show(void)
{
    HDC dc = GetDC(s_window);

    show(dc);
    ReleaseDC(s_window, dc);
}

void platform_video_present(const u8 *pixels, int pitch)
{
    int row = frame_begin(8), y;

    for (y = 0; y < s_height && row > 0; y++) {
        memcpy(s_frame + y * row, pixels + y * pitch, (size_t)s_width);
    }
    frame_show();
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    int row = frame_begin(24), x, y;

    for (y = 0; y < s_height && row > 0; y++) {
        const u8 *in = rgbx + y * pitch;
        u8 *out = s_frame + y * row;

        for (x = 0; x < s_width; x++, in += 4, out += 3) {
            out[0] = in[2];
            out[1] = in[1];
            out[2] = in[0];
        }
    }
    frame_show();
}

void platform_video_toggle_fullscreen(void)
{
    s_fullscreen = !s_fullscreen;
    if (s_fullscreen) {
        DEVMODEA mode;

        memset(&mode, 0, sizeof(mode));
        mode.dmSize = sizeof(mode);
        mode.dmPelsWidth = 640;
        mode.dmPelsHeight = 480;
        mode.dmBitsPerPel = 16;
        mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        if (s_width <= 640) {
            ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN);
        }
    } else {
        ChangeDisplaySettingsA(NULL, 0);
    }
    place_window();
}

int platform_video_is_fullscreen(void)
{
    return s_fullscreen;
}

void platform_show_system_cursor(int show_it)
{
    s_cursor_shown = show_it;
}

/* ---- sound --------------------------------------------------------------------------- */

#define SOUND_BUFFERS 4
#define SOUND_FRAMES 1024

static HWAVEOUT s_wave;
static WAVEHDR s_headers[SOUND_BUFFERS];
static s16 s_samples[SOUND_BUFFERS][SOUND_FRAMES * 2];
static HANDLE s_sound_event, s_sound_thread;
static CRITICAL_SECTION s_sound_lock;
static volatile int s_sound_running;
static platform_audio_fn s_audio_fn;
static void *s_audio_user;

static unsigned __stdcall sound_main(void *arg)
{
    int i;

    (void)arg;
    while (s_sound_running) {
        for (i = 0; i < SOUND_BUFFERS; i++) {
            if (s_headers[i].dwFlags & WHDR_INQUEUE) {
                continue;
            }
            EnterCriticalSection(&s_sound_lock);
            s_audio_fn(s_samples[i], SOUND_FRAMES, s_audio_user);
            LeaveCriticalSection(&s_sound_lock);
            waveOutWrite(s_wave, &s_headers[i], sizeof(s_headers[i]));
        }
        WaitForSingleObject(s_sound_event, 100);
    }
    return 0;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    WAVEFORMATEX format;
    unsigned id;
    int i;

    if (s_wave != NULL) {
        return 1;
    }
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = (DWORD)rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = (DWORD)rate * 4;
    s_sound_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (waveOutOpen(&s_wave, WAVE_MAPPER, &format, (DWORD)s_sound_event, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        s_wave = NULL;
        CloseHandle(s_sound_event);
        return 0;
    }
    s_audio_fn = fn;
    s_audio_user = user;
    InitializeCriticalSection(&s_sound_lock);
    for (i = 0; i < SOUND_BUFFERS; i++) {
        memset(&s_headers[i], 0, sizeof(s_headers[i]));
        s_headers[i].lpData = (LPSTR)s_samples[i];
        s_headers[i].dwBufferLength = sizeof(s_samples[i]);
        waveOutPrepareHeader(s_wave, &s_headers[i], sizeof(s_headers[i]));
    }
    s_sound_running = 1;
    s_sound_thread = (HANDLE)_beginthreadex(NULL, 0, sound_main, NULL, 0, &id);
    if (s_sound_thread != NULL) {
        SetThreadPriority(s_sound_thread, THREAD_PRIORITY_HIGHEST);
    }
    return 1;
}

void platform_audio_close(void)
{
    int i;

    if (s_wave == NULL) {
        return;
    }
    s_sound_running = 0;
    SetEvent(s_sound_event);
    if (s_sound_thread != NULL) {
        WaitForSingleObject(s_sound_thread, INFINITE);
        CloseHandle(s_sound_thread);
    }
    waveOutReset(s_wave);
    for (i = 0; i < SOUND_BUFFERS; i++) {
        waveOutUnprepareHeader(s_wave, &s_headers[i], sizeof(s_headers[i]));
    }
    waveOutClose(s_wave);
    s_wave = NULL;
    CloseHandle(s_sound_event);
    DeleteCriticalSection(&s_sound_lock);
}

void platform_audio_lock(void)
{
    if (s_wave != NULL) {
        EnterCriticalSection(&s_sound_lock);
    }
}

void platform_audio_unlock(void)
{
    if (s_wave != NULL) {
        LeaveCriticalSection(&s_sound_lock);
    }
}

/* ---- time, files, messages -------------------------------------------------------------- */

u32 platform_ticks(void)
{
    static u32 start;

    if (start == 0) {
        start = timeGetTime();
    }
    return timeGetTime() - start;
}

void platform_delay(u32 ms)
{
    Sleep(ms);
}

/* Windows ignores case. */
int backend_find_in_dir(const char *dir, const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s/%s", dir, name);
    return GetFileAttributesA(out) != 0xFFFFFFFFul;
}

int backend_make_dir(const char *path)
{
    return CreateDirectoryA(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

int backend_list_dir(const char *dir, platform_dir_fn fn, void *user)
{
    WIN32_FIND_DATAA found;
    char pattern[1100];
    HANDLE find;

    snprintf(pattern, sizeof(pattern), "%s/*", dir);
    find = FindFirstFileA(pattern, &found);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (found.cFileName[0] != '.') {
            fn(found.cFileName, (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, user);
        }
    } while (FindNextFileA(find, &found));
    FindClose(find);
    return 1;
}

/* silver.exe's folder, with '/' as the engine has it. */
static const char *program_folder(void)
{
    static char folder[MAX_PATH];
    char *p;

    if (folder[0] == 0) {
        GetModuleFileNameA(NULL, folder, sizeof(folder) - 1);
        for (p = folder; *p != 0; p++) {
            if (*p == '\\') {
                *p = '/';
            }
        }
        p = strrchr(folder, '/');
        if (p != NULL) {
            *p = 0;
        } else {
            strcpy(folder, ".");
        }
    }
    return folder;
}

int backend_data_dir_candidates(char paths[][1024], int max)
{
    int count = 0;

    if (count < max) {
        snprintf(paths[count++], 1024, "%s/data", program_folder());
    }
    if (count < max) {
        snprintf(paths[count++], 1024, "%s", program_folder());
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
    return "in a folder named data next to silver.exe";
}

void backend_user_data_dir(char *out, size_t size)
{
    snprintf(out, size, "%s", program_folder());
}

int platform_ctrl_is_taken(void)
{
    return 0;
}

void platform_error_box(const char *title, const char *message)
{
    if (s_fullscreen) {
        platform_video_toggle_fullscreen();
    }
    MessageBoxA(s_window, message, title, MB_OK | MB_ICONERROR);
}

int main(int argc, char **argv)
{
    return slv_main(argc, argv);
}
