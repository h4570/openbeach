# Sprites

`src/game/ui/sprite.h` declares the animation cache, sprite resources, bank and per-object animation instance in
`obl::ui`. Runtime implementations build into the game host; the frame arithmetic and pixel planners remain portable.

- `sprite_anim.cpp` loads converted frames, either together or by direction. `ConfigureSpriteAnimations` selects the
  pack directory and registers the cache driver.
- Background decoding (`EnableSpritePrefetch`, switched on by `sdl_present.cpp` in every windowed host; `OBL_SPRITE_PREFETCH=0` turns it
  off): whole animations are decoded ahead of time. `MapView::PrefetchSprites` (`map_view_culling.cpp`) runs once per world draw,
  before the object lists. It queues the current animations of objects within half a view of the view, which also covers the view one
  zoom level out, and further ahead in the camera's direction of travel; separately drawn building parts count. It hands the
  animations of the frame itself to the workers when two or more are cold (a camera jump, the first frame of a save), so they decode
  alongside the game's thread. While nothing nearer waits, it puts the current animations of the rest of the map in a warm lane, every
  30 frames (a large converted park warms about 50 MB). `GetFrame` also queues the other directions of an animation that just loaded.
  On Windows, Linux and the handheld up to three worker threads decode (one core fewer than the machine has), and at most one
  of them takes warm jobs at a time (`sprite_warm_slots.h`): warming on all of them made calm frames slower.
  At shutdown they finish any in-flight sheet, discard queued work and join before the game tears down. In the browser,
  `PumpSpritePrefetch` (called after presentation in `renderer_display.cpp`) decodes on the game's thread in incremental slices
  (`png_read::StreamDecoder` and `sprite_pack::FrameEncoder`) in spare time only (at most 0.8 ms a frame, none once the frame
  has passed 10 ms, for eight frames after a pan, or for thirty frames after a zoom change), near work before warm work.
  A foreground sprite decode during the zoom pause refreshes an eight-frame minimum, giving the new view
  time to load while idle decoding still yields between slices.
  `GetFrame` takes the prepared frames, finishes an in-progress slice or waits for a worker decoding that animation, and otherwise
  loads as before. Frames cut from one decode (`sprite_pack::SliceFrames`) equal
  those of a per-direction load byte for byte, so only the moment of decoding changes; `l0_sprite_prefetch` and
  `l0_sprite_prefetch_off` keep the L0 world hashes with it on and off. Prepared frames that nothing drew yet are capped at 64 MB;
  warm frames go first, and warm jobs start only while an eighth of the cap is free.
- Deferred switches: a guest, staff member or vehicle in the world (`MapView::DrawObjects`, `SpriteDeferralScope`) whose
  animation or direction is not loaded keeps showing the frame of the previous world draw (`DrawInWorldFrames` in
  `sprite_instance_draw.cpp`). `DeferSpriteDraw` puts the sheet at the front of the queue, and the draw switches once it is
  prepared. After 250 ms (`sprite_deferral.h`) the draw decodes or waits inline. In the browser the pump spends up to 8 ms
  after a frame on such sheets (2 to 8 ms by the length of the frame), also while the camera moves, and sets a half-done
  spare-time job aside for them. Only presentation changes: the instance keeps its own animation fields, so world hashes,
  saves and replays are the same (`l0_sprite_deferred`, `l0_sprite_deferred_off`). Screenshot comparisons switch it off.
  Still decoded in the frame: an actor with no previous frame (it just came into view), people drawn by a building (seated
  at tables or loungers), buildings, scenery, and pixel queries on the new animation (hit tests, markers).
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
