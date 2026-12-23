/*
 * apple.m - the gamepads and the sound of the macOS and iOS backends:
 * GameController and AudioToolbox, the same on both.
 *
 * The sound is an AudioQueue of a few short buffers, filled by the
 * engine's own mixer on the queue's thread. For tests, SILVER_AUDIO=silent runs
 * the queue as always but at volume 0, and with SLV_DEBUG logs how many
 * buffers it asked for and their loudest sample.
 */

#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "platforms/apple.h"

/* ---- gamepads --------------------------------------------------------- */

static s16 axis(float v)
{
    v = SLV_CLAMP(v, -1.0f, 1.0f);
    return (s16)(v * 32767.0f);
}

static GCExtendedGamepad *find_pad(int index)
{
    /* The index counts only controllers with a full gamepad profile. */
    for (GCController *c in [GCController controllers]) {
        if (c.extendedGamepad != nil && index-- == 0) {
            return c.extendedGamepad;
        }
    }
    return nil;
}

static void read_pad(GCExtendedGamepad *pad, struct pad_state *out)
{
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
}

int apple_pad_state(int index, struct pad_state *out)
{
    memset(out, 0, sizeof(*out));
    /* The pool: the engine's thread on iOS has none of its own. */
    @autoreleasepool {
        GCExtendedGamepad *pad = find_pad(index);

        if (pad != nil) {
            read_pad(pad, out);
        }
    }
    return out->connected;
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
static int s_audio_rate;
static int s_audio_paused;
static platform_audio_fn s_audio_fn;
static void *s_audio_user;
/* s_audio_mutex keeps the queue's thread out of the mixer; s_queue_mutex
 * guards the queue itself, which iOS also pauses from the main thread. */
static pthread_mutex_t s_audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t s_queue_mutex = PTHREAD_MUTEX_INITIALIZER;

/* SILVER_AUDIO=silent */
enum { SILENT_REPORT = 43 };    /* buffers a report, about 2 s */
static int s_silent, s_silent_buffers, s_silent_peak;

static void silent_count(const s16 *samples)
{
    int i;

    for (i = 0; i < AUDIO_FRAMES * 2; i++) {
        s_silent_peak = SLV_MAX(s_silent_peak, abs(samples[i]));
    }
    if (++s_silent_buffers % SILENT_REPORT == 0) {
        slv_log("audio: %d buffers, peak %d\n", s_silent_buffers, s_silent_peak);
        s_silent_peak = 0;
    }
}

static void audio_fill(void *user, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
    (void)user;
    pthread_mutex_lock(&s_audio_mutex);
    s_audio_fn((s16 *)buffer->mAudioData, AUDIO_FRAMES, s_audio_user);
    pthread_mutex_unlock(&s_audio_mutex);
    if (s_silent) {
        silent_count((const s16 *)buffer->mAudioData);
    }
    buffer->mAudioDataByteSize = AUDIO_FRAMES * 4;
    AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
}

static void queue_close(void)
{
    if (s_audio_queue != NULL) {
        AudioQueueStop(s_audio_queue, true);
        AudioQueueDispose(s_audio_queue, true);
        s_audio_queue = NULL;
    }
}

static int queue_open(void)
{
    AudioStreamBasicDescription format;
    const char *env = getenv("SILVER_AUDIO");
    int i;

    memset(&format, 0, sizeof(format));
    format.mSampleRate = s_audio_rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    format.mBytesPerPacket = 4;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 4;
    format.mChannelsPerFrame = 2;
    format.mBitsPerChannel = 16;
    if (AudioQueueNewOutput(&format, audio_fill, NULL, NULL, NULL, 0, &s_audio_queue) != noErr) {
        s_audio_queue = NULL;
        return 0;
    }
    s_silent = env != NULL && strcmp(env, "silent") == 0;
    if (s_silent && AudioQueueSetParameter(s_audio_queue, kAudioQueueParam_Volume, 0.0f) != noErr) {
        queue_close();      /* never aloud when silence was asked for */
        return 0;
    }
    for (i = 0; i < AUDIO_BUFFERS; i++) {
        AudioQueueBufferRef buffer;

        if (AudioQueueAllocateBuffer(s_audio_queue, AUDIO_FRAMES * 4, &buffer) == noErr) {
            audio_fill(NULL, s_audio_queue, buffer);
        }
    }
    if (!s_audio_paused && AudioQueueStart(s_audio_queue, NULL) != noErr) {
        AudioQueueDispose(s_audio_queue, true);
        s_audio_queue = NULL;
        return 0;
    }
    return 1;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    int ok = 1;

    pthread_mutex_lock(&s_queue_mutex);
    if (s_audio_queue == NULL) {
        s_audio_rate = rate;
        s_audio_fn = fn;
        s_audio_user = user;
        ok = queue_open();
    }
    pthread_mutex_unlock(&s_queue_mutex);
    return ok;
}

void platform_audio_close(void)
{
    pthread_mutex_lock(&s_queue_mutex);
    queue_close();
    pthread_mutex_unlock(&s_queue_mutex);
}

void apple_audio_pause(int paused)
{
    OSStatus status = noErr;

    pthread_mutex_lock(&s_queue_mutex);
    s_audio_paused = paused;
    if (s_audio_queue != NULL) {
        status = paused ? AudioQueuePause(s_audio_queue) : AudioQueueStart(s_audio_queue, NULL);
    }
    pthread_mutex_unlock(&s_queue_mutex);
    if (s_silent) {
        slv_log("audio: %s\n", paused ? "paused" : "running");
    }
    if (status != noErr) {
        slv_log("audio: cannot %s (%d)\n", paused ? "pause" : "start", (int)status);
    }
}

void apple_audio_reopen(void)
{
    pthread_mutex_lock(&s_queue_mutex);
    if (s_audio_queue != NULL) {
        queue_close();
        queue_open();
    }
    pthread_mutex_unlock(&s_queue_mutex);
}

void platform_audio_lock(void)
{
    pthread_mutex_lock(&s_audio_mutex);
}

void platform_audio_unlock(void)
{
    pthread_mutex_unlock(&s_audio_mutex);
}
