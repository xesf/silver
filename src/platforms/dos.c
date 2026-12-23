/*
 * dos.c - MS-DOS backend, 32 bit protected mode (Open Watcom, DOS/32A),
 * after ../dke's.
 *
 *   video  a 640 x 480 VESA 2.0 mode with a linear frame buffer and 256
 *          colours, as the frame; movies through dither.h
 *   input  an INT 9 handler (set 1 scan codes) and the INT 33h mouse
 *   time   the PIT at 1000 Hz, chained to the BIOS's clock
 *   sound  a Sound Blaster 16 (the BLASTER variable), 44100 Hz stereo: its
 *          interrupt fills the DMA buffer from a ring. There are no
 *          threads: the ring is filled in platform_poll_event and
 *          platform_delay
 *   files  data and saves next to SILVER.EXE
 */

#include <conio.h>
#include <ctype.h>
#include <direct.h>
#include <dos.h>
#include <errno.h>
#include <i86.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platforms/backend.h"
#include "platforms/dither.h"

#define SCREEN_W 640
#define SCREEN_H 480

int slv_main(int argc, char **argv);

/* ---- real mode calls through DPMI ----------------------------------------- */

#pragma pack(push, 1)
struct real_registers {
    u32 edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    u16 flags, es, ds, fs, gs, ip, cs, sp, ss;
};
#pragma pack(pop)

/* The VBE mode information block. */
#define VBE_ATTRIBUTES 0
#define VBE_PITCH 16
#define VBE_WIDTH 18
#define VBE_HEIGHT 20
#define VBE_BITS 25
#define VBE_MODEL 27
#define VBE_ADDRESS 40
#define VBE_USABLE 0x91         /* supported, graphics, a linear frame buffer */
#define VBE_PACKED 4
#define VBE_OK 0x004F

/* Memory below 1 MB, for the BIOS and the DMA controller. */
static u8 *dos_alloc(u32 bytes, u16 *segment)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.w.ax = 0x0100;
    r.w.bx = (unsigned short)((bytes + 15) >> 4);
    int386(0x31, &r, &r);
    if (r.w.cflag) {
        return NULL;
    }
    if (segment != NULL) {
        *segment = r.w.ax;
    }
    return (u8 *)((u32)r.w.ax << 4);
}

static void real_int(int n, struct real_registers *regs)
{
    union REGS r;
    struct SREGS s;

    memset(&r, 0, sizeof(r));
    segread(&s);
    r.w.ax = 0x0300;
    r.w.bx = (unsigned short)n;
    r.x.edi = (u32)regs;
    int386x(0x31, &r, &r, &s);
}

static u8 *map_physical(u32 address, u32 bytes)
{
    union REGS r;

    memset(&r, 0, sizeof(r));
    r.w.ax = 0x0800;
    r.w.bx = (unsigned short)(address >> 16);
    r.w.cx = (unsigned short)address;
    r.w.si = (unsigned short)(bytes >> 16);
    r.w.di = (unsigned short)bytes;
    int386(0x31, &r, &r);
    return r.w.cflag ? NULL : (u8 *)((u32)r.w.bx << 16 | r.w.cx);
}

/* ---- the keyboard's and the timer's interrupts ------------------------------ */

#define SCANS_MAX 64

static volatile u8 s_scan[SCANS_MAX], s_scan_extended[SCANS_MAX];
static volatile int s_scan_head, s_scan_tail, s_extended;
static void (__interrupt __far *s_old_keyboard)(void);

static void __interrupt __far keyboard_handler(void)
{
    int code = inp(0x60);

    if (code == 0xE0) {
        s_extended = 1;
    } else {
        int next = (s_scan_tail + 1) % SCANS_MAX;

        if (next != s_scan_head) {
            s_scan[s_scan_tail] = (u8)code;
            s_scan_extended[s_scan_tail] = (u8)s_extended;
            s_scan_tail = next;
        }
        s_extended = 0;
    }
    outp(0x20, 0x20);
}

#define PIT_HZ 1193182
#define TIMER_HZ 1000

static void (__interrupt __far *s_old_timer)(void);
static volatile u32 s_ticks, s_bios_count;

static void __interrupt __far timer_handler(void)
{
    s_ticks++;
    s_bios_count += PIT_HZ / TIMER_HZ;
    if (s_bios_count >= 65536) {
        s_bios_count -= 65536;
        _chain_intr(s_old_timer);       /* the BIOS's clock keeps its 18.2 Hz */
    }
    outp(0x20, 0x20);
}

static void audio_step(void);

u32 platform_ticks(void)
{
    return s_ticks;
}

void platform_delay(u32 ms)
{
    u32 end = s_ticks + ms;

    do {
        audio_step();
    } while ((s32)(s_ticks - end) < 0);
}

/* ---- video ------------------------------------------------------------------- */

static u8 *s_screen;                    /* the card's memory */
static u8 *s_shown;                     /* what is on it */
static int s_pitch, s_video_on, s_mouse;
static int s_width = SCREEN_W, s_height = SCREEN_H;
static u8 s_palette[256 * 3];
static int s_palette_changed;

static void restore(void)
{
    if (s_old_keyboard != NULL) {
        _dos_setvect(0x09, s_old_keyboard);
        s_old_keyboard = NULL;
    }
    platform_audio_close();
    if (s_old_timer != NULL) {
        _disable();
        outp(0x43, 0x36);
        outp(0x40, 0);
        outp(0x40, 0);
        _dos_setvect(0x08, s_old_timer);
        _enable();
        s_old_timer = NULL;
    }
    if (s_video_on) {
        union REGS r;

        memset(&r, 0, sizeof(r));
        r.w.ax = 0x0003;
        int386(0x10, &r, &r);
        s_video_on = 0;
    }
}

/* The number of the 640 x 480 mode with 256 colours, or -1. */
static int find_mode(u32 *address)
{
    struct real_registers regs;
    u16 segment, modes[256];
    u8 *low = dos_alloc(1024, &segment), *mode;
    int n = 0, i;

    if (low == NULL) {
        return -1;
    }
    memset(low, 0, 1024);
    memcpy(low, "VBE2", 4);
    memset(&regs, 0, sizeof(regs));
    regs.eax = 0x4F00;
    regs.es = segment;
    real_int(0x10, &regs);
    if ((regs.eax & 0xFFFF) != VBE_OK || memcmp(low, "VESA", 4) != 0) {
        return -1;
    }
    mode = (u8 *)(((u32)rd_u16(low + 16) << 4) + rd_u16(low + 14));
    while (n < 256 && rd_u16(mode + n * 2) != 0xFFFF) {
        modes[n] = rd_u16(mode + n * 2);
        n++;
    }
    mode = low + 512;
    for (i = 0; i < n; i++) {
        memset(mode, 0, 256);
        memset(&regs, 0, sizeof(regs));
        regs.eax = 0x4F01;
        regs.ecx = modes[i];
        regs.es = (u16)(segment + 32);
        real_int(0x10, &regs);
        if ((regs.eax & 0xFFFF) == VBE_OK && (rd_u16(mode + VBE_ATTRIBUTES) & VBE_USABLE) == VBE_USABLE
            && rd_u16(mode + VBE_WIDTH) == SCREEN_W && rd_u16(mode + VBE_HEIGHT) == SCREEN_H
            && mode[VBE_BITS] == 8 && mode[VBE_MODEL] == VBE_PACKED) {
            s_pitch = rd_u16(mode + VBE_PITCH);
            *address = rd_u32(mode + VBE_ADDRESS);
            return modes[i];
        }
    }
    return -1;
}

int platform_video_init(const char *title, int width, int height)
{
    struct real_registers regs;
    union REGS r;
    u32 address = 0;
    int mode = find_mode(&address);

    (void)title;
    platform_video_set_mode(width, height);
    s_shown = calloc(SCREEN_W, SCREEN_H);
    if (mode < 0) {
        fprintf(stderr, "Silver needs a VESA 2.0 video BIOS with a 640 x 480 mode of 256 colours.\n"
                        "On an older card, load a VESA driver such as UNIVBE first.\n");
        return 0;
    }
    s_screen = map_physical(address, (u32)s_pitch * SCREEN_H);
    if (s_screen == NULL || s_shown == NULL) {
        return 0;
    }
    memset(&regs, 0, sizeof(regs));
    regs.eax = 0x4F02;
    regs.ebx = (u32)mode | 0x4000;      /* the linear frame buffer */
    real_int(0x10, &regs);
    if ((regs.eax & 0xFFFF) != VBE_OK) {
        return 0;
    }
    s_video_on = 1;
    memset(s_screen, 0, (size_t)s_pitch * SCREEN_H);
    atexit(restore);

    memset(&r, 0, sizeof(r));           /* the mouse: reset, then its range */
    int386(0x33, &r, &r);
    s_mouse = r.w.ax == 0xFFFF;
    if (s_mouse) {
        memset(&r, 0, sizeof(r));
        r.w.ax = 7;
        r.w.dx = SCREEN_W - 1;
        int386(0x33, &r, &r);
        memset(&r, 0, sizeof(r));
        r.w.ax = 8;
        r.w.dx = SCREEN_H - 1;
        int386(0x33, &r, &r);
    }
    s_old_keyboard = _dos_getvect(0x09);
    _dos_setvect(0x09, keyboard_handler);
    s_old_timer = _dos_getvect(0x08);
    _disable();
    _dos_setvect(0x08, timer_handler);
    outp(0x43, 0x36);
    outp(0x40, (PIT_HZ / TIMER_HZ) & 0xFF);
    outp(0x40, (PIT_HZ / TIMER_HZ) >> 8);
    _enable();
    return 1;
}

void platform_video_shutdown(void)
{
    restore();
    free(s_shown);
    s_shown = NULL;
}

/* The screen has one size: a wider frame shows its middle. */
void platform_video_set_mode(int width, int height)
{
    s_width = width;
    s_height = height;
}

void platform_display_size(int *width, int *height)
{
    *width = 0;
    *height = 0;
}

void platform_video_set_palette(const u8 *rgb)
{
    if (memcmp(s_palette, rgb, sizeof(s_palette)) != 0) {
        memcpy(s_palette, rgb, sizeof(s_palette));
        s_palette_changed = 1;
    }
}

static void write_palette(const u8 *rgb)
{
    int i;

    outp(0x3C8, 0);
    for (i = 0; i < 256 * 3; i++) {
        outp(0x3C9, rgb[i] >> 2);
    }
}

/* A row to the card, only when it differs from what is there. */
static void show_row(int y, const u8 *row, int width)
{
    u8 *shown = s_shown + y * SCREEN_W;
    int from = SLV_MAX(width - SCREEN_W, 0) / 2, at = SLV_MAX(SCREEN_W - width, 0) / 2;
    int n = SLV_MIN(width, SCREEN_W);

    if (memcmp(shown + at, row + from, (size_t)n) != 0) {
        memcpy(shown + at, row + from, (size_t)n);
        memcpy(s_screen + y * s_pitch + at, row + from, (size_t)n);
    }
}

void platform_video_present(const u8 *pixels, int pitch)
{
    int y;

    if (!s_video_on) {
        return;
    }
    if (s_palette_changed) {
        write_palette(s_palette);
        s_palette_changed = 0;
    }
    for (y = 0; y < SLV_MIN(s_height, SCREEN_H); y++) {
        show_row(y, pixels + y * pitch, s_width);
    }
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    static u8 movie[256 * 3], rows[4 * 864];
    int y, i;

    if (!s_video_on || s_width > 864) {
        return;
    }
    if (movie[3 * 251] == 0) {
        dither_palette(movie);
    }
    if (!s_palette_changed) {
        write_palette(movie);
        s_palette_changed = 1;          /* the game's comes back with its next frame */
    }
    /* Four rows at a time: the dither's pattern is four high. */
    for (y = 0; y < SLV_MIN(s_height, SCREEN_H); y += 4) {
        int n = SLV_MIN(4, s_height - y);

        dither_frame(rgbx + y * pitch, pitch, s_width, n, rows);
        for (i = 0; i < n; i++) {
            show_row(y + i, rows + i * s_width, s_width);
        }
    }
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

/* ---- input ------------------------------------------------------------------------ */

#define EVENTS_MAX 64

static struct platform_event s_events[EVENTS_MAX];
static int s_event_head, s_event_tail;
static int s_modifiers;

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
    s_events[s_event_tail].modifiers = s_modifiers;
    s_event_tail = next;
}

/* Set 1 scan codes up to the space bar, a US keyboard. */
static const char SCAN_PLAIN[] = "\0\0331234567890-=\010\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static const char SCAN_SHIFT[] = "\0\033!@#$%^&*()_+\010\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

static int scan_key(int code)
{
    switch (code) {
    case 0x01: return KEY_ESCAPE;
    case 0x0E: return KEY_BACKSPACE;
    case 0x0F: return KEY_TAB;
    case 0x1C: return KEY_RETURN;
    case 0x1D: return KEY_CONTROL;
    case 0x2A: case 0x36: return KEY_SHIFT;
    case 0x38: return KEY_ALT;
    case 0x39: return KEY_SPACE;
    case 0x47: return KEY_HOME;
    case 0x48: return KEY_UP;
    case 0x49: return KEY_PAGE_UP;
    case 0x4B: return KEY_LEFT;
    case 0x4D: return KEY_RIGHT;
    case 0x4F: return KEY_END;
    case 0x50: return KEY_DOWN;
    case 0x51: return KEY_PAGE_DOWN;
    case 0x53: return KEY_DELETE;
    case 0x57: return KEY_F1 + 10;
    case 0x58: return KEY_F1 + 11;
    default: break;
    }
    if (code >= 0x3B && code <= 0x44) {
        return KEY_F1 + code - 0x3B;
    }
    if (code < 0x39 && isalnum((unsigned char)SCAN_PLAIN[code])) {
        return SCAN_PLAIN[code];
    }
    return KEY_NONE;
}

static void read_keyboard(void)
{
    static u8 held[128];

    while (s_scan_head != s_scan_tail) {
        int code = s_scan[s_scan_head] & 0x7F, up = s_scan[s_scan_head] & 0x80, key;
        int extended = s_scan_extended[s_scan_head], bit;

        s_scan_head = (s_scan_head + 1) % SCANS_MAX;
        if (extended && (code == 0x2A || code == 0x36)) {
            continue;                   /* the Shift the arrows send with them */
        }
        key = scan_key(code);
        bit = key == KEY_SHIFT ? PLATFORM_MOD_SHIFT : key == KEY_CONTROL ? PLATFORM_MOD_CONTROL
              : key == KEY_ALT ? PLATFORM_MOD_ALT : 0;
        s_modifiers = up ? s_modifiers & ~bit : s_modifiers | bit;
        if (key != KEY_NONE && (up || !held[code])) {
            event_push(up ? PLATFORM_EVENT_KEY_UP : PLATFORM_EVENT_KEY_DOWN, key, 0, 0);
        }
        held[code] = (u8)!up;
        if (!up && !extended && code <= 0x39 && !(s_modifiers & (PLATFORM_MOD_CONTROL | PLATFORM_MOD_ALT))) {
            int c = (s_modifiers & PLATFORM_MOD_SHIFT ? SCAN_SHIFT : SCAN_PLAIN)[code];

            if (c >= ' ') {
                event_push(PLATFORM_EVENT_TEXT, c, 0, 0);
            }
        }
    }
}

static void read_mouse(void)
{
    static int x = -1, y = -1, was;
    union REGS r;
    int b, fx, fy;

    memset(&r, 0, sizeof(r));
    r.w.ax = 3;
    int386(0x33, &r, &r);
    fx = r.w.cx + (s_width - SCREEN_W) / 2;
    fy = r.w.dx;
    if (x < 0) {                        /* the first place is not a move */
        x = fx;
        y = fy;
    }
    if (fx != x || fy != y) {
        x = fx;
        y = fy;
        event_push(PLATFORM_EVENT_MOUSE_MOVE, 0, x, y);
    }
    for (b = 0; b < 3; b++) {
        if ((r.w.bx ^ was) & 1 << b) {
            event_push(r.w.bx & 1 << b ? PLATFORM_EVENT_MOUSE_DOWN : PLATFORM_EVENT_MOUSE_UP, b + 1, x, y);
        }
    }
    was = r.w.bx & 7;
}

int platform_poll_event(struct platform_event *out)
{
    if (s_event_head == s_event_tail) {
        audio_step();
        read_keyboard();
        if (s_mouse) {
            read_mouse();
        }
    }
    if (s_event_head == s_event_tail) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENTS_MAX;
    return 1;
}

int platform_pad_state(int index, struct pad_state *out)
{
    (void)index;
    memset(out, 0, sizeof(*out));
    return 0;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}

/* ---- the Sound Blaster 16 --------------------------------------------------------- */

#define DMA_FRAMES 1024                 /* in each half of the buffer */
#define DMA_BYTES (DMA_FRAMES * 4 * 2)
#define RING_FRAMES (1 << 13)           /* 0.19 s */

static u32 s_ring[RING_FRAMES];         /* a frame is two s16 */
static volatile int s_ring_r, s_ring_w;
static u32 *s_dma;                      /* below 1 MB */
static volatile int s_dma_half;
static int s_sb, s_irq, s_channel;
static void (__interrupt __far *s_old_sound)(void);
static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static int s_audio_locked;

static void dsp_write(int v)
{
    int tries = 0xFFFF;

    while ((inp(s_sb + 0xC) & 0x80) && --tries > 0) {
    }
    outp(s_sb + 0xC, v);
}

static int dsp_read(void)
{
    int tries;

    for (tries = 0; tries < 0xFFFF && !(inp(s_sb + 0xE) & 0x80); tries++) {
    }
    return inp(s_sb + 0xA);
}

static int dsp_reset(void)
{
    int i;

    outp(s_sb + 6, 1);
    for (i = 0; i < 1000; i++) {        /* some microseconds each */
        inp(s_sb + 6);
    }
    outp(s_sb + 6, 0);
    for (i = 0; i < 1000; i++) {
        if ((inp(s_sb + 0xE) & 0x80) && inp(s_sb + 0xA) == 0xAA) {
            return 1;
        }
    }
    return 0;
}

/* The card has played one half: fill it again. */
static void __interrupt __far sound_handler(void)
{
    u32 *out = s_dma + s_dma_half * DMA_FRAMES;
    int i, r = s_ring_r, w = s_ring_w;

    inp(s_sb + 0xF);                    /* seen: a 16 bit transfer */
    for (i = 0; i < DMA_FRAMES; i++) {
        if (r != w) {
            out[i] = s_ring[r];
            r = (r + 1) & (RING_FRAMES - 1);
        } else {
            out[i] = 0;
        }
    }
    s_ring_r = r;
    s_dma_half ^= 1;
    if (s_irq >= 8) {
        outp(0xA0, 0x20);
    }
    outp(0x20, 0x20);
}

/* Fills the ring's free part, up to its end. */
static void audio_step(void)
{
    int room, w = s_ring_w;

    if (s_dma == NULL || s_audio_locked) {
        return;
    }
    room = RING_FRAMES - 1 - ((w - s_ring_r) & (RING_FRAMES - 1));
    if (room < 512) {
        return;
    }
    room = SLV_MIN(SLV_MIN(room, RING_FRAMES - w), 1024);
    s_audio_fn((s16 *)(s_ring + w), room, s_audio_user);
    s_ring_w = (w + room) & (RING_FRAMES - 1);
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    static const u8 PAGE_PORT[4] = { 0x8F, 0x8B, 0x89, 0x8A };
    const char *env = getenv("BLASTER");
    u32 address, words = DMA_BYTES / 2;
    int ch, vector, mask;

    if (s_dma != NULL) {
        return 1;
    }
    if (env == NULL) {
        return 0;
    }
    s_audio_fn = fn;
    s_audio_user = user;
    s_sb = 0x220;
    s_irq = 5;
    s_channel = 5;
    for (; *env != 0; env++) {
        switch (toupper((unsigned char)*env)) {
        case 'A': s_sb = (int)strtol(env + 1, NULL, 16); break;
        case 'I': s_irq = atoi(env + 1); break;
        case 'H': s_channel = atoi(env + 1); break;
        default: break;
        }
    }
    if (!dsp_reset()) {
        return 0;
    }
    dsp_write(0xE1);                    /* the version: 4 is a Sound Blaster 16 */
    ch = dsp_read();
    dsp_read();
    if (ch < 4) {
        return 0;
    }
    address = (u32)dos_alloc(DMA_BYTES * 2, NULL);
    if (address == 0) {
        return 0;
    }
    /* A 16 bit transfer cannot cross a border of 128 KB. */
    if ((address & 0x1FFFF) + DMA_BYTES > 0x20000) {
        address = (address + 0x1FFFF) & ~0x1FFFFu;
    }
    memset((void *)address, 0, DMA_BYTES);
    s_dma = (u32 *)address;
    s_dma_half = 0;

    vector = s_irq < 8 ? 0x08 + s_irq : 0x70 + s_irq - 8;
    s_old_sound = _dos_getvect(vector);
    _dos_setvect(vector, sound_handler);
    mask = s_irq < 8 ? 0x21 : 0xA1;
    outp(mask, inp(mask) & ~(1 << (s_irq & 7)));

    ch = s_channel & 3;
    outp(0xD4, 4 | ch);
    outp(0xD8, 0);
    outp(0xD6, 0x58 | ch);              /* single, again and again, memory to card */
    outp(0xC0 + ch * 4, (address >> 1) & 0xFF);
    outp(0xC0 + ch * 4, (address >> 9) & 0xFF);
    outp(PAGE_PORT[ch], (address >> 16) & 0xFE);
    outp(0xC2 + ch * 4, (words - 1) & 0xFF);
    outp(0xC2 + ch * 4, (words - 1) >> 8);
    outp(0xD4, ch);

    dsp_write(0x41);                    /* the output's rate */
    dsp_write(rate >> 8);
    dsp_write(rate & 0xFF);
    dsp_write(0xB6);                    /* 16 bit, again and again */
    dsp_write(0x30);                    /* stereo, signed */
    dsp_write((DMA_FRAMES * 2 - 1) & 0xFF);
    dsp_write((DMA_FRAMES * 2 - 1) >> 8);
    return 1;
}

void platform_audio_close(void)
{
    int mask;

    if (s_dma == NULL) {
        return;
    }
    dsp_write(0xD9);                    /* no more after this half */
    dsp_reset();
    outp(0xD4, 4 | (s_channel & 3));
    mask = s_irq < 8 ? 0x21 : 0xA1;
    outp(mask, inp(mask) | 1 << (s_irq & 7));
    _dos_setvect(s_irq < 8 ? 0x08 + s_irq : 0x70 + s_irq - 8, s_old_sound);
    s_dma = NULL;
}

void platform_audio_lock(void)
{
    s_audio_locked = 1;
}

void platform_audio_unlock(void)
{
    s_audio_locked = 0;
}

/* ---- files and messages ------------------------------------------------------------- */

/* DOS ignores case. */
int backend_find_in_dir(const char *dir, const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s/%s", dir, name);
    return access(out, F_OK) == 0;
}

int backend_make_dir(const char *path)
{
    return mkdir(path) == 0 || access(path, F_OK) == 0;
}

int backend_list_dir(const char *dir, platform_dir_fn fn, void *user)
{
    DIR *d = opendir(dir);
    struct dirent *entry;

    if (d == NULL) {
        return 0;
    }
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] != '.') {
            fn(entry->d_name, (entry->d_attr & _A_SUBDIR) != 0, user);
        }
    }
    closedir(d);
    return 1;
}

static char s_folder[_MAX_PATH] = ".";  /* SILVER.EXE's */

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
    return "in a folder named DATA next to SILVER.EXE";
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
    restore();
    printf("%s: %s\n", title, message);
}

int main(int argc, char **argv)
{
    char *slash;

    if (argc > 0 && strlen(argv[0]) < sizeof(s_folder)) {
        strcpy(s_folder, argv[0]);
        for (slash = s_folder; *slash != 0; slash++) {
            if (*slash == '\\') {
                *slash = '/';
            }
        }
        slash = strrchr(s_folder, '/');
        if (slash != NULL) {
            *slash = 0;
        } else {
            strcpy(s_folder, ".");
        }
    }
    return slv_main(argc, argv);
}
