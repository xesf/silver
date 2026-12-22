/*
 * macos.m - the macOS backend: AppKit, CoreGraphics and GameController.
 * Only frameworks that ship with macOS.
 *
 * Replaces the Win32, DirectDraw, DirectInput and Miles Sound System
 * layer of silver.exe.
 *
 * Audio goes through an AudioQueue of a few short buffers, filled by the
 * engine's own mixer on the queue's thread.
 *
 * The frame is an 8 bit plane drawn through an indexed CoreGraphics colour
 * space, so a palette change costs one colour space and a frame one image.
 * The window keeps the frame's shape (4:3, 16:10 or 16:9, square pixels)
 * and fills the rest with black.
 */

#import <AppKit/AppKit.h>
#import <AudioToolbox/AudioToolbox.h>
#import <GameController/GameController.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/backend.h"

/* ---- state ------------------------------------------------------------ */

@class slv_view;

static NSWindow *s_window;
static slv_view *s_view;
static CGColorSpaceRef s_colorspace;
static u8 s_palette[256 * 3];
static u8 *s_pixels;            /* the frame, width * height, no padding */
static u8 *s_rgbx;              /* a true colour frame, 4 bytes a pixel */
static int s_show_rgbx;         /* 1: s_rgbx is shown */
static int s_width = 640;
static int s_height = 480;
static uint64_t s_start;
static mach_timebase_info_data_t s_timebase;
static int s_system_cursor_hidden;
static int s_want_system_cursor = 1;

#define EVENT_QUEUE_SIZE 256
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head;
static int s_event_tail;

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

/* kVK_* virtual key codes (Carbon's Events.h) to enum key. */
static int mac_key(unsigned short code)
{
    static const short map[128] = {
        [0x00] = 'a', [0x01] = 's', [0x02] = 'd', [0x03] = 'f', [0x04] = 'h',
        [0x05] = 'g', [0x06] = 'z', [0x07] = 'x', [0x08] = 'c', [0x09] = 'v',
        [0x0b] = 'b', [0x0c] = 'q', [0x0d] = 'w', [0x0e] = 'e', [0x0f] = 'r',
        [0x10] = 'y', [0x11] = 't', [0x12] = '1', [0x13] = '2', [0x14] = '3',
        [0x15] = '4', [0x16] = '6', [0x17] = '5', [0x19] = '9', [0x1a] = '7',
        [0x1c] = '8', [0x1d] = '0', [0x1f] = 'o', [0x20] = 'u', [0x22] = 'i',
        [0x23] = 'p', [0x24] = KEY_RETURN, [0x25] = 'l', [0x26] = 'j',
        [0x28] = 'k', [0x2d] = 'n', [0x2e] = 'm', [0x30] = KEY_TAB,
        [0x31] = KEY_SPACE, [0x33] = KEY_BACKSPACE, [0x35] = KEY_ESCAPE,
        [0x37] = KEY_COMMAND, [0x36] = KEY_COMMAND, [0x38] = KEY_SHIFT,
        [0x3c] = KEY_SHIFT, [0x3a] = KEY_ALT, [0x3d] = KEY_ALT,
        [0x3b] = KEY_CONTROL, [0x3e] = KEY_CONTROL, [0x4c] = KEY_RETURN,
        [0x7a] = KEY_F1, [0x78] = KEY_F1 + 1, [0x63] = KEY_F1 + 2,
        [0x76] = KEY_F1 + 3, [0x60] = KEY_F1 + 4, [0x61] = KEY_F1 + 5,
        [0x62] = KEY_F1 + 6, [0x64] = KEY_F1 + 7, [0x65] = KEY_F1 + 8,
        [0x6d] = KEY_F1 + 9, [0x67] = KEY_F1 + 10, [0x6f] = KEY_F1 + 11,
        [0x73] = KEY_HOME, [0x74] = KEY_PAGE_UP, [0x75] = KEY_DELETE,
        [0x77] = KEY_END, [0x79] = KEY_PAGE_DOWN, [0x7b] = KEY_LEFT,
        [0x7c] = KEY_RIGHT, [0x7d] = KEY_DOWN, [0x7e] = KEY_UP,
    };

    return code < 128 ? map[code] : KEY_NONE;
}

static int mac_modifiers(NSEventModifierFlags flags)
{
    int m = 0;

    if (flags & NSEventModifierFlagShift) m |= PLATFORM_MOD_SHIFT;
    if (flags & NSEventModifierFlagControl) m |= PLATFORM_MOD_CONTROL;
    if (flags & NSEventModifierFlagOption) m |= PLATFORM_MOD_ALT;
    if (flags & NSEventModifierFlagCommand) m |= PLATFORM_MOD_COMMAND;
    return m;
}

/* ---- view ------------------------------------------------------------- */

/* The largest rectangle of the frame's shape centred in `bounds`. */
static NSRect frame_rect(NSRect bounds)
{
    CGFloat scale = SLV_MIN(bounds.size.width / s_width, bounds.size.height / s_height);
    CGFloat w = s_width * scale;
    CGFloat h = s_height * scale;

    return NSMakeRect(bounds.origin.x + (bounds.size.width - w) / 2,
                      bounds.origin.y + (bounds.size.height - h) / 2, w, h);
}

static void update_system_cursor(int inside)
{
    int hide = inside && !s_want_system_cursor;

    if (hide && !s_system_cursor_hidden) {
        [NSCursor hide];
        s_system_cursor_hidden = 1;
    } else if (!hide && s_system_cursor_hidden) {
        [NSCursor unhide];
        s_system_cursor_hidden = 0;
    }
}

@interface slv_view : NSView
@end

@implementation slv_view

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { (void)event; return YES; }

- (void)updateTrackingAreas
{
    for (NSTrackingArea *area in self.trackingAreas) {
        [self removeTrackingArea:area];
    }
    [self addTrackingArea:[[NSTrackingArea alloc]
                              initWithRect:self.bounds
                                   options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved
                                           | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                                     owner:self
                                  userInfo:nil]];
    [super updateTrackingAreas];
}

- (void)drawRect:(NSRect)dirty
{
    CGContextRef ctx;
    CGDataProviderRef provider;
    CGImageRef image;
    NSRect fit;

    (void)dirty;
    ctx = [[NSGraphicsContext currentContext] CGContext];
    CGContextSetFillColorWithColor(ctx, CGColorGetConstantColor(kCGColorBlack));
    CGContextFillRect(ctx, NSRectToCGRect(self.bounds));
    if (s_show_rgbx && s_rgbx != NULL) {
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();

        provider = CGDataProviderCreateWithData(NULL, s_rgbx, (size_t)s_width * s_height * 4, NULL);
        image = CGImageCreate((size_t)s_width, (size_t)s_height, 8, 32, (size_t)s_width * 4, rgb,
                              kCGBitmapByteOrderDefault | (CGBitmapInfo)kCGImageAlphaNoneSkipLast, provider,
                              NULL, false, kCGRenderingIntentDefault);
        CGColorSpaceRelease(rgb);
    } else {
        if (s_pixels == NULL || s_colorspace == NULL) {
            return;
        }
        provider = CGDataProviderCreateWithData(NULL, s_pixels, (size_t)s_width * s_height, NULL);
        image = CGImageCreate((size_t)s_width, (size_t)s_height, 8, 8, (size_t)s_width, s_colorspace,
                              kCGBitmapByteOrderDefault, provider, NULL, false,
                              kCGRenderingIntentDefault);
    }
    CGDataProviderRelease(provider);
    if (image == NULL) {
        return;
    }

    /* The view is flipped for top-down mouse coordinates; images draw
     * bottom-up, so undo the flip around the image. */
    fit = frame_rect(self.bounds);
    CGContextSaveGState(ctx);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);
    CGContextTranslateCTM(ctx, 0, self.bounds.size.height);
    CGContextScaleCTM(ctx, 1, -1);
    fit.origin.y = self.bounds.size.height - fit.origin.y - fit.size.height;
    CGContextDrawImage(ctx, NSRectToCGRect(fit), image);
    CGContextRestoreGState(ctx);
    CGImageRelease(image);
}

- (void)keyDown:(NSEvent *)event
{
    int mods = mac_modifiers(event.modifierFlags);
    NSString *chars = event.characters;
    NSUInteger i;

    /* Let the menu take Command+Q and Command+W. */
    if ((mods & PLATFORM_MOD_COMMAND) && [[NSApp mainMenu] performKeyEquivalent:event]) {
        return;
    }
    if (!event.isARepeat) {
        event_push(PLATFORM_EVENT_KEY_DOWN, mac_key(event.keyCode), 0, 0, mods);
    }
    if (!(mods & (PLATFORM_MOD_COMMAND | PLATFORM_MOD_CONTROL))) {
        for (i = 0; i < chars.length; i++) {
            unichar c = [chars characterAtIndex:i];

            /* Printable characters only; the function keys live in
             * Unicode's private use area. */
            if (c >= 0x20 && c != 0x7f && (c < 0xF700 || c > 0xF8FF)) {
                event_push(PLATFORM_EVENT_TEXT, c, 0, 0, mods);
            }
        }
    }
}

- (void)keyUp:(NSEvent *)event
{
    event_push(PLATFORM_EVENT_KEY_UP, mac_key(event.keyCode), 0, 0, mac_modifiers(event.modifierFlags));
}

/* Modifier keys only arrive as flag changes. */
- (void)flagsChanged:(NSEvent *)event
{
    NSEventModifierFlags mask;
    int key = mac_key(event.keyCode);

    switch (key) {
    case KEY_SHIFT: mask = NSEventModifierFlagShift; break;
    case KEY_CONTROL: mask = NSEventModifierFlagControl; break;
    case KEY_ALT: mask = NSEventModifierFlagOption; break;
    case KEY_COMMAND: mask = NSEventModifierFlagCommand; break;
    default: return;
    }
    event_push((event.modifierFlags & mask) ? PLATFORM_EVENT_KEY_DOWN : PLATFORM_EVENT_KEY_UP, key, 0,
               0, mac_modifiers(event.modifierFlags));
}

/* Mouse positions in frame pixels, so the window's size never reaches the
 * game. */
- (void)report:(NSEvent *)event kind:(enum platform_event_kind)kind code:(int)code
{
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSRect fit = frame_rect(self.bounds);
    int x = 0, y = 0;

    if (fit.size.width > 0 && fit.size.height > 0) {
        x = (int)((p.x - fit.origin.x) * s_width / fit.size.width);
        y = (int)((p.y - fit.origin.y) * s_height / fit.size.height);
    }
    x = SLV_CLAMP(x, 0, s_width - 1);
    y = SLV_CLAMP(y, 0, s_height - 1);
    event_push(kind, code, x, y, mac_modifiers(event.modifierFlags));
}

- (void)mouseMoved:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_MOVE code:0]; }
- (void)mouseDragged:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_MOVE code:0]; }
- (void)rightMouseDragged:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_MOVE code:0]; }
- (void)otherMouseDragged:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_MOVE code:0]; }
- (void)mouseDown:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_DOWN code:1]; }
- (void)mouseUp:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_UP code:1]; }
- (void)rightMouseDown:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_DOWN code:2]; }
- (void)rightMouseUp:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_UP code:2]; }
- (void)otherMouseDown:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_DOWN code:3]; }
- (void)otherMouseUp:(NSEvent *)e { [self report:e kind:PLATFORM_EVENT_MOUSE_UP code:3]; }
- (void)mouseEntered:(NSEvent *)e { (void)e; update_system_cursor(1); }
- (void)mouseExited:(NSEvent *)e { (void)e; update_system_cursor(0); }

/* A notch for every whole line; a trackpad's fractions add up. */
- (void)scrollWheel:(NSEvent *)event
{
    static CGFloat sum;

    sum += event.hasPreciseScrollingDeltas ? event.scrollingDeltaY / 10.0 : event.deltaY;
    while (sum >= 1.0 || sum <= -1.0) {
        int notch = sum > 0 ? 1 : -1;

        event_push(PLATFORM_EVENT_MOUSE_WHEEL, notch, 0, 0, 0);
        sum -= notch;
    }
}

@end

/* ---- window delegate -------------------------------------------------- */

@interface slv_delegate : NSObject <NSWindowDelegate, NSApplicationDelegate>
@end

@implementation slv_delegate

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    (void)sender;
    event_push(PLATFORM_EVENT_QUIT, 0, 0, 0, 0);
    return NO; /* the game decides when to close */
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    (void)sender;
    event_push(PLATFORM_EVENT_QUIT, 0, 0, 0, 0);
    return NSTerminateCancel;
}

- (void)windowDidResignKey:(NSNotification *)note
{
    (void)note;
    event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0, 0);
    update_system_cursor(0);
}

@end

static slv_delegate *s_delegate;

static void build_menu(void)
{
    NSMenu *bar = [[NSMenu alloc] init];
    NSMenuItem *app_item = [[NSMenuItem alloc] init];
    NSMenu *app_menu = [[NSMenu alloc] init];
    NSMenuItem *full;

    [bar addItem:app_item];
    full = [app_menu addItemWithTitle:@"Enter Full Screen"
                               action:@selector(toggleFullScreen:)
                        keyEquivalent:@"f"];
    full.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [app_menu addItem:[NSMenuItem separatorItem]];
    [app_menu addItemWithTitle:@"Quit Silver" action:@selector(terminate:) keyEquivalent:@"q"];
    app_item.submenu = app_menu;
    NSApp.mainMenu = bar;
}

/* ---- video ------------------------------------------------------------ */

int platform_video_init(const char *title, int width, int height)
{
    @autoreleasepool {
        NSRect rect;
        NSScreen *screen;
        CGFloat scale = 2;

        mach_timebase_info(&s_timebase);
        s_start = mach_absolute_time();

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        s_delegate = [[slv_delegate alloc] init];
        NSApp.delegate = s_delegate;
        build_menu();
        [NSApp finishLaunching];

        s_width = width;
        s_height = height;
        s_pixels = calloc((size_t)SLV_MAX(width, 1024) * height, 1);

        /* Twice the original size when it fits the screen. */
        screen = [NSScreen mainScreen];
        if (screen != NULL) {
            NSRect visible = screen.visibleFrame;

            while (scale > 1 && (width * scale > visible.size.width || height * scale > visible.size.height - 40)) {
                scale -= 0.5;
            }
        }
        rect = NSMakeRect(0, 0, width * scale, height * scale);
        s_window = [[NSWindow alloc]
            initWithContentRect:rect
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        s_window.title = [NSString stringWithUTF8String:title];
        s_window.delegate = s_delegate;
        s_window.acceptsMouseMovedEvents = YES;
        s_window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
        s_window.contentMinSize = NSMakeSize(320, 240);
        s_view = [[slv_view alloc] initWithFrame:rect];
        s_window.contentView = s_view;
        [s_window makeFirstResponder:s_view];
        [s_window center];
        [s_window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];

        if (@available(macOS 11.3, *)) {
            GCController.shouldMonitorBackgroundEvents = NO;
        }
    }
    return 1;
}

void platform_video_shutdown(void)
{
    update_system_cursor(0);
    if (s_colorspace != NULL) {
        CGColorSpaceRelease(s_colorspace);
        s_colorspace = NULL;
    }
    [s_window orderOut:nil];
    s_window = nil;
    s_view = nil;
    free(s_pixels);
    s_pixels = NULL;
    free(s_rgbx);
    s_rgbx = NULL;
}

void platform_video_set_mode(int width, int height)
{
    u8 *pixels = calloc((size_t)width * height, 1);

    if (pixels == NULL) {
        return;
    }
    free(s_pixels);
    s_pixels = pixels;
    free(s_rgbx);                   /* made again at the new size */
    s_rgbx = NULL;
    s_width = width;
    s_height = height;
    [s_view setNeedsDisplay:YES];
}

void platform_video_present(const u8 *pixels, int pitch)
{
    int y;

    if (s_pixels == NULL) {
        return;
    }
    for (y = 0; y < s_height; y++) {
        memcpy(s_pixels + (size_t)y * s_width, pixels + (size_t)y * pitch, (size_t)s_width);
    }
    s_show_rgbx = 0;
    @autoreleasepool {
        [s_view setNeedsDisplay:YES];
        [s_view displayIfNeeded];
    }
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    int y;

    if (s_pixels == NULL) {
        return;
    }
    if (s_rgbx == NULL) {
        s_rgbx = malloc((size_t)SLV_MAX(s_width, 1024) * s_height * 4);
        if (s_rgbx == NULL) {
            return;
        }
    }
    for (y = 0; y < s_height; y++) {
        memcpy(s_rgbx + (size_t)y * s_width * 4, rgbx + (size_t)y * pitch, (size_t)s_width * 4);
    }
    s_show_rgbx = 1;
    @autoreleasepool {
        [s_view setNeedsDisplay:YES];
        [s_view displayIfNeeded];
    }
}

void platform_video_set_palette(const u8 *rgb)
{
    CGColorSpaceRef base = CGColorSpaceCreateDeviceRGB();

    memcpy(s_palette, rgb, sizeof(s_palette));
    if (s_colorspace != NULL) {
        CGColorSpaceRelease(s_colorspace);
    }
    s_colorspace = CGColorSpaceCreateIndexed(base, 255, s_palette);
    CGColorSpaceRelease(base);
}

void platform_display_size(int *width, int *height)
{
    /* The window takes the output's shape (16:10 or 16:9). */
    *width = 0;
    *height = 0;
}

void platform_video_toggle_fullscreen(void)
{
    [s_window toggleFullScreen:nil];
}

int platform_video_is_fullscreen(void)
{
    return s_window != nil && (s_window.styleMask & NSWindowStyleMaskFullScreen) != 0;
}

void platform_show_system_cursor(int show)
{
    NSPoint p;

    if (s_want_system_cursor == show) {
        return;
    }
    s_want_system_cursor = show;
    p = [s_view convertPoint:[s_window mouseLocationOutsideOfEventStream] fromView:nil];
    update_system_cursor(s_window.isKeyWindow && NSPointInRect(p, s_view.bounds));
}

/* ---- events ----------------------------------------------------------- */

int platform_poll_event(struct platform_event *out)
{
    if (s_event_head == s_event_tail) {
        @autoreleasepool {
            NSEvent *event;

            while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                               untilDate:[NSDate distantPast]
                                                  inMode:NSDefaultRunLoopMode
                                                 dequeue:YES])
                   != nil) {
                [NSApp sendEvent:event];
            }
        }
    }
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

/* ---- gamepads --------------------------------------------------------- */

static s16 axis(float v)
{
    v = SLV_CLAMP(v, -1.0f, 1.0f);
    return (s16)(v * 32767.0f);
}

int platform_pad_state(int index, struct pad_state *out)
{
    NSArray<GCController *> *controllers;
    GCExtendedGamepad *pad = nil;
    int found = 0;

    memset(out, 0, sizeof(*out));
    controllers = [GCController controllers];
    /* The index counts only controllers with a full gamepad profile. */
    for (GCController *c in controllers) {
        if (c.extendedGamepad != nil) {
            if (found == index) {
                pad = c.extendedGamepad;
                break;
            }
            found++;
        }
    }
    if (pad == nil) {
        return 0;
    }

#define BUTTON(b, flag) if ((b) != nil && (b).isPressed) out->buttons |= 1u << (flag)
    BUTTON(pad.buttonA, PAD_A);
    BUTTON(pad.buttonB, PAD_B);
    BUTTON(pad.buttonX, PAD_X);
    BUTTON(pad.buttonY, PAD_Y);
    BUTTON(pad.leftShoulder, PAD_L1);
    BUTTON(pad.rightShoulder, PAD_R1);
    BUTTON(pad.leftTrigger, PAD_L2);
    BUTTON(pad.rightTrigger, PAD_R2);
    BUTTON(pad.leftThumbstickButton, PAD_L3);
    BUTTON(pad.rightThumbstickButton, PAD_R3);
    BUTTON(pad.buttonMenu, PAD_START);
    BUTTON(pad.buttonOptions, PAD_SELECT);
    BUTTON(pad.dpad.up, PAD_UP);
    BUTTON(pad.dpad.down, PAD_DOWN);
    BUTTON(pad.dpad.left, PAD_LEFT);
    BUTTON(pad.dpad.right, PAD_RIGHT);
#undef BUTTON

    /* GameController's y axes point up; ours point down, like the screen. */
    out->axes[PAD_AXIS_LX] = axis(pad.leftThumbstick.xAxis.value);
    out->axes[PAD_AXIS_LY] = axis(-pad.leftThumbstick.yAxis.value);
    out->axes[PAD_AXIS_RX] = axis(pad.rightThumbstick.xAxis.value);
    out->axes[PAD_AXIS_RY] = axis(-pad.rightThumbstick.yAxis.value);
    out->axes[PAD_AXIS_L2] = axis(pad.leftTrigger.value);
    out->axes[PAD_AXIS_R2] = axis(pad.rightTrigger.value);
    out->connected = 1;
    return 1;
}

void platform_pad_rumble(int index, float low, float high, int ms)
{
    /* GCController haptics need CoreHaptics patterns; not done yet. */
    (void)index;
    (void)low;
    (void)high;
    (void)ms;
}

/* ---- audio ------------------------------------------------------------ */

enum { AUDIO_BUFFERS = 3, AUDIO_FRAMES = 1024 };

static AudioQueueRef s_audio_queue;
static platform_audio_fn s_audio_fn;
static void *s_audio_user;
static pthread_mutex_t s_audio_mutex = PTHREAD_MUTEX_INITIALIZER;

static void audio_fill(void *user, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
    (void)user;
    pthread_mutex_lock(&s_audio_mutex);
    s_audio_fn((s16 *)buffer->mAudioData, AUDIO_FRAMES, s_audio_user);
    pthread_mutex_unlock(&s_audio_mutex);
    buffer->mAudioDataByteSize = AUDIO_FRAMES * 4;
    AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    AudioStreamBasicDescription format;
    int i;

    if (s_audio_queue != NULL) {
        return 1;
    }
    memset(&format, 0, sizeof(format));
    format.mSampleRate = rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    format.mBytesPerPacket = 4;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 4;
    format.mChannelsPerFrame = 2;
    format.mBitsPerChannel = 16;
    s_audio_fn = fn;
    s_audio_user = user;
    if (AudioQueueNewOutput(&format, audio_fill, NULL, NULL, NULL, 0, &s_audio_queue) != noErr) {
        s_audio_queue = NULL;
        return 0;
    }
    for (i = 0; i < AUDIO_BUFFERS; i++) {
        AudioQueueBufferRef buffer;

        if (AudioQueueAllocateBuffer(s_audio_queue, AUDIO_FRAMES * 4, &buffer) == noErr) {
            audio_fill(NULL, s_audio_queue, buffer);
        }
    }
    if (AudioQueueStart(s_audio_queue, NULL) != noErr) {
        AudioQueueDispose(s_audio_queue, true);
        s_audio_queue = NULL;
        return 0;
    }
    return 1;
}

void platform_audio_close(void)
{
    if (s_audio_queue != NULL) {
        AudioQueueStop(s_audio_queue, true);
        AudioQueueDispose(s_audio_queue, true);
        s_audio_queue = NULL;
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
    uint64_t elapsed = mach_absolute_time() - s_start;

    return (u32)(elapsed * s_timebase.numer / s_timebase.denom / 1000000u);
}

void platform_delay(u32 ms)
{
    usleep(ms * 1000u);
}

/* ---- files and messages ----------------------------------------------- */

int backend_data_dir_candidates(char paths[][1024], int max)
{
    int count = 0;
    char exe[1024];
    uint32_t size = sizeof(exe);

    @autoreleasepool {
        NSString *resources = [[NSBundle mainBundle] resourcePath];

        if (resources != nil && count < max) {
            snprintf(paths[count++], 1024, "%s/data", resources.fileSystemRepresentation);
        }
    }
    if (_NSGetExecutablePath(exe, &size) == 0 && count < max) {
        char *slash = strrchr(exe, '/');

        if (slash != NULL) {
            *slash = 0;
        }
        snprintf(paths[count++], 1024, "%s/data", exe);
    }
    return count;
}

int backend_store_data_dirs(char paths[][1024], int max)
{
    int count = 0;

    /* The Steam release for macOS keeps the data in its app bundle. */
    @autoreleasepool {
        NSString *steam = [NSHomeDirectory() stringByAppendingPathComponent:
            @"Library/Application Support/Steam/steamapps/common/Silver/Silver.app/Contents/Resources"];

        if (count < max) {
            snprintf(paths[count++], 1024, "%s", steam.fileSystemRepresentation);
        }
    }
    return count;
}

void backend_user_data_dir(char *out, size_t size)
{
    @autoreleasepool {
        NSArray<NSString *> *dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory,
                                                                         NSUserDomainMask, YES);

        if (dirs.count > 0) {
            snprintf(out, size, "%s", dirs[0].fileSystemRepresentation);
        } else {
            snprintf(out, size, ".");
        }
    }
}

void platform_error_box(const char *title, const char *message)
{
    @autoreleasepool {
        NSAlert *alert;

        /* A fatal error can come before the window exists. */
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        alert = [[NSAlert alloc] init];
        alert.messageText = [NSString stringWithUTF8String:title];
        alert.informativeText = [NSString stringWithUTF8String:message];
        alert.alertStyle = NSAlertStyleCritical;
        [alert runModal];
    }
}

int platform_ctrl_is_taken(void)
{
    return 1;
}
