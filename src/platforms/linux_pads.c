/*
 * linux_pads.c - the Linux backend's gamepads, read from the kernel's
 * evdev nodes (/dev/input/event*), with no library. Apart from linux.c
 * because <linux/input.h> names its key codes KEY_A, KEY_UP, ... as
 * platform.h's enum key does; this file uses none of enum key and
 * includes <linux/input.h> after platform.h.
 *
 * Any device with absolute axes and the south face button is a pad; the
 * nodes are scanned again every 2 s for pads plugged in later, and a
 * pad's node going away (ENODEV) frees its slot. On the Steam Deck in
 * Game Mode the pad is Steam Input's virtual X-box 360 pad (the
 * "Gamepad" controller layout). Reading the nodes needs no rights beyond
 * the ones the system's udev rules give the seat's user.
 */

#define _DEFAULT_SOURCE /* glibc: O_CLOEXEC */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/linux.h"

#include <linux/input.h>

static int s_focused = 1;

void linux_pads_focus(int focused)
{
    s_focused = focused;
}

/* ---- gamepads --------------------------------------------------------- */

/* The stick dead zone is the engine's (input.c, radial); here only the
 * device's own flat band, and the threshold past which a trigger counts
 * as pressed. */

enum {
    PAD_RESCAN_MS = 2000,
    VENDOR_MICROSOFT = 0x045e,
    VENDOR_VALVE = 0x28de
};

#define TRIGGER_PRESSED 0.5f
#define LONG_BITS (8 * (int)sizeof(long))
#define BIT_WORDS(n) (((n) + LONG_BITS - 1) / LONG_BITS)
#define TEST_BIT(bits, n) (((bits)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

/* The absolute axes a pad uses. */
static const int s_abs_codes[] = {
    ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_GAS, ABS_BRAKE, ABS_HAT0X, ABS_HAT0Y
};
#define ABS_USED ((int)(sizeof(s_abs_codes) / sizeof(s_abs_codes[0])))

struct evdev_pad {
    int fd;                     /* -1: the slot is free */
    char path[300];
    int xpad;                   /* BTN_X (0x133) is the left face button */
    struct input_absinfo info[ABS_USED];
    int value[ABS_USED];
    u32 keys;                   /* PAD_* bits held */
    u32 tapped;                 /* pressed since the last poll */
};

static struct evdev_pad s_pads[PAD_MAX];
static u32 s_pad_scan_at;
static int s_pads_ready;

static int abs_index(int code)
{
    int i;

    for (i = 0; i < ABS_USED; i++) {
        if (s_abs_codes[i] == code) {
            return i;
        }
    }
    return -1;
}

/* An evdev key code to enum pad_button, or -1. */
static int evdev_button(const struct evdev_pad *pad, int code)
{
    switch (code) {
    case BTN_SOUTH: return PAD_A;
    case BTN_EAST: return PAD_B;
    /* BTN_NORTH and BTN_X are both 0x133, BTN_WEST and BTN_Y 0x134. The
     * X-box driver (xpad), and Steam's virtual pad after it, send BTN_X
     * for the left button (X) and BTN_Y for the top one (Y); drivers
     * that follow the kernel's gamepad document send BTN_NORTH for the
     * top button. */
    case BTN_NORTH: return pad->xpad ? PAD_X : PAD_Y;
    case BTN_WEST: return pad->xpad ? PAD_Y : PAD_X;
    case BTN_TL: return PAD_L1;
    case BTN_TR: return PAD_R1;
    case BTN_TL2: return PAD_L2;
    case BTN_TR2: return PAD_R2;
    case BTN_THUMBL: return PAD_L3;
    case BTN_THUMBR: return PAD_R3;
    case BTN_START: return PAD_START;
    case BTN_SELECT: return PAD_SELECT;
    case BTN_DPAD_UP: return PAD_UP;
    case BTN_DPAD_DOWN: return PAD_DOWN;
    case BTN_DPAD_LEFT: return PAD_LEFT;
    case BTN_DPAD_RIGHT: return PAD_RIGHT;
    default: return -1; /* BTN_MODE: the Steam or Guide button is the system's */
    }
}

static void pad_close(struct evdev_pad *pad)
{
    if (pad->fd >= 0) {
        close(pad->fd);
        fprintf(stderr, "gamepad gone: %s\n", pad->path);
    }
    memset(pad, 0, sizeof(*pad));
    pad->fd = -1;
}

/* Reads every key and axis again (on opening, and after SYN_DROPPED). */
static void pad_sync(struct evdev_pad *pad)
{
    unsigned long keys[BIT_WORDS(KEY_MAX + 1)];
    int i, code;

    memset(keys, 0, sizeof(keys));
    ioctl(pad->fd, EVIOCGKEY(sizeof(keys)), keys);
    pad->keys = 0;
    for (code = BTN_MISC; code < KEY_MAX; code++) {
        int b = TEST_BIT(keys, code) ? evdev_button(pad, code) : -1;

        if (b >= 0) {
            pad->keys |= 1u << b;
        }
    }
    for (i = 0; i < ABS_USED; i++) {
        struct input_absinfo info;

        if (ioctl(pad->fd, EVIOCGABS(s_abs_codes[i]), &info) == 0) {
            pad->value[i] = info.value;
        }
    }
}

static void pad_try(const char *path)
{
    unsigned long ev[BIT_WORDS(EV_MAX + 1)];
    unsigned long keys[BIT_WORDS(KEY_MAX + 1)];
    unsigned long abs[BIT_WORDS(ABS_MAX + 1)];
    struct input_id id;
    char name[128];
    struct evdev_pad *pad = NULL;
    int fd, i;

    for (i = 0; i < PAD_MAX; i++) {
        if (s_pads[i].fd >= 0 && strcmp(s_pads[i].path, path) == 0) {
            return; /* open already */
        }
        if (pad == NULL && s_pads[i].fd < 0) {
            pad = &s_pads[i];
        }
    }
    if (pad == NULL) {
        return;
    }
    fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return;
    }
    memset(ev, 0, sizeof(ev));
    memset(keys, 0, sizeof(keys));
    memset(abs, 0, sizeof(abs));
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev) < 0 || !TEST_BIT(ev, EV_ABS) || !TEST_BIT(ev, EV_KEY)
        || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || !TEST_BIT(keys, BTN_SOUTH)
        || ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs) < 0) {
        close(fd);
        return;
    }
    memset(pad, 0, sizeof(*pad));
    pad->fd = fd;
    snprintf(pad->path, sizeof(pad->path), "%s", path);
    memset(name, 0, sizeof(name));
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
    memset(&id, 0, sizeof(id));
    ioctl(fd, EVIOCGID, &id);
    pad->xpad = id.vendor == VENDOR_MICROSOFT || id.vendor == VENDOR_VALVE
                || strstr(name, "X-Box") != NULL || strstr(name, "Xbox") != NULL;
    for (i = 0; i < ABS_USED; i++) {
        if (TEST_BIT(abs, s_abs_codes[i])) {
            ioctl(fd, EVIOCGABS(s_abs_codes[i]), &pad->info[i]);
        }
    }
    pad_sync(pad);
    fprintf(stderr, "gamepad %d: %s (%s, %04x:%04x%s)\n", (int)(pad - s_pads), name, path, id.vendor,
            id.product, pad->xpad ? ", X-box layout" : "");
}

static void pads_scan(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *entry;

    if (d == NULL) {
        return;
    }
    while ((entry = readdir(d)) != NULL) {
        char path[300];

        if (strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        pad_try(path);
    }
    closedir(d);
}

static void pad_read(struct evdev_pad *pad)
{
    struct input_event ev[64];

    for (;;) {
        ssize_t n = read(pad->fd, ev, sizeof(ev));
        int i, count;

        if (n < 0) {
            if (errno != EAGAIN && errno != EINTR) {
                pad_close(pad); /* ENODEV: unplugged */
            }
            return;
        }
        count = (int)(n / (ssize_t)sizeof(ev[0]));
        if (count == 0) {
            return;
        }
        for (i = 0; i < count; i++) {
            if (ev[i].type == EV_KEY) {
                int b = evdev_button(pad, ev[i].code);

                if (b < 0) {
                    continue;
                }
                if (ev[i].value != 0) {
                    pad->keys |= 1u << b;
                    pad->tapped |= 1u << b;
                } else {
                    pad->keys &= ~(1u << b);
                }
            } else if (ev[i].type == EV_ABS) {
                int a = abs_index(ev[i].code);

                if (a >= 0) {
                    pad->value[a] = ev[i].value;
                }
            } else if (ev[i].type == EV_SYN && ev[i].code == SYN_DROPPED) {
                pad_sync(pad);
            }
        }
    }
}

void linux_pads_update(void)
{
    u32 now = platform_ticks();
    int i;

    if (!s_pads_ready) {
        for (i = 0; i < PAD_MAX; i++) {
            s_pads[i].fd = -1;
        }
        s_pads_ready = 1;
        s_pad_scan_at = now - PAD_RESCAN_MS;
    }
    if ((u32)(now - s_pad_scan_at) >= PAD_RESCAN_MS) {
        s_pad_scan_at = now;
        pads_scan();
    }
    for (i = 0; i < PAD_MAX; i++) {
        if (s_pads[i].fd >= 0) {
            pad_read(&s_pads[i]);
        }
    }
}

/* A stick axis to -1 .. 1, 0 inside the device's flat band. */
static float stick(const struct evdev_pad *pad, int code)
{
    int a = abs_index(code);
    const struct input_absinfo *info = &pad->info[a];
    float centre, half, v;

    if (info->maximum <= info->minimum) {
        return 0.0f;
    }
    centre = ((float)info->minimum + (float)info->maximum) / 2.0f;
    half = ((float)info->maximum - (float)info->minimum) / 2.0f;
    v = (float)pad->value[a] - centre;
    if (v >= -(float)info->flat && v <= (float)info->flat) {
        return 0.0f;
    }
    return SLV_CLAMP(v / half, -1.0f, 1.0f);
}

/* A trigger axis to 0 .. 1. */
static float trigger(const struct evdev_pad *pad, int code)
{
    int a = abs_index(code);
    const struct input_absinfo *info = &pad->info[a];
    float v;

    if (info->maximum <= info->minimum) {
        return 0.0f;
    }
    v = ((float)pad->value[a] - (float)info->minimum) / ((float)info->maximum - (float)info->minimum);
    return SLV_CLAMP(v, 0.0f, 1.0f);
}

static s16 to_axis(float v)
{
    v = SLV_CLAMP(v, -1.0f, 1.0f);
    return (s16)(v * 32767.0f);
}

int platform_pad_state(int index, struct pad_state *out)
{
    struct evdev_pad *pad;
    float l2, r2;
    int hx, hy;

    memset(out, 0, sizeof(*out));
    if (index < 0 || index >= PAD_MAX || !s_pads_ready || s_pads[index].fd < 0) {
        return 0;
    }
    pad = &s_pads[index];
    out->connected = 1;
    if (!s_focused) {
        /* Another window has the keyboard: the pad is not ours now. */
        pad->tapped = 0;
        return 1;
    }
    /* A tap shorter than a frame still reaches one poll. */
    out->buttons = pad->keys | pad->tapped;
    pad->tapped = 0;
    hx = pad->value[abs_index(ABS_HAT0X)];
    hy = pad->value[abs_index(ABS_HAT0Y)];
    if (hx < 0) out->buttons |= 1u << PAD_LEFT;
    if (hx > 0) out->buttons |= 1u << PAD_RIGHT;
    if (hy < 0) out->buttons |= 1u << PAD_UP;
    if (hy > 0) out->buttons |= 1u << PAD_DOWN;
    /* evdev's y axes point down, as ours. */
    out->axes[PAD_AXIS_LX] = to_axis(stick(pad, ABS_X));
    out->axes[PAD_AXIS_LY] = to_axis(stick(pad, ABS_Y));
    out->axes[PAD_AXIS_RX] = to_axis(stick(pad, ABS_RX));
    out->axes[PAD_AXIS_RY] = to_axis(stick(pad, ABS_RY));
    /* Some drivers send the triggers as brake and gas. */
    l2 = SLV_MAX(trigger(pad, ABS_Z), trigger(pad, ABS_BRAKE));
    r2 = SLV_MAX(trigger(pad, ABS_RZ), trigger(pad, ABS_GAS));
    out->axes[PAD_AXIS_L2] = to_axis(l2);
    out->axes[PAD_AXIS_R2] = to_axis(r2);
    if (l2 > TRIGGER_PRESSED) out->buttons |= 1u << PAD_L2;
    if (r2 > TRIGGER_PRESSED) out->buttons |= 1u << PAD_R2;
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    /* FF_RUMBLE needs the node opened for writing; not done yet. */
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}
