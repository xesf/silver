# Controls

The original is played with the mouse: click to walk, double click to run,
click on a hero to select, drag a box around several, and fight with
mouse gestures while Ctrl is held (from the Steam release's
`readme.txt`):

| Original (mouse) | Move |
|---|---|
| Ctrl + click | quick slash or jab |
| Ctrl + drag left / right | left / right swipe |
| Ctrl + drag forward | lunge |
| Ctrl + drag backward | backslash |
| Ctrl + hold left button | the equipped special move |
| Ctrl + tap right button | dodge |
| Ctrl + hold right button | shield |
| Ctrl + click on a target | ranged weapon, spell |
| Shift (instead of Ctrl) | the same, with a larger target area (small, fast enemies) |
| 1, 2, 3; `"`; Tab | select a hero; select all; next primary hero |

Here every device feeds the same actions (`src/input.h`). The engine
never sees a key or a button, and no mouse pointer is emulated on a
gamepad.

## Gamepad (started: walking)

Direct control instead of click to move:

| Action | Gamepad |
|---|---|
| Walk the primary hero; push fully to run | left stick |
| Use, talk, pick up (the focused thing, marked by the original's pointer for it) | A |
| Next / previous thing in reach | R1 / L1 (when not fighting) |
| Inventory, equipment | Y |
| Spells and items rings (the pie menus) | hold L2, aim with the right stick |
| Combat stance (the original's Ctrl) | hold R2 |
| Swipes, lunge, backslash (in stance) | flick the right stick left / right / up / down |
| Quick slash (in stance) | X |
| Special move (in stance) | hold X (a scroll readied, a sword in hand) |
| Cast at oneself (in stance) | hold X (an orb in hand): the area spell; life goes to the hero who needs it most, time quickens the caster (an attack with it slows a foe) |
| Dodge / shield (in stance) | B / hold R1 |
| Ranged weapon, spell (in stance) | aims at the nearest enemy; L1 changes the target |
| Next / previous hero; all heroes | d-pad right / left; d-pad up (in play; elsewhere the d-pad steps) |
| Answer a question in a conversation (Nee / Ja) | d-pad or stick left / right, then A |
| The inventory page | the ring's BACKPACK, then its first octant |
| On the inventory page: an item, the map's button; use it; the next hero; close | d-pad; A; R1; B or Y |
| The map of Jarrah (once the Oracle allows it) | Select, or the inventory page's button |
| On the map: the next place that way; go there; close | d-pad or stick; A; B or Select |
| Wide / 4:3 view | R3 |
| The debug menu (ours, for testing: the free camera, the `where` log) | L3 |
| Menu | Start (B no longer opens it: it cancels and dodges) |
| Options: move a slider, change a choice | d-pad left / right on it (a slider by 1/16 of its range); A changes a choice too |

A gesture's direction is relative to the hero's facing, as the original's
"forward" and "backward" are. In stance, the hero faces the targeted
enemy, which stands in for the original's mouse aim and for Shift's
larger target area.

The focus rules (what is "in reach", what A uses) follow
`../sanitarium/src/focus.c`: facing decides, reach by the thing's box,
and doors and exits count as things.

Done so far (`player.c`): A (Enter, Space) uses the focused thing: a
shut chest, an item on the ground, a hotspot (a lever: a walk-map
polygon of type 4, by its middle), a door that is not secret (by its
plane's point) or someone the hero can talk with (`0x0042D620`), within 500, things ahead of the hero first; R1 / L1
(Page Down / Page Up) step through them, the choice kept while it stays
in reach. On a pad or the keys the original's pointer for the focused
thing (`0x004B56C8`, MOUSE.SPR: 9 talk, 16 take, 13 a hotspot 0x1A
.. 0x21, 18 the others, 22 a chest, 11 a door, 24 a locked one, 10 one
not cleared; hotspots 0x12 .. 0x19 show 18 once done, else 22 with the
item they want blinking beside it) floats above it; with the mouse or touch, none. a click or
tap on a chest or an item uses it (not yet a hotspot); an item lying
is clicked in a box of 24 pixels at least. Walking into a door also uses it. The stick pushed fully (STICK_RUN, ours) runs, as the original's
double click; the arrows walk. The stick (the arrows) walks the hero over the floor's
zones, up or down at most 128 a step: up and down stairs, whose steps
are zones 50 apart, but never off a gallery's edge or up onto it
(`movement.c`).
Y (I, a right click) opens the item ring: the left stick or the
pointer points at an octant; the arrows and the d-pad step (left and
right turn to the next octant, up and down go to the top and bottom
one: ours, they have no diagonals); A (Enter) or a click chooses, B
(Escape) or a right click goes back, Y closes. The ring opens around the hero, or the pointer.
X attacks (a normal attack) toward the nearest foe; with none near, it
aims at the nearest hotspot a shot can strike (RAY_SEC's bell, the
sluice in AdeSew02: ours, as a pad has no pointer to aim with). Holding R2 (Ctrl) is the stance: the hero
stands; a flick of either stick (the arrows) left or right slices, up
lunges, down slices turning (the backslash); X attacks, B (Escape)
dodges back, a click attacks toward the point. Holding R1 in the stance (or, as
the original, the right button) raises the shield when one is in the
off hand (state 24), and letting go lowers it; a short press of the
right button (16 ticks at most) dodges, as the original's. The hero's
moves and shots go to the nearest foe; L1 in the stance chooses the
next one in reach (ours), and the original's combat pointer (frame
12) floats above the target. In the stance X attacks when let go;
held still 20 ticks (the original's left button) it makes the special
move of the scroll readied, with a sword in hand. A use takes the
scroll's power, which comes back over time (Web of Death: about 47 s);
until then the move is refused.

The heroes (`object.c`, the original's keys, `0x004B7210`): alone, the
next hero takes the place of the selected one, which then follows it
(`0x0053936C`); with several selected, the next of them leads. All
heroes (`0x005398A0`) selects every one the player may have, the leader
staying. A hero in state 6 or with +0x19 bit 1 is skipped. The d-pad
walks no more: the left stick does, and the d-pad steps through menus,
rings and answers.

## Touch (started: tap to walk)

Touch keeps the original's way of playing, since its combat already is
gestures. For now the first finger is the pointer and its left button
(a tap clicks, a drag drags), and a second finger, while the first is
down, the right button; the table is the aim:

| Action | Touch |
|---|---|
| Walk / run | tap / double tap |
| Use, talk, pick up | tap on the thing |
| Select heroes | tap a portrait; drag a box |
| Combat | hold two fingers (stance), swipe with one: the original's gestures |
| The inventory page | the ring's BACKPACK, then its first octant; tap an item to read it, the statistics for the next hero |
| The map | the inventory page's button, as the original (`0x004514D7`); on it, tap a place, drag to scroll |
| Inventory, rings | the on screen buttons |

## Keyboard and mouse

The original's controls stay as they are, with the keys in its readme:
Tab the next hero, 1 to 3 a hero alone, `'` (the original's `"`) all
of them. The item ring, Tab before, is on I and the right click. Also: M for the map (a click on a place goes there, the pointer at an
edge scrolls it, a right click closes it), F2 for the wide / 4:3 view, F11 for full screen, F12 for a
screenshot, F1 for the debug menu (ours, for testing: up / down pick,
Return changes, Escape closes; the game waits under it). The view
follows the selected hero, also while the scripts lead; only the debug
menu's free camera moves it with the arrows, the stick or a drag. Until the original's mouse gestures are done, the stance's
moves are also on the keys: Ctrl with the arrows (or W A S D) and
Escape, and X for an attack, as on the gamepad.

A save's name: choosing a slot on the save page starts it, the default
name (the scene's) in the box. The letters typed go on its end and
Backspace takes the last off; Enter (or A) keeps it and saves, Escape
(or B) puts the name back. On a gamepad or touch the default name is
kept: A on the slot, then A again. The engine reads the typed letters,
printable ASCII only (`g_input.typed`), never the keys.
