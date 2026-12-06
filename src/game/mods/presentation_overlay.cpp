#include "game/mods/presentation_scripts.h"
#include "game/mods/presentation_scripts_internal.h"

#include "game/game/game_accessors.h"
#include "game/mods/dev_mode.h"
#include "game/mods/overlay_draw.h"
#include "game/ui/renderer_types.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace obl::mods::presentation_internal {

void QueueOverlay(const OverlayOp& op)
{
    OverlayOp placed = op;
    if (op.kind == OverlayOp::Kind::Tile && !PlaceOverlayTile(placed)) return;
    (op.world ? g_worldOverlay : g_overlay).push_back(placed);
}

} // namespace obl::mods::presentation_internal

namespace obl::mods {

using namespace presentation_internal;

void DrawPresentationWorldOverlay()
{
    ui::Renderer* renderer = game::GetRenderer();
    if (renderer && g_overlayShown && !g_worldOverlay.empty()) DrawOverlayOps(*renderer, g_worldOverlay);
}

void DrawPresentationOverlay()
{
    ui::Renderer* renderer = game::GetRenderer();
    if (!renderer) return;
    if (g_overlayShown && !g_overlay.empty()) DrawOverlayOps(*renderer, g_overlay);
    if (!dev::Enabled()) return;
    const auto failures = PresentationFailures();
    const std::string_view error = dev::Error().empty() && !failures.empty() ? std::string_view(failures.back()) : dev::Error();
    if (error.empty()) return;
    const auto screen = CurrentScreen();
    const int x = screen.safeLeft + 8;
    const int y = screen.height - screen.safeBottom - 30;
    const int width = screen.width - x - screen.safeRight - 8;
    if (width <= 0) return;
    std::string message = "Mod error: " + std::string(error);
    message.resize(std::min(message.size(), static_cast<size_t>(width / 7)));
    message = message.substr(0, message.find_first_of("\r\n"));
    constexpr const char* kFont = "guifont8b";
    const std::array<OverlayOp, 2> diagnostic{{
            {.kind = OverlayOp::Kind::Rect, .x = x, .y = y, .w = width, .h = 20, .color = 0xff632020},
            {.kind = OverlayOp::Kind::Text, .x = x + 4, .y = y + 4, .color = 0xffffffff, .text = message, .font = kFont},
    }};
    DrawOverlayOps(*renderer, diagnostic);
}

void SetOverlayShown(bool shown)
{
    g_overlayShown = shown;
}

} // namespace obl::mods
