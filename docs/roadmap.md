# Roadmap

Each step ends with something to run or to look at.

## 0. Foundation (done)

- `silver.exe` unpacked for IDA (`tools/unpack_petite.py`,
  docs/reverse.md).
- The data lookup, for the CD and the Steam release, any case.
- RNC ProPack, the scene backgrounds and `.RAW` images, checked against
  all 308 scenes of both releases (`make check`).
- The scene viewer: every background, the camera, the 4:3 / 16:10 / 16:9
  output and the wide / 4:3 view toggle, with keyboard, mouse or
  gamepad (`make shots`).

## 1. The program's skeleton (started)

Done: WinMain, the window, the window procedure, the game state machine
and most of its states (docs/reverse.md).

In IDA, from `WinMain` (`0x00419E10`): the main loop,
the window procedure (`_WindowProc@16`), the DirectDraw, DirectInput,
Smacker and Miles calls, the file layer (its paths). Name
the modules. Result: a map of the program in docs/reverse.md.

## 2. Formats (started)

Done: the sprite banks, all 50 checked (`./silver --banks`,
docs/formats.md), except the blending of type 1 frames; the texts
(`.eng`, `--texts`); the fonts; Smacker videos (`--movies`), all but
the two line-doubled ones; the scripts (`.SCT`, `--scripts`): the
interpreter, every script decoding, `sprites.sct` and `levels.sct`
running.

The rest of the scene file (chunks 3 to 6: masks, depth, colour tables),
the sprite banks (`.SPR`: fonts, cursors, the interface), the scripts
(`.SCT`), the text (`.eng`), the level sound lists (`.SND`). Result: the
viewer draws a scene's interface and text, and `--list` checks every
file of each kind.

## 3. Characters (started)

Done: the models (`.CHR`, `--models`), the animations (`.ANM`,
`--anims`) and `TEMPLATE.GBL`, all read; the bones posed by an
animation; the software renderer's flat, Gouraud and textured polygons
with the original's back face test; `--model` draws a character in four
views; the scene's camera (chunk 5) and depth layers (chunk 3), so the
objects stand in their scenes, behind what is in front of them
(`--new-game`, `--floor`); the animations the scripts give them
(functions 183, 300), looping on the game clock; walking along a path
through the scene's walk zones at the walk animation's speed (functions
24, 37, 54), and the scene script's tick (entry 1): the opening cutscene
starts, Fuge walks off the ship. Next: function 188, the animations by
name (`gen_anim.sct`), the original's findpath and turning, and the
0x10 styles.

The 3D characters: models (`.CHR`), animations (`.ANM`, `.an2`, `.PRJ`),
shapes (`.S3D`, `.AS`), and the software renderer
(`draw_gouraud_glass_trans_poly` and its kin), drawn into the scene with
its depth. Result: characters standing and animating in the viewer.

## 4. The game

The script object system and its functions, the actors' AI, walking,
doors and exits, combat, the inventory, the spells, the map, saves.
Then the start of the game: the logo movies, the menu, a new game.
Started: the main menu runs (`src/menu.c`, `src/game.c`) with its
video, its pages over the parchment and the quit question, by mouse,
keyboard or gamepad; not yet its choices, sliders, save slots and
sounds. A new game runs the start scripts and opens the first scene
(VERDANTE / Dockside), runs the scene's script and plays its
animations (`--scene-scripts` runs every scene's start), and makes
its characters as script objects (`src/object.c`: engine functions
147, 150, 151, 105, 114, the character scripts), its doors from the
map in the `.PAK`, and the party: the first hero selected, the heroes
kept when the scene is left. Its sound effects play (section 5).
Its music plays (section 5). The conversations play with their speech
(`src/dialog.c`: engine functions 75, 109, 210, 223, the scene's `.eng`
read whole), with the timer (213, 297, 298), the control mode (118,
273), animations that end (92) and the scene change a script asks for
(230): the opening cutscene plays to its end and the game goes on to
David's house, where the next conversation starts. The items
(`src/items.c`: `weapons.SCT`'s table, named from the global text)
and the inventory, the original's pie (`src/pie.c`): engine functions
6 (an item to a character, the party's three of a kind, stacking),
48 and 84, the items a character's script lists, and equipping (what the scripts see of it); not yet the model in
the hand, taking an item off, items on the ground, nor the pie on the
screen. The characters' AI (`src/ai.c`): the AI block, the runner
each tick, engine functions 1, 2, 70, 71, 72, 79, 80, 101, 166, 167,
260, 262, 263, 277, behaviour 13's action lists (walking, turning,
animations, waits) and behaviour 10 (the room's waypoints, engine
functions 8, 16, 63), with flying (197, 198) and the characters'
start states (standing, hovering); not yet the other 12 behaviours.
The scene scripts' tests (finding characters, heroes past a line or
near a point) and the small character functions run; 82 engine
functions are still not done (`--scene-scripts` lists them). Next: combat (Davhouse's first act is a fight), the text box and the
choices, the player's control, the interface.
Result: Silver playable from start to end with the mouse, as the
original.

## 5. Sound and movies

Our own decoders (docs/platforms.md): WAV, Ogg Vorbis, Smacker, `.smg`,
Indeo 3, Theora. The Miles calls the game makes, as a mixer of our own.
Started: WAV (`src/wave.c`), the mixer (`src/mixer.c`, twelve channels
like the Miles samples) and the sound effects (`src/sfx.c`: the events
of `sfxdefs.SCT`, engine functions 89, 117, 127, 159, 162, 189, 251,
281 to 284, 293), the music and speech streams (`src/stream.c`: the
music table, fades, two part tracks, speech that turns the music down;
functions 61, 76, 88, 90, 195, 200, 270, 276, 292), Ogg Vorbis
(`src/vorbis.c`: the Steam release's sounds, music and English speech).
Not yet: the Steam release's other languages (`languages/<name>/`), its
`.smg` videos, the sound in videos.

## 6. Controls

The gamepad and touch controls of docs/controls.md: direct walking, the
focus on things in reach, the combat stance and stick gestures, the
rings. Result: the whole game played on a gamepad.

Started (`src/player.c`): when the scripts give the player control
(IC_USER), the first selected hero walks the way the left stick,
d-pad or arrows point on screen, along the walk zones, and a click or
tap walks it to the floor under the pointer by the scene's paths; the
view follows it. Walking out through a door, or a tap on it, takes the
party to the next scene once the door is cleared (`src/door.c`). Not yet: running, the focus, the stance, the rings,
choosing heroes.

## 7. Widescreen

The camera rules with a wider view, the per-scene checks of
docs/widescreen.md, and the extension art pipeline: export, neighbouring
views, outpainting, packing. Result: every 640 wide scene with art at the
sides, shipped as a separate pack.

## 8. Ports

Linux and the Steam Deck, Windows, Android, PS Vita, PSP, in that order.
