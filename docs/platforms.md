# Platforms

The engine is C99 with no third party libraries. Each host has one
backend in `src/platforms/`, behind `src/platform.h`, that uses only the
libraries that come with the system (on the PSP and the Vita, the
homebrew SDK's own libraries):

| Host | Backend | Video, input, audio | Status |
|---|---|---|---|
| macOS | `macos.m`, `posix.c` | AppKit + CoreGraphics, GameController, AudioToolbox | the scene viewer runs |
| Linux, Steam Deck | `linux.c`, `posix.c` | X11 or Wayland, evdev, ALSA | planned |
| Windows | `windows.c` | Win32 GDI, XInput, WASAPI | planned |
| Android | `android.c`, `posix.c` | NativeActivity, ANativeWindow, AAudio (as `../sanitarium`) | builds and installs (see below) |
| PS Vita | `vita.c` | VitaSDK: GXM, SceCtrl, SceTouch, SceAudio | planned |
| PSP | `psp.c` | PSPSDK: GU, SceCtrl, SceAudio | planned |

The backend copied from `../sanitarium` gives the macOS window, the pads,
the audio queue, case insensitive file names at any depth, the data and
save folders.

## Android

`src/platforms/android.c` with `platforms/android/` (manifest, CMake
list, `build.sh`, `push_card.sh`, the launcher icon). The backend is
`../sanitarium`'s: a NativeActivity with no Java code, built with the
SDK's NDK, aapt2 and apksigner, without Gradle; Android 8.0 (API 26) or
later.

- Video: the 8 bit frame expanded to 32 bit and scaled into the window,
  keeping its shape, black around.
- Input: a gamepad, or a handheld's built-in controls, is pad 0 (buttons,
  d-pad or hat, both sticks, triggers); the touch screen gives touches;
  a keyboard's keys, and Back is Escape.
- Sound: one stereo AAudio stream, paused while the app is in the
  background.
- Files: the game data in the app's folder on shared storage,
  `Android/data/io.github.xesf.silver/files/`, laid out as the Steam
  release's folder: `silver/`, `fixed.pal` and `languages/` (1.8 GB), or
  a CD's SILVER folder as `silver/`. The same folder on an SD card,
  `/storage/<card>/Android/data/io.github.xesf.silver/files/`, is looked
  at first. Saves and settings go in the app's private folder.
- The launcher icon is drawn by `tools/android_icon.py`: no game art.

Build, install and copy the data, with the device connected and USB
debugging on (the Android SDK with an NDK, build-tools, a platform and
CMake, and a JDK; set `ANDROID_HOME` if the SDK is not in
`~/Library/Android/sdk`):

```sh
ABIS=arm64-v8a make android      # build/android/silver.apk; all ABIs without ABIS
make android-install
make android-data                # data/Steam to the device; ANDROID_SOURCE=<folder> for another
```

To an SD card (Android 11 and later keep adb out of `Android/data/`
there): `ANDROID_DEBUGGABLE=1 make android-install`, then
`sh platforms/android/push_card.sh data/Steam`.

## Screens

The frame is 480 lines high and 640, 768 or 854 wide (docs/widescreen.md).
The host scales it to its screen:

| Host | Screen | Frame | Scale |
|---|---|---|---|
| Steam Deck | 1280 x 800 (16:10) | 768 x 480 | 1.67 |
| PS Vita | 960 x 544 (16:9) | 854 x 480 | 1.13 |
| PSP | 480 x 272 (16:9) | 854 x 480 | 0.57 |
| Phones | about 19.5:9 | 854 x 480, centred | to the height |

The PSP's screen is smaller than the frame: text and small sprites must
stay readable at 0.57, so the PSP may need its own scale for the
interface (fonts, the pie menus). To decide once those are drawn.

## Memory

A scene file unpacks to 1.6 MB for `haven/PATH` (800 x 600) and 2.4 MB
for the largest, `ATRO/ATRO9` (1664 x 720), all chunks included. The
first PSP has 32 MB in all, about 24 MB of it for a program (later
models have 64 MB): one scene, its characters and its sounds must fit,
with sounds streamed. To measure once scenes are complete.

## Decoders

No codec of the systems is assumed, so the engine has its own:

| Data | Release | Decoder |
|---|---|---|
| RNC ProPack 1 | both | `src/rnc.c` (done) |
| Smacker video and audio | CD | from `../sanitarium/src/smacker.c` |
| `.smg` animations | Steam | to reverse |
| Indeo Video 3 (`IV32`) AVI | CD movies | to write |
| Ogg Vorbis | Steam sounds | to write from the specification |
| Ogg Theora | Steam movies | to write; the movies can be skipped until then |
| WAV (PCM, ADPCM?) | CD sounds | to write |
