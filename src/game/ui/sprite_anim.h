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
void AttachPackAnim(ui::SpriteAnim* anim, sprite_pack::Anim pack, bool metadataOnly = false, std::vector<uint32_t> rgba = {});
const uint32_t* GetRgbaFrame(const SpriteAnim* anim, int frame, int direction);

// Background decoding of animation frames, so a sheet is not decoded in the frame that first draws it. Once enabled, whole
// animations are decoded ahead of time and GetFrame takes them; the frames stay byte for byte the same, only the moment they are
// decoded changes. Thread: worker threads decode (desktop, handheld). Idle: the host has no threads (the browser), and
// PumpSpritePrefetch decodes on the game's thread, in the time a frame has left.
enum class PrefetchMode { Thread, Idle };
void EnableSpritePrefetch(PrefetchMode mode = PrefetchMode::Thread);
// Called on the game's thread before teardown. Discards queued work and joins any workers.
void StopSpritePrefetch();
bool SpritePrefetchEnabled();
// Idle mode: decodes queued animations in slices until `budget` is used up; a no-op otherwise.
void PumpSpritePrefetch(std::chrono::microseconds budget);
// Deferred switches (once prefetch is enabled): true when the frames `anim` needs for `direction` are not ready and the caller should
// draw what it showed before; the animation is then queued ahead of everything else. After a bound (sprite_deferral.h) it answers
// false, and GetFrame decodes inline. Presentation only. Game thread.
bool DeferSpriteDraw(const SpriteAnim* anim, int direction);
// Whether GetFrame would return a frame of `direction` without loading anything.
bool SpriteFrameLoaded(const SpriteAnim* anim, int direction);
// Counts world draws (MapView::PrefetchSprites); starts at 1. SpriteInstance::m_shownPass refers to it.
void NextSpriteDrawPass();
uint32_t SpriteDrawPass();
// For tests: draws that showed a previous frame, and instances that then drew the animation they had waited for.
struct SpriteDeferralCounts {
    uint64_t held = 0, switched = 0;
};
SpriteDeferralCounts GetSpriteDeferralCounts();
void NoteSpriteDrawHeld();
void NoteSpriteDrawSwitched();
// World draws of guests, staff and vehicles run inside one of these: only they defer. Buildings and scenery draw planes that must not
// fall out of step, and the GUI has no previous frame to keep.
class SpriteDeferralScope {
public:
    SpriteDeferralScope();
    ~SpriteDeferralScope();
    SpriteDeferralScope(const SpriteDeferralScope&) = delete;
    SpriteDeferralScope& operator=(const SpriteDeferralScope&) = delete;
    static bool Active();
};
// For tests: frees the frames of `anim`, loaded or prepared, so its next draw finds it cold.
void CoolSpriteAnim(SpriteAnim* anim);
// Off while a screenshot is taken, which must show the current animations.
void SetSpriteDeferralEnabled(bool enabled);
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
