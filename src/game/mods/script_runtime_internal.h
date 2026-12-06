#pragma once

// The state and Lua helpers shared by the script runtime's core (script_runtime.cpp) and its per-domain binding modules
// (script_runtime_game.cpp, script_runtime_gui.cpp, script_runtime_input.cpp, script_runtime_store.cpp). Every mod's state is
// kept in the extra space of its Lua state, so a binding reaches the mod through Of.
//
// Lua is compiled as C++ (cmake/lua.cmake), so its headers are included without lua.hpp's extern "C": a Lua error is a C++
// exception that unwinds the frames of the functions.

#include "game/mods/script_runtime.h"

#include "core/settings_schema.h"

#include "lauxlib.h"
#include "lua.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace obl::mods {

// Coordinates beyond this are refused as an error in the script rather than drawn or clicked somewhere far away.
inline constexpr double kMaxCoordinate = 1 << 20;

// One mod whose scripts run: its sandbox and the state the runtime and the Lua bindings keep for it.
struct ScriptRuntime::Mod {
    ScriptHost* host = nullptr;
    const ScriptLimits* limits = nullptr;
    std::string id;
    std::filesystem::path directory;
    std::filesystem::path storeFile;
    std::map<std::string, std::filesystem::path> overlayImages;
    lua_State* L = nullptr;
    size_t used = 0; // bytes the state holds now
    uint64_t counted = 0; // instructions of the current call, in kInstructionSampleInterval steps
    bool exhausted = false; // the current call used up its budget
    bool running = false;
    int logLines = 0;
    nlohmann::json store = nlohmann::json::object();
    bool storeDirty = false;
    std::vector<settings_schema::Field> fields;
    std::map<std::string, std::string> settings; // setting id -> canonical value, as of the last read
    std::vector<std::string> takesOver;
    bool consumed = false; // the event of the current on_input call was consumed
    int overlayOps = 0; // drawing calls since the frame began
    bool worldLayer = false; // obl.overlay.set_layer: the layer the next screen-space drawing calls go to
    const std::vector<float>* frameTimes = nullptr;
};

// The mod whose state `L` belongs to; the runtime keeps the pointer in the state's extra space.
inline ScriptRuntime::Mod& Of(lua_State* L)
{
    return **static_cast<ScriptRuntime::Mod**>(lua_getextraspace(L));
}

// Field setters for the tables the bindings build, so each binding does not hand-roll lua_push* + lua_setfield.
inline void SetInteger(lua_State* L, const char* field, lua_Integer value)
{
    lua_pushinteger(L, value);
    lua_setfield(L, -2, field);
}

inline void SetNumber(lua_State* L, const char* field, lua_Number value)
{
    lua_pushnumber(L, value);
    lua_setfield(L, -2, field);
}

inline void SetText(lua_State* L, const char* field, const std::string& value)
{
    lua_pushstring(L, value.c_str());
    lua_setfield(L, -2, field);
}

// Registers `functions` on the table at the top of the stack.
inline void SetFunctions(lua_State* L, std::initializer_list<std::pair<const char*, lua_CFunction>> functions)
{
    for (const auto& [name, function] : functions) {
        lua_pushcfunction(L, function);
        lua_setfield(L, -2, name);
    }
}

// Builds the table `name` with `functions` on the table at the top of the stack.
inline void SetTable(lua_State* L, const char* name, std::initializer_list<std::pair<const char*, lua_CFunction>> functions)
{
    lua_newtable(L);
    SetFunctions(L, functions);
    lua_setfield(L, -2, name);
}

// A coordinate argument: any number, rounded down, so `e.x / 2` works as well as an integer.
inline int CheckCoordinate(lua_State* L, int index)
{
    const lua_Number value = luaL_checknumber(L, index);
    if (!(std::fabs(value) <= kMaxCoordinate)) luaL_argerror(L, index, "a coordinate out of range");
    return static_cast<int>(std::floor(value));
}

// The mod's declared setting `id`, or null when it declares none.
const settings_schema::Field* FindSettingField(const ScriptRuntime::Mod& mod, const std::string& id);

// A setting as a script sees it: a toggle is a boolean, a choice its option's value (a string), a number a Lua integer when every
// value of the setting is whole, else a float. Shared with on_setting, which passes the changed value the same way.
void PushSetting(lua_State* L, const settings_schema::Field& field, const std::string& value);

// Registers the `obl` tables of one domain on the table at the top of the stack. RegisterApi calls each in turn.
void RegisterGameBindings(lua_State* L);
void RegisterCommandBindings(lua_State* L);
void RegisterGuiBindings(lua_State* L);
void RegisterInputBindings(lua_State* L);
void RegisterStoreBindings(lua_State* L);

} // namespace obl::mods
