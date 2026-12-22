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

The device used last decides what the screen shows, at once: with the
mouse the original's pointer, its shape by what is under it (talk, take,
a door, a locked one, a lever, a foe in the stance); with touch the same
while a finger is down and a moment after; with a gamepad or the arrows no
pointer, but the mark over the thing A uses. Keys that go with the mouse
(Shift, the heroes' keys) leave the pointer.

What each device does:

| | Gamepad | Mouse | Keyboard | Touch |
|---|---|---|---|---|
| Walk | left stick | click | arrows, WASD | tap |
| Run | push it fully | double click | press an arrow twice and hold it | double tap |
| Use, talk, take, a lever, a door | A | click it | Enter, Space | tap it |
| Choose a hero | d-pad | click the hero | Tab, 1 to 3, `'` | tap the hero |
| Item ring | Y | right click | I | hold a finger still |
| The stance | hold R1 or R2 | hold Shift (or Ctrl, not on a Mac) | hold Shift | hold one finger, act with a second |
| Attack, in the stance | X | click | X | tap |
| Lunge, slices, backslash | flick a stick, d-pad | drag | arrows | swipe |
| Special move, cast at oneself | hold X | hold the button | hold X | hold the second finger still |
| Dodge / shield | B / hold L1 or L2 | right click / hold it | Escape / Page Down | tap / hold a third finger |
| A foe, without the stance | X | | X | tap it: a blow, or the hero runs to it |
| A line of talk skipped, with its voice; an answer | A, d-pad | click | Enter, arrows | tap |
| Map, menu | Select, Start | the ring's backpack, | M, Escape | the ring's backpack, Back |

Grandad's lessons before the house are the only lines of dialogue that
name keys or buttons (seven moves, and seven for a left-handed mouse).
They tell the device in use, and change with it at once
(`src/controltext.c`, in the nine languages of the releases, each short
enough for one box: `--control-texts`). With the mouse they are the
game's own, with Shift for Ctrl on a Mac; one of two pages goes round.

A drag's, swipe's, stick's or arrow's direction is from the hero's own facing on the screen
(ours: with a foe in reach, from the way to it, as the move turns there):
forward lunges, back is the backslash, to a side slices that way. On a
Mac, Ctrl with a click is a right click and with the arrows changes the
desktop, so the stance is on Shift, which the original has too.

## Gamepad

Direct control instead of click to move:

| Action | Gamepad |
|---|---|
| Walk the primary hero; push fully to run | left stick |
| Use, talk, pick up (the focused thing, marked by the original's pointer for it) | A |
| Next / previous thing in reach | tap R1 / L1 (0.2 s at most) |
| Inventory, equipment | Y |
| Combat stance (the original's Ctrl) | hold R1 or R2 |
| Lunge, backslash, swipes (in stance) | flick either stick, or press the d-pad, ahead of the hero / behind it / to its left or right |
| Quick slash (in stance) | X |
| Special move (in stance) | hold X (a scroll readied, a sword in hand) |
| Cast at oneself (in stance) | hold X (an orb in hand): the area spell; life goes to the hero who needs it most, time quickens the caster (an attack with it slows a foe) |
| Dodge / shield (in stance) | B / hold L1 or L2 |
| Ranged weapon, spell (in stance) | aims at the nearest enemy; a tap of L1 changes the target |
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
tap on a chest, an item or a hotspot uses it; an item lying
is clicked in a box of 24 pixels at least. Walking into a door also uses it. The stick pushed fully runs, as the original's
double click: its dead zone is round and 0.85 of the way to the rim is
enough (`input.c`, ours), so it runs on the diagonals too. The stick (the arrows) walks the hero over the floor's
zones, up or down at most 128 a step: up and down stairs, whose steps
are zones 50 apart, but never off a gallery's edge or up onto it
(`movement.c`).
Y (I, a right click) opens the item ring: the right stick (or the left)
or the pointer points at an octant, and the hero stands while it is open; the arrows and the d-pad step (left and
right turn to the next octant, up and down go to the top and bottom
one: ours, they have no diagonals); A (Enter) or a click chooses, B
(Escape) or a right click goes back, Y closes. The ring opens around the hero, or the pointer.
X attacks (a normal attack) toward the nearest foe; with none near, it
aims at the nearest hotspot a shot can strike (RAY_SEC's bell, the
sluice in AdeSew02: ours, as a pad has no pointer to aim with). Holding R1 or R2 (Shift, Ctrl) is the stance: the hero
stands; a flick of either stick (the d-pad, the arrows) ahead of the hero lunges,
behind it slices turning (the backslash), to its side slices; X attacks, B (Escape)
dodges back, a click attacks toward the point. Holding L1 or L2 in the stance (or, as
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

## Touch

Touch keeps the original's way of playing, since its combat already is
gestures. One finger is the pointer: it acts when lifted where it came
down, so a drag does nothing in play and moves the map. Held still 0.45 s
it opens the item ring; on the inventory page and the map the same goes
back, and so does a tap on the ring's middle. A second finger while the
first is down makes the first one hold the stance and is itself the
button. It cannot type, so a save keeps its default name.

Tested with made-up touches, not yet on a device's screen.

## Keyboard and mouse

The original's controls stay as they are, with the keys in its readme:
Tab the next hero, 1 to 3 a hero alone, `'` (the original's `"`) all
of them. The item ring, Tab before, is on I and the right click. Also: M for the map (a click on a place goes there, the pointer at an
edge scrolls it, a right click closes it), F2 for the wide / 4:3 view, F11 for full screen, F12 for a
screenshot, F1 for the debug menu (ours, for testing: up / down pick,
Return changes, Escape closes; the game waits under it). The view
follows the selected hero, also while the scripts lead; only the debug
menu's free camera moves it with the arrows, the stick or a drag. The
stance's moves are on the mouse, as the original's gestures, and on the
keys: Shift with the arrows (or W A S D), Escape to dodge and X for an
attack.

A save's name: choosing a slot on the save page starts it, the default
name (the scene's) in the box. The letters typed go on its end and
Backspace takes the last off; Enter (or A) keeps it and saves, Escape
(or B) puts the name back. On a gamepad or touch the default name is
kept: A on the slot, then A again. The engine reads the typed letters,
printable ASCII only (`g_input.typed`), never the keys.
