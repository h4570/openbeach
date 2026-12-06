#include "game/mods/script_runtime_internal.h"

#include "core/key_names.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obl::mods {

namespace {

using Mod = ScriptRuntime::Mod;

int CheckButton(lua_State* L, int index)
{
    const std::string_view button = luaL_optstring(L, index, "left");
    if (button == "left") return 0;
    if (button == "right") return 1;
    return luaL_argerror(L, index, "the button is \"left\" or \"right\"");
}

int SynthesizeAt(lua_State* L, SyntheticInput::Kind kind)
{
    SyntheticInput input;
    input.kind = kind;
    input.x = CheckCoordinate(L, 1);
    input.y = CheckCoordinate(L, 2);
    input.button = CheckButton(L, 3);
    ScriptHostDomain<ScriptInputHost>(*Of(L).host).SynthesizeInput(input);
    return 0;
}

int ApiInputClick(lua_State* L)
{
    return SynthesizeAt(L, SyntheticInput::Kind::Click);
}

int ApiInputPress(lua_State* L)
{
    return SynthesizeAt(L, SyntheticInput::Kind::Press);
}

int ApiInputRelease(lua_State* L)
{
    return SynthesizeAt(L, SyntheticInput::Kind::Release);
}

template<SyntheticInput::Kind Kind> int ApiInputKey(lua_State* L)
{
    size_t size = 0;
    luaL_checktype(L, 1, LUA_TSTRING);
    const char* name = luaL_checklstring(L, 1, &size);
    const uint8_t key = input::FindKey(std::string_view(name, size));
    if (!key) return luaL_argerror(L, 1, "key name not recognized");
    const auto& mod = Of(L);
    SyntheticInput synthetic;
    synthetic.kind = Kind;
    synthetic.key = key;
    synthetic.mod = mod.id;
    ScriptHostDomain<ScriptInputHost>(*mod.host).SynthesizeInput(synthetic);
    return 0;
}

// obl.input.move(x, y) holds the pointer there; obl.input.move() gives it back to the device.
int ApiInputMove(lua_State* L)
{
    SyntheticInput input;
    if (lua_isnoneornil(L, 1)) {
        input.kind = SyntheticInput::Kind::Free;
    } else {
        input.kind = SyntheticInput::Kind::Move;
        input.x = CheckCoordinate(L, 1);
        input.y = CheckCoordinate(L, 2);
    }
    ScriptHostDomain<ScriptInputHost>(*Of(L).host).SynthesizeInput(input);
    return 0;
}

int ApiInputLastPointer(lua_State* L)
{
    const std::string pointer = ScriptHostDomain<ScriptInputHost>(*Of(L).host).LastPointer();
    if (pointer.empty())
        lua_pushnil(L);
    else
        lua_pushstring(L, pointer.c_str());
    return 1;
}

constexpr double kZoomScales[] = {2.0, 1.0, 0.5}; // by zoom level, as the renderer scales the view

int ApiCameraPosition(lua_State* L)
{
    const std::optional<CameraView> camera = ScriptHostDomain<ScriptCameraHost>(*Of(L).host).Camera();
    if (!camera) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, camera->x);
    lua_pushinteger(L, camera->y);
    return 2;
}

int ApiCameraSetPosition(lua_State* L)
{
    const int x = CheckCoordinate(L, 1), y = CheckCoordinate(L, 2);
    lua_pushboolean(L, ScriptHostDomain<ScriptCameraHost>(*Of(L).host).SetCameraPosition(x, y));
    return 1;
}

int ApiCameraPan(lua_State* L)
{
    const int dx = CheckCoordinate(L, 1), dy = CheckCoordinate(L, 2);
    Mod& mod = Of(L);
    const std::optional<CameraView> camera = ScriptHostDomain<ScriptCameraHost>(*mod.host).Camera();
    lua_pushboolean(L, camera && ScriptHostDomain<ScriptCameraHost>(*mod.host).SetCameraPosition(camera->x + dx, camera->y + dy));
    return 1;
}

int ApiCameraZoom(lua_State* L)
{
    const std::optional<CameraView> camera = ScriptHostDomain<ScriptCameraHost>(*Of(L).host).Camera();
    if (!camera) {
        lua_pushnil(L);
        return 1;
    }
    // 2 and 1 as integers, so they print as "2" and "1".
    const double scale = kZoomScales[std::clamp(camera->zoomLevel, 0, 2)];
    if (scale >= 1)
        lua_pushinteger(L, static_cast<lua_Integer>(scale));
    else
        lua_pushnumber(L, scale);
    return 1;
}

// The game has three zoom levels; the scale picks the nearest (on a log scale, so 1.4 is nearer 1 than 2).
int ApiCameraSetZoom(lua_State* L)
{
    const lua_Number scale = luaL_checknumber(L, 1);
    if (!(scale > 0)) return luaL_argerror(L, 1, "the zoom is a scale above 0");
    int best = 1;
    for (int level = 0; level < 3; ++level)
        if (std::fabs(std::log(scale / kZoomScales[level])) < std::fabs(std::log(scale / kZoomScales[best]))) best = level;
    lua_pushboolean(L, ScriptHostDomain<ScriptCameraHost>(*Of(L).host).SetZoomLevel(best));
    return 1;
}

int PushPoint(lua_State* L, const std::optional<ScreenPoint>& point)
{
    if (!point) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, point->x);
    lua_pushinteger(L, point->y);
    return 2;
}

// obl.camera.tile_to_screen(x, y): where the centre of the tile is in the game's image, at its terrain height and the camera's zoom.
int ApiCameraTileToScreen(lua_State* L)
{
    const int x = CheckCoordinate(L, 1), y = CheckCoordinate(L, 2);
    return PushPoint(L, ScriptHostDomain<ScriptCameraHost>(*Of(L).host).TileToScreen(x, y));
}

// obl.camera.screen_to_tile(x, y): the tile under that point of the image; nil off the map.
int ApiCameraScreenToTile(lua_State* L)
{
    const int x = CheckCoordinate(L, 1), y = CheckCoordinate(L, 2);
    return PushPoint(L, ScriptHostDomain<ScriptCameraHost>(*Of(L).host).ScreenToTile(x, y));
}

// obl.camera.tile_to_world(x, y): the centre of the tile in world coordinates, for calls that take a world point (for example
// send-staff); nil outside a world or off the map.
int ApiCameraTileToWorld(lua_State* L)
{
    const int x = CheckCoordinate(L, 1), y = CheckCoordinate(L, 2);
    const auto point = ScriptHostDomain<ScriptCameraHost>(*Of(L).host).TileToWorld(x, y);
    if (!point) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushnumber(L, point->x);
    lua_pushnumber(L, point->y);
    lua_pushnumber(L, point->z);
    return 3;
}

// obl.camera.object_to_screen(id): where the object stands in the image; nil when it is off the screen or gone.
int ApiCameraObjectToScreen(lua_State* L)
{
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 0 || id > static_cast<lua_Integer>(UINT32_MAX)) {
        lua_pushnil(L);
        return 1;
    }
    return PushPoint(L, ScriptHostDomain<ScriptCameraHost>(*Of(L).host).ObjectToScreen(static_cast<uint32_t>(id)));
}

void PushKeyList(lua_State* L, const std::vector<std::string>& keys)
{
    lua_createtable(L, static_cast<int>(keys.size()), 0);
    for (size_t i = 0; i < keys.size(); ++i) {
        lua_pushstring(L, keys[i].c_str());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
}

int ApiActionsList(lua_State* L)
{
    const std::vector<ActionInfo> actions = ScriptHostDomain<ScriptActionHost>(*Of(L).host).Actions();
    lua_createtable(L, static_cast<int>(actions.size()), 0);
    for (size_t i = 0; i < actions.size(); ++i) {
        lua_createtable(L, 0, 6);
        SetText(L, "name", actions[i].name);
        SetText(L, "label", actions[i].label);
        SetText(L, "mod", actions[i].mod);
        lua_pushboolean(L, actions[i].held);
        lua_setfield(L, -2, "held");
        PushKeyList(L, actions[i].keys);
        lua_setfield(L, -2, "keys");
        PushKeyList(L, actions[i].defaults);
        lua_setfield(L, -2, "defaults");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

// obl.actions.bind(name, keys): keys is a key name, a list of names, "none" or "default". Answers true, or false and the reason.
int ApiActionsBind(lua_State* L)
{
    const std::string name = luaL_checkstring(L, 1);
    std::string keys;
    if (lua_istable(L, 2)) {
        const lua_Integer count = luaL_len(L, 2);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, 2, i);
            if (lua_type(L, -1) != LUA_TSTRING) return luaL_error(L, "obl.actions.bind: a list of key names is expected");
            if (i > 1) keys += ", ";
            keys += lua_tostring(L, -1);
            lua_pop(L, 1);
        }
        if (keys.empty()) keys = "none";
    } else {
        keys = luaL_checkstring(L, 2);
    }
    const std::string error = ScriptHostDomain<ScriptActionHost>(*Of(L).host).BindAction(name, keys);
    lua_pushboolean(L, error.empty());
    if (error.empty()) return 1;
    lua_pushstring(L, error.c_str());
    return 2;
}

} // namespace

void RegisterInputBindings(lua_State* L)
{
    SetTable(L, "actions", {{"list", ApiActionsList}, {"bind", ApiActionsBind}});
    SetTable(L, "input",
            {{"click", ApiInputClick}, {"press", ApiInputPress}, {"release", ApiInputRelease}, {"move", ApiInputMove},
                    {"key_down", ApiInputKey<SyntheticInput::Kind::KeyDown>}, {"key_up", ApiInputKey<SyntheticInput::Kind::KeyUp>},
                    {"key_press", ApiInputKey<SyntheticInput::Kind::KeyPress>}, {"last_pointer", ApiInputLastPointer}});
    SetTable(L, "camera",
            {{"position", ApiCameraPosition}, {"set_position", ApiCameraSetPosition}, {"pan", ApiCameraPan}, {"zoom", ApiCameraZoom},
                    {"set_zoom", ApiCameraSetZoom}, {"tile_to_screen", ApiCameraTileToScreen}, {"screen_to_tile", ApiCameraScreenToTile},
                    {"tile_to_world", ApiCameraTileToWorld}, {"object_to_screen", ApiCameraObjectToScreen}});
}

} // namespace obl::mods
