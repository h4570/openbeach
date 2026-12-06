#include "game/mods/script_runtime_internal.h"

#include "core/mod_names.h"
#include "core/pack_path.h"
#include "formats/mod_pack.h"

#include <cstdint>
#include <filesystem>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace obl::mods {

namespace {

using Mod = ScriptRuntime::Mod;

constexpr size_t kMaxGuiValueText = 1024;
// Drawing calls one mod may make per frame; the overlay is redrawn every frame, so more is a script that forgot to stop.
constexpr int kMaxOverlayOps = 4096;

int RunGui(lua_State* L, GuiRequest& request)
{
    lua_pushboolean(L, Of(L).host->Gui(request));
    return 1;
}

int GuiByName(lua_State* L, GuiRequest::Op op, bool position)
{
    GuiRequest request;
    request.op = op;
    request.name = luaL_checkstring(L, 1);
    if (position) {
        request.x = CheckCoordinate(L, 2);
        request.y = CheckCoordinate(L, 3);
    }
    return RunGui(L, request);
}

int ApiGuiShow(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::ShowControl, false);
}

int ApiGuiHide(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::HideControl, false);
}

int ApiGuiMove(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::MoveControl, true);
}

int ApiGuiOpen(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::OpenDialog, false);
}

int ApiGuiClose(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::CloseDialog, false);
}

int ApiGuiMoveDialog(lua_State* L)
{
    return GuiByName(L, GuiRequest::Op::MoveDialog, true);
}

int ApiGuiSelect(lua_State* L)
{
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 0 || id > static_cast<lua_Integer>(UINT32_MAX)) {
        lua_pushboolean(L, false);
        return 1;
    }
    GuiRequest request;
    request.op = GuiRequest::Op::Select;
    request.id = static_cast<uint32_t>(id);
    return RunGui(L, request);
}

int ApiGuiPlace(lua_State* L)
{
    GuiRequest request;
    request.op = GuiRequest::Op::Place;
    request.kind = luaL_checkstring(L, 1);
    if (request.kind != "building" && request.kind != "scenery") return luaL_argerror(L, 1, "the kind is \"building\" or \"scenery\"");
    request.name = luaL_checkstring(L, 2);
    return RunGui(L, request);
}

int ApiGuiCancel(lua_State* L)
{
    GuiRequest request;
    request.op = GuiRequest::Op::CancelTool;
    return RunGui(L, request);
}

int ApiGuiPlacement(lua_State* L)
{
    const auto placement = Of(L).host->Placement();
    if (!placement) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 3);
    SetText(L, "kind", placement->kind);
    SetText(L, "key", placement->key);
    if (placement->direction) SetInteger(L, "direction", *placement->direction);
    return 1;
}

void PushGuiBounds(lua_State* L, const GuiBoundsView& bounds, const char* kind = nullptr)
{
    lua_createtable(L, 0, kind ? 6 : 5);
    SetText(L, "name", bounds.name);
    SetInteger(L, "x", bounds.x);
    SetInteger(L, "y", bounds.y);
    SetInteger(L, "w", bounds.w);
    SetInteger(L, "h", bounds.h);
    if (kind) SetText(L, "kind", kind);
}

int ApiGuiNearestControl(lua_State* L)
{
    const int x = CheckCoordinate(L, 1);
    const int y = CheckCoordinate(L, 2);
    const double radius = luaL_checknumber(L, 3);
    if (!(radius >= 0 && radius <= kMaxCoordinate)) return luaL_argerror(L, 3, "a radius out of range");
    if (const auto control = Of(L).host->NearestControl(x, y, radius))
        PushGuiBounds(L, control->bounds, control->kind);
    else
        lua_pushnil(L);
    return 1;
}

int ApiGuiFrontDialog(lua_State* L)
{
    if (const auto dialog = Of(L).host->FrontDialog())
        PushGuiBounds(L, *dialog);
    else
        lua_pushnil(L);
    return 1;
}

int ApiGuiSetBarOffset(lua_State* L)
{
    GuiRequest request;
    request.op = GuiRequest::Op::SetBarOffset;
    request.x = CheckCoordinate(L, 1);
    request.y = CheckCoordinate(L, 2);
    request.mod = Of(L).id;
    return RunGui(L, request);
}

int ApiGuiSetBarVisible(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TBOOLEAN);
    GuiRequest request;
    request.op = GuiRequest::Op::SetBarVisible;
    request.x = lua_toboolean(L, 1);
    request.mod = Of(L).id;
    return RunGui(L, request);
}

int ApiGuiSetBarWidth(lua_State* L)
{
    GuiRequest request;
    request.op = GuiRequest::Op::SetBarWidth;
    if (!lua_isnoneornil(L, 1)) {
        const int width = CheckCoordinate(L, 1);
        if (width < 0) return luaL_argerror(L, 1, "a width must not be negative");
        request.x = width;
    }
    request.mod = Of(L).id;
    return RunGui(L, request);
}

// obl.gui.set_value(name, value): a text a GUI patch Variable with `ModValue:<mod>.<name>` shows; nil clears it.
int ApiGuiSetValue(lua_State* L)
{
    size_t nameLength = 0;
    const char* name = luaL_checklstring(L, 1, &nameLength);
    if (nameLength > mod_names::kMaxGuiValueName || !mod_names::IsVariableName(std::string_view(name, nameLength)))
        return luaL_argerror(L, 1, "a variable name is 1 to 32 ASCII letters, digits, _ and -");
    GuiRequest request;
    request.op = GuiRequest::Op::SetValue;
    request.name.assign(name, nameLength);
    const int type = lua_type(L, 2);
    if (type != LUA_TNONE && type != LUA_TNIL) {
        if (type != LUA_TNUMBER && type != LUA_TSTRING) return luaL_argerror(L, 2, "a value is a number, a string, or nil to clear it");
        size_t textLength = 0;
        const char* text = luaL_tolstring(L, 2, &textLength);
        if (textLength > kMaxGuiValueText) {
            lua_pop(L, 1);
            return luaL_argerror(L, 2, "a text is at most 1024 bytes");
        }
        request.value = std::string(text, textLength);
        lua_pop(L, 1);
    }
    request.mod = Of(L).id;
    return RunGui(L, request);
}

int ApiGuiBarBounds(lua_State* L)
{
    if (const auto bar = Of(L).host->BarBounds()) {
        PushGuiBounds(L, bar->bounds);
        lua_pushboolean(L, bar->visible);
        lua_setfield(L, -2, "visible");
    } else
        lua_pushnil(L);
    return 1;
}

// obl.gui.value(name): the presentation value this mod's GUI patch controls show; nil when it has not been set.
int ApiGuiValue(lua_State* L)
{
    size_t nameLength = 0;
    const char* name = luaL_checklstring(L, 1, &nameLength);
    if (nameLength > mod_names::kMaxGuiValueName || !mod_names::IsVariableName(std::string_view(name, nameLength)))
        return luaL_argerror(L, 1, "a variable name is 1 to 32 ASCII letters, digits, _ and -");
    if (const std::optional<std::string> value = Of(L).host->GuiValue(Of(L).id, std::string(name, nameLength)))
        lua_pushlstring(L, value->data(), value->size());
    else
        lua_pushnil(L);
    return 1;
}

uint32_t CheckColor(lua_State* L, int index)
{
    const lua_Integer color = luaL_checkinteger(L, index);
    if (color < 0 || color > 0xFFFFFFFFll) luaL_argerror(L, index, "a color is 0xAARRGGBB");
    return static_cast<uint32_t>(color);
}

void Draw(lua_State* L, const OverlayOp& op)
{
    Mod& mod = Of(L);
    if (++mod.overlayOps > kMaxOverlayOps) luaL_error(L, "obl.overlay: more than %d drawing calls in one frame", kMaxOverlayOps);
    OverlayOp placed = op;
    // Tint and tile draw in the world whatever the layer says: their coordinates and meaning are the world's, not the screen's.
    placed.world = op.kind == OverlayOp::Kind::Tint || op.kind == OverlayOp::Kind::Tile || mod.worldLayer;
    mod.host->Draw(placed);
}

int Box(lua_State* L, OverlayOp::Kind kind)
{
    OverlayOp op;
    op.kind = kind;
    op.x = CheckCoordinate(L, 1);
    op.y = CheckCoordinate(L, 2);
    op.w = CheckCoordinate(L, 3);
    op.h = CheckCoordinate(L, 4);
    op.color = CheckColor(L, 5);
    Draw(L, op);
    return 0;
}

int ApiOverlayRect(lua_State* L)
{
    return Box(L, OverlayOp::Kind::Rect);
}

int ApiOverlayFrame(lua_State* L)
{
    return Box(L, OverlayOp::Kind::Frame);
}

int ApiOverlayLine(lua_State* L)
{
    return Box(L, OverlayOp::Kind::Line);
}

int ApiOverlayTint(lua_State* L)
{
    Draw(L, {.kind = OverlayOp::Kind::Tint, .color = CheckColor(L, 1)});
    return 0;
}

int ApiOverlayText(lua_State* L)
{
    OverlayOp op;
    op.kind = OverlayOp::Kind::Text;
    op.x = CheckCoordinate(L, 1);
    op.y = CheckCoordinate(L, 2);
    op.text = luaL_checkstring(L, 3);
    op.font = luaL_checkstring(L, 4);
    op.color = static_cast<uint32_t>(luaL_opt(L, CheckColor, 5, 0xFFFFFFFFll));
    if (!Of(L).host->MeasureText(op.text, op.font)) return luaL_error(L, "obl.overlay.text: the pack has no font \"%s\"", op.font.c_str());
    Draw(L, op);
    return 0;
}

int ApiOverlayMeasure(lua_State* L)
{
    const std::string text = luaL_checkstring(L, 1), font = luaL_checkstring(L, 2);
    const auto size = Of(L).host->MeasureText(text, font);
    if (!size) return luaL_error(L, "obl.overlay.measure: the pack has no font \"%s\"", font.c_str());
    lua_pushinteger(L, size->first);
    lua_pushinteger(L, size->second);
    return 2;
}

// obl.overlay.image(x, y, name [, w, h]): a PNG of the mod's overlay/, at its size or scaled to w x h.
int ApiOverlayImage(lua_State* L)
{
    OverlayOp op;
    op.kind = OverlayOp::Kind::Image;
    op.x = CheckCoordinate(L, 1);
    op.y = CheckCoordinate(L, 2);
    size_t nameLength = 0;
    const char* imageName = luaL_checklstring(L, 3, &nameLength);
    const std::string name(imageName, nameLength);
    if (!mod_names::IsOverlayImageName(name)) return luaL_argerror(L, 3, "an image is a file name in overlay/ (lowercase, ending in .png)");
    if (!lua_isnoneornil(L, 4)) {
        op.w = CheckCoordinate(L, 4);
        op.h = CheckCoordinate(L, 5);
    }
    Mod& mod = Of(L);
    auto image = mod.overlayImages.find(name);
    if (image == mod.overlayImages.end()) {
        const auto shipped = mod.directory / mod_pack::kOverlayImages / name;
        const auto gameDirectory = pack_path::GameDirectory(pack_path::Selected());
        std::error_code ec;
        std::filesystem::path selected = shipped;
        if (!std::filesystem::is_regular_file(shipped, ec))
            if (const auto cache = pack_path::ModCacheDirectory(gameDirectory, mod.id)) {
                const auto cached = *cache / mod_pack::kOverlayImages / name;
                if (std::filesystem::is_regular_file(cached, ec)) selected = cached;
            }
        image = mod.overlayImages.emplace(name, std::move(selected)).first;
    }
    op.image = image->second;
    Draw(L, op);
    return 0;
}

// obl.overlay.tile(x, y, color): the tile (a map tile, not a pixel) filled with the color, in the world layer's projection.
int ApiOverlayTile(lua_State* L)
{
    OverlayOp op;
    op.kind = OverlayOp::Kind::Tile;
    op.x = CheckCoordinate(L, 1);
    op.y = CheckCoordinate(L, 2);
    op.color = CheckColor(L, 3);
    Draw(L, op);
    return 0;
}

// obl.overlay.set_layer(name): the layer the screen-space calls draw to: "screen" (over everything, the default each frame) or
// "world" (after the world, under the GUI and cursor). Tint and tile always draw in the world.
int ApiOverlaySetLayer(lua_State* L)
{
    const std::string name = luaL_checkstring(L, 1);
    if (name != "screen" && name != "world") return luaL_argerror(L, 1, "a layer is \"screen\" or \"world\"");
    Of(L).worldLayer = name == "world";
    return 0;
}

// obl.overlay.view(sx, sy, sw, sh, dx, dy, dw, dh): the frame's region (sx, sy, sw, sh) scaled into (dx, dy, dw, dh), a magnifier.
int ApiOverlayView(lua_State* L)
{
    OverlayOp op;
    op.kind = OverlayOp::Kind::View;
    op.sx = CheckCoordinate(L, 1);
    op.sy = CheckCoordinate(L, 2);
    op.sw = CheckCoordinate(L, 3);
    op.sh = CheckCoordinate(L, 4);
    op.x = CheckCoordinate(L, 5);
    op.y = CheckCoordinate(L, 6);
    op.w = CheckCoordinate(L, 7);
    op.h = CheckCoordinate(L, 8);
    Draw(L, op);
    return 0;
}

int ApiScreenSize(lua_State* L)
{
    const ScreenInfo screen = Of(L).host->Screen();
    lua_pushinteger(L, screen.width);
    lua_pushinteger(L, screen.height);
    return 2;
}

int ApiScreenAspect(lua_State* L)
{
    const ScreenInfo screen = Of(L).host->Screen();
    lua_pushnumber(L, screen.height > 0 ? static_cast<lua_Number>(screen.width) / screen.height : 0.0);
    return 1;
}

int ApiScreenSafeArea(lua_State* L)
{
    const ScreenInfo screen = Of(L).host->Screen();
    lua_createtable(L, 0, 4);
    SetInteger(L, "left", screen.safeLeft);
    SetInteger(L, "top", screen.safeTop);
    SetInteger(L, "right", screen.safeRight);
    SetInteger(L, "bottom", screen.safeBottom);
    return 1;
}

int ApiStatsFrameMs(lua_State* L)
{
    const std::vector<float>& times = *Of(L).frameTimes;
    lua_pushnumber(L, times.empty() ? 0.0 : static_cast<lua_Number>(times.back()) * 1000.0);
    return 1;
}

int ApiStatsFps(lua_State* L)
{
    const std::vector<float>& times = *Of(L).frameTimes;
    const double total = std::accumulate(times.begin(), times.end(), 0.0);
    lua_pushnumber(L, total > 0 ? static_cast<lua_Number>(times.size()) / total : 0.0);
    return 1;
}

} // namespace

void RegisterGuiBindings(lua_State* L)
{
    SetTable(L, "gui",
            {{"show", ApiGuiShow}, {"hide", ApiGuiHide}, {"move", ApiGuiMove}, {"open", ApiGuiOpen}, {"close", ApiGuiClose},
                    {"move_dialog", ApiGuiMoveDialog}, {"select", ApiGuiSelect}, {"place", ApiGuiPlace}, {"cancel", ApiGuiCancel},
                    {"placement", ApiGuiPlacement}, {"nearest_control", ApiGuiNearestControl}, {"front_dialog", ApiGuiFrontDialog},
                    {"set_bar_offset", ApiGuiSetBarOffset}, {"set_bar_visible", ApiGuiSetBarVisible}, {"set_bar_width", ApiGuiSetBarWidth},
                    {"set_value", ApiGuiSetValue}, {"value", ApiGuiValue}, {"bar_bounds", ApiGuiBarBounds}});
    SetTable(L, "overlay",
            {{"rect", ApiOverlayRect}, {"frame", ApiOverlayFrame}, {"line", ApiOverlayLine}, {"tint", ApiOverlayTint},
                    {"text", ApiOverlayText}, {"measure", ApiOverlayMeasure}, {"image", ApiOverlayImage}, {"view", ApiOverlayView},
                    {"tile", ApiOverlayTile}, {"set_layer", ApiOverlaySetLayer}});
    SetTable(L, "screen", {{"size", ApiScreenSize}, {"aspect", ApiScreenAspect}, {"safe_area", ApiScreenSafeArea}});
    SetTable(L, "stats", {{"frame_ms", ApiStatsFrameMs}, {"fps", ApiStatsFps}});
}

} // namespace obl::mods
