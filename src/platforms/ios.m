/*
 * ios.m - the iOS and iPadOS backend: UIKit, Metal, GameController and
 * AudioToolbox. Only frameworks that ship with the system. After ../aitd's.
 *
 *   video   the frame, as 32 bit colour, in a Metal texture; the shader
 *           scales it by area, as scale.c does, keeping its shape, with
 *           black bars
 *   input   the touch screen as touches (one finger clicks, a second makes
 *           it a right click); a small button for Back (hold it for the
 *           view toggle), as an iPhone has no such key; a hardware
 *           keyboard; the gamepads in apple.m
 *   sound   apple.m's AudioQueue, paused with the app
 *
 * UIKit owns the main thread, so the engine runs on a thread of its own:
 * main.c's main, built as slv_main, started when the game's files are
 * there. While the app is not active the engine's thread waits in the next
 * platform call it makes (wait_active): nothing runs, nothing is sent to
 * the GPU, the clock stands still, and a save being written is finished
 * first.
 *
 * The game's files go in the app's Documents folder, which the Files app
 * and the Finder show; the saves and settings in Library/Application
 * Support/Silver.
 */

#import <AVFoundation/AVFoundation.h>
#import <GameController/GameController.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>
#include <mach/mach_time.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/apple.h"
#include "platforms/backend.h"
#include "platforms/scale.h"

int slv_main(int argc, char **argv);

@class slv_controller;

enum {
    ENGINE_STACK = 8 * 1024 * 1024, /* as a main thread's */
    TOUCHES = 10,
    FRAMES = 3                      /* in flight to the GPU */
};

static int s_argc;
static char **s_argv;
static slv_controller *s_controller;    /* outlives its window's scene */

/* ---- events ----------------------------------------------------------- */

/* s_lock guards what the main thread and the engine's share: the events
 * and the sizes. */
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

#define EVENT_QUEUE_SIZE 256
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head, s_event_tail;

static void event_push(enum platform_event_kind kind, int code, int x, int y, int modifiers)
{
    int next;

    pthread_mutex_lock(&s_lock);
    next = (s_event_tail + 1) % EVENT_QUEUE_SIZE;
    if (next != s_event_head) {     /* full: drop rather than block */
        s_events[s_event_tail].kind = kind;
        s_events[s_event_tail].code = code;
        s_events[s_event_tail].x = x;
        s_events[s_event_tail].y = y;
        s_events[s_event_tail].modifiers = modifiers;
        s_event_tail = next;
    }
    pthread_mutex_unlock(&s_lock);
}

/* ---- the app active or not ---------------------------------------------- */

static pthread_mutex_t s_run_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_run_cond = PTHREAD_COND_INITIALIZER;
static int s_active;
static int s_waiting;               /* the engine's thread is in wait_active */
static int s_engine_started;        /* main thread */
static uint64_t s_start;            /* the clock's zero; the engine's thread */
static dispatch_queue_t s_sound;    /* the session's calls may block */
static UIBackgroundTaskIdentifier s_task;

/* Ends the time asked for in the background. Main thread. */
static void end_task(void)
{
    if (s_task != UIBackgroundTaskInvalid) {
        [UIApplication.sharedApplication endBackgroundTask:s_task];
        s_task = UIBackgroundTaskInvalid;
    }
}

/* The engine's thread waits here while the app is not active; the clock
 * does not run meanwhile. */
static void wait_active(void)
{
    pthread_mutex_lock(&s_run_lock);
    if (!s_active) {
        uint64_t from = mach_absolute_time();

        s_waiting = 1;
        dispatch_async(dispatch_get_main_queue(), ^{ end_task(); });
        while (!s_active) {
            pthread_cond_wait(&s_run_cond, &s_run_lock);
        }
        s_waiting = 0;
        if (s_start != 0) {
            s_start += mach_absolute_time() - from;
        }
    }
    pthread_mutex_unlock(&s_run_lock);
}

static void sound_resume(void)
{
    dispatch_async(s_sound, ^{
        NSError *error = nil;

        if (![AVAudioSession.sharedInstance setActive:YES error:&error]) {
            slv_log("audio session: %s\n", error.localizedDescription.UTF8String);
        }
        apple_audio_pause(0);
    });
}

static void set_active(int active)
{
    pthread_mutex_lock(&s_run_lock);
    s_active = active;
    pthread_cond_broadcast(&s_run_cond);
    pthread_mutex_unlock(&s_run_lock);
    if (active) {
        sound_resume();
    } else {
        event_push(PLATFORM_EVENT_FOCUS_LOST, 0, 0, 0, 0);
        dispatch_sync(s_sound, ^{ apple_audio_pause(1); });
    }
}

/* In the background: time for the engine to come to its wait, when it is
 * in the middle of a load or a save. */
static void entered_background(void)
{
    int waiting;

    if (!s_engine_started) {
        return;
    }
    if (s_task == UIBackgroundTaskInvalid) {
        s_task = [UIApplication.sharedApplication beginBackgroundTaskWithExpirationHandler:^{ end_task(); }];
    }
    pthread_mutex_lock(&s_run_lock);
    waiting = s_waiting;
    pthread_mutex_unlock(&s_run_lock);
    if (waiting) {
        end_task();
    }
}

/* ---- keys ------------------------------------------------------------- */

/* A keyboard's HID usage to enum key. */
static int hid_key(UIKeyboardHIDUsage usage)
{
    if (usage >= UIKeyboardHIDUsageKeyboardA && usage <= UIKeyboardHIDUsageKeyboardZ) {
        return KEY_A + (int)(usage - UIKeyboardHIDUsageKeyboardA);
    }
    if (usage >= UIKeyboardHIDUsageKeyboard1 && usage <= UIKeyboardHIDUsageKeyboard9) {
        return KEY_0 + 1 + (int)(usage - UIKeyboardHIDUsageKeyboard1);
    }
    if (usage >= UIKeyboardHIDUsageKeyboardF1 && usage <= UIKeyboardHIDUsageKeyboardF12) {
        return KEY_F1 + (int)(usage - UIKeyboardHIDUsageKeyboardF1);
    }
    switch (usage) {
    case UIKeyboardHIDUsageKeyboard0: return KEY_0;
    case UIKeyboardHIDUsageKeyboardReturnOrEnter: return KEY_RETURN;
    case UIKeyboardHIDUsageKeypadEnter: return KEY_RETURN;
    case UIKeyboardHIDUsageKeyboardEscape: return KEY_ESCAPE;
    case UIKeyboardHIDUsageKeyboardDeleteOrBackspace: return KEY_BACKSPACE;
    case UIKeyboardHIDUsageKeyboardDeleteForward: return KEY_DELETE;
    case UIKeyboardHIDUsageKeyboardTab: return KEY_TAB;
    case UIKeyboardHIDUsageKeyboardSpacebar: return KEY_SPACE;
    case UIKeyboardHIDUsageKeyboardUpArrow: return KEY_UP;
    case UIKeyboardHIDUsageKeyboardDownArrow: return KEY_DOWN;
    case UIKeyboardHIDUsageKeyboardLeftArrow: return KEY_LEFT;
    case UIKeyboardHIDUsageKeyboardRightArrow: return KEY_RIGHT;
    case UIKeyboardHIDUsageKeyboardHome: return KEY_HOME;
    case UIKeyboardHIDUsageKeyboardEnd: return KEY_END;
    case UIKeyboardHIDUsageKeyboardPageUp: return KEY_PAGE_UP;
    case UIKeyboardHIDUsageKeyboardPageDown: return KEY_PAGE_DOWN;
    case UIKeyboardHIDUsageKeyboardLeftShift: return KEY_SHIFT;
    case UIKeyboardHIDUsageKeyboardRightShift: return KEY_SHIFT;
    case UIKeyboardHIDUsageKeyboardLeftControl: return KEY_CONTROL;
    case UIKeyboardHIDUsageKeyboardRightControl: return KEY_CONTROL;
    case UIKeyboardHIDUsageKeyboardLeftAlt: return KEY_ALT;
    case UIKeyboardHIDUsageKeyboardRightAlt: return KEY_ALT;
    case UIKeyboardHIDUsageKeyboardLeftGUI: return KEY_COMMAND;
    case UIKeyboardHIDUsageKeyboardRightGUI: return KEY_COMMAND;
    default: return KEY_NONE;
    }
}

static int key_modifiers(UIKeyModifierFlags flags)
{
    int m = 0;

    if (flags & UIKeyModifierShift) m |= PLATFORM_MOD_SHIFT;
    if (flags & UIKeyModifierControl) m |= PLATFORM_MOD_CONTROL;
    if (flags & UIKeyModifierAlternate) m |= PLATFORM_MOD_ALT;
    if (flags & UIKeyModifierCommand) m |= PLATFORM_MOD_COMMAND;
    return m;
}

/* ---- the view --------------------------------------------------------- */

static int s_width = 640, s_height = 480;   /* the engine's frame */
static CAMetalLayer *s_layer;
static int s_view_w, s_view_h;              /* the view, in pixels */
static int s_inset_left, s_inset_right;     /* the notch's sides */
static atomic_int s_button_away;            /* a pad or a keyboard is used */

/* The frame's place in a view of w x h pixels: the largest of its shape,
 * centred, clear of the notch. Called with s_lock held. */
static void picture_rect(int w, int h, int *x, int *y, int *out_w, int *out_h)
{
    scale_fit(w, h, s_width, s_height, x, y, out_w, out_h);
    if (*x < s_inset_left || *x + *out_w > w - s_inset_right) {
        scale_fit(w - s_inset_left - s_inset_right, h, s_width, s_height, x, y, out_w, out_h);
        *x += s_inset_left;
    }
}

/* The button is a key to the engine, as Android's Back is. */
static void key_tap(int key)
{
    event_push(PLATFORM_EVENT_KEY_DOWN, key, 0, 0, 0);
    event_push(PLATFORM_EVENT_KEY_UP, key, 0, 0, 0);
}

@interface slv_game_view : UIView
@end

@implementation slv_game_view {
    UIButton *_button;
    __unsafe_unretained UITouch *_touches[TOUCHES];     /* a finger's id is its place */
}

+ (Class)layerClass { return CAMetalLayer.class; }

- (BOOL)canBecomeFirstResponder { return YES; }

- (instancetype)initWithFrame:(CGRect)frame
{
    self = [super initWithFrame:frame];
    if (self != nil) {
        UIImageSymbolConfiguration *size = [UIImageSymbolConfiguration configurationWithPointSize:18];

        self.multipleTouchEnabled = YES;
        self.backgroundColor = UIColor.blackColor;
        s_layer = (CAMetalLayer *)self.layer;
        s_layer.opaque = YES;
        _button = [UIButton buttonWithType:UIButtonTypeCustom];
        [_button setImage:[UIImage systemImageNamed:@"line.3.horizontal" withConfiguration:size]
                 forState:UIControlStateNormal];
        _button.tintColor = UIColor.whiteColor;
        _button.backgroundColor = [UIColor colorWithWhite:0.25 alpha:1];
        _button.alpha = 0.4;
        _button.layer.cornerRadius = 18;
        _button.hidden = YES;
        _button.accessibilityLabel = @"Menu";
        [_button addTarget:self action:@selector(back) forControlEvents:UIControlEventTouchUpInside];
        [_button addGestureRecognizer:[[UILongPressGestureRecognizer alloc] initWithTarget:self
                                                                                    action:@selector(held:)]];
        [self addSubview:_button];
    }
    return self;
}

- (void)back
{
    key_tap(KEY_ESCAPE);
}

- (void)held:(UILongPressGestureRecognizer *)press
{
    if (press.state == UIGestureRecognizerStateBegan) {
        [[[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight] impactOccurred];
        key_tap(KEY_F1 + 1);            /* F2: the wide or the 4:3 view */
    }
}

- (void)updateButton
{
    _button.hidden = !s_engine_started || s_button_away;
}

- (void)safeAreaInsetsDidChange
{
    [super safeAreaInsetsDidChange];
    [self setNeedsLayout];
}

- (void)layoutSubviews
{
    CGFloat scale = self.window != nil ? self.window.screen.nativeScale : self.contentScaleFactor;
    CGSize size = self.bounds.size;
    const CGFloat side = 36, margin = 10;
    CGFloat bar, right = size.width - margin;
    int x, y, w, h;

    [super layoutSubviews];
    pthread_mutex_lock(&s_lock);
    s_view_w = (int)(size.width * scale);
    s_view_h = (int)(size.height * scale);
    s_inset_left = (int)(self.safeAreaInsets.left * scale);
    s_inset_right = (int)(self.safeAreaInsets.right * scale);
    picture_rect(s_view_w, s_view_h, &x, &y, &w, &h);
    pthread_mutex_unlock(&s_lock);
    s_layer.contentsScale = scale;
    if (size.width > 0 && size.height > 0) {
        s_layer.drawableSize = CGSizeMake((int)(size.width * scale), (int)(size.height * scale));
    }
    /* The button: in the middle of the black side when there is room,
     * lower than the screen's round corner, else over the picture's
     * corner. */
    bar = size.width - (x + w) / scale;
    if (bar >= side + margin) {
        right = size.width - (bar - side) / 2;
        _button.frame = CGRectMake(right - side, 28, side, side);
    } else {
        _button.frame = CGRectMake(right - side, margin, side, side);
    }
}

/* The button is a finger's size, larger than it looks. */
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
    if (!_button.hidden && CGRectContainsPoint(CGRectInset(_button.frame, -8, -8), point)) {
        return _button;
    }
    return [super hitTest:point withEvent:event];
}

/* Touches in the frame's pixels, as every backend gives them. */
- (void)report:(NSSet<UITouch *> *)touches kind:(enum platform_event_kind)kind
{
    CGFloat scale = s_layer.contentsScale;
    int x, y, w, h, fw, fh;

    pthread_mutex_lock(&s_lock);
    picture_rect(s_view_w, s_view_h, &x, &y, &w, &h);
    fw = s_width;
    fh = s_height;
    pthread_mutex_unlock(&s_lock);
    for (UITouch *touch in touches) {
        CGPoint p = [touch locationInView:self];
        int i, id = -1;

        for (i = 0; i < TOUCHES; i++) {
            if (_touches[i] == touch || (kind == PLATFORM_EVENT_TOUCH_DOWN && id < 0 && _touches[i] == nil)) {
                id = i;
            }
        }
        if (id < 0) {
            continue;
        }
        _touches[id] = kind == PLATFORM_EVENT_TOUCH_UP ? nil : touch;
        event_push(kind, id, (int)floor((p.x * scale - x) * fw / w), (int)floor((p.y * scale - y) * fh / h), 0);
    }
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    if (s_button_away) {
        s_button_away = 0;
        [self updateButton];
    }
    [self report:touches kind:PLATFORM_EVENT_TOUCH_DOWN];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self report:touches kind:PLATFORM_EVENT_TOUCH_MOVE];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self report:touches kind:PLATFORM_EVENT_TOUCH_UP];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self report:touches kind:PLATFORM_EVENT_TOUCH_UP];
}

/* The keys the game knows; the rest goes to the system. */
- (void)reportKeys:(NSSet<UIPress *> *)presses
              kind:(enum platform_event_kind)kind
             event:(UIPressesEvent *)event
              rest:(void (^)(NSSet<UIPress *> *))rest
{
    NSMutableSet<UIPress *> *others = [NSMutableSet set];

    for (UIPress *press in presses) {
        UIKey *key = press.key;
        int code = key != nil ? hid_key(key.keyCode) : KEY_NONE, mods = key_modifiers(event.modifierFlags);
        NSString *text = key.characters;

        if (code != KEY_NONE) {
            event_push(kind, code, 0, 0, mods);
        }
        /* One printable character; the arrows' names are longer. */
        if (kind == PLATFORM_EVENT_KEY_DOWN && text.length == 1 && [text characterAtIndex:0] >= 0x20
            && [text characterAtIndex:0] != 0x7f && !(mods & (PLATFORM_MOD_COMMAND | PLATFORM_MOD_CONTROL))) {
            event_push(PLATFORM_EVENT_TEXT, [text characterAtIndex:0], 0, 0, mods);
        } else if (code == KEY_NONE) {
            [others addObject:press];
        }
    }
    if (others.count > 0) {
        rest(others);
    }
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    [self reportKeys:presses kind:PLATFORM_EVENT_KEY_DOWN event:event rest:^(NSSet<UIPress *> *others) {
        [super pressesBegan:others withEvent:event];
    }];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    [self reportKeys:presses kind:PLATFORM_EVENT_KEY_UP event:event rest:^(NSSet<UIPress *> *others) {
        [super pressesEnded:others withEvent:event];
    }];
}

- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
    [self reportKeys:presses kind:PLATFORM_EVENT_KEY_UP event:event rest:^(NSSet<UIPress *> *others) {
        [super pressesCancelled:others withEvent:event];
    }];
}

@end

/* ---- the start -------------------------------------------------------- */

static NSString *documents_dir(void)
{
    return NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
}

static void *engine_thread(void *arg)
{
    (void)arg;
    wait_active();
    slv_main(s_argc, s_argv);
    /* The engine keeps its state in globals: a new start needs a new
     * process. Not exit(): UIKit still runs on the main thread. */
    fflush(NULL);
    _exit(0);
    return NULL;
}

static void start_engine(void)
{
    pthread_attr_t attr;
    pthread_t thread;

    s_engine_started = 1;
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, ENGINE_STACK);
    pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
    pthread_create(&thread, &attr, engine_thread, NULL);
    pthread_attr_destroy(&attr);
}

@interface slv_controller : UIViewController
@end

@implementation slv_controller {
    UIView *_help;          /* what to copy, while there is no game */
    UILabel *_result;
}

- (void)loadView
{
    self.view = [[slv_game_view alloc] initWithFrame:UIScreen.mainScreen.bounds];
}

- (BOOL)prefersStatusBarHidden { return YES; }
/* A swipe from an edge first reaches the game. */
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    [self.view becomeFirstResponder];
    if (!s_engine_started && _help == nil) {
        if (platform_data_there()) {
            [self start];
        } else {
            [self showHelp];
        }
    }
}

- (void)start
{
    [_help removeFromSuperview];
    _help = nil;
    start_engine();
    [(slv_game_view *)self.view updateButton];
}

- (void)retry
{
    if (platform_data_there()) {
        [self start];
    } else {
        _result.text = @"The game is still not there: no levels and sprites folders with their .sct files.";
    }
}

static UILabel *text_label(NSString *text, UIFont *font, CGFloat white)
{
    UILabel *label = [[UILabel alloc] init];

    label.text = text;
    label.font = font;
    label.textColor = [UIColor colorWithWhite:white alpha:1];
    label.numberOfLines = 0;
    return label;
}

/* No game yet: what to copy and where, and a button to look again. */
- (void)showHelp
{
    NSString *device = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? @"iPad" : @"iPhone";
    UIButtonConfiguration *look = [UIButtonConfiguration filledButtonConfiguration];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    UIStackView *stack;
    UIButton *button;

    /* The Files app shows an app's folder only with something in it. */
    [NSFileManager.defaultManager createDirectoryAtPath:[documents_dir() stringByAppendingPathComponent:@"data"]
                            withIntermediateDirectories:YES attributes:nil error:nil];
    look.title = @"Try Again";
    look.baseBackgroundColor = [UIColor colorWithRed:0.55 green:0.33 blue:0.12 alpha:1];
    look.baseForegroundColor = UIColor.whiteColor;
    button = [UIButton buttonWithConfiguration:look primaryAction:nil];
    [button addTarget:self action:@selector(retry) forControlEvents:UIControlEventTouchUpInside];
    _result = text_label(@" ", [UIFont systemFontOfSize:14], 0.65);
    stack = [[UIStackView alloc] initWithArrangedSubviews:@[
        text_label(@"Silver needs your copy of the game", [UIFont boldSystemFontOfSize:22], 1),
        text_label([NSString stringWithFormat:
            @"1. Open the Files app and go to On My %@ > Silver > data.\n"
             "2. Copy your game there: the silver folder (levels, chars, sprites, sound, intro), fixed.pal, "
             "and the languages folder if your release has one.\n"
             "3. When everything is copied, come back here and tap Try Again.", device],
                   [UIFont systemFontOfSize:16], 0.85),
        text_label([NSString stringWithFormat:
            @"With a cable and a Mac, use the Finder: select the %@, then Files, and drag the files to "
             "Silver.", device],
                   [UIFont systemFontOfSize:14], 0.65),
        button, _result
    ]];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 14;
    stack.alignment = UIStackViewAlignmentLeading;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    _help = [[UIView alloc] initWithFrame:self.view.bounds];
    _help.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _help.backgroundColor = UIColor.blackColor;
    [_help addSubview:stack];
    [self.view addSubview:_help];
    [NSLayoutConstraint activateConstraints:@[
        [stack.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
        [stack.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
        [stack.widthAnchor constraintLessThanOrEqualToConstant:620],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor constant:-40]
    ]];
}

@end

/* ---- the app ---------------------------------------------------------- */

@interface slv_scene_delegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation slv_scene_delegate

/* The system may take the window's scene down in the background and make
 * another later: the controller and the engine stay. */
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session
      options:(UISceneConnectionOptions *)options
{
    if (s_controller == nil) {
        s_controller = [[slv_controller alloc] init];
    }
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = s_controller;
    [self.window makeKeyAndVisible];
}

- (void)sceneDidBecomeActive:(UIScene *)scene { set_active(1); }
- (void)sceneWillResignActive:(UIScene *)scene { set_active(0); }
- (void)sceneDidEnterBackground:(UIScene *)scene { entered_background(); }

@end

@interface slv_app_delegate : UIResponder <UIApplicationDelegate>
@end

@implementation slv_app_delegate

- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options
{
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;

    s_sound = dispatch_queue_create("silver.sound", DISPATCH_QUEUE_SERIAL);
    s_task = UIBackgroundTaskInvalid;
    /* The silent switch silences the game, and the player's own music
     * goes on under it. */
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryAmbient error:nil];
    [center addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
    [center addObserver:self selector:@selector(rerouted:) name:AVAudioSessionRouteChangeNotification object:nil];
    [center addObserver:self selector:@selector(soundReset:)
                   name:AVAudioSessionMediaServicesWereResetNotification object:nil];
    [center addObserver:self selector:@selector(padCame:) name:GCControllerDidConnectNotification object:nil];
    return YES;
}

static void resume_when_active(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (s_active) {
            sound_resume();
        }
    });
}

/* A call or an alarm: the system stops the queue; it starts again after,
 * or when the app comes back (set_active). */
- (void)interrupted:(NSNotification *)note
{
    if ([note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue]
        == AVAudioSessionInterruptionTypeEnded) {
        resume_when_active();
    }
}

/* Headphones in or out: the queue follows the route; started again in
 * case the change stopped it. */
- (void)rerouted:(NSNotification *)note
{
    resume_when_active();
}

- (void)soundReset:(NSNotification *)note
{
    dispatch_async(s_sound, ^{
        [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryAmbient error:nil];
        apple_audio_reopen();
    });
    resume_when_active();
}

/* Select is the game's: held, it is half of two combinations
 * (docs/controls.md), not the system's screen recording. */
- (void)padCame:(NSNotification *)note
{
    GCController *pad = note.object;

    pad.extendedGamepad.buttonOptions.preferredSystemGestureState = GCSystemGestureStateDisabled;
}

@end

int main(int argc, char **argv)
{
    s_argc = argc;
    s_argv = argv;
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(slv_app_delegate.class));
    }
}

/* ---- video ------------------------------------------------------------ */

/* A triangle over the viewport, which is the picture's place. Each pixel
 * is the average of the part of the frame it covers, as in scale.c: no
 * shimmer when the factor is not whole. */
static NSString *const s_shader =
    @"#include <metal_stdlib>\n"
     "using namespace metal;\n"
     "struct place { float2 origin, step; };\n"
     "vertex float4 corner(uint i [[vertex_id]]) {\n"
     "    return float4(i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
     "}\n"
     "fragment float4 area(float4 at [[position]], constant place &p [[buffer(0)]],\n"
     "                     texture2d<float, access::read> frame [[texture(0)]]) {\n"
     "    float2 a = (floor(at.xy) - p.origin) * p.step, b = a + p.step;\n"
     "    int2 last = int2(frame.get_width(), frame.get_height()) - 1;\n"
     "    int2 lo = int2(floor(a + 0.001)), hi = int2(ceil(b - 0.001)) - 1;\n"
     "    float3 sum = 0.0;\n"
     "    float total = 0.0;\n"
     "    for (int y = lo.y; y <= hi.y; y++) {\n"
     "        for (int x = lo.x; x <= hi.x; x++) {\n"
     "            float2 cover = min(b, float2(x + 1, y + 1)) - max(a, float2(x, y));\n"
     "            float w = max(cover.x, 0.0) * max(cover.y, 0.0);\n"
     "            sum += w * frame.read(uint2(clamp(int2(x, y), int2(0), last))).rgb;\n"
     "            total += w;\n"
     "        }\n"
     "    }\n"
     "    return float4(sum / max(total, 0.000001), 1.0);\n"
     "}\n";

static id<MTLDevice> s_device;
static id<MTLCommandQueue> s_commands;
static id<MTLRenderPipelineState> s_pipeline;
static id<MTLTexture> s_textures[FRAMES];   /* one for each frame in flight */
static int s_texture;
static dispatch_semaphore_t s_free;         /* textures the GPU is done with */
static u32 s_palette[256];                  /* 0x00RRGGBB: B, G, R in memory */
static u32 *s_rgb;                          /* the 8 bit frame through it */
static size_t s_rgb_size;

static mach_timebase_info_data_t s_timebase;

int platform_video_init(const char *title, int width, int height)
{
    (void)title;
    @autoreleasepool {
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        NSError *error = nil;
        id<MTLLibrary> library;
        int i;

        wait_active();
        s_device = MTLCreateSystemDefaultDevice();
        library = [s_device newLibraryWithSource:s_shader options:nil error:&error];
        d.vertexFunction = [library newFunctionWithName:@"corner"];
        d.fragmentFunction = [library newFunctionWithName:@"area"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        if (library != nil) {
            s_pipeline = [s_device newRenderPipelineStateWithDescriptor:d error:&error];
        }
        s_commands = [s_device newCommandQueue];
        if (s_pipeline == nil || s_commands == nil) {
            fprintf(stderr, "metal: %s\n", error != nil ? error.localizedDescription.UTF8String : "no device");
            return 0;
        }
        s_free = dispatch_semaphore_create(FRAMES);
        for (i = 0; i < 256; i++) {
            s_palette[i] = (u32)i * 0x010101u;
        }
        dispatch_sync(dispatch_get_main_queue(), ^{
            s_layer.device = s_device;
            s_layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        });
    }
    platform_video_set_mode(width, height);
    return 1;
}

void platform_video_shutdown(void)
{
}

void platform_video_set_mode(int width, int height)
{
    pthread_mutex_lock(&s_lock);
    s_width = width;
    s_height = height;
    pthread_mutex_unlock(&s_lock);
    /* The button may move with the bars. */
    dispatch_async(dispatch_get_main_queue(), ^{ [s_controller.view setNeedsLayout]; });
}

void platform_video_set_palette(const u8 *rgb)
{
    int i;

    for (i = 0; i < 256; i++) {
        s_palette[i] = (u32)rgb[i * 3] << 16 | (u32)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
    }
}

/* The next texture, of this size. The GPU is done with it (s_free). */
static id<MTLTexture> next_texture(int width, int height)
{
    id<MTLTexture> t = s_textures[s_texture];

    if (t == nil || (int)t.width != width || (int)t.height != height) {
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:(NSUInteger)width
                                                                                    height:(NSUInteger)height
                                                                                 mipmapped:NO];

        t = s_textures[s_texture] = [s_device newTextureWithDescriptor:d];
    }
    s_texture = (s_texture + 1) % FRAMES;
    return t;
}

/* Pixels of 0x00RRGGBB, `pitch` pixels a row. */
static void present_pixels(const u32 *pixels, int width, int height, int pitch)
{
    if (width <= 0 || height <= 0 || s_pipeline == nil) {
        return;
    }
    wait_active();
    @autoreleasepool {
        struct { float origin[2], step[2]; } place;
        dispatch_semaphore_t done = s_free;
        id<MTLCommandBuffer> commands;
        id<MTLRenderCommandEncoder> encoder;
        id<CAMetalDrawable> drawable;
        id<MTLTexture> texture;
        MTLRenderPassDescriptor *pass;
        int x, y, w, h;

        dispatch_semaphore_wait(s_free, DISPATCH_TIME_FOREVER);
        texture = next_texture(width, height);
        drawable = texture != nil ? [s_layer nextDrawable] : nil;
        if (drawable == nil) {
            dispatch_semaphore_signal(s_free);
            return;
        }
        [texture replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height) mipmapLevel:0
                     withBytes:pixels bytesPerRow:(NSUInteger)pitch * 4];
        pthread_mutex_lock(&s_lock);
        picture_rect((int)drawable.texture.width, (int)drawable.texture.height, &x, &y, &w, &h);
        pthread_mutex_unlock(&s_lock);
        place.origin[0] = (float)x;
        place.origin[1] = (float)y;
        place.step[0] = (float)width / (float)w;
        place.step[1] = (float)height / (float)h;

        pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable.texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        commands = [s_commands commandBuffer];
        encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setRenderPipelineState:s_pipeline];
        [encoder setViewport:(MTLViewport){ x, y, w, h, 0, 1 }];
        [encoder setFragmentBytes:&place length:sizeof(place) atIndex:0];
        [encoder setFragmentTexture:texture atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        [commands addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
            (void)buffer;
            dispatch_semaphore_signal(done);
        }];
        [commands presentDrawable:drawable];
        [commands commit];
    }
}

/* s_rgb with room for a frame; 0 without the memory. */
static int frame_room(void)
{
    size_t size = (size_t)s_width * (size_t)s_height * sizeof(u32);

    if (s_rgb_size < size) {
        free(s_rgb);
        s_rgb = malloc(size);
        s_rgb_size = s_rgb != NULL ? size : 0;
    }
    return s_rgb != NULL;
}

void platform_video_present(const u8 *pixels, int pitch)
{
    int x, y;

    if (!frame_room()) {
        return;
    }
    for (y = 0; y < s_height; y++) {
        const u8 *src = pixels + (size_t)y * (size_t)pitch;
        u32 *row = s_rgb + (size_t)y * (size_t)s_width;

        for (x = 0; x < s_width; x++) {
            row[x] = s_palette[src[x]];
        }
    }
    present_pixels(s_rgb, s_width, s_height, s_width);
}

void platform_video_present_rgb(const u8 *rgbx, int pitch)
{
    int x, y;

    if (!frame_room()) {
        return;
    }
    for (y = 0; y < s_height; y++) {
        const u8 *src = rgbx + (size_t)y * (size_t)pitch;
        u32 *row = s_rgb + (size_t)y * (size_t)s_width;

        for (x = 0; x < s_width; x++, src += 4) {
            row[x] = (u32)src[0] << 16 | (u32)src[1] << 8 | src[2];
        }
    }
    present_pixels(s_rgb, s_width, s_height, s_width);
}

/* The view's, without the notch's sides: an iPhone gets the wide shape, a
 * 4:3 iPad the 4:3 one. */
void platform_display_size(int *width, int *height)
{
    pthread_mutex_lock(&s_lock);
    *width = s_view_w - s_inset_left - s_inset_right;
    *height = s_view_h;
    pthread_mutex_unlock(&s_lock);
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

/* ---- events and gamepads ---------------------------------------------- */

/* The button goes away while a pad or a keyboard plays; a touch brings it
 * back. */
static void button_away(void)
{
    if (!s_button_away) {
        s_button_away = 1;
        dispatch_async(dispatch_get_main_queue(), ^{ [(slv_game_view *)s_controller.view updateButton]; });
    }
}

int platform_poll_event(struct platform_event *out)
{
    int got = 0;

    wait_active();
    pthread_mutex_lock(&s_lock);
    if (s_event_head != s_event_tail) {
        *out = s_events[s_event_head];
        s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
        got = 1;
    }
    pthread_mutex_unlock(&s_lock);
    if (got && out->kind == PLATFORM_EVENT_KEY_DOWN) {
        button_away();
    }
    return got;
}

int platform_pad_state(int index, struct pad_state *out)
{
    const int half = 16384;

    if (!apple_pad_state(index, out)) {
        return 0;
    }
    if (out->buttons != 0 || abs(out->axes[PAD_AXIS_LX]) > half || abs(out->axes[PAD_AXIS_LY]) > half) {
        button_away();
    }
    return 1;
}

/* ---- time ------------------------------------------------------------- */

u32 platform_ticks(void)
{
    if (s_start == 0) {
        mach_timebase_info(&s_timebase);
        s_start = mach_absolute_time();
    }
    return (u32)((mach_absolute_time() - s_start) * s_timebase.numer / s_timebase.denom / 1000000u);
}

void platform_delay(u32 ms)
{
    wait_active();
    usleep(ms * 1000u);
}

/* ---- files and messages ----------------------------------------------- */

/* The Documents folder, then
 * each folder in it. */
int backend_data_dir_candidates(char paths[][1024], int max)
{
    int count = 0;

    @autoreleasepool {
        NSString *documents = documents_dir();
        NSArray<NSString *> *names = [NSFileManager.defaultManager contentsOfDirectoryAtPath:documents error:nil];

        if (count < max) {
            snprintf(paths[count++], 1024, "%s", documents.fileSystemRepresentation);
        }
        for (NSString *name in [names sortedArrayUsingSelector:@selector(caseInsensitiveCompare:)]) {
            NSString *path = [documents stringByAppendingPathComponent:name];
            BOOL folder = NO;

            if (count < max && ![name hasPrefix:@"."]
                && [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&folder] && folder) {
                snprintf(paths[count++], 1024, "%s", path.fileSystemRepresentation);
            }
        }
    }
    return count;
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
    return "to Silver > data in the Files app";
}

int platform_ctrl_is_taken(void)
{
    return 0;
}

/* Library/Application Support is not there until an app makes it. */
void backend_user_data_dir(char *out, size_t size)
{
    @autoreleasepool {
        NSString *dir = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask,
                                                            YES).firstObject;

        [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil
                                                      error:nil];
        snprintf(out, size, "%s", dir.fileSystemRepresentation);
    }
}

/* From the engine's thread, which waits until the player has read it. */
void platform_error_box(const char *title, const char *message)
{
    @autoreleasepool {
        NSString *head = @(title), *body = @(message) ?: @"";
        dispatch_semaphore_t read = dispatch_semaphore_create(0);

        dispatch_async(dispatch_get_main_queue(), ^{
            UIAlertController *box = [UIAlertController alertControllerWithTitle:head message:body
                                                                  preferredStyle:UIAlertControllerStyleAlert];

            [box addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleDefault
                                                  handler:^(UIAlertAction *action) {
                                                      dispatch_semaphore_signal(read);
                                                  }]];
            [s_controller presentViewController:box animated:YES completion:nil];
        });
        dispatch_semaphore_wait(read, DISPATCH_TIME_FOREVER);
    }
}
