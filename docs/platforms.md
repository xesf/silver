# Platforms

The engine is C99 with no third party libraries. Each host has one
backend in `src/platforms/`, behind `src/platform.h`, that uses only the
libraries that come with the system (on the PSP and the Vita, the
homebrew SDK's own libraries):

| Host | Build | Backend | Video, input, sound | Tried on |
|---|---|---|---|---|
| macOS 11 | `make`, `make app` | `macos.m`, `apple.m` | AppKit, CoreGraphics, GameController, AudioToolbox | a Mac |
| Linux, Steam Deck | `make linux` | `linux.c`, `linux_pads.c` | X11 with XShm, evdev, ALSA | Xvfb in a container |
| Windows 7 | `make windows windows32` | `windows*.c` | Win32, GDI, XInput, WASAPI or waveOut | Wine |
| Windows 95, 98 | `make win9x` | `win9x.c` | Win32, GDI, winmm | Wine |
| MS-DOS | `make dos` | `dos.c` | VESA 2.0, INT 9 and 33h, Sound Blaster 16 | DOSBox-X |
| Android 8 | `make android` | `android.c` | NativeActivity, ANativeWindow, AAudio | a handheld |
| iOS 15 | `make ios`, `make ios-sim` | `ios.m`, `apple.m` | UIKit, Metal, GameController, AudioToolbox | the simulator |
| PS Vita | `make vita` | `vita.c`, `vita_core.c` | VitaSDK: GXM, SceCtrl, SceTouch, SceAudio | not run yet (`make vita-test`) |
| PSP-2000 | `make psp` | `psp.c` | PSPSDK: GU, SceCtrl, SceAudio | PPSSPP |
| Browsers | `make web` | `web.c`, `platforms/web/index.html` | Emscripten: canvas, Gamepad, Web Audio | Chrome |

The compilers are in `platforms/hosts.mk`, the targets in
`platforms/targets.mk`. Shared by the backends: `files.c` (the data folder,
its languages, the saves) over `posix.c`, `windows_files.c`, `dos.c` or
`win9x.c` (the system's folders, `backend.h`); `scale.c` (the frame scaled
into a window); `dither.c` (a movie's frame on a screen of 256 colours).

With the same data, `--new-game --ticks=700 --shot=` writes the same picture,
byte for byte, from the macOS, Linux, Windows (64 and 32 bit), Windows 9x and
DOS programs.

## What each build needs

| Target | Needs |
|---|---|
| `linux` | Docker: the image is `platforms/linux/Dockerfile` (Debian 12, glibc 2.36 like SteamOS) |
| `windows`, `windows32` | mingw-w64 |
| `win9x`, `dos` | Open Watcom 2.0 in `~/watcom` (or `WATCOM=`), Python 3 |
| `android` | the Android SDK, an NDK and a JDK (below) |
| `ios`, `ios-sim` | Xcode |
| `vita` | VitaSDK in `~/vitasdk` (or `VITASDK=`), CMake |
| `psp` | pspdev in `~/pspdev` (or `PSPDEV=`) |
| `web` | Emscripten 4.0 or later |

`make deck-install DECK=<ssh host>` copies the Linux build to a Steam Deck.
`python3 tools/icons.py` draws the icons again, `tools/android_icon.py`
Android's: no game art.

Open Watcom takes C99, but not run-time values in an array's initialiser:
`tools/watcom_src.py` rewrites those in a copy, and `src/platforms/watcom.h`
adds what its C library lacks.

## Slow hosts

The game makes a step each 16 ms. A host that cannot draw every step draws
only some (at least one in seven), so the game keeps its speed; the sound and
the scripts are never skipped. The consoles keep the names of the folders'
files (`posix.c`), since the engine asks for many that are not there.

## The browser

The page keeps the game in the browser's storage (IndexedDB) and gives the
engine one empty file for each; `fopen` is wrapped at link time and brings a
file in when the engine opens it, and the page drops the ones used least once
they take 96 MB. ASYNCIFY lets the engine keep its own loop. To play a copy
from your own server without the import, put it next to the page, run
`python3 tools/web_index.py build/web/game` and open
`http://localhost:8080/?data=game`. Never do that on a public site.

## Releases

`.github/workflows/build.yml` builds every platform on each push and pull
request. For a release:

1. Set the new version in `VERSION`, and write its section in `CHANGES.md`
   (`## 0.2.0 - <date>`).
2. Commit, push, and wait for the builds.
3. `git tag v0.2.0 && git push origin v0.2.0`.

The tag's run publishes the packages (`platforms/dist.sh`) with that section
as the notes. The Android key comes from the repository's secrets
`ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASS` and `ANDROID_KEY_ALIAS`;
without them each run signs with a new debug key, and Android then does not
install one release over another. Keep a copy of the keystore outside
`build/`: if it is lost, no later version can update an installed one. The
release's run stops when the secrets are missing.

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

The PSP's screen is smaller than the frame (0.57): the texts can be read in
PPSSPP; on a real one, nobody has looked yet.

## Memory

A scene unpacks to 1.6 to 2.4 MB, and the start's 200 sounds are kept
decoded. The first PSP has about 24 MB for a program, which is not enough:
the PSP build asks for the 64 MB of the later models. The DOS build runs
with 64 MB.

## Decoders

No codec of the systems is assumed: the engine has its own for RNC ProPack,
Smacker, the Steam release's `.smg`, WAV, Ogg Vorbis and Ogg Theora. Not
done: the CDs' Indeo Video 3 AVIs.
