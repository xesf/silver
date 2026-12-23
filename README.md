# silver

A reimplementation of the Silver engine (Spiral House, published by
Infogrames, 1999) in C99. It runs the game from its original data files.

The work is based on our own reverse engineering of `silver.exe`, the
Windows release. Each function is rebuilt from the disassembly, and the C
code names the original address in a comment.

The repository has no game data and no part of the original program. You
need your own copy of the game: the original CDs, or the Steam or GOG
release.

| | |
|---|---|
| ![The main menu](docs/screenshots/menu.jpg) | ![The opening on the docks](docs/screenshots/talk.jpg) |
| ![The lightning orb's area spell](docs/screenshots/magic.jpg) | ![Apocalypse](docs/screenshots/apocalypse.jpg) |
| ![The item ring](docs/screenshots/ring.jpg) | ![The map of Jarrah](docs/screenshots/map.jpg) |

Screenshots of this engine with the Steam release's data. The art in
them belongs to the game's owners.

> Status: the story can be followed from the opening to the credits: a
> scripted player goes through the whole game in one run. It heals its
> heroes, and nobody has yet played it all by hand. How hard the fights are
> may differ from the original. Of the platforms, only macOS and Android have
> been played on real devices. See [docs/roadmap.md](docs/roadmap.md) and
> [CHANGES.md](CHANGES.md).

## Download

The [releases](https://github.com/xesf/silver/releases) have a package for
each system. They hold no game files: the README in each one says where to
put yours.

| System | File |
|---|---|
| macOS 11 or later (Apple and Intel) | `silver-macos-*.zip` |
| Linux x86_64, Steam Deck | `silver-linux-*.zip` |
| Windows 7 or later (64 and 32 bit) | `silver-windows-*.zip` |
| Windows 95 and 98 | `silver-win9x-*.zip` |
| MS-DOS | `silver-dos-*.zip` |
| Android 8 or later | `silver-android-*.apk` |
| iPhone and iPad, iOS 15 or later | `silver-ios-*.ipa` |
| PlayStation Vita | `silver-vita-*.vpk` |
| PSP-2000 or later | `silver-psp-*.zip` |
| Web browsers | `silver-web-*.zip` |

## Goals

- **Faithful.** It plays like the original, including the original
  behaviour that matters to the game, and fixes the bugs that break it.
- **Modern controls.** The original is played with the mouse, combat
  included (mouse gestures). Here the whole game also plays with a
  gamepad or a touch screen, with no emulated mouse pointer. See
  [docs/controls.md](docs/controls.md).
- **Widescreen.** For now the game starts in the original 4:3;
  `--aspect=16:10` or `16:9` gives a wide output, where you can switch
  to the 4:3 picture, with black bars, while it runs.
  Scrolling scenes show more of their background; fixed 640 x 480 scenes
  get extension art at the sides, shipped apart from the game data. See
  [docs/widescreen.md](docs/widescreen.md).
- **Portable.** Plain C99 with no third party libraries. Each platform has
  a small backend that uses only what comes with the system. See
  [docs/platforms.md](docs/platforms.md).

## Build

On macOS you need the Xcode command line tools; on Linux gcc, make and the
X11, Xext and ALSA development files.

```sh
make
```

The build writes the `silver` executable to the repository root. The other
systems have a target each (`make windows`, `make psp`, ...):
[docs/platforms.md](docs/platforms.md) lists them and what they need.

## Add the game data

Copy the game's `SILVER` folder (the one with `levels`, `chars`,
`sprites`, `sound` and `intro`) into `data/`. Either release works:

| Release | Where its files are |
|---|---|
| CD | the `SILVER` folder of the installed game, with the CDs' `intro` |
| Steam (macOS) | `Silver.app/Contents/Resources/silver` |
| Steam, GOG (Windows) | the game's install folder |

The menu also needs `fixed.pal`, which the CD installer copies from
`SETUP/FIXED.PAL` on CD 1 into the install folder. Put it in the data
folder, or in the folder above it (the Steam release has it there).

The engine finds file names in upper or lower case. It looks in `data/`,
`data/silver/`, then in the folders inside `data/` by name: first one
with a `languages` folder (the Steam release: `data/Steam/silver`), then
the others (`data/Classic`), then in the Steam install. To use another
folder, give `--data=<folder>` or set `SILVER_DATA_DIR`.

## Choose the language

A CD has one language. The Steam release has English in `silver/` and
six more in `languages/` (Brazilian Portuguese, French, German, Italian,
Russian, Spanish): their texts, and for most their speech and intro.
Copy `languages/` next to `silver/` (the whole Steam `Resources`
folder, as `data/Steam`), and choose the language in the main menu:
OPTIONS, then PREFS, then LANGUAGE. The choice is kept in
`settings.txt` in the save folder (`~/Library/Application
Support/Silver` on macOS). `--language=<folder>` (`french`, `german`,
...) chooses one for a run.

## Run

```sh
./silver                               # the game: the main menu
./silver --aspect=16:9 --shot=menu.ppm # one frame of the menu to a file, no window
./silver --new-game                    # skip the menu: a new game's first scene
./silver --new-game --ticks=700 --shot=g.ppm  # the first scene 10 seconds in
./silver --new-game --no-subtitles     # the conversations' speech without their text
./silver --new-game --scene=VERDANTE/SubArch  # the game in a scene, once the hero is made
./silver --viewer                      # the scene viewer, first scene
./silver --scene=haven/PATH            # the scene viewer at a scene
./silver --scene=haven/PATH --aspect=16:9
./silver --scene=haven/PATH --wide    # start in the wide view (4:3 is the default for now)
./silver --scene=haven/PATH --shot=out.ppm   # one frame to a file, no window
./silver --list                        # every scene background and its size
./silver --banks                       # every sprite bank and its frames
./silver --bank=FONT --shot=font.ppm   # all frames of a sprite bank
./silver --movies                      # decode every video
./silver --movie=intro/silver2.smk --frame=60 --shot=logo.ppm
./silver --texts                       # read every text file
./silver --scripts                     # load and decode every script
./silver --items                       # the item table and the party's pie
make check                             # every scene, bank, text, script and video must read
make shots                             # sample scenes, the menu, the first scene in 4:3, 16:10, 16:9
```

| Action | Keyboard | Mouse | Gamepad |
|---|---|---|---|
| Walk; run | arrows, WASD; press twice and hold | click; double click | left stick; push it fully |
| Use, talk, take | Return, Space | click | A |
| Combat stance; attack in it | hold Shift; X, arrows | hold Shift; click, drag | hold R2; X, flick a stick |
| Item ring | I | right click | Y |
| Menu: move between items | arrows | point | d-pad, left stick |
| Menu: choose | Return, Space | click | A |
| Menu: back, answer no | Escape | | B |
| Game, viewer: move the camera | arrows, WASD | drag | either stick, d-pad |
| Game: back to the menu | Escape | | B |
| Viewer: next / previous scene | Page Down / Page Up | | R1 / L1 |
| Game: the map of Jarrah (after the Oracle) | M | | Select |
| Map: choose a place, go there, close | arrows, Return, Escape | point, click, right click | d-pad, A, B |
| Wide / 4:3 with bars | F2 | | R3 |
| Debug menu | F1 | | L3 |
| Full screen | F11, Alt+Return, Cmd+Ctrl+F | | |
| Screenshot | F12 | | |
| Viewer: quit | Escape | | B |

## Debug

F1 (L3 on a gamepad) opens the debug menu over the game. Up and down
pick an entry:

- `FREE CAMERA`: the arrows or the stick move the camera, which otherwise
  follows the hero.
- `WHERE`: logs the scene, and where the characters, the items on the
  ground and the doors are.

![The debug menu, in Deadgate](docs/screenshots/debug-menu.jpg)

`SLV_DEBUG=1` prints what the engine loads and does. `--route=<file>`
plays a file of orders with `--shot`, for tests (`src/route.h` lists the
orders).

## License

GPL version 3 or later. See [LICENSE](LICENSE).

## Credits

- Silver by Spiral House, published by Infogrames (1999).
