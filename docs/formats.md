# Data formats

What each kind of file holds, and how far it is checked. The C headers
give the byte layouts; this page says what is known and how it was
checked.

| Files | Header | Status |
|---|---|---|
| `levels/<area>/<scene>/*.PAK` | `src/background.h` | Chunks 0 to 2 (header, palette, picture) known; 4 the map (`src/scenemap.h`): its lists, doors, vertices, walk zones and findpath graph read and checked in all 308 of the CD and of Steam (`--list` counts the doors, zones, portals and steps). A door polygon holds where it leads (+0x28 level, +0x29 scene, +0x2A the door it comes in by, signed bytes) and its slot two planes (+0x1C/+0x28 one on the scene's side, +0x34/+0x40 the door's); `--scene-scripts` checks all 657 doors of the CD: every one leads to a scene of the level table, 15 to a door that scene has not, and 18 have their near and arrival points on one side of the door's plane. A polygon of type 4 is a hotspot, its number at +0x25: `--list` reads the 42 of the CD, all numbered 2 to 34. 3 the depth layers (`src/scenedepth.h`) and 5 the camera (`src/camera.h`), both read and checked in all 308 (`--list` counts the layers); 6 below. All 308 load (`make check`). |
| `levels/*.RAW` | `src/background.h` | Known. `jarrah.raw` is the map, 960 x 720. |
| `levels/map.sct` | `src/mapscreen.h` | The map's places, 0x24 bytes each: level and scene names, the door, a MENU token, x y. `--map` checks that all 29 name a scene of the level table. |
| `sprites/*.SPR` | `src/sprite.h` | Known, but not the meaning of the type 1 values or of some animation commands. All 50 load (`make check`). |
| `*.SCT` (scripts) | `src/script.h` | Known: the layout, the relocations and the whole bytecode. All 460 scripts of the CD and of Steam decode, every entry to its end (`--scripts`, `make check`); `chars/Bigswamp/SWAMPY.SCT` is an older layout nothing loads. Run so far: `sprites`, `levels`, the seven character scripts a new game loads, every scene's entry 0 (`--scene-scripts`) and the characters' own scripts. |
| `intro/*.smk`, `levels/**/*.smk` | `src/smacker.h` | Smacker 2 and 4, from the public format. 360 of the CD's 362 decode every frame (`make check`); the two line-doubled ones (`levels/CHAINS/BIGROOM8/torch1.smk`, `torch2.smk`, flags 5) are not done. Sound is skipped. Scene animations decode into the background picture at their place (`src/sceneanim.c`). |
| Steam `*.smg` | `src/smacker.c` | Known: the Smacker videos' frames without their sound. A 16 byte header (width, height, frame count, flags: 1 a ring frame), then each frame as two LZ4 blocks, each after its u32 size: the 768 byte palette and the pixels; frame 0 whole, each later frame added byte by byte (modulo 256) to the one before. No frame rate: ours plays them at 24 frames a second. The ring frame (flag 1) is the Smacker one, frame 0 to within a palette index in some pixels; the later frames are exact differences, so ours loops a `.smg` from its frame 0, whole, and leaves the ring frame. All 359 of the Steam release decode (`SILVER_DATA_DIR=data/Steam/silver ./silver --movies`); 120 frames of 40 videos picked at random are the same, pixel for pixel, as the CD's `.smk` of the same name. |
| Steam `intro/*.ogv` | `src/theora.h`, `src/ogg.h` | Ogg with a Theora (4:2:0) and a Vorbis stream, the CD's Indeo 3 AVIs re-encoded: our Theora decoder, from the Theora I specification. `--movie=INTRO.AVI --frame=N --shot=x.ppm`; the intro's 10907 frames decode. |
| `intro/*.AVI` (CD) | | Indeo 3 video (`IV32`) with MS ADPCM (`intro.avi`) or IMA ADPCM sound. Not yet: the codec's tables are not in the game's files. |
| `*.eng` (texts) | `src/text.h` | Known: the conversations, sequences and texts. All 115 of the CD release (1440 conversations, 1355 sequences, 2467 texts) read and link (`make check`); all 933 of the CD and Steam releases, every language, were read by a script once. |
| `sound/*.wav`, `levels/**/*.wav` | `src/wave.h` | RIFF WAVE, IMA ADPCM (format 0x11) or 16 bit PCM, mono or stereo, 11025 to 44100 Hz. All 3203 of the CD release decode (`--sounds`, `make check`); the ADPCM gives the same samples as macOS's decoder (`afconvert`). |
| `sound/sfxdefs.SCT` | `src/sfx.c` | The sound events: 85 lists (variable 14), events of 0x18 byte entries (the layout in `src/sfx.c`). All 719 events' samples are there (`--sounds`). |
| Music, `sound/<track>.wav` | `src/stream.c` | The 41 tracks of the music table in the program (`0x00563244`), streamed: all open and decode (`--sounds`). |
| Steam `*.ogg` | `src/vorbis.h` | Ogg Vorbis, the Steam release's sounds, music and speech: our decoder, from the Vorbis I specification. All 13463 of the Steam release decode (3231 under `silver/`, `--data=data/Steam/silver --sounds`: 3231 sounds and the 41 music tracks); a sound compared with the CD's WAV of it: correlation 0.992 (mono) and 0.998 (stereo music), the same length and level. Floor 0 is not done; none of the files uses it. |
| `chars/**/*.CHR` (models) | `src/model.h` | Known: the chunks, meshes, polygons, texture, skeleton and each bone's meshes; the layouts in `src/model.c`. All 388 of the CD and Steam releases read (`--models`, `make check`); `chars/oldman/OLDMAN.CHR` has an older skeleton (fixed point bones) and is counted apart. |
| `chars/**/*.ANM` (animations) | `src/anim.h` | Known: the tracks (position, rotation, scale) and their keys; the layout in `src/anim.c`. All 1595 of the CD release read (`--anims`, `make check`); 3 copies of an older `KNOCKDWN.ANM` in character folders (track headers ending with 0x4F) are counted apart. A rotation key's quaternion is the key before's times its axis and angle in all 14882 pairs. |
| `chars/TEMPLATE.GBL` | `src/anim.h` | The 7 template skeletons the animations are made for: their bones' offsets (`--anims`). |
| `chars/ITEMS/weapons.SCT` (items) | `src/items.h` | The item table (variable 34): 0x60 byte entries to a first word of -1, their place in the pie, kind, flags, names and icon; the fields read so far in `src/items.h`. All 122 of the CD read and their names are in the global text (`--items` lists them, and the pie the party gets from the whole start list: 92 items, each in its place). |
| `fixed.pal` | `src/game.c` | 256 colours, 8 bits a component, 768 bytes. CD 1 `SETUP/FIXED.PAL` and the Steam file are the same. |

## Characters (.CHR, .ANM)

A model's mesh holds its vertices in its bone's space (around the
bone, the mesh's middle at +0x20). The bind pose is the bones' offsets
added up from the root: y up, +z the way the character faces, 46 bones
for people (template 0).

An animation's positions are the template's; a model whose bones differ
from the template's moves by the difference (`0x0046C4E0`). Its
quaternions keep the exporter's axes (z up, right handed):
`0x004026F6` makes the matrix of (-x, z, -y, w) in the game's space (y
up, left handed), found by running the routine on a test quaternion.

A texture is rows of 256 texels; a polygon's texels start at the
texture plus the offset of its texture number (`0x00404A66`), and the
loader takes the texture from the block's +0x18, 8 bytes past the first
row in every model. The game reads them from there, and so do we.

The polygon styles in the data, by count: 0x08 Gouraud 40874, 0x02
textured 20382, 0x01 flat 2339, 0x18 1103, 0x12 236, 0x11 85, 0x00 12,
0x04 12, 0x14 4. The 0x10 styles also use the object's colour value
(`0x005600D0`), not done yet.

## A scene's camera and depth (.PAK chunks 5 and 3)

Chunk 5, the camera (`0x0046BF3C` `camera_set`): 11 floats, the lens,
the eye's x y z, the point looked at, the roll, two ranges, the film's
width. The look-at heading is atan2(dx, dz) and the pitch comes from
the slope (`0x0046BA78`); the focal length is the picture's width times
lens / film. A point goes to the camera's space (x right, y up, z
forward) and then x = w/2 + f x / z, y = h/2 - f y / z (`0x00475CA4`).
A character's place on the floor, seen this way, lands where the
pictures show it in every scene tried.

Chunk 3, the depth layers (`0x00477E80` `scene_depth_load`): the
picture in 32 x 32 tiles; each tile a list of layers, far first, each a
depth (z, 16.16 fixed point) and a run-length mask of the tile's pixels
nearer than it. After a character is drawn, each tile it touched gets
the mask of the first layer nearer than the character's z copied back
from the picture (`0x004786E8`, `0x00409880`). The layout is in
`src/scenedepth.h`. Checked in all 308: the lists, every mask's runs
(32 pixels a row), and that a tile's masks start at its corner. Four
scenes have a few layers behind the eye (negative z) out of order; the
original compares unsigned, so those are never picked, and nor are
ours. Eleven scenes have extra blocks (`+0x1C`, 0x14 bytes each: the
offset of their first tile's layers, then x, y, width and height in
tiles); engine function 78 (`0x00478080`) puts block n's layer lists,
which follow each other, in those tiles, as the scene changes (a door
opened, a wall fallen). Checked in all 308: every block inside the grid
and its lists inside the layers.

## A scene's walk zones (.PAK chunk 4)

The floor a character walks on is a set of convex polygons of type 1,
the walk zones, numbered at the polygon's +0x28. The map ends with the
findpath graph (`0x0047A428` `load_findpath_graph`): the portals (an
edge two zones share, or part of one), the walls, and the links (a step
from a wall of one zone to a wall of another); each zone lists its
polygon's edges as portals, walls and links. The layout is in
`src/scenemap.h`. Checked in all 308 scenes of the CD and of Steam:
each list's size adds up to the chunk's end, every index is in range,
each zone's polygon is of type 1 and numbered as its node. Some portals
bridge a gap between two zones that do not touch, and some scenes have
zones no portal reaches (separate floors, reached by a lift or a
script).

`src/findpath.c` finds a way (ours: A* over the zones, then the funnel
through the portals); in a test over every scene, 11767 of 12320 random
pairs of points have a way, and 98% of the straight lines between path
points stay on the zones (the rest cross a step or a bridging portal).

## Sprite banks (.SPR)

From `sprbank_load_by_name` (`0x0044AAAC`) and the blitter
(`0x00401A10`); the layout is in `src/sprite.h`.

A bank has a type, which says how its frames are coded:

| Type | Banks | Coding |
|---|---|---|
| 0 | the fonts, cursors, interface, item icons (28) | rows of skip and copy codes, the pixels in the codes |
| 1 | orbs, glass, explosions, stars, twinkles (19) | rows of skip and run codes for the shape, then the whole picture |
| 2 | `BIGTEX`, `SHADOW`, `SOLIDTEX` | the picture, raw |

Checked on every bank of the CD release by `./silver --banks`: the
frame sizes in the table and before each frame agree, every row of a
type 0 or 1 frame decodes to the frame's width, the data ends exactly
at the end of the file. Contact sheets (`./silver --bank=FONT
--shot=font.ppm`) show the type 0 banks right under the menu's
palette.

Things the data does that the loader must allow:

- Type 1 frames end with padding after the picture: leftover memory
  from the tool that wrote them (pieces of other sprites).
- The Steam release's Russian `FONT` (`languages/russian/silver/sprites`)
  was made for that release's own port. Its first word gives 38119 bytes, its frames run to 38400,
  and 369 bytes follow the last frame. The original reads only the
  size the first word gives. Ours reads a bank whose first word
  disagrees with the file to the file's end, and leaves the bytes after
  its last frame.
- Some animations name frames that the bank does not have, or go to
  entries past their end (`BIGGUNS`, `SPINALL`). The original never
  checks; those animations must never play.

Not known yet:

- What the values of a type 1 picture are. They are small and in ramps
  (the acid orb uses 0x3F .. 0x49, the glass 0x08 .. 0x0B), so they are
  probably levels in a blend table, `sprites/alphamap.SCT` being the
  first suspect. Its blitter is not found yet.
- Animation header fields 0 and 4, and commands -2 to -7.
- The flag at `+0x88` of a draw command: with bit 0 clear, the camera
  scroll is taken off the position (world space); set, the position is
  on screen.

## Texts (.eng)

`.eng` files are XOR coded: byte `i` is XORed with `(0x52 + 0x54 * i) &
0xFF`. Decoded (`0x0042C4D0` dialog_load), the file is:

- a header of u32: `[0]` the file's size, `[1]` the number of
  conversations, `[2]` of sequences, `[3]` of texts, `[4]` 1 when the
  scene loads the font `SYSTFONT`, then 12 bytes of the original's
  pointers;
- the conversations: each a 0x18 byte header (`+0` the number of its
  sequences, `+0x14` its flags, 1: it plays without stopping the game),
  then NUL ended its name, a second name (an act, `ACT_3`, or `NULL`;
  the scripts give both to engine function 75) and the names of its
  sequences, `IGNORE` among them;
- the sequences: each a 0x14 byte header (`+0` the number of items),
  then its name and its items: a text's key, or a mark (`BREAK1` ..
  `BREAK20`, `INTERUPT`, `INTERUP2` .. `INTERUP9`, `TIMED`);
- the texts, to the end: five NUL terminated fields each, the key
  (`START`; `$`, `+` or `?` first for a choice), the speaker (a last
  digit its instance), the colour (`RED`, `BLUE1`, `BLUE2`, `GREY`,
  `GREEN`, `PURPLE1`, `PURPLE2`, `BROWN`), an animation (empty in all
  but a few), and the text (a form feed starts a page).

How a scene plays them is in `src/dialog.h`. Checked (`make check`,
`--texts`): every file of both releases reads to its last byte, and
every name links to a sequence, a text or a mark. The menu's texts are
in `levels/global/global/GLOBAL.eng`; the CD here is the Dutch release.

## Fonts

A font is a type 0 sprite bank of 256 frames, a frame a character
(`FONT`, `SMALFONT`). `0x004033DF` measures it: the line height is the
tallest glyph from `' '` up (at least 4), the top the smallest y
offset (at most 0). Text advances by a glyph's width, plus 1 after a
glyph that is not a space (`0x00413BE4`). `SMALFONT` has capitals only.

Text is drawn shaded: each pixel becomes `max(1, pixel + shade)`. The
font's pixels are in the first 32 colours, which every screen takes from
`fixed.pal`; the parchment's palette has text colours at 144 and up.

## Scripts (.SCT)

A `.SCT` file is a checksum, the plain sum of every byte after it, and
the script: a header of eight u32 (`src/script.h`), the code, the entry
table, the data and the relocations. A relocation's low 30 bits are a
word index; bit 31 puts the word in the data (else the code), bit 30
points it into the data (else the code). The header's fourth word is the
data size: the relocation table's offset less the data's, in all 460
scripts.

The code is s32 words:

| Item | Words |
|---|---|
| Block | -4, length in words from the -4, statements |
| Expression | -3, item count, items |
| Label | 0, kind, then by kind: 1 call (entry); 2 engine variable (0, index, size); 3 engine function (id, argument count, the arguments); 4 field of an engine object (kind, offset, size); 5 data array (address, an index expression); 6 data word (address); 7 data address; 8 engine function's address (id, 0) |
| Assignment | 7 and the operator (0 ++, 1 --, 2 =, 3 +=, 4 -=, 5 \|=, 6 &=), then an expression for 2 to 6 |
| Keyword | 1 and 0 if, 1 else, 2 return, 7 while, 8 break, 9 switch; 14 in an expression makes the result a float |
| Switch | 1, 9, case count, default offset (-1 none), 64 values, 64 byte offsets from the switch; then the expression and the block |
| Constant | 2, value |
| Operators | 3 (1 + 2 - 3 * 4 / 5 % 6 \| 7 & 8 ^ 9 << 10 >>), 4 (0 <= 1 >= 2 == 3 != 4 < 5 >), 6 (0 && 1 \|\| 2 !), 6 followed by its operand as an expression |

A label in an expression may carry a modifier in its kind's high bits:
`0x80000000` negates, `0x20000000` is `!`, `0x40000000` is `~`.
Expressions run left to right, with no precedence.

One CD script (`levels/LMETALON/BLACK_IN/BLACK_IN.SCT`) has a block
whose length runs past the next entry's start; the interpreter takes the
`-4` it meets as the block's new end and carries on, as here.

The Steam release's scripts call engine functions 308 and up, which the
CD program does not have (12 calls).

`sprites.SCT` calls engine function 185 with its list of 41 bank names
(the list ends on an empty name, then NULL). `levels.SCT` builds the
level table (`src/level.h`): 13 levels, 397 scenes.

The original reads a `.PAK` front to back (`pak_read` `0x0041F298`
returns where it is and moves on): chunk 0 as 0x28 and 4 bytes, the
palette, the picture; then `scene_chunk3_load` (`0x00477E80`) reads
chunk 3 as a 0x20 header (its +0x1C a count) and entries of 0x14
bytes, then three blocks, each a u32 length and its bytes, which fill
the chunk exactly in all 308; `scene_map_load` (`0x004BCA64`) chunk 4
(the original names it after `.MAP`); `0x0046BF3C` chunk 5 (after
`.CAM`); chunk 6, 256 KiB, goes to `0x005D7DE0`.

`chars/charstat.SCT` points variable 33 at the character table: 198
entries of 7 words, the first the name (DAVID, CHIARO, ... SUMGOL), up
to an entry whose name is 0. Before relocation a pointer is a word
index into the data. `chars/chartemp.SCT` points variable 70 at the
character templates engine function 151 uses: 2 words an entry, the
first pointing at {name, place word}. Each character has
`chars/<name>/<name>.SCT`, whose entry 1 and entry 0 fill the object's
parts (entry 0 its statistics, field kind 3). The other words of both
tables are not known yet.

## Saved games (ours, .slv)

The original writes `SAVEGAME\<n>.SAV`, its number as 8 digits
(`0x00529200`): a 0x8C byte header of offsets, then copies of its
memory (`savegame_save` `0x00528948`): the level and scene
(`0x005C9B14`, `0x005C9B10`), the scene's and two global scripts'
images (`0x00565D00`, `0x005D39E8`, `0x005D3A00`), the pies
(`0x0045020C`), each hero's 8 bytes of flags and its 0x120 byte
statistics part, the game history with the heroes and the scene kept
as if it were left (`history_keep_object`, `history_leave_scene`,
`0x0051F928`), two floats, the music's name and position, and the
timers (`0x00692408`, 0x18 bytes). Ours does not read those files: its
memory is not the original's.

Ours writes `<save folder>/<n, 8 digits>.slv` (`src/save.c`): the
8 bytes `SLVSAVE1`, then chunks, each a 4 character tag, a u32 size
and the data, little endian:

| Tag | Module | What |
|---|---|---|
| `HEAD` | game.c | version 1, the description (u32 length, bytes), the level, the scene |
| `GAME` | game.c | the arrival door and kind, a scene before, the homes and walkers, each hero's place and angle |
| `VARS` | script.c | the 102 variables, the 13 object kinds' addresses |
| `HEAP` | script.c | every heap block: its index, size and bytes |
| `SCRS` | script.c | every loaded script: its slot, name, size and bytes |
| `OBJS` | object.c | the objects' table, the selection, the lists' counts, the character scripts' names |
| `PIES` | pie.c | the global pie and the characters', the item objects |
| `HIST` | history.c | the misc and kept records |
| `AI  ` | ai.c | the objects with an AI, the waypoints, the bosses' globals |
| `DIAL` | dialog.c | the hero who talked last, the mark |
| `CLOK` | clock.c | the ticks, the clock, the random number state |

A save leaves the scene, as a load enters it, without its leave entry
(`0x00692490`), writes the chunks, then enters the scene again; a load
starts a game, puts the chunks back, moves each script to its saved
slot (the saved bytes hold that slot's addresses), and enters the
scene. Checked: a game saved on the test route in Rain (`--route`,
`--ticks=600000`, `--save=98`) loads (`--load=98`) to the same frame,
byte for byte.
