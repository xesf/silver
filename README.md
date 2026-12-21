# silver

A reimplementation of the Silver engine (Spiral House, published by
Infogrames, 1999) in C99. It runs the game from its original data files.

The work is based on our own reverse engineering of `silver.exe`, the
Windows release. Each function is rebuilt from the disassembly, and the C
code names the original address in a comment.

The repository has no game data and no part of the original program. You
need your own copy of the game: the original CDs, or the Steam or GOG
release.

> Status: early. The main menu runs (its video, its pages, the quit
> question) with a mouse, a keyboard or a gamepad. START runs the game's
> own start scripts and opens the first scene, which runs its script and
> plays its animations, sound effects and music (the CD release's WAV, or
> the Steam release's Ogg Vorbis). Its characters stand in the
> scene, through its camera and behind what is in front of them, play
> the animations the script gives them, walk where it sends them and
> talk: the opening cutscene plays with its speech to its end, and the
> game goes on to David's house. Many of the scripts' commands are not
> done yet, nor the player's control, and the game is not playable. A scene viewer shows every background in 4:3, 16:10 and
> 16:9. See [docs/roadmap.md](docs/roadmap.md).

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
  a small backend that uses only what comes with the system: macOS first,
  then Linux and the Steam Deck, Windows, Android, PS Vita and PSP. See
  [docs/platforms.md](docs/platforms.md).

## Build on macOS

You need the Xcode command line tools.

```sh
make
```

The build writes the `silver` executable to the repository root.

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
| Menu: move between items | arrows | point | d-pad, left stick |
| Menu: choose | Return, Space | click | A |
| Menu: back, answer no | Escape | | B |
| Game, viewer: move the camera | arrows, WASD | drag | either stick, d-pad |
| Game: back to the menu | Escape | | B |
| Viewer: next / previous scene | Page Down / Page Up | | R1 / L1 |
| Game: the map of Jarrah (after the Oracle) | M | | Select |
| Map: choose a place, go there, close | arrows, Return, Escape | point, click, right click | d-pad, A, B |
| Wide / 4:3 with bars | F2 | | R3 |
| Full screen | F11, Alt+Return, Cmd+Ctrl+F | | |
| Screenshot | F12 | | |
| Viewer: quit | Escape | | B |

`SLV_DEBUG=1` prints what the engine loads.

## License

GPL version 3 or later. See [LICENSE](LICENSE).

## Credits

- Silver by Spiral House, published by Infogrames (1999).
