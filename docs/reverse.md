# Reverse engineering silver.exe

What we know about the program, and how to read it. Addresses are those
of `decomp/silver_unpacked.exe` (never committed), which IDA opens as
`decomp/silver_unpacked.exe.i64`.

## Tools

- **IDA Free 9.5**, driven through the `ida-mcp` server. Its local tools
  (`disasm`, `xrefs_to`, `callees`, `callgraph`, `rename`, `find_regex`)
  have no limit; `decompile` uses the cloud decompiler, which is rate
  limited, so keep it for long or hard routines and read the assembly
  first.
- IDA Free has no batch mode (no `idat`, and `ida -S<script>` is
  refused: "Unknown switch '-S'"), so a whole-program listing cannot be
  scripted. To make one, in the IDA window: **File > Produce file >
  Create ASM file**, saved as `decomp/ida/silver.asm`.
- Names given in IDA during the work are listed below, so they can be
  given again in a new database.

## The program

- Compiled with **Watcom C** (the `clib_` runtime, `__CHP`): arguments
  go in `eax`, `edx`, `ebx`, `ecx`, then on the stack; functions save
  the registers they use. A few hand-written assembly routines (the
  sprite blitter at `0x004019B0`) pass everything in registers.
- **Windows calls** all go through one thunk, `winapi_thunk`
  (`[0x006A6228]`), so the API called is told from its arguments. The
  engine starts at `WinMain` (`0x00419E10`).
- **Source files.** Asserts pass `__FILE__`, so 558 functions name the
  file they come from. `tools/module_map.py` turns those into address
  ranges (`decomp/ida/modules.txt`): about 1300 of 3414 functions are
  placed in a file.

## The skeleton

| Address | Name | What it does |
|---|---|---|
| `0x00419E10` | `WinMain` | Keeps `hInstance` (`0x0059145C`) and the command line, then loops: `msg_pump`, then `game_state_step`, until the pump says to stop. |
| `0x0041A51C` | `window_create` | The single instance check ("Silver is running, don't mess."), `RegisterClassExA` (class "Silver", icons "SilverIcon" and "SSilverIcon", `_WindowProc@16`), `CreateWindowExA` (`WS_EX_TOPMOST`, `WS_POPUP`). The window is in `0x00591460`. |
| `0x0041C798` | `msg_pump` | `PeekMessage` and dispatch; returns 1 while the game runs. |
| `0x0041CC98` | `_WindowProc@16` | `WM_ACTIVATEAPP` (0x1C): on losing focus it saves the mouse position and releases the surfaces (`0x00529A18`); on regaining it restores them, and redraws by game state. Also `WM_DESTROY` (2), `WM_ERASEBKGND` (0x14, handled), `WM_SETCURSOR` (0x20, hides the system cursor), `WM_POWERBROADCAST` (0x218, refuses to suspend). |
| `0x0041A16C` | `game_state_step` | One step of the game, switched on `g_game_state` (`0x0055D030`). |

### Game states

`g_game_state` (`0x0055D030`), as `game_state_step` handles them. A
handler that returns a value sets the next state. Names are ours.

| State | Handler | What it is |
|---|---|---|
| 1 | `state_in_game` `0x00444D3C` | A frame of the game. |
| 2 | `state_main_menu` `0x004132D0` | The main menu. The first call opens `silver\intro\silver2.smk` (Smacker), the menu's palette, and the sprite banks `SLIDER`, `FONT`, `SMALFONT`, `MOUSE`, and puts the mouse at (320, 240); later calls run `main_menu_tick` (`0x0041360C`). Returns the next state. |
| 3 | | A fatal error with the message "SILVER". |
| 4 | `avi_play_file` | An AVI from the name at `0x00591210`, then state 2: the main menu sets it to `INTRO.AVI` after 2000 ticks with no input (`0x00413999`, the count at `0x0055CA64`). Ours: `src/movie.c`. |
| 5 | `0x00445F68` | Leaves the game, then state 2. |
| 6, 8 | `state_in_game_menu` `0x00534454`, `state_save_menu` `0x0053442C` | Both run `menu_state_run` (`0x0053447C`) on a page over the parchment (`menu_parchment_enter(1)`), the speech paused: 6 the in-game menu (`0x0056ACD0`: LOAD, OPTIONS, QUIT, BACK), which Escape opens in the game (`0x00445229`); 8 the save page (`0x0056A570`: four slots, SAVE). `menu_run`'s 2 leaves the game (state 5), 4 or 6 goes back to it (state 1), 5 loads (state 7). |
| 7, 15 | `game_new_init`, `game_level_enter` | Starts a game (loads `levels.sct`, ...), then state 1. |
| 9 | `state_cut_smacker` `0x00444520` | A Smacker cut scene, `\silver\intro\<name>.smk` (engine function 203 `native_play_smacker` `0x0041DA5C` names it at `0x00591228`): `cut_smacker_open` (`0x0044455C`) centres it, `cut_smacker_frame` (`0x00444844`) shows a frame a call, fades from 0x22 frames before the end, and after the last goes back to state 1. One wider than 640 pans (`0x00444AA4`). |
| 10 | `0x00451200` | In `invpage.c`: the inventory page (the ring's BACKPACK, octant 0, `invpage_ask` `0x004511DC`), from which the map opens too. |
| 11 | `state_map` `0x00535814` | The map of Jarrah (`teleport.c`): see "The map". Ours: `src/mapscreen.c`. |
| 12 | `avi_play_file` | An AVI (engine function 204 `native_play_avi` `0x0041DA90` names it at `0x00591210`), then state 1. |
| 13 | `0x004458EC` | The pause: `in_game_keys` (`0x00445650`) sets it on key 0x35 or the configured one, and draws `PAUSE`. |
| 14 | `0x00540CD4` | Near `ai_apoc.c` / `treasure.c`. |
| 16 | `avi_play_default` | The default AVI, then state 2: the first state, `window_create` (`0x0041A57B`) sets `INTRO.AVI` by `avi_set_default` (`0x0041DAC4`). |

The window procedure's redraw (on regaining focus) has its own switch on
the same states.

## Sprites

| Address | Name | |
|---|---|---|
| `0x0044AAAC` | `sprbank_load_by_name` | Loads `SILVER\SPRITES\<name>.SPR` into the bank table `0x005D6FA8` (a pointer per bank id), its name in `0x005D6FA0` (10 bytes a bank). |
| `0x0044A590` | | Links a bank's animations. |
| `0x0043C1EC` | | Draws a sprite command (a structure: bank, frame, x, y, flags). |
| `0x004019B0` | | The type 0 blitter: `0x00401A10` clips, `0x004019C0` copies. |
| `0x00413A98` | `cursor_draw` | Draws the cursor: bank 31 (MOUSE), frame 0, at the mouse. |

The format is in docs/formats.md and `src/sprite.h`.

## Other names given

| Address | Name |
|---|---|
| `0x0041C8F8` | `fatal_error` (a message box, then exit) |
| `0x00446630` | `levels_sct_load` (`\silver\levels\levels.sct`) |
| `0x00446668` | `sprites_sct_load` (`\silver\sprites\sprites.sct`) |
| `0x00414E14` | `avi_play_file` |
| `0x00414EF0` | `avi_play_default` |
| `0x00445D50` | `game_new_init` |
| `0x00444C90` | `game_level_enter` |

## The main menu

`state_main_menu` (`0x004132D0`), on its first call, opens
`silver2.smk`, loads `menu.raw` (`menu_parchment_load`), `fixed.pal`
(`fixed_pal_load`), the banks `SLIDER`, `FONT`, `SMALFONT`, `MOUSE`, and
opens the page `g_menu_main` (`0x0056ADC0`). The palette is the video's
with colour 0 black and colours 1 to 31 from `fixed.pal` (the first
0x60 bytes are copied over). It fades in over 64 ticks
(`palette_fade_start`, `palette_fade_step`, 16.16 steps).

`main_menu_tick` (`0x0041360C`) plays a video frame a tick, runs the
menu (`menu_run`), draws the cursor, and plays an ambient sound every
100 ticks. `menu_run` returns 2 (quit: fade, state 3), 4 (START: fade,
state 15) or 5 (a loaded game: state 7). After 2000 ticks with no
input, it plays `INTRO.AVI` if there is one (state 4).

| Address | Name | What it does |
|---|---|---|
| `0x0053183C` | `menu_open` | Sets the font (FONT, its line height) and the page. |
| `0x00533C9C` | `menu_run` | Lays out and draws the page, then does the action (`g_menu_action`, `0x00692FE8`): 1 quit, 2 back (pop the page, call its close callback), 3, 4 (sets `g_menu_start` `0x00692FA4`), 5 .. 11 open the item's page (open callback item[3], close callback item[4]). The page stack is at `0x006927F0`, its depth `0x00692FF4`. |
| `0x00531E14` | `menu_layout` | The page's first y: 240 minus half the height of its text lines (line = font + 8; types 8 and 9 not counted), at least 32. Then each item by type. |
| `0x005322A8` | `menu_button` | A text item. Under the pointer (`point_in_rect` `0x0053274C`, half open) when no question is open; a click or the item's hotkey (`0x00533C30`) sets the action and the current item; type 10 sets its variable to 1 instead. Drawn with `style[0]`, or `style[1]` under the pointer. |
| `0x0053391C` | `menu_question` | Type 14: "question (yes/no)" on one line, centred; writes 1 or 0 to its variable. Escape is no. QUIT's variable is `g_menu_quit_answer` (`0x00692FA0`): 1 becomes action 1, 0 action 2. |
| `0x005321BC` | `menu_line` | Type 16: a literal string in SMALFONT, 6 pixels a character, centred, shade -7. It upper-cases the text first (the call is into the encrypted runtime; SMALFONT has capitals only). |
| `0x0053437C` | `menu_hover_sound` | Plays sound 1 when the pointer reaches a new item. |
| `0x0053111C` | `menu_parchment_enter` | The LOAD and OPTIONS pages' open callback (`0x00530E50`): saves the palette, takes `menu.raw`'s (`g_parchment_palette` `0x006924F0`), and draws `menu.raw` (`menu_parchment_draw`, `blit_640x480`). `0x00530E80` goes back. |
| `0x005343F4` | `native_save_menu` | Engine function 302, f302(value): keeps the value (`0x00693010`) and goes to game state 8, the save page. A save made there writes the value as the scene's act (`0x00528959`). 48 scenes call it, the save points. (Engine function 0 is `0x00514108`, a lift's +0x68 set: GoingDwn's `f0(lift, 1)`.) |
| `0x00532E70` | `menu_save_list` | Type 5: 8 rows of the 64 slots (`0x0052874C` reads their names, EMPTY for none), the top `0x00692FC8`, the chosen `0x00692FB4`; up, down, page up, page down and home move it; a double click (25 ticks) chooses: value 5 loads, 6 saves. |
| `0x0053352C` | `menu_save_name` | Type 6 (`draw_input_box`): a box 22 characters wide at y 32 with the name, 21 characters at most, typed in (Return ends, Backspace); with +0x16 bit 0 shown only (LOAD). |
| `0x00534CC4` | `menu_scroll_arrow` | Type 11: a FONT glyph (7 up, 8 down) that presses DirectInput up (0xC8) or down (0xD0) while under the pointer. |
| `0x00528948` | `savegame_save` | The game into `SAVEGAME\<n>.SAV` (docs/formats.md). |
| `0x005292BC` | `savegame_load` | A saved game back; the scene is entered without its leave entry (`0x00692490` set). |
| `0x00529200` | `savegame_name` | `%8d`, spaces as `0`, then `.SAV` in `SAVEGAME\`. |
| `0x005324A0` | `menu_choice` | Type 2: the option the variable holds, drawn at x 466. A click on it (or the label's hotkey) moves to the next option, after the last the first, plays sound 2 of race 0x52 in the main menu (state 2) or 0x60 elsewhere, and calls the callback when the value changed. Record: variable, callback, count, options (text record, value; a null record ends them), the text shown. |
| `0x0053286C` | `menu_slider` | Type 3: SLIDER.SPR's track (frame 0) at x 466 and the knob (frame 1) at (value - min) / (max - min) of the track less the knob; MIN and MAX in the small font under it (`0x00405C7A`, 6 pixels a character). While the button is held over the track (16 pixels more either side), the value follows the pointer's x. Record (0x1C bytes): variable, callback, min, max, MIN and MAX text records, flags (+0x1A: 2 dim knob at min, 8 sound 0x62 on a move, 0x10 at every move, else when the pointer moved 8 pixels from `0x00569DC0`, 0x20 the sound at the new effects volume). |
| `0x00532C90` | `options_sfx_volume` | SFX_VOL's callback: sets `0x00569DC4`; the music, when it stands for an effect, to half; every effect playing to its volume times this / 255, halved. |
| `0x00532D80` | `options_music_volume` | MUS_VOL's: the music, when it plays as music, to half the value. |
| `0x00532DE0` | `options_speech_volume` | SPEC_VOL's: the line playing to half the value. |
| `0x00532E34` | `options_brightness` | BRIGHT's: `brightness_set(value, 0, 0x7F, 1)`. |
| `0x0050A00C` | `brightness_set` | Keeps the level to 0 .. 10 in `g_options_brightness` (`0x00569DD0`), then `brightness_palette` on the colours given. |
| `0x0050A078` | `brightness_palette` | Each colour through `brightness_colour` with the level's gamma (`brightness_gamma`, `0x00568780`: 1.5 down to 0.5 by 0.1, 1.0 at 5); at 1.0 a copy. |
| `0x0050A210` | `brightness_colour` | floor(pow(c / 255, gamma) * 255 + 0.5), kept to 0 .. 255; 0 stays 0. |
| `0x00531A68` | `options_left_mouse` | LFTMOUSE's callback (`0x005356D8`): copies one of two 0x70 byte tables (`0x0056AF3C` YES, `0x0056AECC` NO). `mouse_swap_buttons` (`0x004B5180`) swaps the buttons' bits when it is YES. |
| `0x00531478` | `menu_blend_table` | A 256 entry table (`0x00692B98`): for each colour, the nearest to `colour * 2.3 + colour[120] * 0.4`. Not used yet. |

The options (`0x00569DC4` .. `0x00569DE4`, src/options.c): SFX_VOL,
MUS_VOL and SPEC_VOL 240, BRIGHT 5, MENU_SET 1 (read by
`piemenu_input`), AUTO_RAN 1 (read by `0x00508214`), COM_DIA 2 (1 text,
2 speech; read by the dialog), ENERGY 1 (ALWAYS 0, BATTLES 1; read by
`0x004543CC`), LFTMOUSE 0.

Items are 24 bytes: the text record, a parameter, the action, the open
and close callbacks, the type (low 16 bits) and flags (high 16 bits; 4
centred). A text record is the key, the text (filled at run time) and
two style indexes. A style is 8 shades; the main page's
(`0x00569EFC`) starts -3, 0, the parchment pages' (`0x00569F1C`) 144,
160.

| Type | What |
|---|---|
| 1, 4, 7, 8, 10 | A button (`menu_button`). 8 is BACK; 10 sets a variable. |
| 2 | A button and a choice, its value at x = 466 (`0x005324A0`). |
| 3 | A button and a slider at x = 466 (`0x0053286C`). |
| 5, 6, 11 | The LOAD page's save slots (`0x00532E70`, `0x0053352C`, `0x00534CC4`). |
| 9 | A heading at y = 80. |
| 12 | Sets y. |
| 13 | Sets the style. |
| 14 | A question (`menu_question`). |
| 15 | `0x00534728`, 21 lines high. |
| 16 | A literal line (`menu_line`). |

The pages, from `g_menu_main`: MAIN (START, LOAD, OPTIONS, QUIT, the
copyright line), LOAD `0x0056A6B0`, OPTIONS `0x0056AC28` (PREFS
`0x0056A878`, SOUND `0x0056A7B8`), QUIT `0x0056AD78`. `src/menu.c`
transcribes them.

## Scripts

`interp.c` in the original. `src/script.c` follows it routine for
routine; docs/formats.md has the bytecode.

| Address | Name | What it does |
|---|---|---|
| `0x004F8CC8` | `script_load` | Reads the file, checks the sum ("Script File Checksum Error"), then relocates. |
| `0x004F8AC8` | `script_relocate` | Makes the entry table, data and relocations into addresses. |
| `0x004F8C44` | `script_run` | Runs entry n ("Trying To Call Script #%d"). |
| `0x004F7800` | `script_run_block` | The statement loop; calls itself for blocks. Its state is global: `g_script_returning` (`0x00691A14`), `g_script_depth` (`0x0056825C`), the switch stack (`0x00691A2C`, top `0x00568258`, 128 words), `g_script_breaking` (`0x00568254`). A while gives up after 10000 turns. |
| `0x004F82E8` | `script_evaluate` | An expression: two values and a pending operator, paired left to right. |
| `0x004F87E8` | `script_operate` | The operators. |
| `0x004F8010` | `script_assign` | The assignment operators. |
| `0x004F902C` | `script_modify` | The label modifiers. |
| `0x004F9000` | `script_to_float` | The result as a float (keyword 14). |
| `0x004F80E8` | `script_object_base` | The object a field label reads: kinds 0 and 7 the running object (`g_script_object`, `0x00691A28`), 12 its +0x64, 1 and 11 the pointer at +0x64, 3 +0x6C, 4 +0x70, 5 +0x7C, 6 +0x80, 10 +0xD8, 8 `0x00691660`, 9 the scene's entry (`g_scene_entry`, `0x00691668`), 2 `0x00691860`. |
| `0x00403AB0` | `script_call_native` | Calls engine function n from the table at `0x00568264` (308 functions) with up to four arguments in `eax`, `edx`, `ebx`, `ecx`. |

The engine variables the scripts see are a table of 102 addresses
(`g_script_variables`, `0x00562954`). Known: 0 the level (`0x005C9B14`),
1 the scene (`0x005C9B10`), 4 and 5 the mouse (`0x0055CFEC`,
`0x0055CFF0`), 26 the level table (`0x0069166C`), 85 the menu page.

## A new game

`game_new_init` (`0x00445D50`) resets the memory pools and many
systems, runs `sprites.sct` (`sprites_sct_load`: engine function 185,
`native_load_banks` `0x0044A518`, loads each bank of the list through
`sprbank_load_by_name`; `sprbank_find` `0x0044A4B0` compares all 50
name slots, free ones included) and `levels.sct`, then
`game_start_place` (`0x004466F4`) finds level "VERDANTE", scene
"DOCKSIDE" in the level table, comparing without case (the table has
"Dockside"), into variables 0 and 1. `game_level_enter` (`0x00444C90`)
loads the scene: `scene_background_load` (`0x004B7CC8`) opens the
scene's folder and its name, or `repN` when the scene entry's +4 is N,
and `.PAK`.

## Scenes and their scripts

`scene_enter` (`0x004BBBD8`, from `game_level_enter`) keeps the last
level and scene (`0x00595698`, `0x005956A0`), sets the scene entry's
+0x30 bit 0, stops on bit 2 ("Can't Run Scene"), and loads the scene's
script `SILVER\LEVELS\<level>\<scene>\<scene>.SCT` through
`script_load_scene` (`0x004F81D8`) into `g_scene_script`
(`0x00565D00`). It then loads the background, the text (`.ENG`) and
the rest, and last runs the script's **entry 0** and gives the script
an object (`0x004BC4F8`, pool `0x005D3C7C`, magic `0x05464563`).
`scene_leave` (`0x004BB4AC`) runs **entry 2** unless a save is being
loaded (`0x00692490`). `object_run_script` (`0x004BC8B4`) runs
**entry 1** of the script at an object's +0x64 each tick;
`object_free_script` (`0x004BC8EC`) frees it.

Scene animations: engine function 160, `native_scene_anim`
(`0x00512240`), builds "`<level>\<scene>\<name>.smk`" and
`scene_anim_open` (`0x0051233C`) opens it with SmackOpen (flags 0x200
when preloaded, else 0xFE000) at `g_place_x`, `g_place_y`
(`0x0069235C`, `0x00692358`, script variables 22 and 23), drawing with
SmackToBuffer into the background. The control block (4th argument):
word 0 at 0 holds the video, `scene_anim_destroy` (`0x005125C8`) sets it
to -1; word 1 is the frame shown (Smacker +0x374). Without flag 1 the
video stops at its last frame and ends after two more ticks
(`scene_anim_tick` `0x00512670`, +0x1C). `src/sceneanim.c`.

Field kinds (`script_object_base` `0x004F80E8`): 0 and 7 the running
object (`0x00691A28`, variable 37), 12 its +0x64, 1 and 11 the pointer
at its +0x64, 3 +0x6C, 4 +0x70, 5 +0x7C, 6 +0x80, 10 +0xD8; 2
`0x00691860`, 8 the pointer at `0x00691660`, 9 the scene entry.

`./silver --scene-scripts` enters every scene in `levels.sct` and runs
its entry 0: 266 of the 397 scenes are in the data (131 were cut), 2
have no script, and 96 starts stop when they write to a character that
engine function 147 (`0x00432754`) should have made. The list of
functions still missing, by calls, is in `build/scene-scripts.txt`.
`./silver --script=<name>` prints a script as C-like code.

## Characters

A new game loads and runs, besides `sprites` and `levels`,
`game_load_extra_scripts` (`0x0044631C`: `chars/extra`,
`sprites/alphamap`) and `game_load_char_scripts` (`0x00446424`:
`damage`, `door_key`, `charstat`, `fxscrdef`, `chartemp`; run in the
order damage, chartemp, fxscrdef, charstat, door_key). They stay
loaded: variables point into their data.

Engine function 147, `native_new_character` (`0x00432754`), takes
(&position, name, angle, word). It fills `g_place` (`0x00691860`, field
kind 2): the word at +0, x, y, z at +0x10 (the original shifts them by
16 and back), the angle at +0x1C (360 added when negative). It then
calls `object_new_by_name` (`0x004BC294`), which upper-cases the name
and goes by its first letter: H, F, N and B make a character
(`object_new_character` `0x004C4774`), E an effect (`0x004BC3C0`, FIRE
and CHIM), I an item (`0x004F3954`). Errors -1 to -3 are fatal:
"Invalid Character Name", "Exceeded List Nodes", "Exceeded Char Slots".

`object_new_character`: at most 15 in the hero, enemy, NPC and
inanimate lists (`0x00445A8C`: HERO_L 8, ENEMY_L 8, NPC_L 16, ITEM_L 32,
INANIMATE_L 8, nodes of 0x68 bytes, the object at +0x64); an OBJECT of
0x27C bytes (pool `g_object_pool`, 512), magic `0x05464563`, flags
+0x20 = 2 | H 0x1004, F 8, N 0x20000, B 0x80000, and by a last '.'
0x220000, '!' 0x400000 (0x420000 on a hero), '*' 0x2020000, which is
taken off. The name goes to +0x24, without its letter at +0x25.
`character_id_by_name` (`0x00446B54`) takes off a last digit (the
instance) and finds the name in the table: +0x10 = (index + 1) << 16 |
digit. `character_shown_name` (`0x00446DD8`) gives +0x68 the table
entry's +0x10, the name shown under the portrait ("David", "Grunt",
"William"; 0 for many, such as GRANDAD, FUGE and DUKE, whose +0x14 is
their speaker key) until engine function 265 sets another. `object_parts_alloc` (`0x004C636C`) makes the parts: +0x6C 0x120,
+0x70 0x60C, +0xD8 0xA44, +0x7C 0x38C, +0x80 0x15C, +0xDC; the model
+0x64 (`object_model_new` `0x0046D280`, 0xE8 bytes) comes from the
`.CHR`. `object_character_setup` (`0x004C5EDC`) runs the character
script's entry 1, then `object_new_character` its entry 0, both with
variable 37 the object. `object_place` (`0x004BC474`): +0x14 = the
place's word, the model's +0x10 and +0x1C = x, y, z as floats.

Engine function 151, `native_new_from_template` (`0x00432864`):
(template, instance, &position, angle), the name from the templates
(`g_character_templates` `0x0068D370`, variable 70) with "%s%d" when the
instance is above 0, the place word from the template. 150,
`native_init_char_at_door` (`0x004346B0`), puts it at a door of the
scene instead (the scene's doors, `0x00691674`, entries of 0x80 bytes).
105, `native_find_character` (`0x0042FC84`), finds an id in the hero,
enemy, NPC and inanimate lists; not finding it is fatal. 114,
`native_get_first_selected_char` (`0x004345A4`), returns
`g_first_selected_char` (`0x0068D688`). `heros_cfg_load` (`0x004BA364`)
reads `heros.cfg` (`heros.pla` in mode 2), which no release has.

`src/object.c` makes the object and its parts in script memory, runs the
character's script and places it; no model, animation or behaviour.
With them `--scene-scripts` stops in 13 scene starts (from 96): those
need a hero an earlier scene made (DAVID is made by `Davhouse.SCT`),
the selected hero (114) or a door (150).

## Heroes and doors

`hero_add` (`0x004DFB04`), from `object_new_character` for a hero (flag
4): DAVID (id 0x10000) goes first in HERO_L (`list_push_front`
`0x00447078`), other heroes last (`list_append` `0x00446FF0`), and the
node is kept at the object's +0x90. If the hero has no flag 0x20000 and
no one is selected, `select_char_add` (`0x005395E0`) puts it in the
SELECTED CHAR LIST (`g_selected_list` `0x0068D65C`, 8) with state 1 (a
byte at part +0x80's +0x24) and `select_char` (`0x005392B0`) selects
it: state 6, `g_first_selected_char` (`0x0068D688`), which engine
function 114 returns. The player picks another through
`select_char_by_player` (`0x0044DAB0`, from `select_event`
`0x004B3B30`). `objects_leave_scene` (`0x00448B60`), when a scene is
left, frees every object but those with flag 0x1000 (heroes) or 0x400;
a hero's +0x50 handler (`0x004C5B88`) runs instead.

Doors: `scene_map_load` reads the map from the `.PAK` (chunk 4,
`src/scenemap.h`) into `g_scene_map` (`0x00691674`). The zones are a run
of its polygons; type 3 is a door, its letter in the low nibble of
+0x2B and a slot of the header in the high nibble. `scene_door_find`
(`0x004B7C28`) finds a door by letter ("Door %c Does Not Exist in
Destination Room." when none); engine function 150 puts a character
where the slot says, the floats truncated.

Going through (`src/door.h`): `poly_clicked` (`0x004B447C`) calls
`door_use` (`0x0053AAB4`) for a door polygon. The scene entry's +0x0C +
letter * 4 holds each door's flags, named by the debug text there: 1
Locked, 2 Cleared, 4 Secret, 8 Hidden. A door is used when Cleared and
not Locked: `party_exit_by_door` (`0x0053ACA8`) checks the heroes
(`0x0053AD08`) and starts each one's walk out (`door_walk_start`
`0x0053AD70`: the hero's +0x98 the door, +0xA8 its state);
`door_walk_tick` (`0x0053A794`) walks it and at the end sets exit kind 1
(`0x00693618`) with the door, and control 0. The game loop enters the
door's level and scene (`0x00445470`); `scene_enter` takes the arrival
door from the polygon's +0x2A (`0x004BBF5A`) and clears it
(`door_arrived` `0x0053C94C`). `door_clear_tick` (`0x0053B488`):
entering a scene unclears every door (`doors_unclear` `0x0053B6D8`);
then every 32 ticks it tests one enemy a tick (`enemy_harmless`
`0x004BA578`), and when all are harmless clears every door without
flag 0x10 (`doors_clear` `0x0053B63C`). A Locked, Cleared door tries
the selected heroes' keys (`door_try_keys` `0x004BAD2C`).

`--scene-scripts` runs every scene alone, then again after `Davhouse`
(where the game makes HDAVID) with the heroes kept: 11 starts stop
alone, 3 after `Davhouse`, which need heroes later scenes make
(GRANDAD, SEKUNE, TYRONIS).

## Sound effects

From the original's `sfx_res.c` and `sevent.c` (their names are in its
messages), `0x00410AD0` .. `0x004132A4`; `src/sfx.c`, `src/mixer.c`,
`src/wave.c`.

`sound_init` (`0x00469EE4`) opens Miles on DirectSound at 44100 Hz,
stereo, 16 bit, takes twelve sample handles (`g_sfx_samples`
`0x005D8120`), builds the pitch table (`g_sfx_pitch_table` `0x0058C010`:
49 rates a quarter tone apart, 11025 .. 44099 Hz, 22050 in the middle)
and sets `g_sound_enabled` (`0x0055C9BC`). The Miles calls go through
thunks at `0x005538F6` .. `0x00553932`, told from their arguments:
`AIL_sample_status` (2 done, 4 playing), `AIL_init_sample`,
`AIL_set_sample_file`, `AIL_set_sample_loop_count`, `AIL_start_sample`,
`AIL_set_sample_volume`, `AIL_set_sample_pan`,
`AIL_set_sample_playback_rate`, `AIL_end_sample`.

| Address | Name | What it does |
|---|---|---|
| `0x00412C90` | `sfx_load_defs` | A new game (from `game_load_char_scripts`) and the main menu: loads `sound\sfxdefs.sct`, runs entry 0 (variable 14: 85 lists, a race each; 65 and 66 the override lists), and loads list 0, the general sounds, for good. |
| `0x00412D10` | `sfx_load_sound_event_list` | Engine function 189: loads a list's samples (`sfx_load_race` `0x00413044`, `sfx_load_event_samples` `0x00412F28`, `sfx_load_sound_effect` `0x004131EC`: `\SILVER\SOUND\%s.wav`, `BLANK.wav` when missing) into entry +8, counted; at most 32 lists. `sfx_free_lists` (`0x00412DB0`) frees them when the scene is left. |
| `0x00410E74` | `sfx_play` | Engine function 162 (event, object, race, place): "EventNdx = %d, RaceType = %d" when the event's sample is not loaded, else `sfx_init_sound_event`. 117 (`sfx_play_following` `0x00410DD4`) makes the sound follow the place. |
| `0x00410F3C` | `sfx_init_sound_event` | Runs an event's entries (layout in `src/sfx.c`): 0 plays, -2 plays for ever where the place is, -3 picks one of the next entries at random, -5 sets the last sound to fade out after a while, -8 shifts the pitch, -1 ends. An entry > 0 waits: the rest becomes a "Sound Event" object that `sevent_tick` (`0x00411E9C`) runs each tick, waiting on the clock (-6 jumps and restarts it, -7 waits on the character's animation, `SFX_EVENT_ANIM_SYNC`). A character has one such event (its +0x80 part's +8); a new one deletes the old. 255 entries without an end: "Timeout in init_sound_event". |
| `0x004113C0` | `sfx_play_entry` | Takes the first channel that is done (`g_sfx_channels` `0x005D7E70`, 0x34 bytes; "Used all 12 Channels"), plays once, or for ever when the object is -1. The handle is `g_tick_count` * 16 + channel + 1. Volume: the entry's (0 .. 255) * 240 / 255 (`g_sfx_master_volume` `0x00569DC4`) / 2. With a place, `sfx_place_sound` (`0x004117D4`) pans from where the place is on the screen ((x - scroll) / 640 * 64 + 64, through the camera at `0x00475CA4`, `0x0046B120`, not read). A random pitch (`sfx_pitch_rate` `0x00410B24`) when the entry's +0x10 or the shift is not 0: a rate between two of the table's. |
| `0x00412578` | `sfx_update` | Once a frame: the -5 countdowns, the fades' factor (+0x18 by +0x1C a tick; below 0 ends the sound, and the rest of the channels wait for the next frame), the places followed. |
| `0x004128E4`, `0x0041296C` | `sfx_fade_in`, `sfx_fade_out` | Engine functions 127 and 159 (handle, hundredths): the factor from 0 or 1, over hundredths / 100 * 60 ticks. |
| `0x0041188C`, `0x004119F8` | `sfx_set_volume`, `sfx_set_pan` | `SetSfxVolume` (0 .. 255, function 284) and `SetSfxPan` (0 .. 127, functions 281 and 282). |
| `0x00412AD4`, `0x00412514` | `sfx_stop`, `sfx_end` | Functions 89 (a fade of 60, or at once when variable 86 is 1) and 293 (at once). 251 (`sfx_set_rate`) sets the rate; 283 (`0x00410B08`) does nothing. |
| `0x00412434` | `sfx_stop_all` | When a scene is left. |
| `0x00411AEC` | `sfx_play_override` | Function 149: an event from the object's own list (+0xDC). Not done. |

`_fade_sfx@4` (`0x00412B70`), one of the program's two exports, is a
Miles timer callback that lowers a channel's volume; the timers are
made (60 Hz) but never started.

The clock: `clock_frame_time` (`0x0041D814`) gives the frame's time in
1/70 s (at most 5); `state_in_game` runs that many logic ticks, each
adding 1 to `g_tick_count` (`0x005D3C8C`) and 0.5 to `g_clock`
(`0x005636C0`, through `g_clock_step` `0x005636C4`): 35 units a second.
Random numbers: `clock_random` (`0x00406AF6`, `g_random_seed`
`0x00559988` = 0x27F81EC1, * 0xFFFFFFFB + 0x8FC71626 + the tick count's
low bit) and `clock_random_range` (`0x00406B20`).

`--sounds` decodes all 3203 `.wav` of the CD release (IMA ADPCM and
PCM; the ADPCM checked against macOS's decoder, the same samples) and
finds every sample sfxdefs.SCT names. `--scene-scripts` plays 1423
sound events, none missing. The Steam release has the sounds in Ogg
Vorbis, not decoded yet: it is silent.

## Music and speech

`0x0046A114` .. `0x0046B114`; `src/stream.c`. Four Miles streams:
`g_stream_old` (`0x005631EC`), `g_stream_music` (`0x005631F0`),
`g_stream_next` (`0x005631F4`) and `g_stream_speech` (`0x005631F8`). A
track opens as the next, then moves down (next to music, music to old);
the old one closes when the next track opens.

The music table, `g_music_table` (`0x00563244`), is in the program:
41 entries of 0x18 bytes. +0 the kind (1 a track: stops the music and
starts; 2 a second part: starts when no music plays), +1 the name
(`sound\<name>.wav`), +0x0D how it plays (3 once, 4 for ever, 5 once and
then the next entry, 6 the stings, as 3), +0x10 its volume (a float,
0.17 .. 1), +0x14 1 when it follows the effects' volume and starts
silent (SEWERPT1, DEADIN1, DEADPT1).

The volume: `g_music_level` (`0x005D8154`, 0 .. 240, the options'
`g_music_master_volume` `0x00569DC8`); the stream plays at level / 2
times the track's volume. A Miles timer at 60 Hz (`g_music_timer`
`0x005D8150`, `music_fade_tick` `0x0046A950`) moves the level by its
user value a tick towards `g_music_target` (`0x005D8158`). Down to 0, the
music closes, or pauses after function 270.

| Address | Name | What it does |
|---|---|---|
| `0x0046A114` | `music_play` | Engine function 200 (name). Nothing when the name's first 6 letters are the track playing (`g_music_name` `0x005631FC`). Looks it up (`music_find` `0x0046A51C`, which also takes its volumes; "Having trouble finding %s in music table.") and opens it as the next stream ("Having trouble opening %s."). |
| `0x0046A3B8` | `music_start` | Starts the next stream as the music, its loops, its name; for +0x0D 5 it calls `music_play` on the next entry (`0x00563234` set), which waits as the next stream until `music_ended` (`0x0046ABE8`, the stream's end callback) starts it. A second part named GNO takes the name, so asking for GNO later does nothing. |
| `0x0046A8A4` | `music_fade_out` | Function 88 (step): the level from the volume, to 0. |
| `0x0046AB00` | `music_fade_up` | Function 90 (step, -1 in the scripts): back to the options' volume. |
| `0x0046AC58` | `music_set_volume` | Function 276: at once (1 in the scripts, before 90). |
| `0x0046B050`, `0x0046B0AC` | `music_pause`, `music_go_on` | Functions 270 and 61 (`g_music_paused` `0x0056323C`). |
| `0x0046AFF8` | `music_done` | Function 76: done, stopped or none. |
| `0x0046A7E8` | `streams_stop` | Function 292: closes all four. |
| `0x0046A588` | `speech_play` | From the dialogue (`0x0042B9F8`): `SILVER\LEVELS\<level>\<name>.WAV` (the prefix at `0x006915C0`) at the options' speech volume / 2 (`0x00569DCC`). The music goes down (`music_duck` `0x0046ACAC`, step 3). |
| `0x0046A6A0`, `0x0046A6F8` | `speech_done`, `speech_log_status` | Function 195 logs SMP_DONE, SMP_PLAYING, SMP_STOPPED. |
| `0x0046ADDC` | `sound_pause_all` | The window behind others, the game's menu: pauses the streams and stops the playing effects, then starts them again. `speech_pause` and `speech_go_on` (`0x0046AF0C`, `0x0046AF5C`) the speech alone. |

`music_fade_tick` calls `0x00547E2B` on its step and treats a result of
50 apart (one level every 5 ticks). That address is in the part of the
program that is not read (copy protection); it is taken to be `abs`.

`debug_print` (`0x00430DF0`, function 205) writes to the debug log
(`log_write` `0x0043CC58`, `g_debug_log` `0x005D3A0C`, channel 0x80): the
scripts' "act1", "it's_raining"; `src/script.c` logs them.

`--sounds` opens all 41 tracks. `src/wave.c` decodes a stream a block
at a time, so a 13 MB track does not become 50 MB of samples.

## Drawing the characters

| Address | Name | What |
|---|---|---|
| `0x0046D048` | `model_load` | a `.CHR` (resource `0x005D83E0`) |
| `0x0046CF28` | `chunk_walk` | calls a handler for each chunk of a tag |
| `0x0046D310` | `model_chunks` | the handlers of `0x7F01`, `0x7F04`, `0x7F03`, `0x7F05`, `0x7F06` |
| `0x0046D3D8` | `model_texture_offsets` | `0x7F01` |
| `0x0046D424` | `model_meshes` | `0x7F03`, then each `0x7F02` |
| `0x0046D550` | `model_texture` | `0x7F04`: the pixels at +0x18 |
| `0x0046D398` | `model_skeleton` | `0x7F05` |
| `0x0046D65C` | `mesh_fixup` | a mesh's pointers |
| `0x0046CA18` | `anim_load` | a `.ANM` (resource `0x005D83B4`) |
| `0x0046D8B8` | `templates_load` | `chars/TEMPLATE.GBL` (`g_templates`, `0x005D83F4`) |
| `0x0046C050` | `bones_create` | a model's bones, 0x118 bytes each |
| `0x0046C4E0` | `anim_bone_deltas` | each bone's offset minus the template's |
| `0x0046C7C0` | `bones_draw_items` | a draw item for each mesh of each bone |
| `0x004774BC` | `mesh_to_shape` | a mesh made ready to draw: its screen vertices, its matrices |
| `0x00473388` | `anim_rotations_step` | steps each bone's rotation to the next key |
| `0x00402640` | `quat_from_axis_angle` | through the sine tables (`0x005D8E7C`, `0x00632E7C`, 1/256 degree) |
| `0x00402672` | `quat_mul` | |
| `0x00476644` | `quat_normalise` | |
| `0x004026F6` | `quat_to_matrix` | scaled; see docs/formats.md for its axes |
| `0x00403ED0` | `shape_draw` | each polygon through the table at `0x00556320` by its style |
| `0x0040480C` | `poly_facing` | drawn when (p2 - p1) x (p1 - p0) >= 0 on the screen |
| `0x0040458C` | `poly_fill_flat` | styles 0, 1 |
| `0x00404A66` | `poly_texture` | style 2 |
| `0x00404E18` | `span_texture` | |
| `0x00405653` | `span_gouraud` | style 8 |
| `0x00408CCE`, `0x00408FF8`, `0x0040938A` | `edges_flat`, `edges_gouraud`, `edges_texture` | the edges' 0x20 byte records |

| `0x0046BF3C` | `camera_set` | a scene's camera from its chunk 5, into `0x005D3A18` |
| `0x0046BC94` | `camera_build` | its matrix, focal length and centre |
| `0x0046BA78` | `camera_look_at` | heading and pitch toward the point looked at |
| `0x0046B9B8` | `camera_roll` | |
| `0x00475CA4` | `camera_to_eye` | a point into the camera's space |
| `0x004028EC` | `matrix_apply` | a packed 3 x 3 times a vector |
| `0x004BC948` | `object_set_facing` | the root bone's angle about the up axis, degrees x 256 |
| `0x004B7BD4` | `pak_read_named` | a scene `.PAK`'s chunk by its name (`.MAP`, `.CAM`) |
| `0x00477E80` | `scene_depth_load` | chunk 3 (`g_depth`, `g_depth_tiles`, `g_depth_layers`, `g_depth_masks`, `g_depth_tiles_x`, `g_depth_tiles_y`, `g_depth_tile`) |
| `0x004786E8` | `scene_depth_cover` | puts back the picture in front of a character, tile by tile |
| `0x00409880`, `0x00409790` | `mask_copy_clipped`, `mask_copy` | a tile's mask copied from the picture |
| `0x0040981B` | `mask_hit` | whether a mask covers a pixel |
| `0x004E3A50` | `script_add_item_to_char_inventory` | engine function 6 (the original's name, from its error): an item of `g_items` (`0x00691A08`, variable 34, 0x60 bytes each, `chars/ITEMS/weapons.SCT`) into a character's inventory |
| `0x004BC654` | `native_anim_load` | engine function 183: `SILVER\CHARS\ANIMS\<name>.ANM` into the scene's list of 64 (`0x00691760`) |
| `0x0043794C` | `native_anim_play` | engine function 300: an animation on an object at a frame |
| `0x00473188` | `anim_start` | the animation player at the model's +0x28: frame and speed (+0x5C) |
| `0x00473304` | `anim_restart` | again from (clock - start + 1) modulo the frames: animations loop |
| `0x004730A0` | `anim_blend_reset` | |
| `0x004E3494` | `native_character_script` | engine function 188 |
| `0x0047A428` | `load_findpath_graph` | the findpath graph at the end of a scene's map (docs/formats.md) |
| `0x0047B768` | `character_walk_to` | the target's zone, then a new findpath |
| `0x004DDC38` | `findpath_target_zone` | |
| `0x0047B454` | `initialise_new_findpath` | the A* search's start (findpath.c) |
| `0x0042E5BC`, `0x0042FFCC`, `0x0042EDCC` | `native_walk_to`, `native_arrived`, `native_face_point` | engine functions 24, 37, 54 |
| `0x004CCF34` | `behaviour_face_point` | 54's handler, through `angle_between` (`0x004DBA2C`) and `vec_normalise` (`0x0047605C`) |
| `0x004BC8B4` | `object_run_script` | runs entry 1 of the script at an object's +0x64 |

Each logic tick (`state_in_game`, `0x00444FCA`): `0x00447D94`, the
objects' updates (the pool walk `0x004479DC`), the tick count, the
clock, and one more to variable 29 (`0x00691654`, the scripts' tick
counter) and to `0x00562CA0`.

The animations a character has by name: `chars/anims/gen_anim.sct`
(variable 15) is a table of 165 entries of 0x14 bytes, a name and four
words: 0 UStand, 2 Walk, 8 Run, 57 Stand, and on; variable 69 points at
a second table in it, not read yet.

`src/model.c`, `src/anim.c` and `src/render3d.c` read and draw them;
`--model=NAME --shot=x.ppm [--anim=NAME] [--frame=N]` draws one in four
views. `src/camera.c` and `src/scenedepth.c` put them in their scene,
`src/actors.c` draws every object there (`--new-game`, `--floor` in
the viewer). Ours: the polygons are sorted one by one, far to near (the
original sorts meshes). Not yet: the 0x10 styles' colour value, and the
characters' animations from their actions.

## Conversations

The scene's `.eng` is read when the scene starts (`0x004BBEB8`:
`0x0042C4D0` dialog_load, kept in `g_dialog_file` `0x00592A88`); the
layout is in docs/formats.md. Names given:

| Address | Name |
|---|---|
| `0x0042DDE8` | native_conversation_start (75) |
| `0x0042DFA8` | dialog_start_conversation |
| `0x0042D98C` | dialog_cannot_start (its four messages) |
| `0x0042E188` | dialog_find_conversation (by both names) |
| `0x0042E120` | dialog_pick_sequence (500 skipped, under 1000 a place) |
| `0x0042B3AC` | dialog_find_sequence |
| `0x0042E260` | dialog_find_item (a text, or a mark from `0x0055FA90` / `0x0055FB0C`) |
| `0x0042DE20` | dialog_halt_characters |
| `0x0042CD90` | dialog_update (each tick) |
| `0x0042B9F8` | dialog_start_line |
| `0x0042B880` | dialog_find_speaker (hero, enemy, NPC lists) |
| `0x0042D2E8` | dialog_option_changed |
| `0x00429700` | dialog_box_update, `0x0042A3DC` dialog_box_layout |
| `0x0042D4C4` | native_conversation_break (109) |
| `0x0042D3AC` | native_conversation_resume (223) |
| `0x0042D36C` | native_conversation_stop (210) |
| `0x0046A588` | speech_play (`"%s%s.WAV"`), `0x0046A6A0` speech_done |
| `0x00434C58`, `0x00434C88`, `0x00434CCC` | native_timer_mark, native_timer_past, native_timer_between (213, 297, 298) |
| `0x0043112C` | native_anim_changed (92) |
| `0x004B6904`, `0x004B69B0` | control_set (273), control_mode (118) |
| `0x004BAC00` | script_exit_scene (230); `0x004BAAB0` level_find_by_name, `0x004BAB4C` scene_find_by_name |

Data: `g_dialog_sequence` `0x00592A78`, `g_dialog_paused` `0x00592A5C`,
`g_dialog_interrupt` `0x00592A54`, `g_dialog_goes_on` `0x00592A9C`,
`g_dialog_control` `0x00592A90`, `g_dialog_line_mode` `0x0055FB94`,
`g_dialog_box` `0x0055FB98`, `g_option_speech_text` `0x00569DDC`
(default 2, speech alone), `input_control_system` `0x00565BD8` (IC_USER
1, IC_DIALOG 4, IC_PIE_MENU 5), `g_timer_mark` `0x00592A8C`,
`g_timer_now` `0x00691658` (variables 54 and 91).

The text box (`src/textbox.h`):
`dialog_box_plain` (`0x0042AB74`) sets up the box at `0x00592918`,
`dialog_box_place` (`0x0042BEB4`) puts it by the speaker, once, as
`dialog_start_line` (`0x0042B9F8`, at `0x0042BDD0`) starts the line,
`dialog_box_fill` (`0x004031A5`) tints the picture under it through the
line's colour table, found by name by `dialog_colour_find`
(`0x0042A974`) among the tables `dialog_colour_tables_build`
(`0x0042CC84`) makes with `dialog_colour_table` (`0x0042B420`).
`fonts_set` (`0x00455BB0`) puts FONT (bank 22) in `0x005D7740`.
`dialog_box_draw_portrait` (`0x00403373`) draws the box's portrait
(+0x54), then BIGPORTS' frame 0 over it, about the point 32 right and
44 down from the box's corner (or 33 in from its right with +0x84),
and the speaker's +0x68 in the small font centred 0x2E under that point
(`0x0053D6E0`), all unless `0x00592A9C` is set.
The dialog setup keeps BIGPORTS (bank 3) in `dialog_portraits`
(`0x00592A58`). `dialog_portrait` (`0x0042A908`) gives a name's frame:
its index in `dialog_portrait_names` (`0x0055FC3C`, 72 names, FRAME
first). `dialog_load` (`0x0042C4D0`) looks up each line's speaker, one
digit at its end dropped, and `object_new_character` (`0x004C4774`)
gives each character its own (+0xCC). The text shows with the speech
by default in ours (an option of ours, SUBTITLES in PREFS): the
original's default, speech alone, leaves the box out.

An animation without loop flag (`.ANM` +0x08 = 0; 362 of 1595 loop)
ends at its last frame: the player clears its animation
(`0x00472FA8`, player +0x18 = model +0x40). Function 92 remembers the
model's +0x40 at +0x80 and answers when it changes.

A scene change (`f230`) is kind 2 of `0x00693618`; the game loop
(`0x004453FC`) enters the scene, and `0x004466AC` (`0x004B8A74`,
`0x004B8750`) puts the view's middle at the position. As the scene
loads, before its script starts (which may move them), the exit's kind
places the party (`0x004BBFEF` .. `0x004BC073`, the table
`0x004BC02C`): kinds 1, 3 and 5 by the door (`0x0053BC98`,
`0x0053C94C`), kind 2 at the position (`start_heros_at_position`
`0x004BA9A0`: the heroes, `0x005D3CFC`, and the list `0x005D3C84`
gathered and put there by `0x00486318`, the first at the point on the
floor, the others spaced by their sizes, stats +0x34), kind 4 nowhere.

`object_new_by_name` (`0x004BC294`, engine function 161) makes the
object the place (`0x00691860`) is set for: its coordinates are 16.16
(function 147 shifts them, `0x00432754`), made whole toward zero, then
the name's first letter picks characters (`object_new_character`
`0x004C4774`), effects (`0x004BC3C0`) or items (`0x004F3954`);
`object_place_model` (`0x004BC474`) gives the model the place.

Engine function 188 (`native_character_script` `0x004E3494`,
`0x004E3508`) loads a character ahead of its making: its script
(`SILVER\CHARS\<name>\<name>.SCT`), whose entry 1 it runs with the
engine collecting (`0x005C6110` bit 0) the animations (`0x004E3674`)
and sounds (`0x004E3740`) it names, which it then loads.

## Items and the pie

A held weapon is its own item object, drawn as its own model (items.c):
`item_model_load` (`0x004F4090`) loads `chars\items\<name>.CHR` by the
item's +0x20 name (a first digit dropped) through `item_chr_load`
(`0x004F4E0C`, the model cache `0x005D83E0`) into the object's +0x114;
`item_body_new` (`0x004F455C`) gives it a body (+0x64) with
`item_model_instance` (`0x0046D1A8`: `bones_create`,
`bones_draw_items`) and a draw list entry (`0x0047817C`). A character's
equipped items are its part +0x70's +0xE4, +0xF0 (the weapon), +0xFC
and +0x108. `item_equip` (`0x004FE4A0`) latches the left slot's item,
food being eaten (kind 8) or a shield (kind 3, through `0x004FC344`), and,
through `item_attach` (`0x004FA0A8`), a weapon held with proficiency
(+0x14) 2 or 3: `item_latch` (`0x004F51C8`, "No Latch point!!!") hangs
the item's root bone (an item's skeleton is template 1, two bones)
from the holder's bone its entry's +0x18 names, with a scale (1 here).
Proficiency 2 latches the item's second object (+0x10C) from bone
+0x1C too: the same model again, made with it (`item_new`
`0x004F3C08`). Item kinds (+0x04): 2 a bow, 3 a shield, 4 a potion, 6
magic, 8 food, 10 a scroll; an earlier note here took kind 3 for a
ranged weapon and 8 for a shield. Ours draws the left slot and the
weapon so (actors.c), and its twin; not the scale.


`items_load` (`0x004464F0`, from `game_new_init` after the character
scripts) runs `\silver\chars\items\weapons.sct`, whose entry 0 sets
the item table (variable 34, `g_items` `0x00691A08`), and counts it
into `g_item_count` (`0x00691A04`). `items_name_all` (`0x00506450`)
gives each its name shown, from `text_token` (`0x00435BD0`:
conversation MENU of the global text, the sequence of that name, its
first text).

The inventory is the pie (`pie.c` in the original). `pie_new`
(`0x0044DFE4`) makes one of 12 nodes of 0x1F0 bytes
(`pie_node_init` `0x0044EA1C`, `pie_node_init_invent` `0x0044EAD8`),
links the octants that lead on (`pie_link` `0x0044EB98`) and gives
the octants items have their place in their icons (`pie_icons`
`0x0044E2BC`); a hero gets the global pie, `g_global_pie`
(`0x005D764C`, made by `pie_global_new` `0x004504C0` with the nodes'
names, which then adds the start items, `pie_start_items`
`0x004E39C0`). An octant is 0x3C bytes: +4 the node it leads to, +8
its icon, +0xC its count, +0x10 nine item objects, +0x34 its total.

Engine function 6 (`0x004E3A50`) calls `char_add_item` (`0x004E3CA8`):
`item_new` (`0x004F3C08`, `item_new_one` `0x004F3C70`: an object of
the OBJECT pool with flags 0x80) and `pie_add_item` (`0x0044E34C`),
which finds the item's octant (`item_place` `0x005036E4`: keys and the
backpack's items take the first free octant), stacks the four
stacking icons (`pie_find_same` `0x00451984`, `item_stack_update`
`0x00451A5C`) and sets the counters' flags. `pie_item_count`
(`0x00451AE8`) holds the party to three of an item with flag 0x2000;
`counter_add` (`0x004E407C`); `item_free` (`0x004F4F98`). Engine
function 48 is `item_in_global_inventory` (`0x0050358C`).

A new character gets the items its script lists (variable 18, {index,
flags} to -1; variables 43 and 24 name two to equip, last) from
`char_items` (`0x004E37CC`, called by `object_new_character` at
`0x004C4BE3`); variable 48 skips them for the next character. Items
with flag 0x20 there and in the party's start list are given only
when `g_items_for_testing` (`0x00562D74`) is set, and nothing sets it:
engine function 84 (`native_give_tested_item` `0x00436498`) gives and
equips an item only then, so in the game it does nothing (David's
script asks for his short sword with it).

Equipping (the fourth argument of function 6): `char_equipped_in`
(`0x005024A8`) and `char_equip_item` (`0x00501788`) keep the item
object in the character's part +0x70 by the entry's +0x14 (1: +0xE4;
2, 3: +0xF0; 4, 6: +0xFC; 5: +0x108), and `char_last_of_kind`
(`0x00501AA4`) the item's index by its kind (1: +0x11C; 2, 11: +0x124;
3: +0x128; 6, 7: +0x120). Taking off the item there (`0x005058C8`)
calls a routine for each kind, and the model in the hand comes after
(`0x004FE4A0`).

Engine function 174 (`char_equipped_item` `0x00504128`) answers the
item object of an index a character has equipped; 181
(`native_remove_item` `0x00451D44`) takes an item off its character,
out of its pie (`pie_remove_item` `0x0044E8E4`) and frees it. The
pie is the item's own (its octant at +0x108), not the one its
character names: leaving Davhouse, act 1 takes Grandad out of the game
(`f178`) and then removes the party's short sword he had equipped
(`f181`), which is in the party's pie, not his.

## The item ring

The pie is shown as a ring (`piemenu_new` `0x0044D5D0`, its state at
`0x005D75E4`: +0x58 its screen object, +0x64 the character, +0x68 the
octant the pointer is on, +0x6C the node shown). `select_char_by_player`
(`0x0044DAB0`) opens it around the pointer with input mode 5
(`IC_PIE_MENU`); `piemenu_input` (`0x0044EBE4`) picks the octant by
the pointer's direction (octant 0 above, clockwise, 45 degrees each),
goes back a node on a right click, closes on a click 90 out, and on a
click chooses: an octant that leads on opens its node, an item is
readied if `piemenu_can_ready` (`0x0044F304`) allows it
(`piemenu_choose_item` `0x0044FA80`, `char_ready_item` `0x0050278C`
keeps it after its prof's equipped slot, and the event
`char_change_item` `0x004F90FC` changes it in the hand), and the ring
closes (`0x00569DD4`, 1). A click on the centre opens the next hero's.

`piemenu_draw` (`0x004526CC`) draws each octant 60 pixels out
(C_ITEMS frame 3, 4 under the pointer), the cards of the octants that
lead on 82 out (C_CARDS frame 6 + octant), and the icons: an icon is a
byte offset in a table of {bank, frame} pairs (`0x00568004`), runs of
P_MAIN, P_PACK, C_ITEMS, P_MISC and CRITICAL. The item shown is
`pie_octant_choice` (`0x004507B8`: the one equipped, else the first
free, else the first) and, for an octant that leads on, the one
equipped from its node (`pie_child_equipped` `0x00452488`).

## Chests and items on the ground

A click on an object (`char_click_object` `0x004B5234`) goes by its
flags: a character with flag 0x20000 (N) is talked to (`0x0042D620`),
0x8 (F) attacked, 0x80000 (B) opened (`char_open_object`
`0x004E0D68`). The hero walks there with an aim (`char_walk_with_aim`
`0x004B85A0`: the point snapped to the floor, the kind at part +0x7C
+0x104, the target at part +0x70 +4), and on arrival
`char_aim_reached` (`0x004C8910`, a switch on the kind at
`0x004C8A44`) acts: kind 7 opens a TREASURE (`treasure_open`
`0x00541E08`) or a MIMIC (`0x005426F4`) nearer than 350, in state 14
or 17, then the hero stands.

`treasure.c`: place word 14 starts a chest shut (`treasure_start`
`0x00541A80`), 11, 12 and 15 open (`treasure_start_open`
`0x00541CA4`, its own animation 2, OPENED). Opening plays its own
animation 0 (FLIPOPEN, the character's own list: variable 17, pairs of
{entries, count}, an entry 0x18 bytes {name, slot}, loaded by
`char_own_anims_load` `0x0046DDE4`), and `treasure_tick`
(`0x00541F4C`) throws the items that drop (count at +0xD0) in a fan in
front of it, one every 0 to 15 ticks, while fewer than 20 lie on the
ground. Angles are in 1/256 degree; `0x005D8E7C` is the cosine table
and `0x00632E7C` the sine table.

A dropped item (`item_drop` `0x004FE970`, `item_put` `0x004FEC54`)
starts 8 above its owner and flies (`item_fly` `0x004FF4FC`): 0.55 of
gravity a tick down to -30, the floor under it found by a ray from 40
above (`floor_under` `0x005000B0`), its horizontal speed stopped by a
wall or no floor; it rests 1 above the floor. Its model is
`chars/ITEMS/<name>.CHR`, the entry's +0x20 name without a leading
digit; `item_slot_new` (`0x004422C4`) holds 44. A click on one
(`char_pick_up_click` `0x004B6BFC`) picks it up when in reach
(`item_in_reach` `0x004F7574`: 200 up or down; the character's +0x34
by 1.2 and the item entry's +0x30 across), else walks there with kind
5; `item_pick_up` (`0x004F57C4`) adds it to the global pie and does
not equip it.

Engine function 278 is `set_scene_act` (`0x004BB058`): a scene
entry's +8, which the scene's script chooses by; leaving a scene runs
its script's entry 2 first (`scene_leave` `0x004BB4AC`). Function 178
(`0x00430FE0`) takes a character out of the game: the heroes aiming
at it stand (`char_aimers_stand` `0x00430E74`) and it is freed (`0x004C68FC`).

## The characters' AI

`ai_init` (`0x0048BF5C`) fills a new character's part +0xD8 (0xA44
bytes): word 0 is 1 (the AI runs), and from +0x44 come 14 records of
0xB0 bytes, copied from a template (`0x005637A4`), one per behaviour:
its routine (+0), running (+4), its state (+8: 0 to start, 0xFFFF
asks it to stop), a word engine function 260 sets (+0xC, 2 at first),
20 parameters (+0x10) and 20 more for its next start (+0x60, taken by
`ai_take_pending` `0x0048C918`). It then adds `ai_tick` (`0x0048D920`)
to the object's timed events (`event_add` `0x00447F4C`: each tick, at
priority 500; `events_run` `0x00447D94` runs them before the objects'
updates). The scene's own object runs its script's entry 1 the same
way, at priority 0 (`0x004BC4F8`).

`ai_tick` does nothing when +0x18 has bit 0x100 or `0x0056379C` is set;
+0x18 bit 0x200000 stops every behaviour (unless +0x18 bit 0x2000000
or +0x1C bit 8). A character in state 9 (+0x14) runs only behaviours 0
and 11. Otherwise each running behaviour runs in turn, while none sets
the block's +0x40. The block's +0x24 is the behaviour running.

| Address | Name | What |
|---|---|---|
| `0x0048CF24`, `0x0048D2A4` | `ai_start`, `ai_start_mask` | functions 79 and 80: a behaviour not running runs at once |
| `0x0048D564`, `0x0048D3F8` | `ai_stop`, `ai_stop_mask` | functions 70 and 71: one last run in state 0xFFFF |
| `0x0048D778` | `ai_clear` | function 72: none running, no last run |
| `0x00491810`, `0x004919F0` | `ai_pause`, `ai_resume` | functions 1 and 2, the paused mask at +0x3C |
| `0x0048C5F0` | `ai_set_param` | function 262: to +0x60 before the first run, else +0x10 |
| `0x0048CBF4`, `0x0048CD8C`, `0x0048C984` | `ai_state`, `ai_running`, `ai_set_level` | functions 101, 167, 260 |
| `0x004A8BE0`, `0x004A8C48`, `0x004A984C` | `ai_set_list`, `ai_restart_list`, `ai_list_ended` | functions 263, 277, 166 |

The routines: 0 `0x0049A1E4`, 1 `0x0049C1C4`, 2 `0x0048DB54`, 3
`0x004B1210`, 4 `0x0040DCB0`, 5 `0x004A85A0`, 6 `0x00495A60`, 7
`0x00495D40`, 8 `0x0049F86C`, 9 `0x004AFD50`, 10 `0x0049B3F0`, 11
`0x0049CC80`, 12 `0x004A7FA0`, 13 `ai_list_behaviour` (`0x004A8DE4`,
in `ai_scrpt.c`). Behaviour 13 plays a list of actions in the script's
data (function 263, parameter 0): a kind and its arguments, kind 8
the end; `0x00565884` gives each of the 39 kinds a start, a tick and
its argument count. State 0 takes the list, 1 starts the action, 2
ticks it until it moves to the next (`ai_action_next` `0x004AC4E8`);
3 .. 19 are talks between two characters (action 9).
`ai_list_prepare` (`0x004A94E0`) turns the animations' names (actions
3 and 28) into handles when the list is set, and a list with action 27
gives +0x1C the flags 0x0A007010 (the old ones kept at part +0x80's
+0x130).

The actions: 0 walk to x y z (functions 24, 37), 1 / 2 turn to an
object / a point (until state 13), 3 an animation until another plays,
4 wait for a word to be set, 5 wait n ticks, 7 the list again, 8 end,
9 a talk, 10 / 13 fly (197, 198), 11 wait at random, 14 / 15
functions 34 / 32, 16 set a word, 17 walk to one of a table of points
(at random or in turn), 21 / 22 equip / take off, 23 / 36 cast / shoot
at the nearest, 24 / 25 / 26 functions 80 / 71 / 260, 29 walk to an
object (25), 30 function 81, 32 75, 33 236, 34 a sound (149), 35 a
timed event, 37 pick up an item, 38 an item. `src/ai.c` does all but
9 (the chat itself), 18, 21 and 22.
`--scene-scripts` plays every scene two seconds and lists the
behaviours and actions asked for that are not done.

A character's state (+0x14) starts as the place word. `init_character`
(`0x004C4C92`) keeps it at +0x60 and calls a start routine by it
(`0x00565D74`; 0 or 20 and up: "Illegal Character Init State"): 1 ..
10 and 13 `char_start_stand` (`0x004C4F84`), 16 `char_start_hover`
(`0x004C4D78`, the gulls: +0x22 bit 4, the flier's flag, and +0x19
bit 8), 11, 12, 15 `0x00541CA4`, 14 `0x00541A80`, 17 `0x005422EC`,
18 `0x004C51B8`, 19 `silvorb_start`
(`0x0053DBB0`, Silver's orb). Both starts add events at priorities
180 and 220 (and 190 when standing), and at 200 the state routine, `char_stand`
(`0x004C73A0`) or `char_hover` (`0x004C7DC4`), which set the state to
13 (standing). `event_set_routine` (`0x00448658`) changes the routine
of the object's event at a priority: the states' routines go through
it.

Waypoints (`waypoint.c`): function 63 (`waypoints_clear`
`0x005087B0`) empties the room's list (`0x00691D90`, 20 at most, 0x14
bytes: x y z as floats, the zone, a word; the count at `0x00691F20`),
function 8 (`waypoint_add` `0x005087D4`) adds x y z, function 16
(`char_use_waypoint` `0x00508A60`) gives a character one of them, up to
12 (the AI block's +0x9F4 count, +0x9FC indices). Behaviour 10
(`ai_waypoints` `0x0049B3F0`) goes between them: state 0 takes the
parameters, 1 waits for state 13 and picks the next
(`ai_waypoint_pick` `0x0049B290`, by parameter 0: 1 the nearest by
findpath, 2 the second, 3 in turn, 4 at random, 5 near the block's
+0x9E4 object), then a flier flies there (function 198) and another
walks (`char_walk_to_waypoint` `0x0050891C`, which takes the place in
the character's list as the room's index), 2 waits to arrive
(`char_arrived` `0x0047B400`, as function 37). Only mode 3 is in the
scripts (Courtyrd's imps, Dockside's gulls).

Sensing (`ai_sense.c`): behaviour 0 (`ai_sense` `0x0049A1E4`) keeps a
list of the foes the character senses (its parameter 0), nearest
first, made again every 10 ticks (`ai_sense_all` `0x00499DF0`): an
enemy (+0x20 bit 8) looks at the heroes and at the NPCs with +0x20
bit 0x2000000, the others at the enemies, none in state 6 or with
+0x18 & 0x20200340. `ai_senses` (`0x00499920`) hears all round within
the stats' +0x40, and sees within +0x3C (`ai_sees` `0x00499690`):
within +0x90 degrees of the head's facing, when a ray through the
room (`0x004C082C`) hits nothing before the other. It notes the
nearest (+0x9F0), the lowest stats +0x30 (+0x9E8) and the highest
(+0x9EC), and takes the target (+0x9E4) by behaviour 2's routine and
level: level 0 the nearest, else when it has none, 1 the strongest, 3
the weakest, others the nearest. Function 136 (`0x00499C9C`) answers
whether the list holds anyone. Ours: the list in C, no ray, and the
nearest when there is no target.

Combat (`ai_combat` `0x00495D40`, behaviour 7): the character a fighter
attacks (part +0x70's +4) becomes its target, and with a target it
hears all round (0x3FFFFFFF). Its level picks the tactics: 0
`0x00495F70`, 1 and 2 `0x00497C90`, 3 `0x00497344`, 4 `0x004963A8`.
Level 0's: with a target it engages it (`char_engage` `0x0048E9DC`,
"%s engaged combat with %s": function 199's work) and waits in state
7 while part +0x70's +0xE0 holds; a new target while it fights, it
turns to. Levels 1 and 2 (a new character's is 2): only parameter 7's
low half (1; scripts give 2 and 3) fight one target at once, counted by
`0x0049950C`; the others hold a ring 7 to 13 of its widths out (12 to 20
with a blade or a wand, `0x005063E0`), taunt, and take the place of a
fighter farther off once within 6 of their own (`0x0049941C`). Ours
plays level 0's for 3 and 4.

A new character's statistics start from `char_defaults` (`0x004C2E18`,
before `ai_init` and its script): sight 2000, hearing 500, field of
view 50, +0x38 0x10000, +0x58 350, +0x60 1400, +0x94 300, +0x98 400,
the favourite weapon class and item -1, +0xE0 .. +0xFC 1.0; the parts'
other words, mostly 0. A character from a template (functions 150 and
151) then takes the template's rest (`char_template` `0x0048DB70`):
the place word (0x12 sets +0x18 bit 0x800000), a sleeping and a
waking animation (-1 for none), the items {item, equip, state, and for
items below 8 a word for the item's +0x154} to -1, behaviour 2's
variant {routine, level, {parameter, value} to -1} or -1, and the
behaviours {behaviour, level, {parameter, value} to -1} to -1, each
started, or held paused for function 2 when the character sleeps.
Fuge's soldiers (`fsgrunt`) carry item 16 equipped and start
behaviours 0, 7 and 11. Function 129 (`char_slots_enemies`
`0x00442B3C`) counts the characters in the 15 character memory slots
(`0x005B0E90`) that are not heroes, NPCs or inanimate: the enemies.

A hero's fall (`char_fall` `0x004DAC14`): sound 0x55 at it, state 6
(not sensed, not fought), its flags and fight cleared, general
animation 72 ("unc_fall"), then `0x004DAE9C`. A hero falls rather
than dies when its hit points reach 1 or less at the end of a hit
state (`0x004E1558`, after the "electro" state `0x004E14EC`), keeping
1; others go to their death routine (part +0x70's +0x154,
`char_die` `0x004DA110` by default: state 0x1B). With no hero selected
(`0x0068D688`) and no hero of character 6 standing (`0x004DAE24`) the
game is over (`gameover_start` `0x00534F60`, `gameover.c`): the scene
dialog ends, the scene script's object goes, control 0, the music
fades, race 0x1A's sounds load and event 1 plays for ever (volume
45), event 2 every 300 ticks. Its object's routine (`gameover_tick`
`0x005351CC`) waits 240 ticks, fades the palette to its reds over 256
steps, waits 60, fades to black over 128, waits 60, frees the other
objects and shows "Game Over" at (320 - width / 2, 240) in FONT while
the palette fades in over 128, holds 360 ticks, fades out over 128,
then frees the sounds and sets game state 5 (the main menu). Ours: the
fall takes the hero out of the selection (`0x0053976C` is not read),
a fallen hero pants on the ground, and the fades take a step a tick.

Small functions: 14 (`0x00434038`) turns three whole numbers at an
address into floats in place; 111 (`0x00434914`) answers the door the
party came in by (`0x0056B7C4`, set by `scene_enter` from the door's
polygon or the script's exit) when there was no scene before
(`0x005956A0` -1) or the scene was entered by a door, else -1; 135
(`0x004E2D20`) whether a character is in no fight (part +0x70's +0xE0
is 0); 184 (`0x004F5FE4`) loads an item's models ahead (`0x004F6068`).
`scene_enter` gives the player control (`0x0044DF18`, control 1) just
before the scene script's entry 0.

Flying: function 197 (`native_fly_clear` `0x00487F08`) drops the
flight's points (the movement part's +0x40 +0x68) and 198
(`native_fly_to` `0x00488080`) adds one. `move_fly_tick`
(`0x004883DC`) steers: the speed is the movement part's +0xF4 (the
character script's `o5.0xF4`, 8 for a gull) by half a step by the
model's +0x5C (1.0); the velocity (+0x58) turns 0.45 of the way to
the point each step (0.65 for character 0xB4) and is held to the
speed; a point is passed within 12 speeds (1.5 times that after 60
steps), the last reached within 4 speeds, or nearer as it gets old
when within five times the stats' +0x34. Ours does all but the
limited turn of the model and facing the +0x9E4 object.

Small character functions: 95 (`0x004C45B0`) stops a character and
stands it (`char_stand`, or `char_hover` for a flier), 103
(`0x00431640`) answers the address of its position in whole units
(one vector, `0x00592A48`, for every call), 106 (`0x00431510`) the
address of its position (the model's +0x10), 194 (`0x00434F7C`) sets
the model's scale (+0x5C) from 16.16, 268 (`0x0042A218`) names part
+0x80's +0x44 (15 letters, "NULL" without one), 211 is `0x00406B20`
itself (lo .. hi - 1 at random), 53 (`0x0042F0B8`) turns to a point
given by address, 32 and 34 (`0x004307B0`, `0x004308E0`) set and
clear the movement part's +0xA0: its walks run (state 2's routine
`0x004D32FC`, gen_anim's "Run"), else walk (state 1's). The party
arriving by a door runs in (`0x0053C669`). 19 and 47 (`0x004D5FA4`,
`0x004D6AA0`) give a character the state routines `0x004D60D4` (26)
and `0x004D6BD0` (37); 13 and 226 (`0x004350B0`, `0x00432A20`) start a
move by kind toward a point: `0x004B656C` finds the character's
animation for the kind (`0x0046E310`; none: an error naming the kind,
the table at `0x004B66AC`), prepares it (`0x0048B920`), and leaves the
move in part +0x70: +0xC0 the point, +0xCC the fourth argument, +0xD8
the kind, +0xD4 1 (a move waits). The attack state's routine
(`0x004D43CC`, state 4) and a few others (`0x004E5784`, `0x004F4AB4`,
`0x0053DF9C`, `0x0053E10C`) take it: combat.

The states' routines found so far, by the state they set: 1
`0x004CC6FC`, `0x004E0F38`; 2 `0x004D32FC`, `0x0053C198`; 3
`0x004D8DEC`, `0x004E2018`; 4 `0x004D43CC`; 5 `0x004C1F14`,
`0x004D8A24`, `0x004E09F0`, `0x004E121C`, `0x004E14EC`; 6 `0x004DAC14`,
`0x004E1614`, `0x004E4344`; 7 `0x004CDDE0`; 8 `0x004CD0A8`,
`0x004CE0F0`, `0x004D16B4`, `0x004D1EA0`; 9 `0x004C7B08`, `0x004CCC3C`;
11 `0x00541E08`; 12 and 15 `0x00541F4C`; 13 `char_stand`, `char_hover`
and others that end a state; 19 `0x0053DE24`; 21 `0x00537544`; 22
`0x0053798C`; 23 `0x004C53FC`; 24 `0x004E2280`; 25 `0x004D8F0C`; 26
`0x004D60D4`, `0x004D6194`, `0x004D6384`, `0x004E29D8`; 27 `0x004DA110`,
`0x0053E470`; 37 `0x004D6BD0`; 40 `0x004E4764`; 41 `0x004E4AC4`.

Finding and testing characters: 105 and 22 (`0x0042FC84`,
`0x0042FE58`) find a character by id in the hero, enemy, NPC and
inanimate lists (105 stops the game when there is none, 22 answers 0;
22 checks the id is below `MAX_HANDLE`, 199 << 16). 112 and 126
(`0x00435684`, `0x004356CC`) go through the heroes (`HERO_L`
`0x005D3CFC`, the cursor at `0x00592A98`). 138 (`0x004301A4`) answers
the first hero past a line (two points; `0x004C15B8` tests the side,
from above), 299 (`0x0043036C`) whether one object is past it, 209
(`0x004F22F0`) the first projectile past it (`PROJECT_L`
`0x005D3D04`; 208 `0x004E31A0` counts them). 168 (`0x00432238`)
answers whether an object is within a reach of a point (in three
dimensions), 171 (`0x00435724`) the first hero within it. 139
(`0x0043012C`) whether every hero has arrived (37 for each).
`0x005637A0` set draws the lines and circles these test.
56 (`0x00430664`) answers whether a character is in a state (+0x14),
120 (`0x00430B88`) its height in whole units, 267 (`0x00434444`) puts
it at a point facing an angle (degrees, `0x004BC948` takes them << 8),
206 (`0x00430E28`) prints a number ("%8x (Hex)") to the debug console.
175 (`0x0042FBC0`) answers the first item object of an item in
`ITEM_L` (`0x005D3C78`). The lists (`0x00446FF0`) add at the tail:
+0x8 the first node, +0xC the last, +0x14 the count, a node's +0x4
the next and +0x64 the object. 295 (`0x00432B84`) answers whether
the player is in a conversation they started with a character
(variable 32, `0x0068D650`; `0x00592A84` is 1 when the player
started it, `0x0042DAC4`, and 0 when a script did, function 75).

## Combat moves

`anims_load` (`0x0046DC10`) runs `chars/ANIMS/gen_anim.SCT` first of
the global scripts (`0x0044631C`). Its data gives variable 15
(`0x005D8410`): the general animations, 0x14 bytes each, the name
first ("UStand", "Fast180", "Walk" ... 13 "DodgeB", 17 "RParryR", 18
"LParryL"), and variable 69 (`0x005D8408`): five move sets of 28 slots,
each slot an entry {kind, name, animation} or 0. A new character
(`0x004C61A6`) copies the 0x230 bytes of slots to part +0x70's +0x16C
and clears +0x3CC.

`char_weapon_class` (`0x0046E4E0`) picks the set by the item in the
hand (part +0x70's +0xF0): none, set 0 (+0x16C); prof 2 and kind not 6
or 16, set 1 (+0x1DC), or 3 (+0x2BC) when the item entry's +0x1C is
set; else kind 1 or 7, set 2 (+0x24C); else set 0. Set 4 is +0x32C.
`char_move_anim` (`0x0046E310`) gives a move's animation: a kind up to
27 is its slot; 28 NORMAL_ATTACK takes one of slots 0 .. 5, 29 LUNGE
10 .. 11, 30 SLICE_LEFT 12 .. 13, 31 SLICE_RIGHT 14 .. 15, 32 AIR
18 .. 19, at random among those filled (`move_slot_random`
`0x0046E594`; with one filled it gives the first slot). Unarmed, set 0
has only punches (0, 1), slot 10 "kiki", 18 and the specials 20 .. 27:
no slices.

Engine function 13 (`0x004350B0`, `char_queue_move` `0x004B656C`)
leaves a move in part +0x70: +0xC0 .. +0xC8 the point, +0xCC the
target, +0xD8 the kind, +0xD4 1, +0x10 its length (`0x0048B920`).
`char_attack_start` (`0x004D3E18`) sets state 3, keeps the kind at
+0x2C (the scripts read it: `o4.0x2C`), plays turning slots 6 .. 9 by
the angle and adds `char_attack_tick` (`0x004D43CC`). The player's
specials (`0x005380C0` ..) call it with kinds 20 .. 27. Function 19
(`char_dodge` `0x004D5FA4`, its event `0x004D60D4`) dodges back: state
26, the general animation 13 when `0x004D69B8` finds room. Function 47
(`char_parry` `0x004D6AA0`, event `0x004D6BD0`) parries: state 37,
"LParryL" when `0x004D70A4` answers 15, else "RParryR". Functions 55
and 56 (`0x00430518`, `0x00430664`) answer whether a character is in a
state.

Davhouse's second act is the combat lesson: Grandad shows a move, a
hint ("SYSTEM", "attack" ...) asks for it, then the script waits for
David's state 3 (26 for the dodge) and checks +0x2C: 28, 29, 31, 30,
16 or 17, then the dodge. The hint is a conversation that goes on
(flag 1, `0x00592A9C`): `dialog_update` (`0x0042CD90`) does not end
its line (`0x0042D0D6` skips `0x0042D2E8`), so it stays until function
210 stops it, and the control the script set after it (1) holds.
Grandad's own sword comes from function 84, which gives nothing in the
release (`0x00562D74` is 0), so his slices find no animation.

| Address | Name | What |
|---|---|---|
| `0x0046DC10` | `anims_load` | runs gen_anim.sct, loads the general animations |
| `0x0046E4E0`, `0x0046E310`, `0x0046E594` | `char_weapon_class`, `char_move_anim`, `move_slot_random` | the set, a move's animation, a random slot |
| `0x004B656C` | `char_queue_move` | function 13's move, left in part +0x70 |
| `0x004D3E18`, `0x004D43CC` | `char_attack_start`, `char_attack_tick` | state 3 |
| `0x004D5FA4`, `0x004D60D4` | `char_dodge`, `char_dodge_event` | function 19, state 26 |
| `0x004D6AA0`, `0x004D6BD0` | `char_parry`, `char_parry_event` | function 47, state 37 |
| `0x00435254` | `native_set_side` | function 15 |
| `0x004E2A40`, `0x00514DE8`, `0x00514FC0` | `char_fight`, `attack_rounds_join`, `attack_rounds_leave` | functions 199 and 214 |
| `0x004E09F0` | `char_take_hit` | +0x3C of the one hit, the push back |
| `0x004C38CC`, `0x004C3C9C`, `0x004C37B4` | `char_set_level`, `char_keep_stats`, `char_settle` | function 266, the bases, creation |
| `0x0044B1A4`, `0x0044B574` | `scroll_tick`, `scroll_done` | the scripts' hold on the view; function 94 |
| `0x0044AFD4`, `0x0044B058`, `0x0044B11C`, `0x0044B0B8` | `scroll_to_point`, `scroll_to`, `scroll_to_point_at`, `scroll_to_at` | functions 255, 256, 287, 288 |
| `0x0042E350`, `0x0047B834` | `native_walk_to_character`, `char_go_to` | function 25 |
| `0x0048A818`, `0x0048A0D8` | `char_weapon_damage`, `char_heal` | a hit's damage; the hit points back |
| `0x004B24D0` | `input_dispatch` | the player's input by control mode; mode 2 takes none |
| `0x0042D2E8`, `0x0042DB24` | `dialog_line_done`, `dialog_control_event` | a line's end; the control after a walk to talk |

Davhouse's practice that follows: function 15 (`0x00435254`) changes
a character's side, the flags given added to +0x20; when the hero (4),
enemy (8) or NPC (0x20000) bits change it leaves its list for the new
one (Grandad becomes an enemy, 0x4000008). Function 199 (`0x004E2A40`)
sets a character on a target: part +0x70's +4 the target, a normal
attack ready, and it joins the attack rounds (`0x00514DE8`,
att_rnds.c); 214 (`0x00514FC0`) takes it out. A hit (`0x004E09F0`,
from the AI's messages `0x004A1D8C`) adds 1 to the part +0x70's +0x3C
of the one hit and pushes it back; the script counts five hits in all,
and whoever took more lost (N_DvdJen when David won, S_DvdJen else).

After the practice Grandad's level goes to 5 (function 266,
`0x004C38CC`): from the statistics' bases (+0xAC .. +0xC8, kept at the
character's creation by `0x004C3C9C` from +0x8 .. +0x20 and +0x2C), each
level past the first adds 0.3 of +0x8, +0xC and +0x14, 0.2 of +0x10 and
+0x18, 0.42 of +0x1C for a hero (0.352 for others), 0.1 of +0x20 with
an eighth of +0x14, and 0.6 of +0x2C, rounded; +0x1C is copied to +0x24
and +0xCC, +0x20 to +0x28 and +0xD0 (likely the hit points and their
current value; not checked), +0xD4 to 0, the level to +4. A character
of no side keeps its bases. Creation also gives +0x34 60 when the
script gives none (`0x004C37B4`).

The view of a wide scene: the camera scroll (`0x005D6FF4`, its tick
`0x0044B1A4`) follows a point (functions 255, 287) or a position (256,
288) while the scripts hold it (+0x74), at 4 pixels a tick or the
speed given (16.16), speeding up by 0.1 a tick while the point is more
than 120 pixels from the view's middle and slowing by 0.05 inside, to
stop under 0.5; stopped on both axes, the hold ends. Function 94
answers whether there is none (`scroll.c`). Function 25 (`0x0042E350`)
sends a character to another (part +0x70's +4, movement mode 3, the
event `0x0047B8C4` that `0x0047B834` adds; ours walks it once).

The damage of a hit is `char_weapon_damage` (`0x0048A818`, attacker
and target; "%s Weapon Damage %d   RDamage %d"). With a weapon of kind
1 or 7 in the hand: the measure is the attacker's +0x8, unless the
weapon's level (entry +0x54) is below the attacker's (+4), when it is
the base +0xAC raised by 0.3 a level of the weapon (a target's +0x74
sharing a bit with the weapon's damage kinds, entry +0x10, takes the
attacker's +0x8 and level). The weapon's table (entry +0x50) gives
the move's damage: +0 the normal attacks, +4 the slices (12 .. 15, 30,
31), +8 the turns (16, 17), +0xC the lunges (10, 11, 29); the specials
20 .. 27 have their own (10, 20, 30, 40, 50, 60, 70, 100, of levels 1,
2, 3, 6, 7, 9, 10, 10). It grows by 0.2 a level, then is the measure
over the level's measure (`0x00563704`: 40, 52, 68, 88 ... 2047) times
it, halved; 1.7 times with the favourite weapon (+0xD8 its class,
+0xDC its item); an enemy's special above its level is scaled down.
Without one: the base +0xAC times 0.25 (slices, turns), 0.5 (lunges)
or 0.3 when the favourite is unarmed (0x10000, -1), else 0.04, grown
by 0.2 a level, times +0x8 over the level's measure. Then a roll: 0.8
of it plus 1 .. 0.4 of it; a critical, the target's part +0x70's +0x34
1 (else 50), 5 in 100 for a hero or NPC (1.85 times), 3 in 100 for
others (1.72 times). The hit points are +0x1C, at most +0x24
(`0x0048A0D8` heals: a weapon whose damage kinds the target's +0x70
holds heals it). The routine that takes a hit (`0x00543800`) is not
read: IDA does not take it as code past its start.

Ours (`combat.c`): a move plays its animation facing the point, in its
state, and the character stands when it ends. A move hits at its
middle the foes within 300 in front (60 degrees), unless they dodge or
parry, and they play "HitFace"; a character set on a target walks to
within 220 and attacks every 1 to 2.5 seconds; the hero's moves face
the nearest foe. All of this stands in for the attack state's tick
(`0x004D43CC`) and the attack rounds until they are read. Not done:
the knock back, the room tests, the turning slots. A hit takes the
damage off +0x1C; a character with none left that is not a hero plays
"DieTwist" (its own death animation first) and leaves the game; an
enemy a hero hits fights back. The heroes' death is not done.

## Generators

`generate_new` (`0x0050D8A8`, engine function 164) makes a generator,
an object of flag `0x10000000` with a zeroed block of `0x59C` bytes at
+0x64 (`generate_object_new`, `0x0050D6E4`; its id from the counter at
`0x005687E0`, starting at 1). It reads a table of tokens from script
memory (a word each, the low byte counting, -1 ends it) and schedules
`generate_tick` (`0x0050DFF8`) after f164's second argument in ticks;
the tick schedules itself again every tick.

| Token | Block | Words |
|---|---|---|
| 0 place | +0x18 | 0 doors: letters to -1 (+0x28, count +0x20); 1 points: count, address of whole x y z (+0x3C, at most 31); 2 around the target: min, max radius |
| 1 waves | +0x358 | the waves, then template indexes to -1 (bytes at +0x360, at most 8; their count +0x370 and +0x354) |
| 2 per wave | +0x354 | characters in a wave |
| 3 type order | +0x368 | 0 go on, 1 random start, 2 start + per wave |
| 4 target | +0x1C0 | 0 a hero (set as its AI target), 1 a door's near point, 2 points: count, address (+0x1D0); sets +0x1C4 to 1 |
| 5 delay | +0x378 | 0: ticks (+0x37C); 1: min, max (+0x380) |
| 6 behaviour | +0x38C | behaviour 1 at level 2, parameter 0 = the value; -1 none |
| 7 wave start | +0x0C | 0 at once; 1 when the enemies are fewer than a word; 2 when the word at an address is not 0 |
| 8 place pick | +0x1C | 0 the first, 1 the next, 2 random |
| 9 target pick | +0x1C4 | 0 the nearest, 1 random, 2 the next |
| 10 drops | +0x390 | items to -1; items 0x53 and 0x55 take a second word; 0x55 is never given |
| 11 hold | +0x49C, +0x498 | the behaviours paused on arrival, then a delay to resume them, or -2 and wake conditions to -1 |

The wake conditions (`generate_check_wakes`, `0x0050EAE8`): 0 a hero
within a distance of one of them, 1 x y z reach (engine function 171),
2 a line (engine function 138), 3 one of them hit (state 5 or +0x1C
bit 4; its target becomes part +0x70's +0x140).

The tick's states (+0x04): 0 start (shuffle the drops,
`generate_shuffle_drops` `0x0050F444`, and mark which characters by
their number carry one), 3 next wave, 1 put a character (when its list
is not full, `generate_can_come` `0x005120B0`; at a door, unless it is
the door the party came by and a hero is within 400; at a point with no
one within 100; or around the target, `char_point_around` `0x00487288`),
2 wait, 4 all out, 5 gone (all its characters left; the object is
freed). A character put there gets its id ORed with `0x8000 | id << 5 |
number` (`generate_tag`, `0x005119A8`), and each tick finds them again
by it (`generate_find_members`, `0x005119E4`). Engine function 290
(`0x0050EF3C`) answers waves done < waves, 10 (`0x00511C30`) state 4,
9 (`0x00511AE4`) state 5.

When a hero falls, `char_forget_fallen` (`0x004DA9A8`) makes every
other hero, NPC and enemy forget it (`char_forget`, `0x004DA6B0`): the
sense list, the AI's target and picks, behaviour 7 and 9's third
parameter, the fight's target and several part +0x70 fields.

## The game history

`history.c` ("Game History", `0x0051D990`) keeps 0x6E4 records of
0xC0 bytes for the whole game, linked newest first from the list's
+0x0C (free ones from +0x08, the free count at +0x00, the used at
+0x04). A record: +0x00 its kind, +0x04 and +0x08 the level and scene,
+0x0C flags (ORed with `0x006923B4` when added, `0x0051EF9C`), its data
from +0x10, the next at +0xBC. Kind 4 is a script's misc record: an id
and three words. Engine functions: 7 (`0x0051DFFC`) adds one for the
current scene; 191 (`0x0051F2B0`) and 192 (`0x0051F330`) say whether
there is one for an id at a scene, by indexes or by names; 216
(`0x0051E0F8`, `remove_misc_from_history_with_level` `0x0051E12C`)
copies the current scene's out (the id, then the words) and removes
it; 124 (`get_misc_from_level`, `0x0051E200`) copies one out by names.
When a scene is left (`history_leave_scene` `0x0051DA64`, from
`scene_leave`), each inanimate object gets a record of kind 1
(`history_keep_object` `0x0051E5B4`, once per id and scene,
`0x0051F1F4`): +0x10 its flags, +0x14 its place word (+0x60), +0x18
flags +0x18 & `0xF3FFF7FE`, +0x1C flags +0x1C & `0xFFFEFF38`, +0x20 its
id, +0x24 its position (whole), +0x30 its angle, +0x34, +0x38, +0x3C
the stats' +0x04, +0x1C (hit points), +0x20, +0x40 part +0x80's +0x00,
+0x44 the items equipped at part +0x70's +0xE4, +0xF0, +0x108, +0xFC
(item indexes, -1 none), +0x54 and +0x58 its AI (`0x0048C41C`), +0x5C
up to 12 {item, state} of its own pie (`0x0051E8BC`). Each item on the
ground gets kind 2 (`0x0051F098`), each hero and NPC whose part +0x80's
+0x44 is set kind 3 (`0x0051DB80`). When a scene is entered
(`history_enter_scene` `0x0051DC20`, before its script starts), its
records are taken: kind 1 makes the object again (`history_restore_object`
`0x0051EB88`, the heroes first): its name from the kind letter
(`0x0051F554`), the character table and the instance (`0x0051F4AC`,
a '.' for flag `0x200000`), made at the place with the character
script's item list cleared (`0x00565E44`), then its fields and items;
kind 2 puts the item on the ground (`init_item_at_pos`, `0x004F3730`),
kind 3 sets the character's string back. Ours does kind 1 for the
inanimate objects.

Engine function 52 (`0x0051E2D4`) keeps a character for the scene it is
in (`history_keep_object` with `0x005C9B14`, `0x005C9B10`); engine
function 51 (`0x0051E484`) keeps it for no scene (-1, -1: then
`history_kept_at` does not stop a second record). Engine function 36
(`history_bring_back` `0x0051E408`, ids below `0xC70000`) goes through
the records for no scene (`0x0051EA5C`): a kind 1 record with the id is
made again here (`history_restore_object`), a kind 3 one sets its
character's string; every one of them leaves the history, the ones of
another id too. The other functions of the module (36, 68, 221, 258)
are not read yet.

Engine function 170 (`0x004E97C4`, charfx.c) sets an object's flags
+0x1C bit `0x400000`: a hidden chest (see "What is hidden").

## The map

`teleport.c`. `map_load` (`0x0053671C`) reads the picture
(`map_picture_load` `0x00536784`: `levels\jarrah.raw`, a .RAW, with a
row table "Map Line Table") and runs `levels\map.sct`, whose one entry
sets engine variable 75 (`0x00693490`) to its place table;
`map_places_index` (`0x00536958`) finds each place's level and scene
(`0x004BAAB0`, `0x004BAB4C`) and `map_places_name` (`0x005369C4`) its
name, a token of the global text's MENU, and MENU's LATER.

Engine function 11 (`map_allow` `0x00536A28`, called by H_Orout as the
party leaves the Oracle), when the word engine variable 76 points at
(`0x006934BC`: levels.sct's first) is 0, sets it, keeps the hero
`0x00435684` gives in `0x005D75CC`, sets `0x0056B7AC` and goes to
state 10, the inventory page (`0x004511DC`; the page `0x00451200`
checks `0x0056B7AC`); 144
(`map_forbid` `0x00536A70`, in met_beam) clears it. In the game,
`map_key_pressed` (`0x004B77BC`: the configured key, not the pause key
0x35) opens the map when that word is set (`map_open_by_key`
`0x005357DC`, mode 1); the inventory page opens it too
(`map_open_from_ring` `0x005357B0` from `0x004514D7`, mode 0).

`state_map` keeps the scene's view, palette and cursor and shows the
picture in their place, at x half its spare width, y 0, with the
scene's scrolling (`map_view_restore` `0x005363E0` puts them back). Its
phases (`0x0056B7B4`): 0 choosing: `display_location_names`
(`0x005364C0`) draws each place whose scene has flag 1 (+0x30, set on
entering, `0x004BBC4A`; flag 2 is "a Deleted Scene", fatal) with
MAPFONT's frame 0 (a dot) at x + its x offset and its name at x and y
less it, shaded 0x10 (0x14 the scene the party is in), one more under
the pointer, the hover sound 0x62; the cursor shows travel (frame
+0x1B8) on a place the party can go to. A click there plays 0x60 and
fades the map (0x32 ticks); a click on the party's place plays 0x66.
Escape, the right button or the key again close it (0x61). 2: LATER in
FONT at ((640 - w) / 2, 240) on black, fading in in the scene's
palette; 3: 180 ticks; 4: it fades; then the scene change of kind 5
(`0x00693618`) to the place's level, scene and door (+8), and state 1.
On arrival kind 5 takes the door like a door's (`0x004B8B0E`); it
places the heroes of `0x005D3CFC` rather than `0x005D3C88`
(`0x0053C225`, as kind 0 does when `0x006935E0` is 1).

A door's arrival (`0x0053C198`) puts each hero at the door's stand
point (map slot +0x10) and walks it (state 2, behaviour `0x004D33A0`)
to the near point (+0x28); with two heroes or fewer each after the
first aims 200 (`0x00588FFC`) further back along the door's normal
(+0x34); more fan out by the table `0x0056B7DC` (the end of this file).

## The inventory page

`state_inventory` (`0x00451200`, state 10) shows, over a copy of the
scene as it was (`0x0055CF50`), a hero's page (`invpage_draw`
`0x00450990`). The ring's BACKPACK octant 0 (`0x0044E273`) and
`map_allow` go to it through `invpage_ask` (`0x004511DC`, which only
sets the state); the hero is `0x005D75CC`. Its first call plays 0x60
(not when `0x0056B7AC` is set) and loads the MENU words
(`invpage_load_words` `0x0045235C`: LEVEL, H_POINTS, MAGIC, STRENGTH,
DEXT, R_SKILL, CONST, WISDOM, A_CLASS, DEFENCE, DAMAGE). With
`0x0056B7AC` set (engine function 11) it closes after 0x32 ticks, its
map button blinking (ticks & 7); else Escape or the right button close
it (0x61), a click in the band x 0 to 0x218, y 0 to 0x60 shows the next
hero (`0x0044F944`, only with more than one) and a click on the map
button opens the map (`map_open_from_ring`), or plays 0x66.

- `invpage_draw_stats` (`0x00450A10`): a box (`draw_box` `0x00403599`,
  an outline in colour 0x0F, its corners rounded) at 0, 0, 0x218 x
  0x60; the portrait (object +0xCC, a BIGPORTS frame engine function
  265 picks; else C_CARDS 5 and 0) at 0x2C, 0x20 and +0x68's name
  centred under it at y 0x42; two columns of statistics at x 0x5E and
  0x154, a line every 0xB from y 8, the value 0xA8 on: level +4, hit
  points +0x1C/+0x24, magic +0x20/+0x28, strength +8, dexterity +0xC;
  ranged skill +0x10, constitution +0x18, wisdom +0x14, armour class
  +0x2C. The item under the pointer: its name at y 0x44 and
  `invpage_item_text` (`0x00452148`) at y 0x4E: by kind, a weapon's
  level (+0x54, if any) and damage, a shield's defence (both
  `calc_weapon_stat` `0x0048A620`: a weapon's largest of normal, slice
  and lunge, worked as a hit's, 1.7 times with the hero's favourite;
  a shield's +0x50's first word), a bow's level, a spell's level
  (object +0x154), food's +N (+0x50).
- `invpage_draw_panel` (`0x00450D70`): a box at 0x219, 0 (0x67 x 0x60);
  the map button (C_ITEMS 10, 11 under the pointer) at 0x235, 0x17 if
  variable 76's word is set; the money (C_ITEMS 2) at 0x261, 0x17 with
  watched counter 0's value centred on it; C_ITEMS 0 and 9 at y 0x47
  with counters 1 and 5 once variables 94 and 95's flags are set.
- `invpage_draw_column` (`0x00450F58`), for nodes 2 to 11 at x 0x25 +
  0x3F n, y 0x6A: the node's name, then from y + 0x2A, every 0x2B,
  each octant's first item: C_ITEMS 4 behind the one under the pointer
  (its sound `0x0053437C`), the icon, and with more than one, SMALFONT
  1 and the count's digit at +8 and +14, +12. Over 4, a spell has C_ITEMS
  12 shaded by its entry's +0x5C + 3 (`0x004510BD`).
- The text is SMALFONT, a letter every 6 pixels (`draw_small_text`
  `0x00405C7A`; centred, `draw_small_text_centred` `0x0053D6E0`).

## Food and potions

Readying an item goes through `char_change_item` (`0x004F90FC`) by
proficiency; proficiency 1 is `char_init_equip_left` (`0x004F973C`): a
shield (kind 3, `0x004FC274`), a potion (kind 4, `char_drink`
`0x0052478C`) or food (kind 8, `char_eat` `0x005008E8`). Food is
refused at full hit points; else taken out of the pie and, in a fight,
eaten at once: `char_heal` (`0x0048A0D8`, hit points up to the most) by
the entry's +0x50, sound 0x58, the amount floating up (`0x00524E58`);
out of a fight animation 0x78 plays and `0x005010B8` heals at its end.
A potion's effect is its entry's +0x34 (`potion_effect` `0x00524B54`):
0xB0 the hit points to the most, 0xB2 the magic (`char_add_magic`
`0x0048A1EC`, stats +0x20 up to +0x28), 0xB4 0xB6 0xBE and 0x1AE effects
that last (`0x00525A2C`, `0x00525F24`, `0x00526360`); the first two are
refused when full. Ours: `pie.c` use_up, at once, the lasting ones not
done.

## Next

- Taking off an item (`0x005058C8`) and the model in the hand
  (`0x004FE4A0`), items on the ground (function
  154, `init_item_at_pos` `0x004F3730`), the pie on the screen.
- Combat: the attack state (`0x004D43CC`), the hits (part +0x70's
  +0x3C counts them in Davhouse's practice), the damage, the states a
  hit leads to (`0x00543800`), the death, the heroes' death; then the AI
  that fights (behaviours 0, 1, 7, the sensing of `ai_sense.c` that
  function 136 asks). Davhouse's first act needs it: the player fights
  the template 98 character there.
- The characters' states past standing: walking, turning, the start
  routines 11 .. 19 (`init_character`). Then the behaviours: 1 (groups,
  `0x0049C1C4`), 0 (`0x0049A1E4`), 10's modes 1 and 5, 7 (combat:
  `0x00495F70`, `0x00497C90`, `0x00497344`, `0x004963A8`), and the
  list's talks (action 9, states 3 .. 19).
- Sound: pan through the scene's camera, function 149 (a character's
  own sounds), the menu's sounds, the dialogue's speech, Ogg Vorbis for
  the Steam release.
- Doors: the walk out and in (`0x0053AD70`, `0x0053A794`), keys,
  the enemy test that holds doors shut (`0x004BA578`).
- Characters in their scenes: function 188, the animations by name
  (`gen_anim.sct`, variable 69), the findpath search itself
  (`0x00483458` on) and the turning animations.
- The cutscene functions of dialog.c: 84, 262, 80, 263, 14, 1, 268,
  34, 72, 79, 32, 226, 23 (the most called); the text box and the
  choices (`0x00429700`); the speaker's talking (`0x0053D570`).
- The rest of the states: what 5, 6, 8, 9, 11, 13, 14 are.
- The menu's choices, sliders, save slots and sounds.
- The Steam release's `.smg` videos.
- The type 1 sprite blitter (it draws through a blend table, below).
- `.SCT` files: `sprites.SCT` starts with a table of bank names.

## Particle effects

Engine function 244 (`particle_new_effect` `0x00415010`) takes a name,
a place (three ints, or 0), a target (three ints, or 0) and a number,
and starts the effect whose name the given one begins with, tried in
this order: FIRE `0x00415450`, FHOLEUP `0x00416EC0`, FHOLE `0x00416C7C`,
SPARK `0x00415670`, CHIM `0x004158A8`, SJET `0x00415AE4`, DRIP
`0x00415D38`, TEST `0x004160A0`, ROCKFALL `0x00416298`, TOMB
`0x00416440`, MUSHGEN `0x00416A64`, MUSHACT `0x00416678`, MUSH
`0x0041687C`, RAIN `0x004170D4`, MRAIN `0x004175AC`, SNOW `0x00417368`,
WISP `0x00417840`, ORACLE `0x00419744`, SILVORB `0x00417A98`,
EARTHTRAIL `0x00418528`, NEMDAVE `0x00419028`, WOLFSMOKE `0x004194D8`
(an unknown name gives 0). Each makes a parent in the object pool
(`particle_new_parent` `0x00456694`: the object identifier, +0x20
`0x100`), copies its name to +0x24 (at most 0x28 bytes), its place to
+0x130 as floats, and sets its emitter: +0x110 a byte, 1 while it
emits, +0xB4 particles to make (-1 for ever), +0x118 and +0x11C
callbacks, then `0x00447F4C` with the particle callback. Engine
function 303 (`particle_stop` `0x0045E154`) clears +0x110 and +0xB4.
Ours makes the parent and keeps the place, target and number (in
fields of ours) so the scripts' handles work; the emitters and the
particles are not done.

## Dialog variations, walking to a point, ids, effect scripts

- Engine function 269 (`dialog_set_variation` `0x00436D44`): f269(name,
  second name, entry) sets the entry a conversation plays next (+0x04 of
  the conversation found by `0x0042E188`), reporting one at or past its
  count (+0x00). Engine function 110 (`dialog_variation` `0x00436DDC`)
  reads it.
- Engine function 26 (`dialog_walk_to_point` `0x0042E720`): f26(object,
  &x y z) is engine function 24 (`0x0042E5BC`: `character_walk_to`
  `0x0047B768`, then part +0x70's +0x04 = 0 and movement +0x104 = 1)
  with the point at an address.
- Engine function 102 (`dialog_character_id` `0x004366AC`): a
  character's id (+0x10).
- Engine function 246 (`fxscript_start` `0x00437B60`): f246(table,
  index, &point, character) makes an effect object (`fxscript_new`
  `0x00437CE8`) running the table's entry, at the point or on the
  character. The eight tables are chars/fxscrdef.SCT's (variables 56 to
  61, 64 and 71). An entry is a word, then {op, argument, tick} to a -1;
  `fxscript_tick` (`0x004390A4`) runs each tick's (`fxscript_op`
  `0x00438538`): 0 and 1 shock waves (`shockwave_new` `0x004239BC`,
  table `0x0055D930`, only drawn), 2 a particle effect (`0x0055FDC4`),
  3 a projectile, 4 an area of damage, 5 a sound (number, race << 16),
  8 another script (table << 16), 9 and 19 a lightning (no harm), 10 the
  place raised, 14 a random wait, 18 a loop, 20 a hit on the target, 23
  the maker hit too, 25 the sound faded; 7, 11 to 13, 15, 16, 21 and 22
  drawn. One starting with op 6 is a pattern
  (`fxscript_pattern_start` `0x00438374`, `fxscript_pattern_tick`
  `0x004392C4`, the places `0x00439560`, 0 to 8). An area
  (`fxscript_area_start` `0x0043A49C`) goes from the row's first radius
  to its last in its ticks and hits each character once (part +0x70
  +0x158), from its feet (`area_hit_list` `0x0043A65C`): an enemy's the
  heroes and the enemies, the others' the enemies.
- The blend tables (`0x00467B90`, `src/blend.h`): 128 values by 256
  colours, `[value][the colour under it]`, made from the palette with
  its 64 x 64 x 64 cube of nearest colours (`0x005D7DE0`). Eight add the
  value's colour, fainter each (`blend_make_light` `0x00467F10`,
  `0x005D7D90` ..), eight mix it (`blend_make_mix` `0x0046809C`,
  `0x005D7DB0` ..), and one is of the ramps of sprites/alphamap.SCT
  (`blend_make_alpha` `0x004682BC`, `0x005D7DDC`; variable 21): sixteen
  rows a ramp, {strength, three words, way}. A draw command's +0x84 is
  its table.
- A shock wave (`shockwave_new` `0x004239BC`, `shockwave_tick`
  `0x00424358`, `shockwave_shape` `0x004253B8`, `shockwave_fade`
  `0x00425124`, `shockwave_map` `0x00424D10`; rows of 0x4C bytes at
  `0x0055D930`) is a ring of quads of SOLIDTEX or SHADOW (rectangles
  `0x0055D170`). A lightning (`lightning_new` `0x0050AB00`): 8 to 25
  segments (`0x0050B0DC`), its points moved at random each tick
  (`lightning_shake` `0x0050B494`), a band across the screen each
  (`lightning_draw` `0x0050BDA4`).
- The particle systems (`particle.c`, `src/psys.c`): each has a routine
  that takes `particle_new_parent` (`0x00456694`) and fills it: the
  speed +0x74 and spread +0x80, a speed out all round +0x8C, the gravity
  +0x94, the radius +0x9C, the life +0xAC, the ticks it launches +0xB4,
  how many +0xBC every +0xC4, at most +0xD4, the size +0xF0 to +0xF8,
  the launch +0x118, the drawing +0x11C and +0x128 (1 a dot, 2 a sprite,
  3 a line), the blend table +0x124, the animations +0x204 and +0x20C.
  `particle_tick` (`0x00456DCC`) launches: `particle_launch_point`
  `0x0045B6A4`, `_ball` `0x0045ABAC`, `_disc` `0x0045BDAC`, `_ring`
  `0x0045BC50`, `_box` `0x0045AED4`; `particle_begin` (`0x0045CA64`) sets
  a new one, `particle_move` (`0x00457DD4`) moves them, `particle_age`
  (`0x00457978`) ends them.
- A shot's drawing (`0x00565EB0`, 0x28 bytes a kind): its body +0x04 and
  trail +0x18, and at its end the effect script +0x08, +0x0C, or a
  routine. Its turning (`projectile_turn` `0x004F0404`) is only for a
  hero's shots and kinds of flag 0x20000000: Apocalypse's fly straight.
  A lobbed one's angle is `projectile_lob` (`0x004F0AE4`).
- A cast at oneself (`char_init_cast_magic` `0x005228C4`): life and time
  go to whoever is clicked, the others start an area spell
  (`char_area_attack` `0x00515DD8`): state 31, tables by orb x 3 + level
  - 1 in the order fire, lightning, earth, acid, ice, light: the
  animation `0x00569B80`, the routine `0x00569BD4`, the sound
  `0x00569C28`, the least ceiling `0x00569CD0`; its routine runs at the
  animation's fire frame (`char_area_tick` `0x0051610C`). `magic_life`
  (`0x00523BDC`) heals 200, 600, 1000 (`0x00569D60`), raises with 75,
  225, 375 (`0x00569D6C`), or cures venom; `magic_time` (`0x005240C0`)
  quickens a hero by 1.25, 1.5, 2 or slows a foe by 0.5, 0.25, 0.125
  for 900, 1500, 1200 ticks. `magic_practise` (`0x005213B4`): each orb
  counts every spell that does something (`0x006923D0`, variable 90) and
  at 140, 140, 130, 120, 110, 90, 70 goes up a level when a hero's most
  magic points reach the cost at the level.
- The potions that last (`potion_effect` `0x00524B54`): part +0x80's
  +0x8C holds {ticks left, hundredths, level, two of its look, which}:
  strength 0xB4 (`potion_strength` `0x00525BB0`, 40 hundredths more),
  armour 0xB6, protection 0xBE; +0x18 bit 0x20 while one works.
- The area spells that circle (`src/orbital.c`): `magic_earth_ring`
  `0x00516424` and `magic_lightning_ring` `0x0051738C` make an object of
  areattak.c that `orbital_tick` `0x00516B88` runs for 700 ticks and
  `orbital_free` `0x00516F1C` ends. Three rocks (projectile 38,
  `psys_rock_orbital` `0x00517A70`: 140 out, 6 degrees a tick) until they
  have struck 9 times; two balls (`orbital_turn` `0x00517260`: 140 out,
  4 degrees a tick) that each strike with projectile 42 the first foe
  outward (`orbital_foe_ahead` `0x00516A0C`: within 28 degrees and 700)
  every 100 ticks, 20 times at most. The rocks' size and that one strikes
  a foe once a turn are ours.
- `char_walk_out` (`0x00432540`, engine function 43) and the group's
  (`0x004323D8`, 46) walk to `g_scene_map` + slot x 0x80 + 0x40: the
  slots start at +0x30, so this is a slot's +0x10, where one stands
  beyond the door, not its +0x40. The outro's E_THRONE waits (function
  299) until Jennifer, Beth and Bonnie have passed the door's line.
- What hides a character: masks, items sorted among what is drawn
  (`draw_list_masks` `0x00449AAC`, by a mask's +0x64 type). Each mesh is
  drawn on its own at the depth of its centre (`meshes_to_screen`
  `0x00402C8D`, the mesh's +0x20), and a character (`mask_character`
  `0x00449EF4`) has five masks, from a unit before its nearest mesh on by
  fifths of the way to its farthest; an item (`mask_item` `0x0044A03C`)
  one. Ours sorts polygons, not meshes, between the same masks.
- A character's tick (`char_tick` `0x004C3D44`) counts its timers down
  and gives a hero's magic points back: its statistics' +0xD4 grows by
  its level's word of `0x00565DC4` (42 at level 1, 1654 at 15), a point
  at 15000. Read there, not done: a companion shoots by itself at a foe
  in reach (`0x004B6168`).
- Behaviour 5 `ai_guard` (`0x004A85A0`, ai_guard.c): it faces who
  comes within parameter 2 (1500), plays general animation 114, and
  holds the later behaviours (AI +0x40) until it is within parameter 3
  (700). Behaviour 6 `ai_area_caster` (`0x00495A60`): with an orb, the
  area spell when a foe is within parameter 2 (400, 600, 800 by the
  level), every parameter 6 ticks (300).
- The list's actions 6 (`0x004AB354`: on at the n-th action,
  `ai_list_place` `0x004A96E0`), 13 (`0x004ABFB8`: flies to a point of a
  table), 23 (`0x004AD7B0`: shoots its target), 31 (`0x004AEB88`: turns
  to a point of a table), 36 (`0x004AF5E4`: turns to its target) and 38
  (`0x004AFB80`: drops an item).
- Behaviour 4 `ai_swap_weapons` (`0x0040DCB0`, ai_strat.c): one with
  a weapon for afar (the pie's nodes 2 or 3, `pie_first_in_node`
  `0x004517EC`) and a sword (node 7) shoots (behaviour 9) and, with its
  target nearer than its statistics' +0x94, changes to the sword and
  fights (7), and back beyond +0x98. Behaviour 11 `ai_bored`
  (`0x0049CC80`, ai_bored.c): standing 240 to 719 ticks, by a chance of
  30 in 100 it plays general animation 57, 58 or 59 (part +0x7C's +0xE4
  to +0xEC). Behaviour 3 `ai_summon` (`0x004B1210`): it calls a
  generator's waves, animation 0x5B; read, not done.
- Engine functions 39 `char_knock_down` (`0x004E4344`: it falls,
  general animation 0x17, lies 80 ticks, `0x004E449C`, and gets up,
  0x18), 50 `ai_go_for_hero` (`0x004961E0`: a normal attack on the
  selected hero), 96 `char_unequip_item` (`0x005058C8`), 104
  `char_keep_equipped` and 125 `char_equip_kept` (`0x00505344`,
  `0x00505588`: the item numbers at part +0x70's +0x3BC to +0x3C8), 133
  `enemies_kill_start` (`0x005309B0`; its event `0x005309F8` names itself
  "maintain_gib_all_enemy_chars"), 177 `enemies_stop` (`0x0048C250`), 180
  `particles_end` (`0x00434A0C`), 226 `char_queue_move_ahead`
  (`0x00432A20`), 234 `char_kill` (`0x00530B58`), 240 `lightning_to_char`
  (`0x0050C784`) and 291 `wander_goes_on` (`0x00510278`: 0 from states 7
  and 4). 59 (`0x0053BB60`) clears a character's +0x98 and +0xA8, 107
  (`0x004F6310`) an item's +0x16C bits, 254 (`0x00503158`) puts its
  weapon away.
- The missiles: a bow looses (`char_shoot_tick` `0x004D0EC0`) and a
  thrown weapon leaves (`char_throw_tick` `0x004D217C`) at the fire
  frame of general animation 0x2F "bowshoot" or 0x7F "throw", or 0x3C to
  0x3F and 0x7B to 0x7E with a turn; the item's +0x34 gives the kind
  (0x20 the catapult 1, 0x22 knives 2, 0x24, 0x26, 0x2C the bows 3 to 5,
  0x28 axes 28, 0x2A bombs 29, 0x2E the glaive 31, 0xB8 to 0xBC the
  vials 32 to 34). The models in flight are chars/extra.SCT's list
  (`0x005D3A14`, variable 62), by the kind's row at `0x00567490`.
- The damage table (`0x006919EC`, variable 72, chars/damage.SCT), 12
  words a row: the level, a projectile's damage, an area's, whether the
  measure is the strength (+0x08, else +0x14), the most, the first and
  last radius, the ticks, two more, the kinds, flags. `area_damage`
  (`0x0048B148`): the area's grown by 0.2 a level, times the measure over
  the level's, scaled down under the row's level, then 0.8 of it plus 1
  .. 0.4. `projectile_damage` (`0x0048ADF0`) is the same for a
  projectile's (its kind's +0x24 the row), by 0.15 a level, or for a
  missile 0.2 and the level, its measure +0x10. `global_damage` is `0x0048B394`.
- A projectile kind's +0x38 (a byte) is its flight: 0 straight, 1 lobbed,
  2 turning to its target (+0x3C the rate, tables `0x00565E80` and
  `0x00565E98`), 4 and 5 others (straight in ours).
- Engine function 264 (`dialog_tag_all` `0x0042A190`): engine function
  268 (`0x0042A218`) with the same tag for every hero (`0x005D3CFC`) and
  then every NPC (`0x005D3C84`, the NPC list; the enemies are
  `0x005D3C74`).
- Engine function 279 (`set_scene_override_act` `0x004BB360`): like 278,
  but the act goes to the scene entry's +0x2C. When a saved game is
  loaded, scene enter (`0x004BBDB7`) plays the scene's acts from +0x08
  up to it, then puts it back.
- Engine function 23 (`dialog_face_character` `0x0042F26C`): the
  character turns to face the other (`char_face_point` `0x004CD0A8`:
  state 8 unless 7, 0x19 or 0x26; above 0x2D00 (45 degrees) a turn
  animation, 0x35 to 0x38 by side and size, played out by
  `char_turn_tick` `0x004CD400`; else the angle is set at once).
- Engine function 236 (`sfx_play_at` `0x00436B18`): engine function 162
  (`sfx_play` `0x00410E74`) with the place given in whole numbers, made
  floats on the stack.
- Engine function 66 (`pie_item_count` `0x00451AE8`): f66(character or
  0, index) counts the items in the octant the item goes to
  (`item_place` `0x005036E4`) of the character's pie (0: the party's,
  `0x005D764C`; else the character's +0xD4) that are the item or are
  shown by the same name (entry +0x28, compared without case).
- Engine function 81 (`char_template_ai` `0x0048DFC0`): f81(character,
  template) reads the template (`0x0068D370`, entries of 8 bytes) past
  its four words and its items, and gives the character its AI as a new
  one gets it (`0x0048DB70`), never held: behaviour 2's level and
  parameters (`0x0048C5F0`) and its variant (`0x0048D0E8`), then each
  behaviour's record +0x04 set, its level, its parameters and its start
  (`0x0048CF24`).
- Engine function 154 (`init_item_at_pos` `0x004F3730`): f154(&x y z,
  index, angle, state) makes an item object (`item_new` `0x004F3C08`)
  and lays it at the point, its angle in 1/256 degree (`0x004BC948`),
  on the item list (`0x005D3C78`) with its resting event
  (`0x004FFDC8`). An item whose entry +0x09 has bit 0 is placed by its
  own +0x84 instead (`0x004F455C`, `0x004F49BC`). Ours lays it, without
  the angle.
- Engine function 187 (`char_set_anim` `0x0046DF18`): f187(character,
  &entry) loads an own animation entry ({name, slot, ...}, as in the
  character's list, `0x0046DDE4`) for a character made already:
  `SILVER\CHARS\` + its name without the kind letter + `\` + the
  entry's name + `.ANM` (`0x00442D5C` on `0x005D83B4`), its +0x40 to
  the entry's +0x08, and the entry into part +0x7C's +0x74 table at its
  slot.
- Engine function 85 (`dialog_ready_index` `0x004336E4`): f85(character,
  index) is 1 when the character has the item equipped (`0x00504128`),
  or when it has one in its pie (`char_free_item` `0x00503294`: in the
  octant the item goes to, not equipped by anyone) and readies it
  (`0x00502C40`); else 0.
- Engine function 97 (`char_unequip_all` `0x00504F54`): part +0x70's
  +0xF0, +0xE4, +0xFC and +0x108 taken off (`char_unequip_item`
  `0x005058C8`).
- Engine function 65 (`psys_dust` `0x004664D4`): a particle parent named
  "dust" following a part of the character's model (+0x150; none past
  its part count), with its emitter set and the tick `0x00456DCC`.
- Engine function 250 (`charfx_effect` `0x004E74F0`): the effect named
  by `0x00592AD8`'s +0x20 on the character (`fxscript_new`, kept at part
  +0x80's +0x134) and sound 0xE9 at its model's position.

## Wandering generators

Engine function 165 (`wander_new` `0x005103D4`): f165(&table, delay)
makes a wandering generator (`wander_object` `0x005100C0`: an object of
flags `0x10000000`, its block of 0x604 bytes at +0x64, +0x4E0 = -1,
+0x00 its id from `0x005687E0`) ticked by `wander_tick` (`0x005109D4`)
from `delay` on, every tick. Its table is tokens of a word each to -1:

| token | fields | meaning |
|---|---|---|
| 0 | +0x08 | place: 0 doors (letters inline to -1 at +0x18, count +0x10; one door sets +0x0C to 0), 1 points (count +0x28, then their address; read by `0x0050F088` to +0x2C, at most 32), 2 two words (+0x1C, +0x20, not used by the tick) |
| 5 | +0x4CC | wait: 0 one (+0x4D0), 1 the least and most (+0x4D4, +0x4D8); `0x0050FFC0` sets +0x4DC |
| 6 | +0x4E0 | behaviour 1's value for each one (as the generator's) |
| 8 | +0x0C | pick of a door or point: 0 the current, 1 the next, 2 random |
| 11 | +0x5EC | their AI held until woken |
| 12 | +0x1EC | templates to -1, at most 8 (count +0x1C0) |
| 13 | +0x1F4 | read, not used |
| 14 | +0x1C4, +0x1C8 | how many: 0 the least and most, 1 one number |
| 15 | +0x220 | AI lists to -1 (count +0x1F8) |
| 16 | +0x240 | list order: 0 in turn, 1 random (`0x00511798`) |
| 17 | +0x244, +0x248 | wake conditions to -1, 0x1C each: 0 a hero within +0x04 of one of them (`generate_hero_near_them`), 1 a hero within +0x10 of the point +0x04 (`0x00435724`), 2 a hero past the line +0x04 (`0x004301A4`), 3 one of them hit (part +0x70's +0x130) or dying (state 0x1B) |
| 18 | +0x328 | the chance, out of 100, that they come at all |
| 19 | +0x1AC | a point, read, not used |

Its states (+0x04): 0 start: when `random(0, 100) <= +0x328`, the count
+0x1BC (from +0x1C4..+0x1C8, else 1..templates) and that many templates
chosen once each (`0x00511898`, flags at +0x1CC), then 6; else 4.
6 put: while fewer than 8 enemies, after each wait, the next chosen
template without a sleeping or waking animation (`0x00511950`) is put
at a clear point (100 around, `generate_put_at`) or at a door other
than the one the party came by (`generate_put_at_door`); with AI lists
it starts behaviour 13 on the next list; tagged as the generator's
(`generate_tag`) and held (`0xFFFFDFFD`, all but behaviours 1 and 13)
with token 11 or lists. With doors and wake conditions none is put and
it stays. When every template was looked at: 5 watch: the first
condition met gives the hero (+0x338) every one of them targets
(`0x00511F1C`) and wakes them (`generate_wake_all`), then 1; with no
condition a random hero at once (`0x00511F70`). With none there and
none to come: 4. 1 more: one more (template at the count's slot), at a
point toward the hero +0x338 or at a door toward the hero nearest it
(`0x0050FA34`), then 2; with none to come, 7. 2 wait, then 1. 7: when
none is left there, 4. 4: the generator removes itself. After each
tick, its characters are found again (`generate_find_members`) and one
that walked its AI list to the end goes on (`0x00511710`).

## The view's corner, behaviour 2's variants, the companion

- Engine function 275 (`view_set_corner` `0x004B8750`): f275(x, y) puts
  the view's top left corner at x, y in the background (at least 0, at
  most its size less 640 x 480; globals `0x005D6FDC`, `0x005D6FE0`).
  With Direct3D (`0x0055CFC8`) it also rebuilds the background's
  textures. Ours keeps the original view's middle on a wider view.
- Behaviour 2 (`0x0048DB54`) runs record 2's routine (AI +0x1A4), the
  variant engine function 83 (`ai_set_variant` `0x0048D0E8`) gives:
  f83(character, variant) sets record 2 running, AI +0x38 the number
  and +0x1A4 the routine from the table at `0x00564144` (20 entries,
  0xB0 apart: 0 `0x004A7A40`, 1 `0x0049C6B0`, 2 `0x004A0650`,
  3 `0x004A6420`, 4 `0x004A7020`, 5 `0x00495310`, 6 `0x00493F70`,
  7 `0x00495240`, 8 `0x00409F3C`, 9 `0x0040DC80`), then runs it once.
  `0x0048BEE4` finds a character's variant number from its routine. A
  template's variant starts the same way (`0x0048DB70`).
- Variant 4 (`ai_companion` `0x004A7020`), the companion (Grandad's):
  state 0 finds character 1 (f22(0x10000), the leader, AI +0x10) and
  goes to 3. State 3 follows: with enemies there, 1; standing 80 ticks
  with the leader standing more than 800 away, it walks to him; more
  than 1500 when he runs, 800 when he walks; it stops 500 from him
  (`0x004A7948`, the way left). State 1 watches: with the leader down
  (state 6) it fights at stats level 8 the enemy nearest him; else at
  level 4 the enemy that hit him (part +0x70's +0x144, when his hits
  +0x3C changed), the one that hit it, or with him fighting (+0x04,
  movement +0x104 2) the enemy nearest him but his, else his; with no
  enemies and standing, 3. State 2 fights (f199) until part +0x70's
  +0xE0 or +0x04 is 0, then 1. In a conversation or a cutscene (control
  4 or 2) it leaves its fight (`0x00514FC0`).
- Engine function 78 (`scene_depth_use_extra` `0x00478080`): f78(n),
  the scene's extra depth block n (chunk 3's +0x1C records) goes in:
  its tiles take the layer lists that follow each other from its first
  offset. With no block, or n past them, the game stops with "No Extra
  Mask Block Info For This Scene." (`0x0041C8F8`, the fatal error);
  ours logs it.
- Engine function 232 (`geffects_composite` `0x00425A1C`): f232(&x y z,
  not read) makes a composite effect there (`0x00426444`): an object
  of kind `0x10000000` named "composite_fx" (+0x64 the point, +0x70
  ticks left, -1, +0x74 its age, +0x78 30), a light (`0x004239BC`, +0x98),
  sound 0xDE looping (+0xA8, faded in over 50) and 0xDD once, and a tick
  (`0x00426608`, every tick): at age 50 a "GLOW" particle parent
  (`0x0045E61C`, +0x88), then sound 0xDF every 3 ticks while it glows,
  a light flash every 30. Engine function 286 (`geffects_composite_end`
  `0x0042689C`) sets +0x70 to 0: the next tick stops the glow, fades the
  sound out (0x53) and frees the object. Ours: not the light.
- Engine function 227 (`dialog_face_each_other` `0x0042F750`): f227(a,
  b), each character's part +0x80 +0x3C the other, and each turns to
  face the other (event `0x0042F9E0`: `0x004CD0A8` toward its position).
- Engine function 146 (`init_char_named_at_door` `0x004345DC`): f146(door,
  name, angle, word), engine function 147 at the door's slot point
  (+0x40, whole numbers, as 150); the movement part's +0x348 the door.
- Engine function 64 (`0x00434980`): f64(door, count, kind, life), a
  particle parent on a door (`psys_door` `0x00466E68` with the door's
  polygon from `0x004B7C28`): +0x14C the polygon, +0xBC the count,
  +0xB4 the life (-1 for ever), its emitter fields by the kind (0, 1,
  2), an event every 600 ticks (`0x00456DCC`). Doors past H stop the
  game.
- Engine function 155 (`item_slide_to` `0x004F6F1C`): f155(item, &x y z,
  speed as float bits): the item's state 1, its velocity the way there
  (`0x00475F28` normalises it) times the speed, +0x134 the ticks (length
  / speed), +0x138 the point; heroes walking to pick it up stop. Its
  event (`0x004F718C`) moves it a step a tick, its shadow on the floor
  under it; at the end it is at the point, state 0, and rests
  (`0x004FFDC8`).
- Engine function 149 (`sfx_play_override` `0x00411AEC`): f149(character,
  number, not read): event `number` at the character's place
  (`0x00411C30`), from its own table (+0xDC, built by the object maker
  at `0x004C63BD`; an entry's race part +0x80's +0x0C's +0x04) when it
  has an entry there, else from the engine's list.
- Engine function 304 (`char_unfollow` `0x004C57E4`): f304(character),
  AI +0x10 (the companion's leader), part +0x70's +0x04 and +0x0C and the
  movement's +0x104 back to 0.
- Engine function 77 (`0x00520524`): f77(id, &data, level, scene) by
  names: the misc history record of the id at that scene (words
  data[1..3], `0x0051E078`), the one there before removed
  (`0x0051F2B0`, `0x0051E12C`).
- Engine function 259 (`0x00455454`, panel.c): f259(character), an
  enemy's flags +0x1C get `0x04000000`; `0x004353B1` clears it when the
  kind changes.
- Engine function 229 (`0x00502C40`, weapon.c): f229(character, item),
  state 0x27 and `char_ready_item` (`0x0050278C`), its event
  `0x004F90FC`.
- Not done: engine function 265 (`0x00446984`, handle.c: f265(object,
  -1 .. 3) sets +0x68 from the table at `0x005D3AE0` and +0xCC from
  `0x00592A58`), 241 (`0x004E7BFC`, charfx.c: the model's colour tables
  from `0x005D7D90` / `0x005D7DB0`, `0x004E6514`) and the lifts (lift.c:
  157 `0x005138B0` makes one, a model with its own movement part, 148
  `0x00514920` moves it, 225 `0x0051417C` puts a character on it).
- Engine function 130 (`get_scene_act` `0x004BAF60`): f130(level, scene)
  by names, the scene entry's act (+0x08). Engine function 113
  (`set_scene_door_state` `0x004BB150`): f113(level, scene, door, flags),
  the door's flags word (+0x0C + 4 * door, door 0 .. 8) in that scene's
  entry. The door code reads and writes the current scene's words
  (`0x00691668`, A to H, `0x0053B6D8`), so a door keeps its state
  between visits. Locked at the start in the level table: PathEnd B,
  WizTower A.
- Locks and keys: script variable 41 (`0x0069165C`) is chars/door_key.sct,
  20 locks of 0x28 bytes (door.h). `door_lock_all` (`0x004BAC9C`, at a
  new game from `0x004464E0`) finds each lock's level and scene and
  locks its door; `door_try_keys` (`0x004BAD2C`) walks the first
  selected hero holding a free key (`door_hero_key` `0x004BAD90`,
  `door_lock_of` `0x004BAE34`) to the lock, its movement's arrival
  action 6 and `0x006935E4` the door; `door_unlock` (`0x0053B3A0`) opens
  it. `0x004BAEA4` gives a lock's key item's picture for the panel.
- Doors clear (`door_clear_tick` `0x0053B488`): every 32 ticks one
  enemy in turn (`0x0056B7CC`) is weighed by `door_enemy_threat`
  (`0x004BA578`): a threat while it runs behaviour 9, flies, has its
  movement's +0xF8 set, or has a path to the first hero (`0x0047B644`,
  `0x0047ED4C`). Once the harmless ones of a round (`0x0056B7D0`) make
  the enemy count, the doors clear. An enemy that cannot reach the hero
  no longer keeps the doors shut.
- Lifts (lift.c, lift.h): engine function 148 `lift_move` (`0x00514920`)
  flies an object to a point at a speed, its tick `lift_move_tick`
  (`0x00514B24`); 225 `lift_ride` (`0x0051417C`) puts a rider on it,
  its tick `lift_ride_tick` (`0x00514480`); 252 `lift_off`
  (`0x005147E0`) takes the rider off. The rafts of rain/WIZARD and
  rain/CLD_RD_3 use them.
- AI behaviour 1, the group (`ai_group` `0x0049C1C4`): parameter 0 is
  the group's number (generators give theirs). `ai_group_leader`
  (`0x0049BEDC`) finds a member's leader, `ai_group_gather`
  (`0x0049B91C`) makes the members follow it, `ai_group_pool`
  (`0x0049BAAC`) lists their foes, `ai_group_share_foes` (`0x0049BD20`,
  with `ai_group_fighting_before` `0x0049BCA4`) gives each the foe the
  fewest members before it fight, `ai_group_share_level` (`0x0049C018`)
  and `ai_group_restore_levels` (`0x0049C160`) lend behaviour 1's level
  to the fight behaviours, `ai_group_done` (`0x0049C564`) ends the group,
  and `generate_group_done` (`0x0051003C`) answers whether a generator
  still sends members. `0x0048C984` sets a behaviour's level.
- Engine function 43 `char_walk_out` (`0x00432540`): a character walks
  to a door's point, movement +0xF0 set. Engine function 265
  `char_set_handle` (`0x00446984`, handle.c): one of four pairs of
  charstat.sct's table (variable 78, `0x005D3AE0`) for +0x68 and a panel
  frame (`0x00592A58`) for +0xCC.
- Engine functions 60 `char_end_fights` (`0x0051512C`, att_rnds.c: every
  fight about a character ends), 119 `char_x` (`0x00430A54`), 169
  `char_x_below` (`0x00434138`), 179 `char_strike_down` (`0x00434284`:
  lightning, sound 0x8B, then `char_kill` `0x00530B58`), 201
  `ai_pause_enemies` (`0x00491BA8`), 207 `each_enemy` (`0x004340DC`: a
  test and an act, both engine functions passed by address), 218
  `ai_resume_enemies` (`0x00491BF4`) and 305 `char_follow`
  (`0x004C593C`, AI +0x10). The dialog setup `0x0042AA7C` (from
  `0x00445E58`) sets variable 83 (`0x00592AAC`) to -1; variable 68 is
  the first selected hero (`0x0068D688`).
- Engine function 67 `char_run_death` (`0x00433C44`: the death routine `char_die`
  `0x004DA110`, state 27). findpath.c's groups: 98 `group_new`
  (`0x00485C38`), 4 `group_add` (`0x00485DF4`), 99 `group_walk`
  (`0x00485F98`: the first member to the point, the others on a ring of
  twice both reaches, `0x00486748` the members' nearest and farthest,
  `0x00487D2C` the walk that sets AI +0x1C) and 45 `group_arrived`
  (`0x00485D28`). The ring's angles use the sine and cosine tables at
  `0x005D8E7C` and `0x00632E7C`, 92160 steps a turn.
- Engine functions 69 `group_free` (`0x00485C84`), 29 `char_turn_to`
  (`0x0049117C`: part +0x70 +0x6C mode 1, +0x5C the point, the turn
  routine `char_turn_event` `0x004CE0F0`, state 8, turn animations 60
  to 63, 47 under 0x2D00) and 86 `char_equip_index` (`0x004338A8`: 85
  with `char_equip_item` in place of readying).
- The Oracle: engine function 243 `palette_brightness` (`0x0043A428`:
  `0x0055CF6C` the scale, 65536 for 1.0, `0x0055CF70` set so that
  `0x0041D4D0` makes the palette again, each colour times it, at most
  255; `0x00444DB9` puts 1.0 back at a scene's start). A scene
  animation's object (engine function 160) has the Smacker record at
  +0x64, its flags at +8: the scripts set and clear 0x40000000 there.
  `item_new_by_name` (`0x004F3954`) makes an "i" object: the item whose
  entry +0x20 is the rest of the name, in the place's word as its state.
  Engine functions 56 and 55 test any object's state, items too. 202
  `char_pick_up` (`0x004F54F8`, items.c: `0x0047B974`, movement mode 5).
  The bring-back by id is engine function 36, not 0 (0 is lift.c's
  `0x00514108`). Done later: 158 (`0x004204F4`, rays of light), 248 (`0x0053D4F8`, the item message panel
  `0x0053CD14`), 11 (`0x00536A28`, the inventory opened for the first
  hero as a lesson), 258 and 3 (`0x0051FB0C`, `0x005204CC`: the party's
  heroes, those left out kept at haven/h_camptp by `0x00520310`).
- Talking (`0x004B3B88`, the click on a character with flags +0x22 bit
  2): variable 32 the NPC; `0x0042D620` `dialog_can_talk` (no
  conversation plays, the scene has its dialog, no enemy is about, and
  the conversation is the hero's short name and the NPC's, e.g. DVDSEK,
  with the NPC's part +0x80 +0x44 name, engine function 268's, as its
  second name, an entry left); the short names are charstat.sct's
  pairs at variable 38 (`0x005D3AE4`, `char_short_name` `0x00446E94`).
  `0x00431CE4` walks the hero there; `0x004C92B7` stops it within 350
  (`0x005837D4`), both face each other, and the NPC's event
  `dialog_control_event` (`0x0042DB24`) starts it by `0x0042DAC4` with
  `0x00592A84` set (engine function 295's "by the player").
- To the gnomes: engine functions 116 `player_walk_point_y`
  (`0x004B6A94`: the height of the point the player last walked to,
  `0x0068D628`) and 220 `player_walk_point_reset` (`0x004B6A14`: that
  point set to half the walk map header's +0x00, +0x08 and +0x10,
  `0x005822D8` the half); 33 (`0x0043129C`: the character faces a point
  at once, `char_face_now`, `0x004DBA2C` the turn); 20 `char_drop_index` (`0x005003B4`: drops the item of
  that index it has not equipped, `0x00503294`, at 20 straight up by
  `0x004FE970` `item_drop`); 274 (`0x004F61E4`: flags set in an item's
  +0x16C, `item_set_flags`); 44 `char_go_through_door` (`0x0042EAF0`: the character goes out by door 0 to 7,
  `scene_door_find` then the door walk `char_door_walk` `0x0053AD70`, movement +0x98 to
  +0xBC, state +0xA8). Engine function 300 sets the model's +0x80 to
  the animation it starts (`0x00437B3B`), so engine function 92 waits
  for that one to end; a character that stops walking keeps it.
- Through the gnomes: engine function 57 `char_going_out` (`0x0053AF14`:
  whether a character is on its door walk, state +0xA8 1 and not yet
  past the door's reach times `0x00588F40`, or 2); ours holds the
  party's exit one tick so a script sees it, and engine function 95
  stops it. 28 `char_turn_to_char` (`0x00490F10`: part +0x70 +0x6C
  mode 2, +0x68 the other, then the turn routine). 41 `char_drop_down`
  (`0x004E1770`): `char_drop_start` (`0x004E18A0`) sets +0x1A |= 0x880
  and +0x1F |= 8, finds the floor of the character's zone (movement
  +0x2FC from +0x44, `0x004BC9F0` the plane), and goes to state 0x22
  near it or 0x23 above it; `char_drop_tick` (`0x004E19E8`) falls by
  the velocity at movement +0x58 plus the gravity at `0x004C2E0C`.
  271 `path_set_mode` (`0x00488E64`: movement +0x40 +8). Behaviour 9
  `ai_shoot` (`0x004AFD50`, ai_missl.c): the shooters'. Its record +0x10
  block (AI +0x684) holds its own words, parameters 5 and 6 its perches
  and their count; state 1 waits for a target, 13 chooses, 4 shoots in
  reach (`0x004B0D34`, a routine by weapon kind), 6 leaves who comes too
  near (`0x004B0B58`), 11 and 12 go to a perch, 10 walks to the target
  (`0x0047B834`), 15 leaves by the way out at movement +0x348
  (`0x00484AD8`, `0x00484E00`). `door_enemy_threat` (`0x004BA578`)
  counts an enemy running behaviour 9 (AI +0x678) as a threat. The walk
  zones are 2D polygons that can lie over one another (a perch, a
  stair): ours picks the one whose floor is nearest the point's height.
- The library areas and TELEROOM: behaviour 8 `ai_swoop` (`0x0049F86C`,
  a flier's attack: state 1 waits for a target, 2 flies near it,
  `0x00486800` within 8 times its reach at the height of the target's
  bone 0x1C, by `0x00488080`; 3 to 7 attack and climb; one it no longer
  senses sends it to 4). Engine functions 247 `item_set_154`
  (`0x0052267C`, an item object's +0x154), 30 `char_aim_at`
  (`0x00491338`, as 28 with the ranged strike routine `0x004CE528`) and
  253 `char_use_item` (`0x00502EA4`: state 0x27, part +0x70 +0x114 the
  item, `0x004F943C`). Hotspots: a walk-map polygon of type 4 with its
  number at +0x25; clicking one (`player_click_polygon` `0x004B33B8`,
  from the pick `0x004B35FC`) sets script variable 39 (`0x00565BDC`) to
  it, except numbers 19 to 33 whose bit (1 << (number - 17), the table
  `0x00565AF8`) is set in variable 53 (`0x0068D638`, cleared at a scene's
  start `0x004BB521`). TELEROOM's lever is hotspot 18. The pointer
  (`pointer_choose` `0x004B5ED6`) over hotspots 18 to 25 is frame 18
  when their bit is set (done), else 22 with, while the tick has bits
  0x18, the icon of variable 97 (`0x0068D640`, a byte offset in the
  icon table `0x00568004`; 0x20000 none, set at a scene's start
  `0x004BB599`; ADESEW02 sets 428) 13, 20 pixels from the pointer.
- Items lying as sprites (`item_body_new` `0x004F455C`): an entry
  whose flags (+8) have 0x100 is drawn from the sprite bank of the
  flags' low byte, animation +0x48 (`sprite_instance_new`
  `0x0044A338`, `sprite_anim_start` `0x0044A788`; `sprite_anim_tick`
  `0x0044A7D8` runs it: a frame each field4 ticks of
  `0x005C9AEC`, which adds the whole ticks of each frame `0x00444ECF`;
  commands 1 goto, 4 end, 5 and 6 set words, 7 a random entry), sized
  by +0x3C (`0x0044A3E4`). The eight orbs (items 0 to 7: fireorb ..
  lightorb) also make an effect (`0x00417A98`, light `0x0041F808`);
  the others (the Magic orb, ORBS) have ORBS' animation 1 under them.
- GNOLAST: engine function 175 counts only the items in ITEM_L, the
  world's list: an item joins it when made or put down (`0x004FF224`,
  its node at +0x104) and leaves when picked up (`0x004F5A85`); ours
  skips those in a pie. A falling item finds its floor by height too.
- Entering a scene sets variable 29 (the tick count) to 0
  (`0x004BC111`), before the script starts.
- Engine function 230's fourth argument is the act the new scene starts
  in (`0x00565D0C`): `scene_enter` (`0x004BBDC4`) sets the act to 1, 2,
  ... running the leave entry at each but the last, and keeps +0x2C.
  It also starts a fade to black of 0x41 steps (`0x0050A6C4`,
  `0x0050A6F0`); the main loop changes the scene only when the fade is
  over (`0x00445261`, `0x00692248`), so the old scene runs on meanwhile.
- `char_walk_near` (`0x00486E78`, engine function 35 `0x00434D24`).
- `char_fade_away` (`0x00509020`, engine function 245 `0x004E3078`):
  `0x00509084` makes the character a plain object, `0x005091F0` the
  effect that fades its model.
- Ours: a dying character cannot be sent walking, so its death plays to
  the end (the COURTYRD imps were walked again by the scene's script).
- A scene animation's control block +4 is the Smacker record's +0x374
  (`0x005126B6`), FrameNum: the next frame to decode, which reaches the
  frame count when the ring frame is next (SCREEN6 waits for 29).
- Engine function 46 (`0x004323D8`): a group walks out by a door.
- Projectiles: `projectile_new` (`0x004E9EC8`, kind in eax) makes an
  object (flags 0x00100000, its kind at +0x7C) in PROJECT_L
  (`0x005D3D04`, 0x80 of them). The kind table `0x00566680` (0x48 bytes
  each): +0x00 its life in ticks (0x7FFFFFFF until it hits), +0x04 its
  radius, +0x08 its speed a tick (times the caster's model +0x5C).
  `projectile_fly` (`0x004EEBA0`) moves it, `projectile_free`
  (`0x004EC498`) ends it. `projectile_hit_char` (`0x004ED818`): its way
  this tick against the character's box (feet to stats +0x30 high,
  stats +0x34 each way) widened by half its radius (`0x00584804`), then
  writes part +0x70's +0x130 (its number), +0x134 (its kind) and +0x13C
  (the tick); `0x004EDE20` does the damage.
- `char_do_move` (`0x004CD90C`) runs a queued move by the weapon's
  item kind (entry +0x04, the jump table `0x004CDBF0`, kind - 2): 7, the
  wands, `char_cast_wand` (`0x004D16B4`: state 8, "fcast" or the
  turning casts 0x5C .. 0x5F by the angle); 5 and 11 `char_throw`
  (`0x004D1EA0`). `char_cast_wand_tick` (`0x004D1990`) fires at the
  general animation's +0x08 frame (12 for "fcast") the projectile of
  the wand's item +0x34: 0x30 the ice staff 7, 0x32 the fire sword 8,
  0x34 the lightning staff 9.
- The SCREEN6 demon, behaviour 2's variant 2 (`ai_demon` `0x004A0650`,
  ai_demb.c): `script_demon_comes` (engine function 301 `0x004A15A8`)
  wakes it; `demon_hover` (`0x004A1700`) keeps it at (545, 640, 7725);
  the attacks go by the table `0x00565474`; states 4 .. 13 by the jump
  table `0x004A0B2C`. A hit by any projectile but kind 7 hurts it (state
  11); it dodges an ice shot within 600 unless it strikes the ground
  (`demon_strike_ground` `0x0042380C`: sound 0xF1 and effects at a point
  near its target) or is hurt.
- Engine function 280 `set_scene_version` (`0x004BB6A4`): the
  background a scene loads, repX.PAK. Engine function 193
  `script_set_home` (`0x00433D8C`): a character's scene in its part
  +0x98 (+0x28 level, +0x29 scene, +0x2A the high half of the fourth
  argument), and the low half becomes the next scene's act
  (`0x00565D0C`). Engine function 177 `enemies_stop` (`0x0048C250`).
- A character's generic death (`0x004DA110`) puts it in state 27.
- `script_set_home` is the original's `modify_chars_exit_data`: the
  scene a character goes to by a door. SCREEN6 gives Duke BOILAREA,
  act 3, and his engine function 44 through door A takes the party
  there; ours sends the party when his door walk ends, as the reader of
  the exit data is not found yet.
- Every hero that is not an NPC gets behaviour 2's variant 17
  (`0x0040E4F0`, from `ai_hero.c`) when it is made (`0x004C4D55` in
  `object_new_character`). The hero the player does not lead follows
  the first selected hero and fights its foes. Ours runs it as variant
  4 (the companion) with the first selected hero as leader; its own
  states 4, 7 and 8 and its helpers `0x004108A8`, `0x0040EAB4`,
  `0x0040EFE0` and `0x0040FA28` are not read yet. The variant table
  is at `0x00564144`, 0xB0 bytes an entry.
- A question line (its key starts with `?`, `0x0042BE18`) opens the
  text box with two buttons (`0x0042A063`): the first answers 0, the
  second 1 into `0x005929AC` (-1 when a box opens, `0x00435D34`), with
  sound 0x62 when the pointer goes to a button (`0x0053437C`) and 0x61
  for the click. Engine function 74 (`0x00435CFC`) gives the answer,
  -1 while a conversation plays. Ours asks with left/right and the
  action, the answers drawn as GLOBAL.eng's NO and YES.
- The counters at `0x00691A00` are {most, now} pairs behind 8 byte
  entries: engine function 21 (`0x004E40C0`) adds to one, 134
  (`0x00436440`) gives the first one's value, and 108 (`0x004373EC`)
  counts a character's items whose entry +0x0C is within it.
- Behaviour 2's variant 5 (`0x00495310`) is the hounds': a bite (move
  28) within its reach, a leap (animation 0x80, then move 29) when the
  way is clear (`0x0048F2FC`), turning to the target first when it
  does not face it within cos 0.707 (`0x0048F0B0`). Ours fights as
  behaviour 7 does.
- `char_stand_tick` (`0x004C7798`) runs while a character stands
  (state 13). When the model's animation has ended (+0x2C), it plays the
  stand that `char_stand_anim` (`0x004C759C`) picks for the item readied
  (part +0x70's +0xF0). The stands are UStand (none), BowBob (a bow),
  magkbob (magic) and Stand (any other item). `char_anim_is`
  (`0x004DCB70`) checks whether that stand is the one playing, and
  `char_anim_play_general` (`0x004DC950`) plays it. A stand that
  changes is what engine function 92 sees in Inwiztow: Othias readies
  fire magic, and his UStand gives way to magkbob.
- Engine function 231 (`0x004354E4`) turns an object to a point, as
  function 53 does.
- Script variable 31 (`0x0068D63C`) is the door the player used last,
  A 0. `door_use` (`0x0053AC28`) and `player_click_polygon`
  (`0x004B3445`) set it before the door's flags are read, so a locked
  door sets it too. WizTower's door A and ICECAVE4's door B start
  scripted scenes this way. A script's walk (engine functions 24, 25
  and 26) takes the place of the hero's walk to a door.
- Behaviour 2's variant 6 (`0x00493F70`) is Angus's in ICECAVE4. Its
  states: 0 starts, 1 comes, then once standing where it walked to,
  2 taunts (its sound 1, general animation 0x39), and 3 fights, with
  sub-states of its own (`0x004941DA`). ICECAVE4's script waits for
  state 2. Ours fights as the hounds do in state 3.
- Every new character gets the talk topic "NULL" (`0x0055FA8C`) from
  engine function 268's routine (`0x0042A218`, called at `0x004C4B04`).
  A conversation's second name is then matched against it, so the
  BurntEdg mayor's DVDMAY NULL talk is found without a script setting
  the topic first.
- Engine function 176 (`char_free_item`, `0x00503294`) finds a
  character's item of an index that nobody has equipped. A fixed item
  is looked for in its own octant. An item that takes a free octant,
  such as a key, is looked for in every octant from its first on
  (`0x00503461`). A locked door's key is found this way. The hero then
  walks to the lock (`0x0053B3A0`).
- `item_pick_up` (`0x004F57C4`) decides what becomes of a picked up
  item, by its icon. A fourth knife, axe or bomb adds its counter's
  gives. With entry flag 0x4000 the item is used up at once:
  - the moneybag (0x16C) adds the high half of its state to its
    counter, the gold. The scripts give 25, 50, 100 or 200 this way
    (engine function 6's third argument);
  - the quiver (0x168) and the fire quiver (0x17A) add the entry's
    +0x50 to the first or second watched counter and set its flag;
  - the magic orb (0x178) adds half of the statistics' +0x28 to their
    +0x20, up to +0x28 (`stats_20_add`, `0x0048A1EC`).
  Picking up item 117 (dualswrd) gives item 23 (daveswrd). Any other
  item goes into the pie, and its counter gets its gives.
- Engine function 40 (`char_drop_all`, `0x00500168`) drops a
  character's items that drop (+0x16C bit 0) and its ranged weapons.
  They go up at 20 and out at 2 a tick, spread evenly round it
  (0x16800 in 1/256 degree, shared out). `char_die` (`0x004DA110`)
  calls it at `0x004DA470` when `0x004BA63C` allows. That test is not
  read yet; ours always drops.
- Engine function 272 (`counter_first_set`, `0x0043646C`) sets the
  gold. Engine function 219 (`dialog_answer_clear`, `0x00435D34`)
  forgets the question box's answer.
- Behaviour 13 (`ai_list_behaviour`, `0x004A8DE4`) has 20 states
  (table `0x004A8D94`). After its switch (`0x004A9474`) it checks the
  player's click (`0x0068D650`). If the player clicked this character
  while it runs a list (state not 0), and the selected hero can talk
  with it (`0x0042D620`), it goes to state 16 and REC13_WAIT gets 400.
  The click is cleared either way. In state 16, control mode 2 leads
  to 19. Otherwise, once no hero is on its way to talk with it
  (`hero_coming_to_talk`, `0x004A99AC`: movement mode 10 or 11 aimed
  at it), it goes back to state 1. State 19 goes to 17 in a
  conversation (mode 4), and 17 goes back to 1 when the conversation
  ends. The scripts test `f101(npc, 13) == 17` for "the player talks
  with it". Velding's incantation and the Cld_Rd_3 boatman wait for
  it. Ours goes from 16 to 19 on mode 4 too, as ours has no mode 2
  step before a talk.
- TownGate's bell (hotspot 18) takes the old villager's code, which
  costs 30 gold in Tavern01: three rings, a pause, two rings, a pause,
  one ring. Each ring waits for the bell's swing to end. The next ring
  must come within 9 timer units (engine function 297), and a pause
  lasts 10 to 18 units (engine function 298).
- Behaviour 2's variant 16 (`ai_variant_dragade`, `0x004A44BC`, 29
  states, table `0x004A4804`) is the dragade's, which Jag calls in the
  Spires' Window. State 0 puts it 1200 above its place (`0x00580B88`).
  In state 1 it comes down 2 a tick (`0x00580B8C`) for 600 ticks
  (`0x00565700` counts them), then plays general animation 0x3A. Once
  standing, state 6 waits for the conversation to end, sets control
  mode 2 and plays 0x3B (state 3), then 0x39 (state 4), then 0 (state
  5). The Window's script waits for state 4. State 7 strikes at Jag
  (character 0x2F0000, `0x004E9EC8` kind 0x2D), and state 8 gives the
  control back (`0x004A4BD2`) before state 24 waits 200 ticks. Ours
  fights as the hounds do from state 5 on and gives the control back
  there.
- The Window counts the orbs the party holds (engine function 66 for
  items 0 to 7). With all eight it sets the rebel camp's act 9.
- A template's sleeper (`char_template` `0x0048DB70`, its +0x08 word
  above -1) has its AI off (block +0x00 0), object +0x1B bit 8 set, and
  plays that general animation; its variant and behaviours wait in the
  paused mask. The state routine `char_template_wake` (`0x0048DF2C`)
  wakes it when the animation ends: the variant (if paused), the
  paused behaviours started, the AI on, and it stands. The Arena's fire
  boss (template 0) is one; the Arena's script waits for its variant's
  state to pass 0 before it gives the variant its parameters.
- Behaviour 2's variant 10 (`ai_variant_fire`, `0x0049D08C`, 20
  states) is the Arena's fire boss (FFIREL). Its parameters (record 2's
  +0x10 on) are the Arena's: 0 the five holes (three words each), 1
  their count, 13 and 14 the points about the arena. It keeps to its
  hole (`ai_fire_keep_to_hole` `0x0049E150`). Standing in state 2, a
  foe within 600 (the movement part's distance table) sends it into
  the hole (animation 0x3A, object +0x18 bits 0x8800040: not sensed),
  where after 180 ticks the hole nearest a hero glows (FHOLEUP, sound
  0x0A; `ai_fire_choose_hole` `0x0049E494`, the foe that hero) and it
  rises there (0x39, sound 1, the burning sound 2 for ever). After 180
  ticks standing, or reeling from hits for 120, it throws (0x3B):
  projectile kind 10 at frames 13 and 20. Each quarter of its hit
  points lost wakes the fire sprites (`ai_fire_wake_sprites`
  `0x0049E808`: enemies with +0x10 bits 0x9C0000, given item 83) and
  throws at a point near the foe (`ai_fire_far_point` `0x0049E5AC`),
  then it sinks until it is the only enemy left. `0x004E2E60`
  (`char_anim_end_stand`) is the state routine that stands a character
  when its animation ends. When it dies, the Arena's script makes the
  Chronicler (template 178), who saves the game.
- Engine function 129 (`char_slots_enemies` `0x00442B3C`) counts the
  character slots in use less the heroes, NPCs and inanimate, and less
  the slot kept for the golem spell (`char_slot_golem` `0x00441EF4`,
  "Golem Slot") unless the golem (character 0xC6, `char_golem_out`
  `0x00442C00`) is out.
- Action 23 (`0x004AD7B0`, tick `0x004AD9A8`) is the original's
  `ai_fire_spell_at_nearest_character`: it aims at its foe (AI
  +0x9E4) and casts. The Spires' Steproom's fishman uses it from a
  ledge; his chest (template 136, entry 7) holds Infernum Exstinguere
  (item 69), the key to Verdante's Fire Tree.

## Magic

- `magic_equipped` (`0x00521F78`): the item a character holds ready
  (part +0x70's +0xF0) when its entry's kind is 6, an orb. Its entry's
  +0x34 is the spell's code (fire 0x10, earth 0x12, life 0x14,
  lightning 0x16, ice 0x18, acid 0x1A, light 0x1C, time 0x1E), the
  orb object's +0x154 its level (1 to 3), the entry's +0x50 its
  statistics: two cost tables of a word a level (+0x00, +0x0C) and the
  level entries (+0x18; an entry's +0x08 bit 0 picks the other casts).
- `char_do_move` (`0x004CD90C`) case 6, an orb readied: it casts when
  `magic_can_cast` (`0x00520AB0`) allows; life and time, or too few
  magic points (part +0x6C's +0x20), make move 0x1C instead.
  `magic_can_cast` says no when the caster's +0x19 bit 1 is set and
  yes for enemies; `magic_spend` (`0x00521888`, "%d magic used")
  takes the cost.
- `char_init_cast_ranged` (`0x004CE528`): above 65° the cast up
  (general animation 0x91, 0x92 for the other casts), else the cast
  0x4D (0x84) plus the turn: +1 or +3 for a quarter or half turn to
  the left (past 45° and 135°), +2 or +4 to the right.
  `char_cast_direction_tick` (`0x004CF168`) turns the caster over the
  animation and, at its fire frame (the general animation's +8),
  calls `char_fire_magic_bolt` (`0x004D068C`), which fires from the
  hand (bone 0x17) the projectile of the code and the level: fire
  10-12, earth 13-15, lightning 16-18, ice 19-21, acid 23, 24 and three
  of 25 at level 3, light 26.
- `char_init_cast_magic` (`0x005228C4`) is the cast at the caster
  itself or a friend (character 0xC50000, or in the stance): life and
  time. Not done yet.
- `door_clear_tick(1)` (`0x0053B488`) is called when an enemy is made
  (`object_new_character` `0x004C4CFA`) or a character turns enemy
  (`char_become_enemy` `0x00542578`): the doors close and the count of
  harmless enemies starts again. With no enemy left the tick weighs
  none (`0x0053B513`).

## The party

- charstat.sct's roster (variable 87, `0x005D3AE8`): 0x1C bytes for each
  character who may be a hero (David, Sekune, 3, 2, 5 and Cagen, 4), to
  an entry whose id's high half is 0: the id, the place at Haven's camp
  (x, y, z, angle), the character while it is left out (+0x14), the door
  it leaves by (+0x18). `party_roster_entry` (`0x0044692C`) links a new
  character to its entry at part +0x80's +0x120
  (`object_new_character` `0x004C4D02`); the original matches the whole
  first word, so only a first instance has one.
- `object_new_character` sets +0xCC from the name's portrait
  (`dialog_portrait`, `0x004C4A70`).
- A dialog line whose key starts with '+' (`dialog_box_update`
  `0x00429700`, case 0x2B) shows `dialog_heroes_box` (`0x0042AFD8`): the
  heroes other than David (id 0x10000) with an entry and no NPC bit,
  chosen, then the NPCs with an entry; a click takes or drops one (two
  at most, one at least; sound 0x61, or 0x66 refused), and the button
  ends it (`0x004299C9`): `party_roster_clear` (`0x004468F0`), then each
  chosen one becomes a hero (engine function 15 with 4; an NPC also
  `char_note_equipped` `0x005050CC`, `char_join_global_pie`
  `0x00505878`: its own pie and items freed, `char_set_level` to the
  first hero's level, `char_equip_noted` `0x0050525C`: new items of
  those it had equipped, in the party's pie, equipped), and each left
  out keeps itself in its entry's +0x14, takes off its items if a hero
  (`char_unequip_all`) and becomes an NPC (side 0x20000). The answer is
  then 1 (`0x005929AC`).
- Engine function 172 (`party_left_out`, `0x00520260`): whether the
  character of that id is left out. 258 (`party_choose`, `0x0051FB0C`)
  with a door (0 to 7): each left out is kept at haven/h_camptp at its
  entry's place (`party_send_to_camp`, `0x00520310`, after `ai_stop`
  13), made untouchable (+0x18 bits 0x8800000), and walks out by the
  door (`party_walk_out_event` `0x0051FF98`, then `party_gone_event`
  `0x005200FC` removes it as it arrives). With -1 each walks back to
  its place in the scene (`party_walk_back_event` `0x0051FC28`), not
  done.

## MonkCave to the mill

- AI action 12 (`ai_action_move_start` `0x004ABE10`, tick
  `ai_action_move_tick` `0x004AED6C`): the character does the move of its
  argument toward a point 10000 ahead along its facing
  (`char_queue_move_ahead` `0x00432A20`), and the list goes on once it
  stands again (state 13). LOCTOMON's fast monks attack with it.
- Engine function 182 (`pie_take_away`, `0x0044E694`): the item leaves
  the character's pie (`pie_remove_item`) and is freed (`item_free`).
- Engine functions 73 (`piemenu_lock`, `0x004520A8`) and 82
  (`piemenu_unlock`, `0x004520E4`): `g_piemenu_locked` (`0x005D75EC`).
  The first lock closes the ring (`0x0044DED4`) and gives the player
  control (`0x0044DF18`). While locked, the ring does not open
  (`select_char_by_player` `0x0044DAC1`) and neither does the map
  (`0x004B7291`). `scene_leave` unlocks (`0x004BB594`), and so does
  `piemenu_new` (`0x0044DA2C`). The galleries use it while David is
  alone in the past.
- Engine functions 248 (`show_item_index`, `0x0053D4F8`) and 249
  (`show_item_object`, `0x0053D46C`), and `item_pick_up` for 80 ticks
  unless the hero's +0x1F bit 0x40 is set: `show_start` (`0x0053CD14`)
  kind 2 queues the item (16 at most, 16 bytes each at `0x006936B8`,
  the count at `0x0056B8FC`) and shows the first at once
  (`show_open` `0x0053D040`). The panel (`0x006937C0`, in the list at
  `0x005D6F8C`) is at x 608 (552 beside a speaker's picture of kind 1),
  y 32 (160 with `0x005D39FC`). `show_item_draw` (`0x0053D7C4`) draws
  C_ITEMS frame 4, then the icon (none for 0x20000), then the entry's
  +0x28 name centred 26 below in the small font, and counts its time
  down, except on the inventory page; at 0 `show_close` (`0x0053D63C`).
  Each tick, `input_dispatch` (`0x004B25ED`) counts down the queue's head
  (`show_queue_tick` `0x0053CFD0`), then drops it (`show_queue_pop`
  `0x0053CC48`) and shows the next. `scene_leave` empties the queue
  (`show_queue_clear` `0x0053CBD4`); opening the ring closes the panel.
- Engine function 241 (`charfx_ethereal_step`, `0x004E7BFC`, charfx.c):
  the ethereal look's step on a character (8 down to 4): the blend
  tables from `0x005D7D90`, eight lights, then the eight mixes.

## Glass' palace to Chains

- Behaviour 2's variant 11 (`ai_variant_draco`, `0x004A1D8C`,
  ai_drag.c, 26 states, table `0x004A1FFC`): the blue draco of
  PALACE33. State 0 sets its flags, its death routine (`0x004A3F78`)
  and the enemy panel; state 1 waits 100 ticks and plays general 0x22
  under the animation set "dracob" (`char_set_anim` `0x0046DF18`);
  state 2 waits for its height, then the camera (`0x005D6FD8`) and an
  effect on the leader, and plays 0x21; state 3 counts 200 ticks while
  the heroes look up: the leader (character 1, f105) plays 0x0D, 0x40
  and 0x0E, the second hero 0x41, the third 0x43 (f112 and f126 but the
  leader). PALACE33 gives the control back once its state is past 3.
  Done: states 0 to 3 as far as the animations go; then it fights as
  the hounds do.
- A shot strikes a hotspot: `projectile_scene_hit` (`0x0050AED4`)
  casts the shot's way this tick at the scene's polygons
  (`0x004C082C`), and `scene_note_struck_spot` (`0x004C12D8`) puts the
  polygon's +0x25, when it is 18 to 25, in script variable 67
  (`g_spot_struck`, `0x00565D24`). `scene_leave` clears it with
  variable 39 (`0x004BB503`, `0x004BB50D`). RAY_SEC's bell (hotspot 18)
  opens the way to the sewers when a shot strikes it. Ours tests the
  struck hotspots only, and the gamepad's attack aims at the nearest
  one when no foe is near.
- Start word 18 (`char_start_drop`, `0x004C51B8`): the face under the
  character (`0x004DD6B8`, else "No face under %s start position"),
  then the drop's events (`char_drop_start` `0x004E18A0` among them).
  Ours drops it at once (movement_drop).
- Actions 27 (`0x004AE088`, its tick `0x004AE228`): `char_drop_down`,
  on once it stands. Action 28 (`ai_action_anim_times_start`
  `0x004AE3E4`, `ai_action_anim_times_tick` `0x004AE5D4`): an animation
  played so many times (its second argument), started once the
  character stands; a play counts when the animation starts again or
  another plays. The action table is `0x00565884`, 12 bytes an action
  (start, tick, argument count).
- The Temple's skaven kill Muscles with action 12: ours lets a script's
  move hit a character of any other side.
- The variants' table (`0x00564144`, 0xB0 apart) has 11 at
  `0x004A1D8C`.
- Floors over one another: `find_face_below_point` (`0x004DDB08`)
  casts a ray straight down from 250 above the point (`0x00583E64`) at
  the scene's polygons (`0x004C082C`, mask 0x80): the first floor at or
  below the point, never one overhead. `char_face_under` (`0x004DD6B8`)
  tries it about the character when it finds none. CELLS' lower floor
  lies under a gallery and has a zone of nine corners, not convex.
- Jeremiah's gift in WOZROOM: engine function 156 (`item_throw`,
  `0x004F6DC4`) sets an item's velocity (+0x78, whole numbers made
  floats) and its flight (`item_fly`, `0x004FF4FC`). The lizard boss's
  list then runs action 37 (`ai_action_pickup_item` `0x004AF7DC`, its
  tick `0x004AF9C0`): it goes for the item in a variable and takes it
  (`char_pick_up` `0x004F54F8`), on once the item is gone (`0x0042FBC0`);
  then action 35 (`0x004AF430`) frees it by an event
  (`char_free_event` `0x004C68FC`). An action's address arguments are
  data offsets the loader made addresses (53 is the word at 0xD4).
  A lizard brings the Gold Key back through door B once the heroes go
  down and the 20 of a generator are gone.
- Action 9 (`ai_action_chat_start`, `0x004AB81C`, its tick
  `0x004ABAB8`): two characters chat: the asked one (state 4) comes
  within three times both widths, they face each other, one makes a
  gesture (states 7, 10, 11; ten animations of `0x00565820`), the other
  answers with one (8, 12 to 14), and in 15 both go on with their lists,
  or, with no turn left (record +0x20), one speaks again.
- Engine function 93 (`char_stop_path`, `0x0048953C`, findpath.c): the
  character's path emptied (movement +0x40: 0, then 3), its AI +0x1C
  cleared, its pending 300 tick event dropped (`0x004489E0`). ARCHES
  calls it when a hero reaches the lever (hotspot 18) to flush the room
  and raise the stairs.
- Engine function 152 ("perform special", `0x004375C4`, dialog.c): a
  character shows a special move, 20 to 27: state 0x22 and the move's
  routine as its event (`0x005380C0` … `0x00538B7C`), each putting its
  move in part +0x70 +0x2C and playing it (`char_move_anim`,
  `char_attack_start`). Specials 20 to 24 play the moves of their
  number, 25 plays 26 and 26 plays 25; 27 calls `0x00515BE4` (6, 1),
  not done. Ben shows David the berserker move at the camp (act 8).
- Engine function 128 (`0x00504E00`, weapon.c): the kind (+4 of the
  entry +0xE4) of the item readied (part +0x70 +0xF0), else 0. Engine
  function 224 (`0x00451EA0`, pie.c) looks through the pie's 8 × 9
  slots for an item. Both not done; the camp only uses them to ready a
  sword before Ben's lesson.
- Engine function 3 (`party_keep_npcs_at_camp` `0x005204CC`): every NPC
  with a roster entry (part +0x80 +0x120) kept at the camp
  (`party_send_to_camp`). The camp calls it while its act is 3 to 9.
- Doors with flag 0x10 are left out of `doors_clear` (`0x0053B63C`): only
  arriving through one (`door_arrived` `0x0053C94C`), a script or the
  original's debug key T (its table at `0x005602DC`) clears it. Scripts
  write the scene entry's door words through `o9` (+0x0C door A on):
  PALACE33 sets its three doors to 16 when the blue draco comes (act 1)
  and to 2 once it is gone, which opens the way to PALACE34 and the earth
  orb. The way into the palace from CliffsA is door B, locked with the
  Bronze Key (item 60) from SWAMP3's chest.
- The eight orbs, item indices 0 to 7 (fire, ice, life, lightning,
  earth, acid, time, light). Each orb's scene checks its own with f175
  and, when all 8 are held, sets the camp to act 9 ("all 8 orbs
  taken!"): inwiztow (fire), ice_tomb (ice), Window (life), mill1
  (lightning), PALACE34 (earth), RatUnder (acid), the Dig (time, in its
  chest: f6(chest, 6, 1, 0)), Atro10 (light, lying there: "ilight").
- The Dig: Haven's south (PondEnd's door C to Stairs1, then Fountain,
  Orchard1, BasDome, Canyon2) opens when a hero holds the Scroll of
  Revelation (item 102) in the Bone Yard: Scruttoc gives it, and the
  Bone Yard's script sets PondEnd to act 3 and its version 1 (rep1.PAK).
- The mimic (MIMIC, character table index 21, place word 17): its start
  (`mimic_start` `0x005422EC`) stands it in state 17 showing general
  animation 57, with an event that only moves its body (`0x00542450`).
  `char_aim_reached` (`0x004C9800`) opens it (`mimic_open` `0x005426F4`:
  +0x18 |= 0x08000800, general animation 58), and at the animation's end
  `char_become_enemy` (`0x00542578`) clears the inanimate bit, sets the
  enemy bit and moves it to the enemies' list (`0x004DF86C`), starts the
  doors' clearing again (`door_clear_tick(1)`), readies weapons from
  octants 7 and 6 if it has any (not done), else starts behaviours 0 and
  7 (`ai_start`). Its items drop as it dies: PathEnd's mimic holds the
  Bone Key (item 65), which opens the Bone Yard's door B to Atro.
- Teleports (teleport.c, engine function 153): `teleport_new`
  (`0x00536AA0`) makes a "hero teleport" object (+0x64 kind, +0x68 the
  script's data, +0x6C the next point); `teleport_tick` (`0x00536D84`)
  sends each hero not `char_busy` (`0x004E40F8`) and within the radius
  (`char_near_point` `0x00432238`) of one point to the other (kind 1:
  {&A, radius, &B}) or to the next of a list (kind 0: +0x08 count,
  +0x0C points). The hero's side: `teleport_hero_start` (`0x00537544`,
  state 21, an effect script out), `teleport_hero_move` (`0x0053773C`)
  / `teleport_hero_out` (`0x00537810`) and `teleport_hero_in`
  (`0x0053798C`, state 22), `teleport_hero_end` (`0x00537B8C`), then
  `teleport_hero_leave_wait` (`0x00537E40`) until it leaves the arrival
  point. ATRO10's two pads (x ±1153 on the deck, y -850) lead down to
  the floor (y 0) where the Light orb lies.
- Orbs on the ground have no model of their own in weapons.sct (no
  `itemspin` entry); the original likely draws them from
  sprites/orbs.SPR. Not done: ours draws nothing.
- `find_face_below_point` (`0x004DDB08`) casts a ray from 250 above the
  point (y up) down 250 to the point itself (direction (0, -250, 0),
  `0x004C082C`). A character keeps its own zone (movement +0x44); ours
  does not, so `scenemap_zone_near` first takes a floor within 8 units
  of the point (the one it stands on) and only then the cast. Without
  it, S_ROOM_2's cell (steps at y 74 .. 124 under a floor at y 310)
  gave its flayers the floor above them and no way out.
- Engine function 187 (`0x0046DF18`) loads the own animation at once;
  ours keeps a copy of the entry's name and slot in the script heap: the
  entry lies in the calling scene's data (H_CampTp's for the heroes),
  which the next scenes reuse.
- Engine function 30 (`0x00491338`) is a scripted strike: the
  character turns to the other and strikes with its wand, else its orb
  (`0x004CE528`, ours `combat_strike`). Silver's bolt at William in
  S_Throne is one; the script then waits for William to be gone
  (f22 of his id).
- Projectiles take a side when made (`projectile_new` `0x004E9EC8`,
  +0xA4): 4 for a hero's or an NPC's, 8 for an enemy's.
  `projectile_hit_lists` (`0x004ED278`) strikes by it: an enemy's the
  heroes and the enemies, a hero's the enemies, and any the NPCs.
- Kinds 17 and 18 are lightning: draw kind 2 at `0x00565EB0`,
  speed 0, life 50. `lightning_new` (`0x0050AB00`) makes a beam from
  the hand to the target's point, cut by the scene
  (`projectile_scene_hit` `0x0050AED4`, not done in ours);
  `lightning_hit_lists` (`0x004ED378`) strikes an enemy's beam's
  heroes, then any enemy and NPC on the line (`lightning_hit_char`
  `0x004EE258`), each once a cast.
- The teleport's list kind (kind 0 of engine function 153): data +0x08
  the count and +0x0C the points; each hero on the pad goes to the next
  point in turn (S_Room_3).
- Rend's states (record 2's +0x08): 21 and 20 he comes to `0x0055C8F0`
  and the player gets the control; 5 chooses: within 1000 the duel (11,
  his other behaviours), to 2200 the charge (7 and 6 wind up, 8, 9) or
  one time in three the cast (12, 13: projectile 16, three before a rest
  of 300 ticks), farther the cast or nearer (14); 15 and 10 crashed into
  a wall and stunned. Statistics +0x70 (absorbs) 0x8008, and +0xA8
  (resists, by its use here) the rest, moved to +0x74 (weak) while he is
  stunned; +0x6C is what a character is immune to (life 4, time 0x40).
- Behaviour 2's variant 18 is Rend's (`ai_variant_rend` `0x0040B540`),
  variant 19 Apocalypse's (`ai_variant_apocalypse` `0x0053EA50`,
  ai_apoc.c): its state 8 resumes the conversation, and state 9 gives
  the player control (1) when it ends, which Nether's script waits for.
  The fight: 11 and 12 on the ground, open to its other behaviours, for
  200 of the timer (`apoc_timer_mark` `0x00540834`, `apoc_timer_past`
  `0x00540864`; 13 after a special move); 14 takes off; 15 turns to the
  hero (`apoc_turn` `0x005406B4`) and by a row of waits (`0x0056BDEC`)
  calls lightning down where they stand, the effect script 17 of
  `0x00592AE8`; 19 flies to
  one of three points (`apoc_next_platform` `0x005402BC`); 20 throws two
  bolts (projectile 48, frames 33 and 53 of its animation 59, from bones
  21 and 16), then after an odd landing lands (`apoc_next_landing`
  `0x00540308`, seven points), else 16 and 18: three times the nearest
  of five fires (`0x0056BE28`, `apoc_nearest_fire` `0x005408A8`) flares,
  effect script 19. A hit in the air goes to 17 and 18. 21 to 23: no
  hero left. `apoc_death` (`0x005409FC`): the first time 24 to 26, back
  with one hit point to throw bolts from the middle; then 27 and 28.
  `apoc_take_off` `0x0054013C`, `apoc_land` `0x00540224`,
  `apoc_path_tick` `0x005405A4`.
- Engine function 221 (`history_bring_all_back` `0x0051FA00`) brings
  back every character kept for no scene (engine function 51): the
  outro's E_Throne gets back the heroes the throne room set aside.
- List actions 19 and 20 (`char_vanish` `0x004E7D30`, `char_appear`
  `0x004E7E7C`, charfx.c) set and clear +0x18 bit 0x40, with an
  effect script each; 19 also has the others forget the character
  (`char_forget_fallen` `0x004DA9A8`).
- Engine function 38 (`game_end` `0x00540C30`) ends the game: the
  palettes black, the control 0, and 0x00693618 = 4, which
  `state_in_game`'s scene change (`0x004453F8`) turns into game state
  14, `state_credits` (`0x00540CD4`, credits.c). It sets FONT (bank 22,
  `font_set` `0x00413BC0`), a line of the font's height and 12, plays
  CREDITS and scrolls 0.3 pixels a frame. `credits_draw` (`0x00541790`)
  runs `credits_script` (`0x0056BFC4`; op 0 ends a line, 1 centres on
  x 320, 2 sets the shade, 3 the left, 4 a picture, 5 the end; any word
  of 0x10000 or more a string; the ops' lengths at `0x0056BE88`): titles
  red (shade 16) at x 80, names grey at x 390. The first picture line on
  screen not yet shown starts `credits_fade` (`0x005412A8`): the old
  picture fades out, `credits_load_picture` (`0x005415E4`) and the new
  one fades in. `credits_pictures` (`0x0056BEA0`, seven words: the name,
  x, y, then pointers and +0x18 the shown mark) are levels/credit/*,
  .RAW images whose first 32 colours are fixed.pal's but for colour 0.
  When the last line has gone off the top, `credits_free_pictures`
  (`0x00540E54`) and game state 5. The text is only in the program;
  credits.c keeps it.
- The heroes' keys (`0x004B7210`, the player in control): 1 to 3
  `select_hero` (`0x00539920`, the n-th of `hero_nth` `0x0053997C`
  alone), `"` `select_all_heroes` (`0x005398A0`), Tab
  `select_next_hero` (`0x0053936C`). `select_add` (`0x00539E98`) and
  `select_add_once` (`0x00539D48`) put a hero in the selected list
  (`g_selected_list`) unless its +0x14 is 6 or +0x19 bit 1 is set;
  `unselect_all` (`0x00539B70`) empties it; `unselect_char`
  (`0x00539BD4`, also an engine function) takes one out. The hero list
  is `g_hero_list` (`0x005D3CFC`), DAVID first.
- The pointer in play: `pointer_scroll` (`0x004B53D4`, the edge arrows,
  MOUSE.SPR frames 1 to 8) and `pointer_choose` (`0x004B56C8`): out of
  a fight, 9 someone to talk to (`dialog_can_talk`), 14 a hero, 10, 11
  or 24 a door (blocked, open, locked: its key's picture blinks), 18 or
  22 a hotspot a shot strikes (0x12 .. 0x19, the item at hand or not), 13 a
  hotspot 0x1A .. 0x21, 22 a shut chest, 15 one with +0x19 bit 0x10;
  in a fight 12, 29 and 34 (+240, +580, +680) on foes. A frame is
  20 bytes, so the offset / 20.
- The stance's buttons in `input_dispatch` (`0x004B24D0`, the left
  button's state `0x0068D684`, the right's `0x0068D680`, its held time
  `0x00565B94`): the right held raises the shield (`char_shield_up`
  `0x004E2280`, state 24, general animation 106, or 116 to 119 turning
  first) when the off hand's item (+0x70 +0xE4) is of kind 3; when its
  animation ends, `char_shield_hold` (`0x004E2720`) plays 107; let go,
  `char_shield_down` (`0x004E2840`) plays 108, state 13. Let go within
  16 ticks, a dodge (`0x004D6194`). In state 24 the blows' box test
  (`0x004D8717`) uses another size for the bearer (ours: a blow from in
  front is stopped). The left held still 20 ticks calls
  `char_special_move` (`0x004B4194`): with a sword (+0xF0, kind 1) and
  the item readied (+0x108) and `item_use_cost` (`0x0050374C`)
  answering 3. An item's cost (entry +0x40) is {gain, need, byte +8,
  byte +9}; `items_load` (`0x004464F0`) makes the gain 1 / (gain x 6)
  and the need need / 100 (`0x0057BD0C`, `0x0057BD14`), only on a new
  load, so a saved game keeps them scaled. A scroll's power (kind 10)
  is the character's, statistics +0xE0 + 4 x (place - 0x80000), with
  flags at +0x100 + 4 x slot (4 used, 8 full, 0x10 charged); another
  item's is its own +0x168, flags +0x16C. A use takes the need when
  charged, or when the first selected hero uses it and byte +8's sign
  is clear; else 2 when byte +9's sign is set, 0 for a character not a
  hero. A hero's use counts down the counter (+0x44 +4). Each hero has
  a timed event (`scrolls_recharge_start` `0x004F6590`, from
  `object_new_character`, every tick, priority 0x97) running
  `scrolls_recharge` (`0x004F65D4`): unless the control is 2 or 4
  (`control_lets_time_run` `0x004B69D4`), every kind 10 item in the
  global pie's SPECIALS node (+0xF80) gets `scroll_recharge`
  (`0x004F679C`): when byte +9's sign is set, the gain added, charged
  from the need, at most 1, at least 0. Then
  the scroll's icon (+0x34) picks the move: 0x60 .. 0x68 moves 20 .. 24
  (`special_move_20` `0x005380C0`, `0x00538218`, `0x00538370`,
  `0x0053857C`, `0x005386D4`), 0x6A move 26 (`0x00538928`), 0x6C move
  25 (`0x00538B7C`, and +0x80 +0x118 = 16), 0x6E a cast (`0x00515BE4`,
  state 31); state 34. Ours makes the move; not the cost, the state
  nor 0x6E. A drag of 20 pixels makes a
  gesture (`0x004B4914`).

## Characters that come and go

- The characters' effects are the table `0x00592AD8` (script variable
  64): 20 effect scripts, started by a template (its +0x0C,
  `char_template` `0x0048DB70`), `char_vanish` (8), `char_appear` (6)
  and engine function 250 (8). Their operation 13 draws the caster and
  what it holds through the mix tables, 7 (hardly seen) down to 0;
  12 the light tables; 11 (`0x004E71A0`) ends it. The setter is
  `char_set_blend` (`0x004E6514`).
- A blended texture's pixel is table + colour x 256 + the pixel under it
  (`0x00405254`; a flat colour `0x004044F6`): the characters use only
  colours below 128.
- Particle makers of these effects: `0x0046EF08` (rings, two shades),
  `0x0046F11C` "golemrock", `0x0051B2F0` "telblob", `0x0051BA00` "spoked
  explosion" (eight unseen particles, each with a trail of its own),
  `0x00460D24` "PotionSmash" and `0x0051A2F4` "ice rockbolt" (the last
  two not done).
- Engine functions: 141 `char_disguise` (`0x005064C8`), a character takes
  another's looks (+0x104 the id, +0x108 its own), again gives them
  back: NETHER's David is Nemesis' double (id 196, nemdave). 140
  (`0x00442A0C`) room for a character's files, always 1 here; 143
  (`0x004E3420`) loads them ahead. 253 `char_use_item`, 254 and 306 put
  an item away (animation 40, or 87 for both hands). 128 the weapon's
  kind, 224 the item or the best below it, 142 empties the party's pie,
  107 clears an item's flags, 163 selects one, 12 is 13 with the point
  in floats, 31 casts at a point, 115 and 59 clear fields.
- 157 (`lift_new` `0x005138B0`) and 0 (`lift_set_68`): GOINGDWN's lift,
  a model that the animation "liftdwna" moves; whoever stands on it goes
  with its bone 1 (`lift_carry` `0x0051401C`).
- 68 (`native_history_forget` `0x0051DF48`) drops the history's records,
  158 (`native_lightgen` `0x004204F4`) makes the Oracle's light, 217
  (`char_leaves_npc_list` `0x004E04C0`) takes the raft out of the NPCs.

## Animations that carry, special moves, numbers

- `char_move_with_root` (`0x004DC3C4`): what the root bone went this
  tick (`char_root_step` `0x004DE37C`) is added to the character's
  place, whatever it plays; walls (`char_push_walls` `0x004CBC20`) and
  the others (`char_push_others` `0x004DC0C0`) stop it. Ours: the edge
  of the walk zones, and one nearer than both widths.
- The special moves' animations: 20 flash, 21 fatal, 22 cutter (500
  ahead), 23 dethspin (590), 24 tumble (600), 25 laters, 26 2hurrica,
  27 armaged. Falcon (24) is how Apocalypse is reached the second time:
  S_THRONE empties the party's pie (function 142), NETHER gives
  Nemesis' double his sword and shield and Falcon, and shows its scroll
  as the fight starts; the ledge on the left is 490 from him.
- Statistics +0x6C are the damage kinds that do nothing to a character:
  its script sets them (a fire sprite 1, the blue draco 2, Fuge 8).
- Numbers: `char_show_damage` (`0x0048B690`) puts the damage over the
  character (`damage_number_new` `0x00455DE4`, 60 ticks, a pixel up
  every 4), in MEDFONT (bank 29), whose frames are sets of eleven: 11
  over 75 % of the hit points left, 22 over 50, 33 over 25, 44; not two
  within 10 ticks but the last. `char_show_amount` (`0x00524E58`) is
  what food (22) and potions (55 magic) gave. CRITICAL (bank 6): 0 and 1
  a critical hit on a hero or another; 2 to 5 not known.

## The other fights

- Variant 14 (`ai_variant_teleport` `0x0040AAF0`; Fuge, the palaces'
  flayers): parameters 1 the points, 3 how many, 4 and 5 its effects, 6
  how near, 7 the chance, 9 how often it looks. Its point is the one
  farthest from the nearest hero (`0x0040B430`); general animations 142
  and 141.
- Variant 8 (`ai_variant_tarasque` `0x00409F3C`, ai_tarra.c): 0 the
  first wait, 1 how long it fights, 2 its rest, 3 the kinds it is weak to
  while it gathers its spell (animation 57; a blow stops it, and every
  second time it drops the Bronze Key), then stomps (58, move 16, twice
  the strength).
- Variant 13 (`ai_variant_resurrect` `0x004B16B0`, ai_res.c): SCREEN2's
  samurai imp, unseen, raises the golems. A character with +0x20 bit
  0x01000000 (the golem's script) dies by `char_break` (`0x004D9A5C`):
  while the raiser is about and it has not fallen statistics +0xA4
  times, it lies broken (+0x18 bit 0x02000000), its hit points halved
  each time, until raised (`0x004D9C6C`, animation 113).
- Variant 15 (`ai_variant_follow` `0x004B2030`, ai_follw.c): Tyronis.
- Behaviour 3 (`ai_summon` `0x004B1210`): a generator of its own, 1 its
  table, 2 how near a foe must be; animation 91 as it calls.
- Behaviour 7's level 3 (`0x00497344`) goes round its target, 450 to 650
  out (`ai_way_round` `0x00496B68`), while it is looked at
  (`ai_target_looks` `0x0048F1E8`, cosine 0.352), and strikes from
  behind, with a taunt (30 or 37); level 4 (`0x004963A8`) stands, runs
  700 away when looked at from nearer than 500, else attacks 30 times in
  101 a tick.
- The demon's strike on the ground (`demon_strike_ground` `0x0042380C`)
  calls an imp (template 100), or a winged one (105), 80 ticks later at
  one of 13 points (`0x005654D0`).
- Turning animations (mgk90a .., rchp180a) turn bone 1 about its up
  axis, a quarter or a half turn (`char_init_cast_ranged` `0x004CEC54`:
  under 45 degrees none, over 135 a half; +1 left, +2 right, +3, +4 the
  halves). A bow has 0x3C to 0x3F, a throw 0x7B to 0x7E, a sword its
  slots 6 to 9. The character faces the new way as it ends.
- Acid's level 3 (`0x004F24AC`): three of kind 25, one at the target,
  the others at other foes, or 22.5 degrees to each side.
- A party of three or more fans out behind the first as it arrives
  (`door_party_walk_in` `0x0053C198`): the way back from the door turned
  315, 135 and 225 degrees in turn (`0x0056B7DC`), 200, 283 and 200 away
  (`0x0056B7EC`), then 8 degrees at a time until there is floor
  (`0x0053C790`).

## The effect scripts' other operations, and Silver's orb

- Operation 7 is the screen's brightness (`palette_set_brightness`
  `0x0043A458`, 1 the palette as it is): the thunder, the big spells, the
  bosses. 22 shakes the view by so many pixels, 21 the hundredths kept a
  frame (`view_scroll_draw` `0x0044B5EA`). 16 and 13 make a character's
  shadow fainter (the SHADOW bank's eight squares), 25 fades the sound 5
  started. 17, 24 and 26 draw nothing. The loop (18) is in one script
  (0x00592AE8's 13) that nothing starts.
- Operation 0 is a dome (`dome_new` `0x00426E18`, "hemi"), a row of
  `0x0055EB00`, 0x4C bytes: first and last radius, segments, rings, life,
  a cone's height, what is added to its radius a tick, how it is filled
  (+0x1C, as the shock waves': 0 a colour, 1 and 2 a value through the
  table, 3 to 5 a value a corner, 6 to 8 a texture, 9 and 10 the haze),
  the textures, the ticks of each, the mapping (3 a disc round the top, 4
  once round), degrees a tick, the fade, the shade, the rise, the script
  it ends with (+0x40, +0x44) and flags. Flag 0x80 is the half under the
  point, 0x100 the next row too, 0x400 a cone, 0x1000 no top.
- The textures' bank (`0x0055D170` +0x14) is SOLIDTEX, SHADOW or, 2,
  BIGTEX (`0x00427249`).
- Operation 15 is the glow of a character (`char_glow_new` `0x004E8D30`,
  "char sprite"): eleven sprites on bones 31, 34, 30, 33, 16, 20, 17, 21,
  19, 23 and 4, that swell by 15 at 1280 a tick. The lasting potions have
  it (kinds 0, 3, 2: strength, armour, protection), and a raised hero (1).
- The makers of rays (`lightgen_new` `0x0041F808`): 0 the great light
  spell (300 ticks, with the brightness), 1 the orb on the ground, 2
  engine function 158's (seven words a script changes), 3 Apocalypse's
  end, 4 Silver's orb as light, 99 its burst.
- The demon's call opens a dark disc in the floor for 140 ticks
  (`demon_disc_new` `0x00422A50`).
- Silver's orb (silv_orb.c, id 0xC5, start state 19 `silvorb_start`
  `0x0053DBB0`): it is each of the eight orbs' elements in turn
  (`0x006937D0`). `silvorb_element_tick` (`0x0053DF9C`) makes it immune
  (+0x6C) to all but that item's +0x10. With no hit points left
  (`silvorb_beaten` `0x0053E470`) it is the next element, whole again,
  and after light it bursts (`silvorb_burst_tick` `0x0053E69C`): it
  fades, turns white over 16 steps, and goes with the screen's flash. So
  life and time magic hurt it, and only it (`0x00523EEA`, `0x00524308`:
  80, as an area's harm); on another foe that is immune a 0 shows. When
  Silver and it are all the foes for 480 ticks, a character of template
  54 comes at the point of 16 (`0x0056B914`) farthest from a hero.
- The earth bolts (13 to 15, 47) end in "meteor dust" (`0x0051C14C`:
  unseen bursts, 15 to 75 degrees up, each with a trail, by the kind) and
  a ring (`0x0051C5F0`), and 14, 15 and 47 hurt an area: effects 6, 7
  and 8 of `0x00592AE4`. The light bolt's model (26) is drawn through
  light 3, 41's through light 1 (`0x00567490` +0x0C, `0x004E6628`).
- `enemies_kill_start`'s event passes over a character with +0x18 bit
  0x8000 (`0x00530A31`), as Silver by his orb. +0x18 bit 0x800000 keeps
  every blow, shot and spell off a character (`0x004D8828`,
  `0x004EE37A`): Silver there, some of the scenes' people, one that
  drops, falls or bursts.
- Behaviour 2's variant 7 (`0x00495240`) is Maim's, template 54: immune
  to all but the weapons in the hand (kinds 0x380000).
- Apocalypse's end (states 27 and 28, `0x0053EE0E`): "apflydie" with the
  rays, effects 30 and 34 of the bosses' table, then 35 and 33.

## What is hidden, worn and lying about

- Engine function 170 (`charfx_hide_chest` `0x004E97C4`) hides a chest
  ("btreasure9", some 40 of them): +0x1C bit 0x400000, it does not open,
  and `charfx_haze_start` (`0x004E84AC`) marks its polygons 0x40. The
  fills 0x0A and 0x1A (`fill_haze` `0x00404B33`, `span_haze`
  `0x00405314`) copy the frame itself from a few pixels off, two
  distances that change places at each corner (`edges_haze`
  `0x00404B06`). They swing (`charfx_haze_tick` `0x004E9978`): sine + 2.0
  at 512 a tick and sine + 4.1 at 284.75, 92160 a turn.
- What is worn is part +0x70's +0xFC (kind 12): the Ring of Invisibility
  (icon 0x36), the Amulet of Seeing (0x38), the Ring of Resist Magic
  (0x3A). `equip_ring` (`0x004FC7D8`), then each tick
  `maintain_equipped_ring` (`0x004FCBA4`). Invisible: +0x18 bit 0x40 and
  the haze on the character and what it holds. The amulet shows every
  hidden chest (the haze goes in 100 ticks, `charfx_haze_shown`
  `0x004E9C44`, then effect 18 of the characters' table) and takes the
  rings of invisible enemies off. Resist Magic: +0x18 bit 0x80,
  `modify_damage` (`0x004E31D8`) makes a magic shot (its kind's flags'
  sign) and an area's harm nothing, with a flash (`char_flash`
  `0x004E6FBC`: all of it colour 15 for 5 ticks, by polygon flag 0x40 and
  the entry's +0x5C). The pointer does not find who is unseen; ours, a
  hero does not aim at them by itself either.
- `item_recharge` (`0x004F6A90`, `item_recharge_start` `0x004F3F20`): an
  item with a cost (+0x40) starts at power 1. Cost byte +9: 0x80 it
  charges, 0x40 it has no ticks (the scrolls), 4 it runs down as worn
  things do. Worn, kind 12 loses the need a tick (the amulet 5000 ticks,
  the rings 2500) and comes off when it is below it (not an enemy's), off
  it gains. A staff (kind 7) takes a quarter a cast, 3900 or 4800 ticks
  for the whole; without it the cast is a normal attack (`0x004CDBB6`).
  A bow or a throw gains 1 / (6 x its cost) a tick, times 0.6 to 2.0 by
  the holder's skill / 60 (`0x00569B3C`): an enemy waits for the whole
  of it to shoot again (`ai_shoot` `0x004B0467`), a hero never does.
- A bow's level (`projectile_damage` `0x0048ADF0`): the weapon's +0x54,
  kept in the shot's +0x1A4 (kinds 1, 2, 7, 11). An archer above it
  shoots at that level, with the skill +0xB4 grown a fifth a level
  instead of +0x10. Its power has no part in the damage.
- Items on the ground (`item_body_new` `0x004F455C`): a sprite's size is
  the entry's +0x3C (`sprite_place_scaled` `0x0044A3E4`: its largest
  side). An orb gives off particles (`orb_effect_new` `0x00417A98`, the
  second set of each: fire `0x004180EC`, ice `0x00417C7C`, life
  `0x00418D94`, lightning `0x00418B68`, earth `0x00418334`, acid
  `0x00417EB4`, time `0x00418874`), light has 15 rays (`lightgen_new`
  `0x0041F808` kind 1, `lightray_new` `0x0042051C`, `lightray_tick`
  `0x00420A8C`), the others the shine of ORBS' animation 1 under them,
  +0x4000 in the alpha table (`item_shine_follow` `0x004FFC3C`).
- Two launches more: `particle_launch_plume` (`0x0045B998`: +0x178
  degrees on at each, shared round) and `0x0045C0C0` with +0x6C bit 0x20
  (its angle +0x230, +0x234 a tick).
- Saving anywhere is ours: the original saves at its save points only
  (`savegame_save` sets the scene's act from function 302's value), and a
  load frees every character (`savegame_load`) and makes the kept heroes
  again. Ours keeps the heroes and runs the act's start again, so a hero
  that start makes (Davhouse's Grandad, template 98) is given back
  instead of made twice (`make_again` in object.c).

## Shadows, and no fog

- Every character and item lying about has a shadow (`shadow_new`
  `0x00421D7C`, "texpoly"): the first 63 x 63 of SHADOW's frame through
  the alpha table, a square on the floor. A character's
  (`char_shadow_tick` `0x00425AE4`) is statistics +0x34 (60) x 1.5 each
  way, less 1/16 of its first bone's height over the floor; none over no
  floor or when it is unseen. An item's (`item_shadow_place`
  `0x004585A4`): (entry +0x30 x 1.25 - its height / 6) / 2.
- Nothing dims a character by its distance or by the scene's light:
  `shape_draw` (`0x00403ED0`) puts the model's colours as they are, and
  the palette's first 128, theirs, are the same in all 308 scenes but
  for 7 or 8 (their mean brightness 72 to 75 in every one).

## The golem and the werewolf

- Summon Golem (item 79, kind 9; PATHEND's mimic gives it) is used as it
  is readied (`summon_golem` `0x004F9C48`): its whole power, then
  template 213, NSUMGOL, 20 from the caller in x and z, with sight and
  hearing 50000. Up to three scrolls stack: variable 63's rows give the
  time (x 60 ticks; 3000 for one) and the level (6). Statistics +0x64
  counts down (`golem_time_tick` `0x004F9DC4`), then animation 72, sound
  0x55 and it goes. Ours: +0x20 bits 0x02400000 put it on the party's
  side in a fight; it is not in a saved game.
- Lycanthrope (item 80, kind 16; RIVER's villager gives it), readied as a
  weapon (`lycan_equip` `0x00506860`): all else comes off, animation 143,
  smoke (`0x0052C4C4`), sound 0xF3; then the looks of the entry's +0x5C
  (the werewolf), two levels more, the favourite weapon none (its claws;
  the old ones at part +0x80's +0x138), animation 140. +0x18 bit
  0x10000000: only food is readied. It wears the power down, 2500 ticks,
  then the same back (`lycan_ends` `0x005076D0`, sound 0xF8).
