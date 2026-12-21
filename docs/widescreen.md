# Widescreen

The original runs at 640 x 480, 8 bits a pixel. The frame here is always
480 lines high, so the art keeps its pixel size, and its width follows
the output's shape:

| Output | Frame | |
|---|---|---|
| 4:3 | 640 x 480 | the default for now, the original's |
| 16:10 | 768 x 480 | `--aspect=16:10`; desktops and the Steam Deck, once the game plays through |
| 16:9 | 854 x 480 | `--aspect=16:9`; Vita, PSP, most phones |

On a wide output, the toggle (F2, R3) changes the view inside it, not
the output's shape:

| View | |
|---|---|
| wide | the whole frame |
| 4:3 | the original 640 x 480, centred, with black bars at the sides |

For now the game starts in the 4:3 view (ours), so that it can be
compared with the original while the game itself is being finished;
`--wide` starts in the wide view, and the toggle switches at any time
(`src/screen.c`).

## What the scenes give

From `./silver --list` (NOTES.md): of the 308 scene backgrounds,

| Width | Scenes | In a 16:10 view | In a 16:9 view |
|---|---|---|---|
| 640 | 206 | 64 columns a side to fill | 107 a side |
| 641 .. 767 | 16 | partly | partly |
| 768 .. 853 | 9 | the background fills it | partly |
| 854 and wider | 77 | the background fills it | the background fills it |

A scene wider than the view scrolls; the wide view shows more of it with
no new art. Its camera follows the original's rules, and only its edges
take the wider view into account (as in `../sanitarium`).

Things to check per scene once actors are drawn, because the original
never showed them: actors and objects that wait just outside the 640
columns, and doors or exits at the sides. These get a fix that keeps
them hidden, with a note in the code.

## Extension art

A scene narrower than the view is centred, with black sides, or with
extension art when it is installed. Extension art:

- holds only the new pixels at the sides, never a copy of the scene;
- ships apart from the game data, as a pack the player adds, and is
  never in this repository;
- is painted in true colour and quantised to the scene's palette when it
  loads. Scenes with variants (`rep1.pak` .. `rep3.pak`) have the same
  picture under another palette (NOTES.md), so one painting serves every
  variant.

### Making it

The same pipeline as `../sanitarium` and `../dke` (`tools/outpaint.py`,
`tools/extension_pack.py` there):

1. Export each narrow scene's background in true colour (the palette
   applied), with its depth chunk once it is decoded.
2. Look for other views of the same place. Silver's scenes are joined by
   exits, and the next scene often shows the same ground or building
   from another camera. For example, `haven/PATH` (800 x 600) seems to
   show, at its right edge, the arched bridge that is at the left of
   `haven/PATHEND` (640 x 480): not checked yet. Where
   a neighbour or a larger scene covers the missing sides, its pixels,
   reprojected, are the best source; outpainting fills the rest.
3. Outpaint each side, matched to the scene's grain and lighting, then
   check the seam at 1:1 and at the screen's scale.
4. Pack the strips with the scene's name; the engine loads a scene's
   strips with its background.

Scene animations (`.smk`, `.smg`) and actors drawn at the edge need the
same care: an animation that stops at the old edge, or a sprite cut
there, gets a strip of its own (as in `../sanitarium`'s sprite
extensions).

## Fixed screens

The main menu (`levels/MENU.RAW`), the map, the inventory and the other
640 x 480 screens are drawn in the centre, at `g_screen.fixed_x` (the 640 middle columns), with
extension art or black at the sides. The movies keep black sides.
