# Sprites

`src/game/ui/sprite.h` declares the animation cache, sprite resources, bank and per-object animation instance in
`obl::ui`. Runtime implementations build into the game host; the frame arithmetic and pixel planners remain portable.

- `sprite_anim.cpp` loads converted frames, either together or by direction. `ConfigureSpriteAnimations` selects the
  pack directory and registers the cache driver.
- Background decoding (`EnableSpritePrefetch`, switched on by `sdl_present.cpp` in every windowed host; `OBL_SPRITE_PREFETCH=0` turns it
  off): whole animations are decoded ahead of time for objects near the view, including separately drawn building parts
  (`map_view_culling.cpp`), and for the other directions of an animation that just loaded. On Windows, Linux and the handheld a worker
  thread decodes. In the browser, `PumpSpritePrefetch` (called after presentation in `renderer_display.cpp`) decodes on the game's thread for
  2 ms per frame (a sheet that started runs to its end, so a frame can overrun by one job). `GetFrame` takes the prepared frames, waits
  for an animation being decoded, and otherwise loads as before. Frames cut from one decode (`sprite_pack::SliceFrames`) equal those of
  a per-direction load byte for byte, so only the moment of decoding changes; `l0_sprite_prefetch` and `l0_sprite_prefetch_off`
  keep the L0 world hashes with it on and off. Prepared frames that nothing drew yet are capped at 64 MB (32 MB in the browser).
- `sprite_bank.cpp` loads resources, creates and releases instances, and sweeps idle animation caches.
  `ConfigureSpriteBank` selects the directory and registers the bank driver. `GetSpriteBank` and `SetSpriteBank`
  access the active world's bank.
- `sprite_instance_anim.cpp` advances clocks and plays animation sounds; `sprite_instance_geometry.cpp` computes
  anchors and depth; `sprite_instance_scan.cpp` performs opacity queries.
- `sprite_instance_render.cpp` selects pixel primitives. `sprite_instance_draw.cpp` handles clipping and palette tones.
  `sprite_instance_preview.cpp` draws placement and construction previews; `sprite_instance_bake.cpp` paints map
  backgrounds. `RegisterSpriteBakeDrivers` registers deterministic map fixtures used by the sprite tests.

Operations on a sprite record are members. Internal helpers take role-named inputs. Explicit `Construct`/`Destruct`
methods keep allocation and initialization at the existing ownership boundaries; adding methods does not add a vtable.
Unused layout-only fields are removed. Actor rendering retains its byte option as `m_actorRenderOption`.

Save keys and snapshot labels retain their exact spelling even when a C++ member is renamed. Sprite tests keep the
existing frame and background hashes; the headless suite checks world behavior against its existing references.
