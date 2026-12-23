/*
 * windows_sound.c - the Windows backend's sound: one stereo 16 bit stream
 * in shared mode, written from its own thread. Not in the original.
 *
 * WASAPI converts our rate to the mixer's (AUTOCONVERTPCM). Where it
 * refuses (an old driver, a system without that flag), the same buffers
 * go out through waveOut, which takes every format.
 * SILVER_AUDIO=waveout uses that from the start, and
 * SILVER_AUDIO=none no device at all.
 *
 * The mixer runs on this thread, a buffer at a time, paced by the device.
 * The game's sound clock (a voice line's end, which scripts wait for)
 * moves only as buffers are mixed, so the thread never waits for good: a
 * device that is missing, removed or not taking samples is closed, the
 * mixer goes on by the clock, and the device is opened again every few
 * seconds until it plays (as in linux.c).
 */

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

#include "platform.h"

/* Newer than some headers. */
#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

enum {
    AUDIO_FRAMES = 1024,        /* one write, as on the other hosts */
    AUDIO_BUFFERS = 3,          /* in the device: about 70 ms */
    FRAME_BYTES = 4,
    STALL_MS = 250,             /* a device that takes nothing for this long is closed */
    REOPEN_MS = 3000,
    DEFAULT_CHECK_MS = 1000,    /* has the system's default device changed? */
    CLOSE_MS = 2000
};

enum audio_result {
    AUDIO_TAKEN,
    AUDIO_FAILED                /* gone, or stalled: close it */
};

static HANDLE s_thread;
static HANDLE s_event;          /* the device wants samples */
static SRWLOCK s_lock = SRWLOCK_INIT;
static int s_running;           /* under s_lock */
static platform_audio_fn s_fn;
static void *s_user;
static int s_rate;
static int s_no_wasapi, s_no_device;    /* SILVER_AUDIO */

static void wave_format(WAVEFORMATEX *format)
{
    memset(format, 0, sizeof(*format));
    format->wFormatTag = WAVE_FORMAT_PCM;
    format->nChannels = 2;
    format->nSamplesPerSec = (DWORD)s_rate;
    format->wBitsPerSample = 16;
    format->nBlockAlign = FRAME_BYTES;
    format->nAvgBytesPerSec = (DWORD)s_rate * FRAME_BYTES;
}

/* ---- WASAPI ----------------------------------------------------------- */

static IMMDeviceEnumerator *s_devices;
static IAudioClient *s_client;
static IAudioRenderClient *s_render;
static UINT32 s_client_frames;          /* the device buffer's size */
static int s_client_started;
static wchar_t s_device_id[256];        /* the default device when opened */
static DWORD s_default_checked;

/* The id of the default device, empty when there is none. */
static void default_device_id(wchar_t *id, size_t max)
{
    IMMDevice *device;
    LPWSTR text;

    id[0] = 0;
    if (s_devices == NULL
        || FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(s_devices, eRender, eConsole, &device))) {
        return;
    }
    if (SUCCEEDED(IMMDevice_GetId(device, &text))) {
        if (wcslen(text) < max) {
            wcscpy(id, text);
        }
        CoTaskMemFree(text);
    }
    IMMDevice_Release(device);
}

static void wasapi_close(void)
{
    if (s_client != NULL) {
        IAudioClient_Stop(s_client);
    }
    if (s_render != NULL) {
        IAudioRenderClient_Release(s_render);
        s_render = NULL;
    }
    if (s_client != NULL) {
        IAudioClient_Release(s_client);
        s_client = NULL;
    }
    s_client_started = 0;
}

/* *no_device: there is no output at all, so waveOut has none either. */
static int wasapi_open(int *no_device)
{
    IMMDevice *device;
    WAVEFORMATEX format;
    REFERENCE_TIME length = (REFERENCE_TIME)10000000 * AUDIO_FRAMES * AUDIO_BUFFERS / s_rate;
    HRESULT hr;

    *no_device = 0;
    if (s_devices == NULL
        && FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator,
                                   (void **)&s_devices))) {
        s_devices = NULL;
        return 0;
    }
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(s_devices, eRender, eConsole, &device);
    if (FAILED(hr)) {
        *no_device = 1;
        return 0;
    }
    default_device_id(s_device_id, SLV_ARRAY_SIZE(s_device_id));
    s_default_checked = GetTickCount();
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&s_client);
    IMMDevice_Release(device);
    if (FAILED(hr)) {
        s_client = NULL;
        return 0;
    }
    wave_format(&format);
    hr = IAudioClient_Initialize(s_client, AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                                     | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 length, 0, &format, NULL);
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_SetEventHandle(s_client, s_event);
    }
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_GetBufferSize(s_client, &s_client_frames);
    }
    if (SUCCEEDED(hr)) {
        hr = IAudioClient_GetService(s_client, &IID_IAudioRenderClient, (void **)&s_render);
    }
    if (FAILED(hr)) {
        slv_log("audio: WASAPI refused (%08lx)\n", (unsigned long)hr);
        s_render = NULL;
        wasapi_close();
        return 0;
    }
    return 1;
}

static enum audio_result wasapi_write(const s16 *buffer)
{
    UINT32 left = AUDIO_FRAMES;
    DWORD waiting = GetTickCount();

    if (GetTickCount() - s_default_checked >= DEFAULT_CHECK_MS) {
        wchar_t id[SLV_ARRAY_SIZE(s_device_id)];

        /* Headphones plugged in: a WASAPI stream stays on its device. */
        s_default_checked = GetTickCount();
        default_device_id(id, SLV_ARRAY_SIZE(id));
        if (id[0] != 0 && wcscmp(id, s_device_id) != 0) {
            return AUDIO_FAILED;
        }
    }
    while (left > 0) {
        UINT32 padding, n;
        BYTE *to;

        if (FAILED(IAudioClient_GetCurrentPadding(s_client, &padding))) {
            return AUDIO_FAILED;        /* AUDCLNT_E_DEVICE_INVALIDATED: removed */
        }
        n = SLV_MIN(s_client_frames - SLV_MIN(padding, s_client_frames), left);
        if (n > 0) {
            if (FAILED(IAudioRenderClient_GetBuffer(s_render, n, &to))) {
                return AUDIO_FAILED;
            }
            memcpy(to, buffer + 2 * (AUDIO_FRAMES - left), (size_t)n * FRAME_BYTES);
            if (FAILED(IAudioRenderClient_ReleaseBuffer(s_render, n, 0))) {
                return AUDIO_FAILED;
            }
            left -= n;
            waiting = GetTickCount();
            continue;
        }
        if (!s_client_started) {
            /* Full: play. */
            if (FAILED(IAudioClient_Start(s_client))) {
                return AUDIO_FAILED;
            }
            s_client_started = 1;
        }
        if (GetTickCount() - waiting > STALL_MS) {
            return AUDIO_FAILED;
        }
        WaitForSingleObject(s_event, 20);
    }
    return AUDIO_TAKEN;
}

/* ---- waveOut ---------------------------------------------------------- */

static HWAVEOUT s_wave;
static WAVEHDR s_wave_headers[AUDIO_BUFFERS + 1];
static s16 s_wave_data[AUDIO_BUFFERS + 1][AUDIO_FRAMES * 2];
static int s_wave_next;

static void wave_close(void)
{
    int i;

    if (s_wave == NULL) {
        return;
    }
    waveOutReset(s_wave);
    for (i = 0; i < (int)SLV_ARRAY_SIZE(s_wave_headers); i++) {
        waveOutUnprepareHeader(s_wave, &s_wave_headers[i], sizeof(s_wave_headers[i]));
    }
    waveOutClose(s_wave);
    s_wave = NULL;
}

static int wave_open(void)
{
    WAVEFORMATEX format;
    int i;

    wave_format(&format);
    if (waveOutOpen(&s_wave, WAVE_MAPPER, &format, (DWORD_PTR)s_event, 0, CALLBACK_EVENT)
        != MMSYSERR_NOERROR) {
        s_wave = NULL;
        return 0;
    }
    memset(s_wave_headers, 0, sizeof(s_wave_headers));
    for (i = 0; i < (int)SLV_ARRAY_SIZE(s_wave_headers); i++) {
        s_wave_headers[i].lpData = (LPSTR)s_wave_data[i];
        s_wave_headers[i].dwBufferLength = sizeof(s_wave_data[i]);
        if (waveOutPrepareHeader(s_wave, &s_wave_headers[i], sizeof(s_wave_headers[i])) != MMSYSERR_NOERROR) {
            wave_close();
            return 0;
        }
        s_wave_headers[i].dwFlags |= WHDR_DONE;     /* free */
    }
    s_wave_next = 0;
    return 1;
}

static enum audio_result wave_write(const s16 *buffer)
{
    WAVEHDR *header = &s_wave_headers[s_wave_next];
    DWORD waiting = GetTickCount();

    while (!(*(volatile DWORD *)&header->dwFlags & WHDR_DONE)) {
        if (GetTickCount() - waiting > STALL_MS) {
            return AUDIO_FAILED;
        }
        WaitForSingleObject(s_event, 20);
    }
    memcpy(header->lpData, buffer, header->dwBufferLength);
    header->dwFlags &= ~(DWORD)WHDR_DONE;
    if (waveOutWrite(s_wave, header, sizeof(*header)) != MMSYSERR_NOERROR) {
        return AUDIO_FAILED;
    }
    s_wave_next = (s_wave_next + 1) % (int)SLV_ARRAY_SIZE(s_wave_headers);
    return AUDIO_TAKEN;
}

/* ---- the thread ------------------------------------------------------- */

static int device_open(void)
{
    int no_device = 0;

    if (s_no_device) {
        return 0;
    }
    if (!s_no_wasapi && wasapi_open(&no_device)) {
        return 1;
    }
    return !no_device && wave_open();
}

static void device_close(void)
{
    wasapi_close();
    wave_close();
}

static DWORD WINAPI audio_thread(LPVOID arg)
{
    static s16 buffer[AUDIO_FRAMES * 2];
    LARGE_INTEGER frequency, now;
    LONGLONG length, due = 0;       /* when the buffer after a lost one is due */
    DWORD tried = 0;
    int open, warned = 0, lost = 0; /* lost: the mixer goes by the clock */
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    (void)arg;
    QueryPerformanceFrequency(&frequency);
    length = frequency.QuadPart * AUDIO_FRAMES / s_rate;
    open = device_open();
    tried = GetTickCount();
    for (;;) {
        QueryPerformanceCounter(&now);
        if (!lost) {
            due = now.QuadPart;
        }
        AcquireSRWLockExclusive(&s_lock);
        if (!s_running) {
            ReleaseSRWLockExclusive(&s_lock);
            break;
        }
        s_fn(buffer, AUDIO_FRAMES, s_user);
        ReleaseSRWLockExclusive(&s_lock);

        if (open && (s_client != NULL ? wasapi_write(buffer) : wave_write(buffer)) == AUDIO_TAKEN) {
            if (warned) {
                slv_log("audio: the device plays\n");
                warned = 0;
            }
            lost = 0;
            continue;
        }
        if (open) {
            /* It played until now: the next one (another default device)
             * is tried at once. */
            device_close();
            open = lost ? 0 : device_open();
            tried = GetTickCount();
        } else if (GetTickCount() - tried >= REOPEN_MS) {
            open = device_open();
            tried = GetTickCount();
        }
        if (!open && !warned) {
            fprintf(stderr, "audio: no device plays; sound keeps time by the clock\n");
            warned = 1;
        }
        lost = 1;
        due += length;
        QueryPerformanceCounter(&now);
        if (due > now.QuadPart) {
            Sleep((DWORD)((due - now.QuadPart) * 1000 / frequency.QuadPart));
        }
    }
    device_close();
    if (s_devices != NULL) {
        IMMDeviceEnumerator_Release(s_devices);
        s_devices = NULL;
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return 0;
}

int platform_audio_open(int rate, platform_audio_fn fn, void *user)
{
    const char *env = getenv("SILVER_AUDIO");

    if (s_thread != NULL) {
        return 1;
    }
    s_no_wasapi = env != NULL && strcmp(env, "waveout") == 0;
    s_no_device = env != NULL && strcmp(env, "none") == 0;
    s_rate = rate;
    s_fn = fn;
    s_user = user;
    s_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (s_event == NULL) {
        return 0;
    }
    s_running = 1;
    s_thread = CreateThread(NULL, 0, audio_thread, NULL, 0, NULL);
    if (s_thread == NULL) {
        s_running = 0;
        CloseHandle(s_event);
        s_event = NULL;
        return 0;
    }
    SetThreadPriority(s_thread, THREAD_PRIORITY_ABOVE_NORMAL);
    return 1;
}

void platform_audio_close(void)
{
    if (s_thread == NULL) {
        return;
    }
    AcquireSRWLockExclusive(&s_lock);
    s_running = 0;
    ReleaseSRWLockExclusive(&s_lock);
    /* A driver that hangs does not keep the program. */
    if (WaitForSingleObject(s_thread, CLOSE_MS) == WAIT_OBJECT_0) {
        CloseHandle(s_event);
        s_event = NULL;
    }
    CloseHandle(s_thread);
    s_thread = NULL;
}

void platform_audio_lock(void)
{
    AcquireSRWLockExclusive(&s_lock);
}

void platform_audio_unlock(void)
{
    ReleaseSRWLockExclusive(&s_lock);
}
