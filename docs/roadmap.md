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

## 1. The program's skeleton (done)

WinMain, the window, the window procedure, the main loop and the game
state machine, mapped in docs/reverse.md. The routines reimplemented
carry their address and their IDA name.

## 2. Formats (done, but for a few)

Done, each checked over all the data (`make check`, docs/formats.md):
the scenes and their maps, depth and colour tables; the sprite banks;
the texts (`.eng`); the fonts; the scripts (`.SCT`); the models and
animations; Smacker videos; WAV and Ogg Vorbis. Not yet: the blending
of type 1 sprite frames, the two line-doubled videos, the Steam
release's `.smg` videos.

## 3. Characters (done)

The models and animations posed and drawn by our software renderer in
their scenes, behind what is in front of them, with their general and
own animations, the stands, walking by the original's paths and walk
zones, flying, lifts and rafts.

## 4. The game (in progress)

Done: the start as the original runs it: the intro movie (game state
16, again after 2000 idle ticks in the menu), the main menu, a new
game; the in-game menu Escape opens (state 6: options, quit); the options'
sliders and choices (the volumes, the brightness, the preferences);
saves and loads (the LOAD page, the save page of engine function 302, and
SAVE in the in-game menu, ours; a save's name typed in); the Steam release's languages (ours:
LANGUAGE in PREFS, from the main menu); the cut
scenes the scripts play (engine functions 203, 204); the script interpreter and most
engine functions (`--scene-scripts` lists the 16 the scenes' starts
still meet; the test route meets a few more later); the scene objects, doors (cleared, locked, secret, keys),
exits and the game history between scenes; conversations, the
question box and the timers; items, the pie, chests, items on the
ground, gold and the counters, picking up and dropping; the AI's
behaviours (groups, sensing, waypoints, action lists with the talk
states, swooping, perching, companions, followers, generators,
wanderers, shooters on their perches, those who change weapon, the bored)
and several bosses' variants (the demon, the hounds, Angus,
the dragade's coming, the Arena's fire boss); not yet behaviour 3, nor four of
the list actions; combat (moves, damage, death, the dodge, projectiles,
the wand, the orbs' bolts); particle and composite effects; the game over.

The test route (`tools/routes/start_to_end.txt`, `--route`) plays the
whole game in one run, 435 scenes from a new game to the credits, with no
item given (it heals its heroes, so it says nothing of how hard the
fights are): from the opening on Dockside through Verdante, Haven, the
gnomes, Rain, Inwiztow (fire magic), Winter (Angus, the ice orb), back
to Velding, Verdante again for the city key, Rain's tavern, TownGate's
bell and the boatman to Thaddeus, the vision of Silver's throne room,
the Spires as far as the Window (Jag and the dragade), back by the
Steproom, the Arena's fire boss and the Fire Tree, the swamps to the
monastery (Cagen joins), LOCTOMON's mad monks, MonkCave's monk, Whittle's
scroll, the ethereal potion's look into the past (Ruben's death) and
Ruben's mill, where Chiaro is met and the lightning orb is found.

Then, from the
camp to the Turret and Glass' palace (the Bronze Key from the Tarasque
in SWAMP3 unlocks it), the throne room's blue draco (its take-off, then
a plain fight), back to the camp (Ben's news of the ambush at Chains,
Fatbob's password), Mildew's cellar, RAY_SEC's bell rung with a spell,
the sewers to the valve spanner, the sluice opened in AdeSew02 (Silver
with Khan and Glass on his throne), the Temple (the skaven kill
Muscles), the Rat God and the acid orb, River, Rain_W and CLD_RD_3 to
FLD_KNGT, R_Bridge, Bunks, RayRound and RayStair (Khan's ambush),
RayJoin, Jack2 (its door needs the Barracks Key from PALACE34), Jackjoin
and Jack3 to Chains: Jeremiah's Gold Key taken by the lizard boss, the
Duke in his cell, ARCHES' lever, Fuge beaten in CHAIN, the warden's Cell
Key in MOSSLINK, the Duke and Clay freed, and Glass in her throne room
sending David to Deadgate; the captain's passage from Dockside, Deadgate's
skeletons, Ganitos in BONEYRD3, Boney in BONEYRD2, Dead John in PitProp
naming William, and back at the camp Ben's berserker move (act 8).
Then the last orbs: the Scroll of Revelation from Scruttoc in the Bone
Yard opens the Dig (time); PathEnd's mimic (a chest that fights) holds
the Bone Key to Atro, where the Dead Queen falls in ATRO8 and ATRO10's
teleport pads lead down to the light orb. With all eight, act 9 at the
camp: the Duke's news of Metalon, Glass' offer, the choice of two
companions and the beam to Metalon; Metalon's guards, the maze around
BLACK_2's canal and its far-bank archers (magic), the Anelectus from
KINGHD_3 and the blood falls drained, Rend in BLACJOHN, the palace's
gate, S_ROOM_2's levers and cell, S_ROOM_3's teleport, the throne room:
Silver's bolt at William, Silver and his orb beaten; Nether, where
Apocalypse flies in, talks and fights (variant 19: on the ground,
from the air with its bolts, its fall and return); the outro: the
heroes brought back (engine function 221), the run from the collapsing
palace, the ship and OUTCOMP.AVI, engine function 38 and the credits
(game state 14: the scrolling text, the pictures of levels/credit at
their lines, the music), then the main menu. So
the story plays from start to end.

The map of Jarrah and its travel (game state 11) are done, and the
inventory page (state 10) that opens it by touch; a party arriving by
a door walks in from it, three or more fanned out. The CD's intro is left: Indeo 3's tables
are in no file of the game (the Steam intro plays).
Done since: the fights of Fuge, the Tarasque, the samurai imp and his
golems, Tyronis' following, the imps that call for more, the demon's
imps and behaviour 7's levels 3 and 4; the characters' arrival effects
and fades; animations that carry the character (a lunge goes forward);
the damage numbers; the immunities; Falcon against Apocalypse; hidden
chests, the amulet and the rings; the staffs' and bows' power; the orbs'
effects on the ground; the shadows; the summoned golem and the werewolf;
Silver's orb with its eight elements, Maim, and Apocalypse's end; the
screen's flashes (thunder, spells, bosses) and shakes; the domes, the
rays of light and the characters' glow.
Next: a full play by a person, with a gamepad and by touch. Small things
left: how much a resisted blow hurts (statistics +0xA8), which stays
out (its routine is by the copy protection).
Result: Silver playable from start to end, as the original.

## 5. Sound and movies (most done)

Done: our WAV, Ogg Vorbis and Smacker decoders; the mixer (twelve
channels like the Miles samples); the sound effects of `sfxdefs.SCT`;
the music and speech streams (fades, two part tracks, speech that
turns the music down); the game's videos. The Steam release's `.smg`
videos (ours worked out: LZ4 frames) and its `.ogv` movies (our Theora
decoder, the sound streamed into the mixer). Not yet: the CD's Indeo 3
AVIs, the
`.smg` videos' frame rates (the files have none).

## 6. Controls (started)

The gamepad and touch controls of docs/controls.md. Done
(`src/player.c`, `src/input.h`): the engine sees only actions; the
first selected hero walks the way the stick or arrows point, or to the
floor under a click or tap, and through a door it walks into; the
focus on the things in reach (talk, open, pick up, unlock, hotspots,
doors),
R1 / L1 to step through them and the original's pointer marking the
one A uses; the item ring (open, choose, equip); the map and the
inventory page; attacks, the stance's flicks, the dodge, the shield
(R1 held), the special move (X held), the target (L1); the heroes
(d-pad: the next, all; the keys 1 to 3, Tab, '); Start for the menu.
Running with the stick pushed fully; the special move's power. Not
yet: a check of
the whole game on a gamepad and on touch.
Result: the whole game played on a gamepad.

## 7. Widescreen

The camera rules with a wider view, the per-scene checks of
docs/widescreen.md, and the extension art pipeline: export, neighbouring
views, outpainting, packing. Result: every 640 wide scene with art at the
sides, shipped as a separate pack.

## 8. Ports (started)

Linux and the Steam Deck, Windows, Android, PS Vita, PSP. Android came
first, from `../sanitarium`'s backend: the APK builds, installs and
reads the Steam data from the app's folder (docs/platforms.md). Still to
check on devices: touch play and the pads.
