# Wide screen backdrops

**Stability:** `stable`

The front end (opening, main menu, scenario choice, loading, extras and credits screens) is 800x600, so a wider window or
display shows bars beside it. A mod may fill them with a wide picture drawn behind the frame.

## Files
`<key>` is the screen picture's name: the dialog that shows `TGA(0, 0, 800, 600, title.tga)` has the key `title`.

| File in the mod | Content |
|---|---|
| `images/screens/<key>_wide.png` | The wide picture: an 8-bit indexed, gray, RGB or RGBA PNG, at most 4096 pixels a side. Shipped by the mod or the `output` of an [asset recipe](recipes.md). |
| `images/screens/<key>_wide.json` | Optional placement, below. |

A [presentation mod](recipes.md#scope-rule) may ship the recipe and the placement file. Whether it may ship the PNG itself
follows the list in [scripting.md](scripting.md#scope); a world mod may.

## Placement
```json
{
  "format": "obl.screen_backdrop",
  "version": 1,
  "frame": { "x": 150, "y": 0, "width": 800, "height": 600 }
}
```
`frame` is the rectangle of the wide picture, in its pixels, that the 800x600 screen covers (schema
`data/schemas/screen_backdrop.schema.json`). The picture is scaled so that this rectangle lies on the presented screen;
what reaches past it fills the bars, the window's edges clip the rest, and what the picture does not reach stays black.
Give the rectangle a 4:3 shape, or the picture is stretched. Without the file the frame is the largest centred 4:3
rectangle: for a picture wider than 4:3, one of its whole height.

## When it shows
- Only while the front-end screen of that key is shown: the topmost open full-screen dialog's picture, or a loading screen.
  Never over gameplay, and only while the game's frame is 800x600. While one screen replaces another, or while an OpenBeach
  front-end screen without its own picture (such as the Mods screen) is open, the previous backdrop stays.
- The frame is drawn over the picture, so buttons, dialogs and clicks stay where they are. Screenshots and replays do not
  see the backdrop.
- Of several active mods the last in load order that has the PNG wins; the placement file comes from the same mod. Files of
  the pack and of the legacy `mod/` directory are not used.
- A PNG that cannot be used is logged and leaves the bars black; a broken placement file is logged and ignored.

## Hosts
- Windows and Linux: wherever the window is wider or taller than the frame (full screen, or a resized window).
- Android: the same presenter, over the whole display; the picture is sampled linearly like the frame.
- Browser: while the current screen has a backdrop, the canvas takes the tab's aspect (or the fullscreen viewport's aspect)
  and centres the 800x600 frame. The canvas returns to the game's frame size on screens without a backdrop and during gameplay.
- Handheld builds that hand frames to their own panel code do not draw it.

## Tests
Unit tests `screen_backdrop_test.cpp`; game test `tests/l0_mod_screen_backdrop.txt` with `tests/mods/l0_backdrop`.
