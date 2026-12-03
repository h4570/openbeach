#pragma once

#include "core/ascii_case.h"
#include "core/pack_path.h"
#include "game/ui/display_geometry.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Wide front-end backdrops (docs/modding/reference/screen-backdrops.md): the rules and the placement math. Pure logic.
namespace obl::ui::screen_backdrop {

inline constexpr int kScreenWidth = 800;
inline constexpr int kScreenHeight = 600;
inline constexpr int kMaxSide = 4096; // the cap of an asset recipe's output

// Where the 800x600 frame lies on the wide picture, in the picture's pixels.
struct Frame {
    double x = 0, y = 0, width = 0, height = 0;
};

// Where the whole wide picture goes in the output; it may reach past the output's edges, which clip it.
struct Placement {
    float x = 0, y = 0, width = 0, height = 0;
};

// Without a descriptor the frame takes the picture's whole height (its whole width for a picture narrower than 4:3), centred.
inline Frame DefaultFrame(int width, int height)
{
    const double scale = std::min(width / static_cast<double>(kScreenWidth), height / static_cast<double>(kScreenHeight));
    const double w = kScreenWidth * scale, h = kScreenHeight * scale;
    return {(width - w) / 2, (height - h) / 2, w, h};
}

// `images/screens/<key>_wide.json`. False with `error` when it is not a version 1 descriptor with a frame of positive size.
inline bool ParseFrame(std::string_view text, Frame& frame, std::string& error)
{
    const auto doc = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!doc.is_object() || doc.value("format", nlohmann::json()) != "obl.screen_backdrop" || doc.value("version", nlohmann::json()) != 1) {
        error = "not an obl.screen_backdrop version 1 document";
        return false;
    }
    Frame parsed;
    const auto it = doc.find("frame");
    const auto number = [&](const char* name, double& out) {
        const auto value = it->find(name);
        if (value == it->end() || !value->is_number()) return false;
        out = value->get<double>();
        return std::isfinite(out) && std::fabs(out) <= 1e6;
    };
    if (it == doc.end() || !it->is_object() || !number("x", parsed.x) || !number("y", parsed.y) || !number("width", parsed.width) ||
            !number("height", parsed.height) || parsed.width < 1 || parsed.height < 1) {
        error = "frame needs the numbers x, y, width and height, width and height at least 1";
        return false;
    }
    frame = parsed;
    return true;
}

// The picture placed so that `frame` covers the rectangle the 800x600 screen is presented in (`left`, `top`, `width`, `height`).
inline Placement Place(const Frame& frame, int pictureWidth, int pictureHeight, int left, int top, int width, int height)
{
    const double sx = width / frame.width, sy = height / frame.height;
    return {static_cast<float>(left - frame.x * sx), static_cast<float>(top - frame.y * sy), static_cast<float>(pictureWidth * sx),
            static_cast<float>(pictureHeight * sy)};
}

// The screen key of a screen picture's name or path (`data\screens\Title.tga` -> `title`); empty for anything but a .tga name
// of letters, digits and `_`, so a key can only name a file directly under images/screens/.
inline std::string ScreenKey(std::string_view picture)
{
    const size_t slash = picture.find_last_of("/\\");
    if (slash != std::string_view::npos) picture.remove_prefix(slash + 1);
    std::string name(picture);
    for (char& c : name) c = ascii::Lower(c);
    if (!name.ends_with(".tga")) return {};
    name.resize(name.size() - 4);
    const bool plain =
            std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
    return plain ? name : std::string();
}

// A backdrop belongs to the 800x600 front end only: never to a frame of another size.
inline bool AllowedOnBuffer(int width, int height)
{
    return width == kScreenWidth && height == kScreenHeight;
}

// The browser fits this canvas into the tab. Keep the 800x600 frame at native pixels and extend just one axis.
inline DisplaySize BrowserCanvasSize(double viewportAspect)
{
    if (!std::isfinite(viewportAspect) || viewportAspect <= 0) return {kScreenWidth, kScreenHeight};
    constexpr double kFrameAspect = static_cast<double>(kScreenWidth) / kScreenHeight;
    constexpr double kMaxCanvasSide = 4096; // bound the drawing surface in unusually shaped viewports
    // Round to even sizes so the two bars have exactly the same width or height.
    const auto evenPixels = [=](double pixels) { return 2 * static_cast<int>(std::lround(std::min(pixels, kMaxCanvasSide) / 2)); };
    if (viewportAspect >= kFrameAspect) return {evenPixels(kScreenHeight * viewportAspect), kScreenHeight};
    return {kScreenWidth, evenPixels(kScreenWidth / viewportAspect)};
}

struct ModFiles {
    std::filesystem::path picture;
    std::filesystem::path descriptor; // empty: the default frame
};

// The wide picture of `key` from the active mods, the last of the list first; a mod's own file wins over its recipe's output,
// and the descriptor comes from the same mod. The pack and the legacy `mod/` layer do not count.
inline std::optional<ModFiles> FindModFiles(
        const std::filesystem::path& gameDirectory, std::span<const std::string> mods, std::string_view key)
{
    if (key.empty()) return std::nullopt;
    const std::string stem = "images/screens/" + std::string(key) + "_wide";
    std::error_code ec;
    for (auto id = mods.rbegin(); id != mods.rend(); ++id) {
        const auto own = pack_path::ModDirectory(gameDirectory, *id), cache = pack_path::ModCacheDirectory(gameDirectory, *id);
        for (const auto& layer : {own, cache}) {
            if (!layer || !std::filesystem::is_regular_file(*layer / (stem + ".png"), ec)) continue;
            ModFiles files{*layer / (stem + ".png"), {}};
            for (const auto& other : {own, cache})
                if (other && std::filesystem::is_regular_file(*other / (stem + ".json"), ec)) {
                    files.descriptor = *other / (stem + ".json");
                    break;
                }
            return files;
        }
    }
    return std::nullopt;
}

} // namespace obl::ui::screen_backdrop
