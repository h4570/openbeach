#pragma once

#include "game/ui/sprite.h"
#include "formats/sprite_pack.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>

namespace obl::ui {
// The animation loaders read the frames from `<gameDirectory>/packs/base/sprites/` (sprite_pack.h).
bool ConfigureSpriteAnimations(const std::filesystem::path& gameDirectory);
// Fills the header fields of `anim` (constructed, in the game heap) from the converted animation its frames come from.
// Metadata-only animations provide transparent frames for presentation calls that still run headless.
void AttachPackAnim(ui::SpriteAnim* anim, sprite_pack::Anim pack, bool metadataOnly = false);

// Background decoding of animation frames, so a sheet is not decoded in the frame that first draws it. Once enabled, whole
// animations are decoded ahead of time and GetFrame takes them; the frames stay byte for byte the same, only the moment they are
// decoded changes. Thread: worker threads decode (desktop, handheld). Idle: the host has no threads (the browser), and
// PumpSpritePrefetch decodes on the game's thread, in the time a frame has left.
enum class PrefetchMode { Thread, Idle };
void EnableSpritePrefetch(PrefetchMode mode = PrefetchMode::Thread);
bool SpritePrefetchEnabled();
// Idle mode: decodes queued animations in slices until `budget` is used up; a no-op otherwise.
void PumpSpritePrefetch(std::chrono::microseconds budget);
// Records the start of a rendered frame so idle-mode prefetch can use the frame's remaining time instead of overrunning slow frames.
void MarkSpritePrefetchFrameStart();
// Idle-mode prefetch pauses after camera motion and gives a new zoom level longer to finish its foreground decodes.
void NoteSpritePrefetchCameraMotion(bool zoomChanged);
std::chrono::microseconds SpritePrefetchFrameBudget();
// Near: may come into view next. Warm: speculative (the rest of the map), decoded only while nothing nearer waits and the prepared
// frames leave room.
enum class PrefetchPriority { Near, Warm };
// Asks for every direction of `anim` not loaded yet.
void PrefetchSpriteAnim(const ui::SpriteAnim* anim, PrefetchPriority priority = PrefetchPriority::Near);
// The animations the coming frame draws: when two or more of them still need decoding (a camera jump, the first frame of a save),
// the workers decode all but the largest alongside the game's thread, which decodes that one inline sooner than a worker would.
// Without workers they are queued as near ones, for the planes the frame does not draw.
void PrefetchVisibleSpriteAnims(std::span<const ui::SpriteAnim* const> anims);
// Whether no Near request waits for a decoder: the moment to queue speculative work.
bool SpritePrefetchNearDone();
// Since the start: animations handed to the workers by PrefetchVisibleSpriteAnims, and jobs queued in the warm lane (test probes).
struct SpritePrefetchCounts {
    uint64_t drawn = 0, warm = 0;
};
SpritePrefetchCounts GetSpritePrefetchCounts();
} // namespace obl::ui
