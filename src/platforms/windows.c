/*
 * windows.c - the Windows backend (7 and later): Win32, GDI and XInput.
 * Only libraries that come with the system; those that Windows 7 may lack
 * are loaded when the program runs.
 *
 *   video   the 8 bit frame through the palette, or a true colour one, scaled
 *           by area (scale.c) into a DIB the window's size, with black
 *           bars, and copied with BitBlt
 *   input   keys, typed text, the mouse, touch (WM_POINTER, Windows 8 and
 *           later), up to four XInput gamepads
 *   sound   windows_sound.c (WASAPI, waveOut)
 *   files   windows_files.c, windows_compat.h
 *
 * The program's main() is here: it takes the backend's own options
 * (--fullscreen, --window) out and calls main.c's main, built as
 * slv_main, with the arguments in UTF-8.
 */

#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <xinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/scale.h"

int slv_main(int argc, char **argv);

/* Messages and values newer than Windows 7's headers. */
enum {
    MSG_DPICHANGED = 0x02E0,        /* WM_DPICHANGED, 8.1 */
    MSG_POINTERUPDATE = 0x0245,     /* WM_POINTER*, 8 */
    MSG_POINTERDOWN = 0x0246,
    MSG_POINTERUP = 0x0247,
    POINTER_KIND_TOUCH = 2,         /* PT_TOUCH */
    TIMER_HIGH_RESOLUTION = 2       /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, 10 */
};

enum {
    WINDOW_WIDTH_MAX = 8192,
    WINDOW_MIN_WIDTH = 320,
    WINDOW_MIN_HEIGHT = 240,
    DPI_BASE = 96,
    ICON_ID = 1                     /* platforms/windows/silver.rc */
};

/* ---- state ------------------------------------------------------------ */

static HWND s_window;
static int s_focused;
static int s_fullscreen;
static int s_option_fullscreen;     /* --fullscreen: 1, --window: -1 */
static WINDOWPLACEMENT s_placement; /* the window before full screen */
static int s_show_cursor = 1;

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

/* ---- keys ------------------------------------------------------------- */

/* A virtual key to enum key. The letters follow the keyboard's layout. */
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
    case VK_LWIN: case VK_RWIN: return KEY_COMMAND;
    default: return KEY_NONE;
    }
}

static int modifiers(void)
{
    int m = 0;

    if (GetKeyState(VK_SHIFT) < 0) m |= PLATFORM_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) < 0) m |= PLATFORM_MOD_CONTROL;
    if (GetKeyState(VK_MENU) < 0) m |= PLATFORM_MOD_ALT;
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) m |= PLATFORM_MOD_COMMAND;
    return m;
}

/* ---- view ------------------------------------------------------------- */

static int s_width = 640, s_height = 480;   /* the engine's frame */
static int s_win_w, s_win_h;                /* the window's inside; 0 minimised */
static u32 s_palette[256];                  /* 0x00RRGGBB */
/* Where the frame goes in the window, for the mouse. */
static int s_out_x, s_out_y, s_out_w = 1, s_out_h = 1;

/* The picture shown, the window's size: a DIB of 0x00RRGGBB, top down. */
static HDC s_image_dc;
static HBITMAP s_image;
static HGDIOBJ s_image_before;              /* the bitmap that s_image_dc came with */
static u32 *s_image_pixels;
static int s_image_w, s_image_h;

static void image_free(void)
{
    if (s_image != NULL) {
        SelectObject(s_image_dc, s_image_before);
        DeleteObject(s_image);
        s_image = NULL;
        s_image_pixels = NULL;
    }
    if (s_image_dc != NULL) {
        DeleteDC(s_image_dc);
        s_image_dc = NULL;
    }
    s_image_w = 0;
    s_image_h = 0;
}

static int image_make(int w, int h)
{
    BITMAPINFO info;
    void *pixels = NULL;

    image_free();
    s_image_dc = CreateCompatibleDC(NULL);
    if (s_image_dc == NULL) {
        return 0;
    }
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    s_image = CreateDIBSection(s_image_dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (s_image == NULL) {
        image_free();
        return 0;
    }
    s_image_before = SelectObject(s_image_dc, s_image);
    s_image_pixels = pixels;
    s_image_w = w;
    s_image_h = h;
    return 1;
}

/* The picture to the window; black where the window has grown past it
 * (while its border is dragged). */
static void image_show(HDC dc)
{
    RECT side;

    if (s_image != NULL) {
        BitBlt(dc, 0, 0, s_image_w, s_image_h, s_image_dc, 0, 0, SRCCOPY);
    }
    if (s_win_w > s_image_w) {
        SetRect(&side, s_image_w, 0, s_win_w, s_win_h);
        FillRect(dc, &side, (HBRUSH)GetStockObject(BLACK_BRUSH));
    }
    if (s_win_h > s_image_h) {
        SetRect(&side, 0, s_image_h, s_win_w, s_win_h);
        FillRect(dc, &side, (HBRUSH)GetStockObject(BLACK_BRUSH));
    }
}

static void present(const struct scale_frame *frame)
{
    HDC dc;
    int y;

    if (s_window == NULL || s_win_w <= 0 || s_win_h <= 0 || s_win_w > WINDOW_WIDTH_MAX || s_width <= 0
        || s_height <= 0 || frame->width <= 0 || frame->height <= 0) {
        return;
    }
    if ((s_image_w != s_win_w || s_image_h != s_win_h) && !image_make(s_win_w, s_win_h)) {
        return;
    }
    scale_fit(s_win_w, s_win_h, s_width, s_height, &s_out_x, &s_out_y, &s_out_w, &s_out_h);
    if (!scale_begin(frame, s_out_w, s_out_h)) {
        return;
    }
    GdiFlush();     /* GDI is done with the pixels */
    for (y = 0; y < s_win_h; y++) {
        u32 *row = s_image_pixels + (size_t)y * (size_t)s_win_w;
        int right = s_out_x + s_out_w;

        if (y < s_out_y || y >= s_out_y + s_out_h) {
            memset(row, 0, (size_t)s_win_w * sizeof(*row));
            continue;
        }
        memset(row, 0, (size_t)s_out_x * sizeof(*row));
        scale_row(y - s_out_y, row + s_out_x);
        memset(row + right, 0, (size_t)(s_win_w - right) * sizeof(*row));
    }
    dc = GetDC(s_window);
    image_show(dc);
    ReleaseDC(s_window, dc);
}

/* ---- full screen ------------------------------------------------------ */

/* A borderless window over the whole of the monitor it is on. */
static void cover_monitor(void)
{
    MONITORINFO monitor;

    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(s_window, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT *r = &monitor.rcMonitor;

        SetWindowPos(s_window, HWND_TOP, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

static void set_fullscreen(int on)
{
    LONG_PTR style;

    if (s_window == NULL || on == s_fullscreen) {
        return;
    }
    style = GetWindowLongPtrW(s_window, GWL_STYLE);
    if (on) {
        s_placement.length = sizeof(s_placement);
        GetWindowPlacement(s_window, &s_placement);
        if (s_placement.showCmd != SW_SHOWMAXIMIZED) {
            s_placement.showCmd = SW_SHOWNORMAL;
        }
        s_fullscreen = 1;
        SetWindowLongPtrW(s_window, GWL_STYLE, (style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW) | (LONG_PTR)WS_POPUP);
        cover_monitor();
    } else {
        s_fullscreen = 0;
        SetWindowLongPtrW(s_window, GWL_STYLE, (style & ~(LONG_PTR)WS_POPUP) | (LONG_PTR)WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(s_window, &s_placement);
        SetWindowPos(s_window, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

/* ---- the window ------------------------------------------------------- */

/* A point of the window in frame pixels. */
static void point_push(enum platform_event_kind kind, int code, int wx, int wy)
{
    int x = (wx - s_out_x) * s_width / s_out_w;
    int y = (wy - s_out_y) * s_height / s_out_h;

    x = SLV_CLAMP(x, 0, s_width - 1);
    y = SLV_CLAMP(y, 0, s_height - 1);
    event_push(kind, code, x, y, modifiers());
}

/* 1 left, 2 right, 3 middle. The mouse stays ours while a button is held,
 * so that its release outside the window is not lost. */
static void mouse_button(int button, int down, LPARAM at)
{
    static int held;

    if (down) {
        if (held == 0) {
            SetCapture(s_window);
        }
        held |= 1 << button;
    } else {
        held &= ~(1 << button);
        if (held == 0) {
            ReleaseCapture();
        }
    }
    point_push(down ? PLATFORM_EVENT_MOUSE_DOWN : PLATFORM_EVENT_MOUSE_UP, button, GET_X_LPARAM(at),
               GET_Y_LPARAM(at));
}

/* A finger (WM_POINTER*, Windows 8 and later). Returns 0 for a pen or a
 * mouse, which the system then sends as the mouse. */
static int touch_event(UINT message, WPARAM wp, LPARAM lp)
{
    typedef BOOL(WINAPI * pointer_type_fn)(UINT32, DWORD *);
    static pointer_type_fn pointer_type;
    static int looked;
    DWORD kind = 0;
    POINT at;

    if (!looked) {
        looked = 1;
        pointer_type = (pointer_type_fn)(void (*)(void))GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                                       "GetPointerType");
    }
    if (pointer_type == NULL || !pointer_type(LOWORD(wp), &kind) || kind != POINTER_KIND_TOUCH) {
        return 0;
    }
    at.x = GET_X_LPARAM(lp);
    at.y = GET_Y_LPARAM(lp);
    ScreenToClient(s_window, &at);
    point_push(message == MSG_POINTERDOWN ? PLATFORM_EVENT_TOUCH_DOWN
               : message == MSG_POINTERUP ? PLATFORM_EVENT_TOUCH_UP : PLATFORM_EVENT_TOUCH_MOVE,
               LOWORD(wp), at.x, at.y);
    return 1;
}

static void focus(int focused)
{
    s_focused = focused;
    if (!focused) {
        event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0, 0);
    }
    /* A gamepad does not count as use: keep the screen saver away. */
    SetThreadExecutionState(focused ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED
                                    : ES_CONTINUOUS);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    static int wheel;

    switch (message) {
    case WM_CLOSE:
        event_push(PLATFORM_EVENT_QUIT, 0, 0, 0, 0);
        return 0;       /* the game decides when to close */
    case WM_SIZE:
        s_win_w = wp == SIZE_MINIMIZED ? 0 : LOWORD(lp);
        s_win_h = wp == SIZE_MINIMIZED ? 0 : HIWORD(lp);
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = WINDOW_MIN_WIDTH;
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = WINDOW_MIN_HEIGHT;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;

        image_show(BeginPaint(window, &paint));
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DISPLAYCHANGE:
        if (s_fullscreen) {
            cover_monitor();
        }
        return 0;
    case MSG_DPICHANGED:
        /* On a monitor of another density: the size that looks the same. */
        if (s_fullscreen) {
            cover_monitor();
        } else {
            const RECT *r = (const RECT *)lp;

            SetWindowPos(window, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_SETFOCUS:
        focus(1);
        return 0;
    case WM_KILLFOCUS:
        focus(0);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(s_show_cursor ? LoadCursorW(NULL, (LPCWSTR)IDC_ARROW) : NULL);
            return TRUE;
        }
        break;
    case WM_SYSCOMMAND:
        /* Alt and F10 would open the window's menu and stop the game. */
        if ((wp & 0xFFF0) == SC_KEYMENU) {
            return 0;
        }
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (message == WM_SYSKEYDOWN && wp == VK_F4) {
            break;      /* Alt+F4 closes */
        }
        if (!(HIWORD(lp) & KF_REPEAT)) {
            event_push(PLATFORM_EVENT_KEY_DOWN, win_key(wp), 0, 0, modifiers());
        }
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        event_push(PLATFORM_EVENT_KEY_UP, win_key(wp), 0, 0, modifiers());
        return 0;
    case WM_CHAR:
        /* Printable characters, no halves of UTF-16 pairs. AltGr comes as
         * Control and Alt; Control alone gives control characters. */
        if (wp >= 0x20 && wp != 0x7F && (wp < 0xD800 || wp > 0xDFFF)) {
            event_push(PLATFORM_EVENT_TEXT, (int)wp, 0, 0, modifiers());
        }
        return 0;
    case WM_SYSCHAR:
        return 0;       /* no beep for Alt+Return */
    case WM_MOUSEMOVE:
        point_push(PLATFORM_EVENT_MOUSE_MOVE, 0, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_LBUTTONDOWN: mouse_button(1, 1, lp); return 0;
    case WM_LBUTTONUP: mouse_button(1, 0, lp); return 0;
    case WM_RBUTTONDOWN: mouse_button(2, 1, lp); return 0;
    case WM_RBUTTONUP: mouse_button(2, 0, lp); return 0;
    case WM_MBUTTONDOWN: mouse_button(3, 1, lp); return 0;
    case WM_MBUTTONUP: mouse_button(3, 0, lp); return 0;
    case WM_MOUSEWHEEL:
        /* A notch for every whole one; fine wheels' parts add up. */
        for (wheel += GET_WHEEL_DELTA_WPARAM(wp); wheel >= WHEEL_DELTA; wheel -= WHEEL_DELTA) {
            event_push(PLATFORM_EVENT_MOUSE_WHEEL, 1, 0, 0, 0);
        }
        for (; wheel <= -WHEEL_DELTA; wheel += WHEEL_DELTA) {
            event_push(PLATFORM_EVENT_MOUSE_WHEEL, -1, 0, 0, 0);
        }
        return 0;
    case MSG_POINTERDOWN:
    case MSG_POINTERUPDATE:
    case MSG_POINTERUP:
        if (touch_event(message, wp, lp)) {
            return 0;
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(window, message, wp, lp);
}

/* ---- video ------------------------------------------------------------ */

void platform_display_size(int *width, int *height)
{
    /* The window takes the output's shape (16:10 or 16:9). */
    *width = 0;
    *height = 0;
}

int platform_video_init(const char *title, int width, int height)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSEXW cls;
    MONITORINFO monitor;
    RECT outer, inner, work;
    wchar_t name[128];
    POINT origin = { 0, 0 };
    HDC screen;
    float scale = 2.0f;
    int dpi, frame_w, frame_h, w, h;

    platform_ticks(); /* the clock starts here */
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.lpszClassName = L"Silver";
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ICON_ID));
    cls.hIconSm = LoadImageW(instance, MAKEINTRESOURCEW(ICON_ID), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                             GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&cls);
    s_width = width;
    s_height = height;
    windows_wide(title, name, SLV_ARRAY_SIZE(name));
    s_window = CreateWindowExW(0, cls.lpszClassName, name, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                               width, height, NULL, NULL, instance, NULL);
    if (s_window == NULL) {
        platform_error_box("Silver", "The window cannot be opened.");
        return 0;
    }

    /* Twice the original size (more on a dense screen) when it fits the
     * desktop, as on macOS. The frame's border is measured, as its size
     * depends on the monitor's density. */
    screen = GetDC(NULL);
    dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(NULL, screen);
    scale = scale * (float)SLV_MAX(dpi, DPI_BASE) / DPI_BASE;
    GetWindowRect(s_window, &outer);
    GetClientRect(s_window, &inner);
    frame_w = (outer.right - outer.left) - inner.right;
    frame_h = (outer.bottom - outer.top) - inner.bottom;
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &monitor)) {
        work = monitor.rcWork;
    } else {
        SetRect(&work, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
    while (scale > 1.0f
           && ((float)width * scale > (float)(work.right - work.left - frame_w)
               || (float)height * scale > (float)(work.bottom - work.top - frame_h))) {
        scale -= 0.25f;
    }
    w = (int)((float)width * scale) + frame_w;
    h = (int)((float)height * scale) + frame_h;
    SetWindowPos(s_window, NULL, work.left + (work.right - work.left - w) / 2,
                 work.top + (work.bottom - work.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    if (s_option_fullscreen > 0) {
        set_fullscreen(1);
    }
    ShowWindow(s_window, SW_SHOWNORMAL);
    SetForegroundWindow(s_window);
    return 1;
}

void platform_video_shutdown(void)
{
    if (s_window == NULL) {
        return;
    }
    image_free();
    DestroyWindow(s_window);
    s_window = NULL;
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
        s_palette[i] = (u32)rgb[i * 3] << 16 | (u32)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
    }
}

void platform_video_present(const u8 *pixels, int pitch)
{
    struct scale_frame frame = { pixels, s_palette, NULL, s_width, s_height, pitch };

    present(&frame);
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    struct scale_frame frame = { NULL, NULL, rgbx, s_width, s_height, pitch };

    present(&frame);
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
    POINT at;

    if (s_show_cursor == show) {
        return;
    }
    s_show_cursor = show;
    if (s_window != NULL && GetCursorPos(&at) && WindowFromPoint(at) == s_window) {
        /* WM_SETCURSOR comes with the next move; now, too. */
        ScreenToClient(s_window, &at);
        if (at.x >= 0 && at.y >= 0 && at.x < s_win_w && at.y < s_win_h) {
            SetCursor(show ? LoadCursorW(NULL, (LPCWSTR)IDC_ARROW) : NULL);
        }
    }
}

/* ---- gamepads --------------------------------------------------------- */

/* XInput: pads that speak it (X-box's, and any other through Steam Input).
 * Asking for a pad that is not there is slow, so an empty slot is tried
 * again every PAD_RESCAN_MS. The stick dead zone is the engine's. */

enum { PAD_RESCAN_MS = 2000, TRIGGER_MAX = 255, TRIGGER_PRESSED = 128 };

typedef DWORD(WINAPI *xinput_state_fn)(DWORD, XINPUT_STATE *);

static xinput_state_fn s_xinput_state;
static struct {
    int connected;
    u32 tried;
    XINPUT_GAMEPAD now;
} s_pads[PAD_MAX];

static void pads_update(void)
{
    static const wchar_t *const libraries[] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
    static int looked;
    u32 now = platform_ticks();
    size_t i;

    if (!looked) {
        looked = 1;
        for (i = 0; i < SLV_ARRAY_SIZE(libraries) && s_xinput_state == NULL; i++) {
            HMODULE library = LoadLibraryW(libraries[i]);

            if (library != NULL) {
                s_xinput_state = (xinput_state_fn)(void (*)(void))GetProcAddress(library, "XInputGetState");
            }
        }
        for (i = 0; i < PAD_MAX; i++) {
            s_pads[i].tried = now - PAD_RESCAN_MS;
        }
    }
    for (i = 0; s_xinput_state != NULL && i < PAD_MAX; i++) {
        XINPUT_STATE state;
        int was = s_pads[i].connected;

        if (!was && now - s_pads[i].tried < PAD_RESCAN_MS) {
            continue;
        }
        s_pads[i].tried = now;
        memset(&state, 0, sizeof(state));
        s_pads[i].connected = s_xinput_state((DWORD)i, &state) == ERROR_SUCCESS;
        s_pads[i].now = state.Gamepad;
        if (was != s_pads[i].connected) {
            slv_log("gamepad %d: %s\n", (int)i, was ? "gone" : "there");
        }
    }
}

/* XInput's y axes point up, ours down. */
static s16 axis_down(SHORT v)
{
    return (s16)SLV_MIN(-(int)v, 32767);
}

static s16 trigger_axis(BYTE v)
{
    return (s16)((int)v * 32767 / TRIGGER_MAX);
}

int platform_pad_state(int index, struct pad_state *out)
{
    static const struct {
        WORD xinput;
        int button;
    } buttons[] = {
        { XINPUT_GAMEPAD_A, PAD_A },
        { XINPUT_GAMEPAD_B, PAD_B },
        { XINPUT_GAMEPAD_X, PAD_X },
        { XINPUT_GAMEPAD_Y, PAD_Y },
        { XINPUT_GAMEPAD_LEFT_SHOULDER, PAD_L1 },
        { XINPUT_GAMEPAD_RIGHT_SHOULDER, PAD_R1 },
        { XINPUT_GAMEPAD_LEFT_THUMB, PAD_L3 },
        { XINPUT_GAMEPAD_RIGHT_THUMB, PAD_R3 },
        { XINPUT_GAMEPAD_START, PAD_START },
        { XINPUT_GAMEPAD_BACK, PAD_SELECT },
        { XINPUT_GAMEPAD_DPAD_UP, PAD_UP },
        { XINPUT_GAMEPAD_DPAD_DOWN, PAD_DOWN },
        { XINPUT_GAMEPAD_DPAD_LEFT, PAD_LEFT },
        { XINPUT_GAMEPAD_DPAD_RIGHT, PAD_RIGHT }
    };
    const XINPUT_GAMEPAD *pad;
    size_t i;

    memset(out, 0, sizeof(*out));
    if (index < 0 || index >= PAD_MAX || !s_pads[index].connected) {
        return 0;
    }
    out->connected = 1;
    if (!s_focused) {
        return 1;       /* another window has the keyboard: not ours now */
    }
    pad = &s_pads[index].now;
    for (i = 0; i < SLV_ARRAY_SIZE(buttons); i++) {
        if (pad->wButtons & buttons[i].xinput) {
            out->buttons |= 1u << buttons[i].button;
        }
    }
    if (pad->bLeftTrigger >= TRIGGER_PRESSED) out->buttons |= 1u << PAD_L2;
    if (pad->bRightTrigger >= TRIGGER_PRESSED) out->buttons |= 1u << PAD_R2;
    out->axes[PAD_AXIS_LX] = pad->sThumbLX;
    out->axes[PAD_AXIS_LY] = axis_down(pad->sThumbLY);
    out->axes[PAD_AXIS_RX] = pad->sThumbRX;
    out->axes[PAD_AXIS_RY] = axis_down(pad->sThumbRY);
    out->axes[PAD_AXIS_L2] = trigger_axis(pad->bLeftTrigger);
    out->axes[PAD_AXIS_R2] = trigger_axis(pad->bRightTrigger);
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    /* XInputSetState; not done yet, as on the other hosts. */
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}

/* ---- events ----------------------------------------------------------- */

int platform_poll_event(struct platform_event *out)
{
    if (s_event_head == s_event_tail) {
        MSG message;

        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        pads_update();
    }
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

/* ---- time ------------------------------------------------------------- */

u32 platform_ticks(void)
{
    static LARGE_INTEGER start, frequency;
    LARGE_INTEGER now;

    QueryPerformanceCounter(&now);
    if (frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&frequency);
        start = now;
    }
    return (u32)((now.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
}

/* Windows 10's high resolution timer; before it, Sleep with the system's
 * clock at 1 ms (main). */
void platform_delay(u32 ms)
{
    static HANDLE timer;
    static int looked;
    LARGE_INTEGER due;

    if (!looked) {
        looked = 1;
        timer = CreateWaitableTimerExW(NULL, NULL, TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    due.QuadPart = -(LONGLONG)ms * 10000;       /* in 100 ns, from now */
    if (timer != NULL && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
        WaitForSingleObject(timer, INFINITE);
    } else {
        Sleep(ms);
    }
}

/* ---- messages --------------------------------------------------------- */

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
    wchar_t caption[128], text[2048];

    windows_wide(title, caption, SLV_ARRAY_SIZE(caption));
    windows_wide(message, text, SLV_ARRAY_SIZE(text));
    MessageBoxW(s_window, text, caption, MB_OK | MB_ICONERROR);
}

/* ---- the start -------------------------------------------------------- */

/* The program has no console of its own (it is linked for the desktop).
 * Started from one, its output goes there, unless it is redirected. */
static void console_attach(void)
{
    int out = _get_osfhandle(_fileno(stdout)) >= 0, err = _get_osfhandle(_fileno(stderr)) >= 0;

    if ((out && err) || !AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;
    }
    if (!out && _wfreopen(L"CONOUT$", L"w", stdout) == NULL) {
        return;
    }
    if (!err && _wfreopen(L"CONOUT$", L"w", stderr) != NULL) {
        windows_setvbuf(stderr, NULL, _IONBF, 0);
    }
}

/* --fullscreen and --window are the backend's; the rest goes to main.c. */
int main(void)
{
    int argc = 0, n = 0, i, result;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    char **argv = calloc((size_t)argc + 1, sizeof(*argv));

    console_attach();
    if (wide == NULL || argv == NULL) {
        return 1;
    }
    for (i = 0; i < argc; i++) {
        size_t size = wcslen(wide[i]) * 3 + 1;

        if (i > 0 && wcscmp(wide[i], L"--fullscreen") == 0) {
            s_option_fullscreen = 1;
        } else if (i > 0 && wcscmp(wide[i], L"--window") == 0) {
            s_option_fullscreen = -1;
        } else if ((argv[n] = malloc(size)) != NULL && windows_utf8(wide[i], argv[n], (int)size)) {
            n++;
        }
    }
    argv[n] = NULL;
    LocalFree(wide);
    timeBeginPeriod(1);
    result = slv_main(n, argv);
    timeEndPeriod(1);
    return result;
}
