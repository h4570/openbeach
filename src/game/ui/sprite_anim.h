#pragma once

#include "game/ui/sprite.h"
#include "formats/sprite_pack.h"

#include <chrono>
#include <filesystem>

namespace obl::ui {
// The animation loaders read the frames from `<gameDirectory>/packs/base/sprites/` (sprite_pack.h).
bool ConfigureSpriteAnimations(const std::filesystem::path& gameDirectory);
// Fills the header fields of `anim` (constructed, in the game heap) from the converted animation its frames come from.
// Metadata-only animations provide transparent frames for presentation calls that still run headless.
void AttachPackAnim(ui::SpriteAnim* anim, sprite_pack::Anim pack, bool metadataOnly = false);

// Background decoding of animation frames, so a sheet is not decoded in the frame that first draws it. Once enabled, whole
// animations are decoded ahead of time and GetFrame takes them; the frames stay byte for byte the same, only the moment they are
// decoded changes. Thread: a worker thread decodes (desktop, handheld). Idle: the host has no threads (the browser), and
// PumpSpritePrefetch decodes on the game's thread, in the time a frame has left.
enum class PrefetchMode { Thread, Idle };
void EnableSpritePrefetch(PrefetchMode mode = PrefetchMode::Thread);
bool SpritePrefetchEnabled();
// Idle mode: decodes queued animations until `budget` is used up (a job that started runs to its end); a no-op otherwise.
void PumpSpritePrefetch(std::chrono::microseconds budget);
// Asks the worker for every direction of `anim` not loaded yet (an object about to scroll into view).
void PrefetchSpriteAnim(const ui::SpriteAnim* anim);
} // namespace obl::ui
