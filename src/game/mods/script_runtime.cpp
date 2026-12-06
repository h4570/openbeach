#include "game/mods/script_runtime.h"

#include "game/mods/api_surface.gen.h"
#include "game/mods/script_runtime_internal.h"

#include "core/mod_names.h"
#include "formats/mod_pack.h"

#include <nlohmann/json.hpp>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace obl::mods {

namespace {

// The count hook runs every this many VM instructions; the budget is checked there.
constexpr int kInstructionSampleInterval = 1000;
// Lines one mod may log between Start and Stop; a script printing every frame would bury the log otherwise.
constexpr int kMaxLogLines = 200;
constexpr const char* kStoreFormat = "obl.mod_store";
// Frames obl.stats.fps averages over.
constexpr size_t kFpsFrames = 30;
constexpr const char* kPlatform =
#if defined(__EMSCRIPTEN__)
        "web";
#elif defined(__ANDROID__)
        "android";
#elif defined(_WIN32)
        "windows";
#elif defined(__APPLE__)
        "macos";
#else
        "linux";
#endif

// Explicit opt-in so debug and future engine commands stay private until they have a scripting contract.
constexpr std::string_view kCommands[] = {"set-paused", "resume-game", "set-game-speed", "place-building", "place-scenery", "paint-surface",
        "dozer", "demolish", "hire-staff", "dismiss-staff", "set-staff-wage", "copy-staff-wage", "set-staff-shift", "set-staff-work-area",
        "clear-staff-work-area", "send-staff", "send-staff-to", "set-cleaner-toilets", "set-cleaner-bins", "set-cleaner-litter",
        "set-mechanic-repair", "set-mechanic-vandals", "set-mechanic-water", "set-rep-guest-time", "set-security-harshness",
        "set-building-open", "call-repair", "call-cleaner", "set-price", "set-event-price", "set-beer", "set-beer-strength",
        "set-beer-price", "set-show", "set-repair-interval", "set-beach-open-policy", "mod-action", "set-object-param"};

constexpr std::string_view kOnStart = "on_start", kOnFrame = "on_frame", kOnInput = "on_input", kOnInputObserve = "on_input_observe",
                           kOnAction = "on_action", kOnSetting = "on_setting", kOnStop = "on_stop";
constexpr std::string_view kCallbacks[] = {kOnStart, kOnFrame, kOnInput, kOnInputObserve, kOnAction, kOnSetting, kOnStop};

constexpr ScriptCommandField kCommandFields[] = {
        {"set-paused", "paused", "paused", false},
        {"set-game-speed", "level", "level", false},
        {"place-building", "key", "key", false},
        {"place-building", "x", "x", false},
        {"place-building", "y", "y", false},
        {"place-building", "dir", "dir", false},
        {"place-scenery", "key", "key", false},
        {"place-scenery", "x", "x", false},
        {"place-scenery", "y", "y", false},
        {"place-scenery", "dir", "dir", false},
        {"paint-surface", "key", "key", false},
        {"paint-surface", "x", "x", false},
        {"paint-surface", "y", "y", false},
        {"dozer", "x", "x", false},
        {"dozer", "y", "y", false},
        {"demolish", "building", "object", false},
        {"demolish", "object", "object", true},
        {"hire-staff", "profession", "profession", false},
        {"hire-staff", "home", "home", false},
        {"dismiss-staff", "staff", "staff", false},
        {"set-staff-wage", "staff", "staff", false},
        {"set-staff-wage", "wage", "wage", false},
        {"copy-staff-wage", "staff", "staff", false},
        {"copy-staff-wage", "wage", "wage", false},
        {"set-staff-shift", "staff", "staff", false},
        {"set-staff-shift", "start", "start", false},
        {"set-staff-shift", "end", "end", false},
        {"set-staff-work-area", "staff", "staff", false},
        {"set-staff-work-area", "left", "left", false},
        {"set-staff-work-area", "top", "top", false},
        {"set-staff-work-area", "right", "right", false},
        {"set-staff-work-area", "bottom", "bottom", false},
        {"clear-staff-work-area", "staff", "staff", false},
        {"send-staff", "staff", "staff", false},
        {"send-staff", "x", "x", false},
        {"send-staff", "y", "y", false},
        {"send-staff", "z", "z", false},
        {"send-staff-to", "staff", "staff", false},
        {"send-staff-to", "target", "target", false},
        {"set-cleaner-toilets", "staff", "object", false},
        {"set-cleaner-toilets", "object", "object", true},
        {"set-cleaner-toilets", "value", "value", false},
        {"set-cleaner-bins", "staff", "object", false},
        {"set-cleaner-bins", "object", "object", true},
        {"set-cleaner-bins", "value", "value", false},
        {"set-cleaner-litter", "staff", "object", false},
        {"set-cleaner-litter", "object", "object", true},
        {"set-cleaner-litter", "value", "value", false},
        {"set-mechanic-repair", "staff", "object", false},
        {"set-mechanic-repair", "object", "object", true},
        {"set-mechanic-repair", "value", "value", false},
        {"set-mechanic-vandals", "staff", "object", false},
        {"set-mechanic-vandals", "object", "object", true},
        {"set-mechanic-vandals", "value", "value", false},
        {"set-mechanic-water", "staff", "object", false},
        {"set-mechanic-water", "object", "object", true},
        {"set-mechanic-water", "value", "value", false},
        {"set-rep-guest-time", "staff", "object", false},
        {"set-rep-guest-time", "object", "object", true},
        {"set-rep-guest-time", "value", "value", false},
        {"set-security-harshness", "staff", "object", false},
        {"set-security-harshness", "object", "object", true},
        {"set-security-harshness", "value", "value", false},
        {"set-building-open", "building", "building", false},
        {"set-building-open", "open", "open", false},
        {"call-repair", "building", "building", false},
        {"call-cleaner", "building", "building", false},
        {"set-price", "building", "building", false},
        {"set-price", "slot", "slot", false},
        {"set-price", "price", "price", false},
        {"set-event-price", "building", "building", false},
        {"set-event-price", "slot", "slot", false},
        {"set-event-price", "price", "price", false},
        {"set-beer", "building", "building", false},
        {"set-beer", "key", "key", false},
        {"set-beer-strength", "building", "object", false},
        {"set-beer-strength", "object", "object", true},
        {"set-beer-strength", "strength", "value", false},
        {"set-beer-strength", "value", "value", true},
        {"set-beer-price", "building", "object", false},
        {"set-beer-price", "object", "object", true},
        {"set-beer-price", "price", "value", false},
        {"set-beer-price", "value", "value", true},
        {"set-show", "building", "building", false},
        {"set-show", "slot", "slot", false},
        {"set-show", "key", "key", false},
        {"set-repair-interval", "building", "object", false},
        {"set-repair-interval", "object", "object", true},
        {"set-repair-interval", "interval", "value", false},
        {"set-repair-interval", "value", "value", true},
        {"set-beach-open-policy", "object", "object", false},
        {"set-beach-open-policy", "building", "object", true},
        {"set-beach-open-policy", "staff", "object", true},
        {"set-beach-open-policy", "value", "value", false},
        {"mod-action", "object", "object", false},
        {"mod-action", "text", "text", false},
        {"mod-action", "mod", "mod", false},
        {"mod-action", "action", "action", false},
        {"mod-action", "value", "value", false},
        {"set-object-param", "object", "object", false},
        {"set-object-param", "mod", "mod", false},
        {"set-object-param", "key", "key", false},
        {"set-object-param", "value", "value", false},
};

} // namespace

namespace {

using Mod = ScriptRuntime::Mod;

// The memory cap: an allocation that would take the state over it fails, which Lua reports as a memory error.
void* Allocate(void* data, void* block, size_t oldSize, size_t newSize)
{
    Mod& mod = *static_cast<Mod*>(data);
    const size_t old = block ? oldSize : 0; // without a block, oldSize names the kind of object
    if (newSize == 0) {
        mod.used -= old;
        std::free(block);
        return nullptr;
    }
    if (newSize > old && mod.used - old + newSize > mod.limits->memoryPerMod) return nullptr;
    void* grown = std::realloc(block, newSize);
    if (grown) mod.used = mod.used - old + newSize;
    return grown;
}

// The instruction budget. Once it is used up every further instruction fails, also one after a pcall that caught the first error,
// so a script cannot keep running by catching it.
void CountInstructions(lua_State* L, lua_Debug* ar)
{
    Mod& mod = Of(L);
    if (!mod.exhausted) {
        mod.counted += kInstructionSampleInterval;
        if (mod.counted <= mod.limits->instructionsPerCall) return;
        mod.exhausted = true;
    }
    lua_sethook(L, CountInstructions, LUA_MASKCOUNT, 1);
    lua_getinfo(L, "Sl", ar);
    std::string where = ar->currentline > 0 ? std::string(ar->short_src) + ":" + std::to_string(ar->currentline) + ": " : "";
    lua_pushstring(L,
            (where + "the instruction budget of " + std::to_string(mod.limits->instructionsPerCall) +
                    " per call is used up (an endless loop?)")
                    .c_str());
    lua_error(L);
}

void Log(Mod& mod, const std::string& text)
{
    if (mod.logLines > kMaxLogLines) return;
    if (++mod.logLines > kMaxLogLines)
        mod.host->Log("mod " + mod.id + ": more than " + std::to_string(kMaxLogLines) + " lines, the rest is dropped");
    else
        mod.host->Log("mod " + mod.id + ": " + text);
}

std::string JoinArguments(lua_State* L, const char* separator)
{
    std::string text;
    const int count = lua_gettop(L);
    for (int i = 1; i <= count; ++i) {
        size_t size = 0;
        const char* part = luaL_tolstring(L, i, &size);
        if (i > 1) text += separator;
        text.append(part, size);
        lua_pop(L, 1);
    }
    return text;
}

int Print(lua_State* L)
{
    Log(Of(L), JoinArguments(L, "\t"));
    return 0;
}

int ApiLog(lua_State* L)
{
    Log(Of(L), JoinArguments(L, " "));
    return 0;
}

// obl.command(name, fields): the command's text form built from the table, then the parser the replays use, so a script's command
// is checked exactly like a test script's `command` line.
std::string_view CanonicalCommandField(std::string_view command, std::string_view field)
{
    for (const ScriptCommandField& item : kCommandFields)
        if (item.command == command && item.name == field) return item.engineName;
    return field;
}

std::string_view CanonicalCommandString(const ScriptHost& host, std::string_view command, std::string_view field, std::string_view value)
{
    if (command == "hire-staff" && field == "profession" && !host.HasCustomStaff(value)) {
        constexpr std::pair<std::string_view, std::string_view> kProfessions[] = {{"cleaner", "Cleaner"}, {"builder", "Builder"},
                {"mechanic", "Mechanic"}, {"rep", "Rep"}, {"lifeguard", "Lifeguard"}, {"security", "SecurityGuard"}};
        for (const auto& [alias, canonical] : kProfessions)
            if (value == alias) return canonical;
    }
    return value;
}

int ApiCommand(lua_State* L)
{
    const std::string name = luaL_checkstring(L, 1);
    const auto& list = kCommands;
    if (std::find(std::begin(list), std::end(list), name) == std::end(list))
        return luaL_error(L, "obl.command: \"%s\" is not a command open to scripts", name.c_str());
    std::string text = name;
    if (!lua_isnoneornil(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        lua_pushnil(L);
        while (lua_next(L, 2) != 0) {
            size_t fieldLength = 0;
            const char* field = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &fieldLength) : nullptr;
            if (!field || !mod_names::IsId(std::string_view(field, fieldLength)))
                return luaL_error(L, "obl.command: \"%s\": expected a field id (lowercase letters, digits, _ and -)", name.c_str());
            const std::string_view canonicalField = CanonicalCommandField(name, std::string_view(field, fieldLength));
            std::string value;
            switch (lua_type(L, -1)) {
            case LUA_TBOOLEAN: value = lua_toboolean(L, -1) ? "1" : "0"; break;
            case LUA_TNUMBER:
                if (lua_isinteger(L, -1))
                    value = std::to_string(lua_tointeger(L, -1));
                else {
                    // An integral float (2.0) is written as an integer, so integer fields accept it.
                    const lua_Number number = lua_tonumber(L, -1);
                    lua_Integer whole = 0;
                    value = lua_numbertointeger(number, &whole) && static_cast<lua_Number>(whole) == number
                            ? std::to_string(whole)
                            : command::FormatFloat(static_cast<float>(number));
                }
                break;
            case LUA_TSTRING: {
                size_t size = 0;
                const char* bytes = lua_tolstring(L, -1, &size);
                value = command::EncodeString(CanonicalCommandString(*Of(L).host, name, canonicalField, std::string_view(bytes, size)));
                break;
            }
            default: return luaL_error(L, "obl.command: \"%s\": field %s is not a boolean, number or string", name.c_str(), field);
            }
            text += " " + std::string(canonicalField) + "=" + value;
            lua_pop(L, 1);
        }
    }
    std::string error;
    std::optional<command::Command> parsed = command::Parse(text, &error);
    if (!parsed) return luaL_error(L, "obl.command: %s", error.c_str());
    Of(L).host->SubmitCommand(std::move(*parsed));
    return 0;
}

// `e:consume()` in on_input: the event goes no further, to earlier mods or the game.
int EventConsume(lua_State* L)
{
    Of(L).consumed = true;
    return 0;
}

int ObservedConsume(lua_State* L)
{
    return luaL_error(L, "on_input_observe cannot consume an event; consume it in on_input");
}

// The `obl` table: the whole script API. RegisteredApi walks it, and the reference page lists the same names.
void RegisterApi(lua_State* L)
{
    lua_newtable(L);
    lua_pushinteger(L, mod_pack::kPresentationApi);
    lua_setfield(L, -2, "api");
    SetFunctions(L, {{"log", ApiLog}, {"command", ApiCommand}});
    RegisterGameBindings(L);
    RegisterStoreBindings(L);
    lua_pushstring(L, kPlatform);
    lua_setfield(L, -2, "platform");
    RegisterInputBindings(L);
    RegisterGuiBindings(L);
    lua_setglobal(L, "obl");
}

void RemoveField(lua_State* L, const char* table, const char* field)
{
    lua_getglobal(L, table);
    lua_pushnil(L);
    lua_setfield(L, -2, field);
    lua_pop(L, 1);
}

// The sandbox: only libraries without files, processes, the clock or code loading (cmake/lua.cmake does not even build io, os,
// package and debug), minus the functions of those that still reach outside or load bytecode.
int OpenSandbox(lua_State* L)
{
    const std::pair<const char*, lua_CFunction> libraries[] = {{LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine},
            {LUA_MATHLIBNAME, luaopen_math}, {LUA_STRLIBNAME, luaopen_string}, {LUA_TABLIBNAME, luaopen_table},
            {LUA_UTF8LIBNAME, luaopen_utf8}};
    for (const auto& [name, open] : libraries) {
        luaL_requiref(L, name, open, 1);
        lua_pop(L, 1);
    }
    for (const char* name : {"dofile", "loadfile", "load", "collectgarbage"}) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    RemoveField(L, LUA_STRLIBNAME, "dump");
    // math.random starts from a fixed seed instead of the clock, and randomseed() would read the clock again.
    lua_getglobal(L, LUA_MATHLIBNAME);
    lua_getfield(L, -1, "randomseed");
    lua_pushinteger(L, 0);
    lua_call(L, 1, 0);
    lua_pop(L, 1);
    RemoveField(L, LUA_MATHLIBNAME, "randomseed");
    lua_pushcfunction(L, Print);
    lua_setglobal(L, "print");
    RegisterApi(L);
    return 0;
}

struct LoadRequest {
    const std::string* text;
    const std::string* chunk;
    bool compileOnly;
};

// Text chunks only: a precompiled chunk could break the interpreter's memory safety.
int LoadAndRun(lua_State* L)
{
    const auto& request = *static_cast<const LoadRequest*>(lua_touserdata(L, 1));
    if (luaL_loadbufferx(L, request.text->data(), request.text->size(), request.chunk->c_str(), "t") != LUA_OK) return lua_error(L);
    if (!request.compileOnly) lua_call(L, 0, 0);
    return 0;
}

struct DispatchRequest {
    const char* function;
    float dt = 0;
    const InputEvent* event = nullptr;
    const char* setting = nullptr; // on_setting: the id of the changed setting
    const std::string* consumedBy = nullptr; // on_input_observe: the mod that consumed the event, empty when none did
    const std::string* action = nullptr; // on_action
};

void PushEvent(lua_State* L, const DispatchRequest& request)
{
    const InputEvent& e = *request.event;
    lua_createtable(L, 0, 8);
    SetText(L, "kind", e.kind);
    SetText(L, "phase", e.phase);
    if (!e.key.empty()) SetText(L, "key", e.key);
    if (!e.button.empty()) SetText(L, "button", e.button);
    if (e.kind == "text") {
        SetText(L, "name", e.name);
        SetText(L, "text", e.text);
    }
    if (e.kind == "mouse" || e.kind == "pointer" || e.kind == "wheel" || e.kind == "touch") {
        SetInteger(L, "x", e.x);
        SetInteger(L, "y", e.y);
    }
    if (e.kind == "touch") SetInteger(L, "finger", e.finger);
    if (e.kind == "wheel") SetNumber(L, "delta", e.delta);
    if (request.consumedBy) {
        if (!request.consumedBy->empty()) SetText(L, "consumed_by", *request.consumedBy);
        lua_pushcfunction(L, ObservedConsume);
    } else {
        lua_pushcfunction(L, EventConsume);
    }
    lua_setfield(L, -2, "consume");
}

// Calls the global `function` when the script defines one. Raw access, so a metatable on _G cannot run code outside the call.
int Dispatch(lua_State* L)
{
    const auto& request = *static_cast<const DispatchRequest*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
    lua_pushstring(L, request.function);
    lua_rawget(L, -2);
    if (!lua_isfunction(L, -1)) return 0;
    int args = 0;
    if (request.setting) {
        const Mod& mod = Of(L);
        lua_pushstring(L, request.setting);
        PushSetting(L, *FindSettingField(mod, request.setting), mod.settings.at(request.setting));
        args = 2;
    } else if (request.event) {
        PushEvent(L, request);
        args = 1;
    } else if (request.action) {
        lua_pushstring(L, request.action->c_str());
        args = 1;
    } else if (std::string_view(request.function) == kOnFrame) {
        lua_pushnumber(L, request.dt);
        args = 1;
    }
    lua_call(L, args, 0);
    return 0;
}

// Runs `function(L)` protected with a fresh budget; false with `error` when it failed or used up its budget.
bool Protected(Mod& mod, lua_CFunction function, void* data, std::string& error)
{
    lua_State* L = mod.L;
    mod.counted = 0;
    mod.exhausted = false;
    lua_sethook(L, CountInstructions, LUA_MASKCOUNT, kInstructionSampleInterval);
    lua_settop(L, 0);
    lua_pushcfunction(L, function);
    lua_pushlightuserdata(L, data);
    const int status = lua_pcall(L, 1, 0, 0);
    if (status == LUA_ERRMEM)
        error = "the memory cap of " + std::to_string(mod.limits->memoryPerMod) + " bytes is reached";
    else if (status != LUA_OK)
        error = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : std::string("an error that is not a string");
    else if (mod.exhausted) // caught by the script, but the budget is gone all the same
        error = "the instruction budget of " + std::to_string(mod.limits->instructionsPerCall) + " per call is used up";
    lua_settop(L, 0);
    return status == LUA_OK && !mod.exhausted;
}

void LoadStore(Mod& mod)
{
    std::ifstream in(mod.storeFile, std::ios::binary);
    if (!in) return;
    const nlohmann::json doc = nlohmann::json::parse(in, nullptr, false);
    const bool valid = doc.is_object() && doc.value("format", "") == kStoreFormat && doc.value("version", 0) == 1 &&
            doc.contains("values") && doc["values"].is_object();
    if (!valid) {
        mod.host->Log("mod " + mod.id + ": " + mod.storeFile.generic_string() + " is not a store; starting empty");
        return;
    }
    for (const auto& [key, value] : doc["values"].items())
        if (!key.empty() && key.size() <= kStoreKeyBytes && (value.is_boolean() || value.is_number() || value.is_string()))
            mod.store[key] = value;
}

// Reads the mod's settings from the host: the canonical text of a valid value, else the default. Returns the ids whose value changed.
std::vector<std::string> ReadSettings(Mod& mod)
{
    std::vector<std::string> changed;
    for (const auto& field : mod.fields) {
        const std::optional<std::string> text = mod.host->ReadSetting(mod.id, field.id);
        if (text && !settings_schema::Canonical(field, *text) && !mod.settings.count(field.id))
            mod.host->Log("mod " + mod.id + ": the setting " + field.id + " holds \"" + *text +
                    "\", which is not a value of it; using the default");
        const std::string value = settings_schema::ValueOrDefault(field, text);
        const auto old = mod.settings.find(field.id);
        if (old != mod.settings.end() && old->second != value) changed.push_back(field.id);
        mod.settings[field.id] = value;
    }
    return changed;
}

void WriteStore(Mod& mod)
{
    if (!mod.storeDirty || mod.storeFile.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(mod.storeFile.parent_path(), ec);
    std::ofstream out(mod.storeFile, std::ios::binary | std::ios::trunc);
    out << nlohmann::json{{"format", kStoreFormat}, {"version", 1}, {"values", mod.store}}.dump(1) << '\n';
    if (!out) mod.host->Log("mod " + mod.id + ": cannot write " + mod.storeFile.generic_string());
    mod.storeDirty = false;
}

void Close(Mod& mod)
{
    if (mod.L) lua_close(mod.L);
    mod.L = nullptr;
}

// The .lua files of `directory`/scripts/presentation in name order.
std::vector<std::filesystem::path> ScriptFiles(const std::filesystem::path& directory)
{
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory / mod_pack::kPresentationScripts, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (it->path().extension() == ".lua" && it->is_regular_file(fileError)) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

lua_State* NewState(Mod& mod)
{
    lua_State* L = lua_newstate(Allocate, &mod);
    if (L) *static_cast<Mod**>(lua_getextraspace(L)) = &mod;
    return L;
}

void CollectNames(lua_State* L, const std::string& prefix, std::vector<std::string>& names)
{
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            const std::string name = prefix + "." + lua_tostring(L, -2);
            if (lua_istable(L, -1))
                CollectNames(L, name, names);
            else
                names.push_back(name);
        }
        lua_pop(L, 1);
    }
}

int WalkApi(lua_State* L)
{
    auto& names = *static_cast<std::vector<std::string>*>(lua_touserdata(L, 1));
    OpenSandbox(L);
    lua_getglobal(L, "obl");
    CollectNames(L, "obl", names);
    return 0;
}

} // namespace

const settings_schema::Field* FindSettingField(const ScriptRuntime::Mod& mod, const std::string& id)
{
    const auto it = std::find_if(mod.fields.begin(), mod.fields.end(), [&](const auto& field) { return field.id == id; });
    return it == mod.fields.end() ? nullptr : &*it;
}

// A setting as a script sees it: a toggle is a boolean, a choice its option's value (a string), a number a Lua integer when every
// value of the setting is whole, else a float.
void PushSetting(lua_State* L, const settings_schema::Field& field, const std::string& value)
{
    switch (field.kind) {
    case settings_schema::Kind::Toggle: lua_pushboolean(L, settings_schema::IsOn(value)); break;
    case settings_schema::Kind::Choice: lua_pushlstring(L, value.data(), value.size()); break;
    case settings_schema::Kind::Number:
        if (settings_schema::IsWhole(field))
            lua_pushinteger(L, static_cast<lua_Integer>(std::strtod(value.c_str(), nullptr)));
        else
            lua_pushnumber(L, std::strtod(value.c_str(), nullptr));
        break;
    }
}

ScriptRuntime::ScriptRuntime(ScriptHost& host, ScriptLimits limits) : m_host(host), m_limits(limits) {}

ScriptRuntime::~ScriptRuntime()
{
    Stop();
}

void ScriptRuntime::SwitchOff(Mod& mod, const std::string& why)
{
    mod.running = false;
    m_host.ReleaseSyntheticKeys(mod.id);
    const std::string message = "mod \"" + mod.id + "\" is switched off: " + why;
    m_host.Log("presentation scripts: " + message);
    m_failures.push_back(message);
    WriteStore(mod);
    Close(mod);
}

void ScriptRuntime::Start(std::span<const ScriptMod> mods, bool checking)
{
    Stop();
    m_failures.clear();
    for (const ScriptMod& source : mods) {
        const std::vector<std::filesystem::path> files = ScriptFiles(source.directory);
        if (files.empty()) continue;
        auto mod = std::make_unique<Mod>();
        mod->host = &m_host;
        mod->limits = &m_limits;
        mod->id = source.id;
        mod->directory = source.directory;
        if (!checking) mod->storeFile = source.storeFile;
        mod->fields = source.settings;
        ReadSettings(*mod);
        mod->takesOver = source.takesOver;
        mod->frameTimes = &m_frameTimes;
        LoadStore(*mod);
        Mod& m = *m_mods.emplace_back(std::move(mod));
        m.L = NewState(m);
        std::string error;
        if (!m.L || !Protected(m, OpenSandbox, nullptr, error)) {
            SwitchOff(m, m.L ? error : "no memory for the interpreter");
            continue;
        }
        m.running = true;
        for (const auto& file : files) {
            const std::string chunk = "@" + file.lexically_relative(source.directory).generic_string();
            std::ifstream in(file, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            LoadRequest request{&text, &chunk, !m.running};
            if (!in.good() && !in.eof())
                error = chunk.substr(1) + ": cannot be read";
            else if (Protected(m, LoadAndRun, &request, error))
                continue;
            if (!checking) {
                SwitchOff(m, error);
                break;
            }
            m.running = false;
            m_failures.push_back("mod \"" + m.id + "\" (" + chunk.substr(1) + "): " + error);
        }
        if (m.running) m_host.Log("presentation scripts: mod \"" + m.id + "\" loaded " + std::to_string(files.size()) + " file(s)");
    }
    CallAll(false, DispatchRequest{kOnStart.data()});
}

template<class Request> void ScriptRuntime::CallAll(bool reverse, const Request& request)
{
    const auto run = [&](Mod& mod) {
        if (!mod.running) return;
        std::string error;
        DispatchRequest copy = request;
        if (!Protected(mod, Dispatch, &copy, error)) SwitchOff(mod, error);
    };
    if (reverse)
        for (auto it = m_mods.rbegin(); it != m_mods.rend(); ++it) run(**it);
    else
        for (auto& mod : m_mods) run(*mod);
}

void ScriptRuntime::Frame(float dt)
{
    m_frameTimes.push_back(dt);
    if (m_frameTimes.size() > kFpsFrames) m_frameTimes.erase(m_frameTimes.begin());
    for (auto& mod : m_mods) {
        mod->overlayOps = 0;
        mod->worldLayer = false;
    }
    DispatchRequest request{kOnFrame.data()};
    request.dt = dt;
    CallAll(false, request);
}

std::string ScriptRuntime::Input(const InputEvent& event)
{
    // The owner of the event's area gets every event of it, before the cooperative order.
    const std::string_view area = event.kind == "touch"        ? "input.touch"
            : event.kind == "mouse" || event.kind == "pointer" ? "input.mouse_drag"
                                                               : "";
    const std::string owner = area.empty() ? std::string() : AreaOwner(area);
    std::vector<Mod*> order;
    for (auto it = m_mods.rbegin(); it != m_mods.rend(); ++it)
        if ((*it)->id == owner)
            order.insert(order.begin(), it->get());
        else
            order.push_back(it->get());
    std::string consumedBy;
    DispatchRequest request{kOnInput.data()};
    request.event = &event;
    for (Mod* mod : order) {
        if (!mod->running) continue;
        mod->consumed = false;
        std::string error;
        if (!Protected(*mod, Dispatch, &request, error)) {
            SwitchOff(*mod, error);
            continue;
        }
        if (mod->consumed) {
            consumedBy = mod->id;
            break;
        }
    }
    DispatchRequest observe{kOnInputObserve.data()};
    observe.event = &event;
    observe.consumedBy = &consumedBy;
    CallAll(true, observe);
    return consumedBy;
}

void ScriptRuntime::Action(std::string_view modId, std::string_view event)
{
    const std::string text(event);
    DispatchRequest request{kOnAction.data()};
    request.action = &text;
    for (auto& mod : m_mods) {
        if (!mod->running || mod->id != modId) continue;
        std::string error;
        if (!Protected(*mod, Dispatch, &request, error)) SwitchOff(*mod, error);
    }
}

void ScriptRuntime::TextConfirmed(std::string_view modId, std::string_view name, std::string_view text)
{
    InputEvent event;
    event.kind = "text";
    event.phase = "confirm";
    event.name = std::string(name);
    event.text = std::string(text);
    // The confirm is an input event like the others: only the field's own mod gets on_input, but consume() and the observing mods
    // work as they do for a click or a key.
    std::string consumedBy;
    DispatchRequest request{kOnInput.data()};
    request.event = &event;
    for (auto& mod : m_mods) {
        if (!mod->running || mod->id != modId) continue;
        mod->consumed = false;
        std::string error;
        if (!Protected(*mod, Dispatch, &request, error))
            SwitchOff(*mod, error);
        else if (mod->consumed)
            consumedBy = mod->id;
    }
    DispatchRequest observe{kOnInputObserve.data()};
    observe.event = &event;
    observe.consumedBy = &consumedBy;
    CallAll(true, observe);
}

void ScriptRuntime::SettingsChanged()
{
    for (auto& mod : m_mods) {
        if (!mod->running) continue;
        for (const std::string& id : ReadSettings(*mod)) {
            if (!mod->running) break;
            DispatchRequest request{kOnSetting.data()};
            request.setting = id.c_str();
            std::string error;
            if (!Protected(*mod, Dispatch, &request, error)) SwitchOff(*mod, error);
        }
    }
}

void ScriptRuntime::Stop()
{
    CallAll(true, DispatchRequest{kOnStop.data()});
    for (auto& mod : m_mods) {
        WriteStore(*mod);
        Close(*mod);
    }
    m_mods.clear();
}

std::vector<std::string> ScriptRuntime::RunningMods() const
{
    std::vector<std::string> ids;
    for (const auto& mod : m_mods)
        if (mod->running) ids.push_back(mod->id);
    return ids;
}

std::string ScriptRuntime::AreaOwner(std::string_view area) const
{
    for (auto it = m_mods.rbegin(); it != m_mods.rend(); ++it) {
        const Mod& mod = **it;
        if (mod.running && std::find(mod.takesOver.begin(), mod.takesOver.end(), area) != mod.takesOver.end()) return mod.id;
    }
    return {};
}

std::span<const std::string_view> ScriptCommands()
{
    return kCommands;
}

std::span<const ScriptCommandField> ScriptCommandFields()
{
    return kCommandFields;
}

std::span<const std::string_view> ScriptCallbacks()
{
    return kCallbacks;
}

std::vector<std::string> RegisteredApi()
{
    ScriptLimits limits;
    std::vector<float> frameTimes;
    Mod mod;
    mod.limits = &limits;
    mod.frameTimes = &frameTimes;
    mod.id = "api";
    std::vector<std::string> names;
    if (lua_State* L = NewState(mod)) {
        mod.L = L;
        lua_pushcfunction(L, WalkApi);
        lua_pushlightuserdata(L, &names);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) names.clear();
        lua_close(L);
    }
    std::sort(names.begin(), names.end());
    return names;
}

namespace {

struct ModSourceFile {
    std::filesystem::path relative;
    std::string lowered;
};

std::string LowerAscii(std::string text)
{
    for (char& c : text) {
        const unsigned char value = static_cast<unsigned char>(c);
        if (value >= 'A' && value <= 'Z') c = static_cast<char>(value + ('a' - 'A'));
    }
    return text;
}

bool IsNameByte(char value)
{
    const unsigned char c = static_cast<unsigned char>(value);
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool ContainsName(std::string_view text, std::string_view name)
{
    size_t at = 0;
    while ((at = text.find(name, at)) != std::string_view::npos) {
        const size_t after = at + name.size();
        const bool left = at == 0 || !IsNameByte(text[at - 1]);
        const bool right = after == text.size() || !IsNameByte(text[after]);
        if (left && right) return true;
        ++at;
    }
    return false;
}

bool IsWorldFile(const ModSourceFile& file)
{
    return file.relative.extension() == ".wsc";
}

// The world value prefixes that take a numeric index (Random100, Var0). Their name is a prefix of longer identifiers too
// (`RandomInt`, `DamageRandomBuildings`), so the scan needs the digit after it.
bool IsNumericValuePrefix(std::string_view name)
{
    static constexpr std::string_view kPrefixes[] = {"randdword", "random", "flag", "var", "scenarioobj"};
    for (std::string_view prefix : kPrefixes)
        if (name == prefix) return true;
    return false;
}

bool ContainsNumericValuePrefix(std::string_view text, std::string_view name)
{
    size_t at = 0;
    while ((at = text.find(name, at)) != std::string_view::npos) {
        const size_t after = at + name.size();
        const bool left = at == 0 || !IsNameByte(text[at - 1]);
        const bool digit = after < text.size() && text[after] >= '0' && text[after] <= '9';
        if (left && digit) return true;
        ++at;
    }
    return false;
}

bool IsObjectFile(const ModSourceFile& file)
{
    return file.relative.extension() == ".obs";
}

bool IsLuaFile(const ModSourceFile& file)
{
    return file.relative.extension() == ".lua";
}

bool IsGuiFile(const ModSourceFile& file)
{
    const auto parent = file.relative.parent_path().generic_string();
    return parent == "gui" || parent.starts_with("gui/");
}

bool UsesSurfaceName(const ApiSurfaceEntry& entry, const ModSourceFile& file, std::string_view lowered)
{
    const std::string group(entry.group);
    const std::string name = LowerAscii(std::string(entry.name));
    if (group == "lua.api") return IsLuaFile(file) && ContainsName(lowered, name);
    if (group == "lua.callback") {
        if (!IsLuaFile(file)) return false;
        return ContainsName(lowered, "function " + name) || ContainsName(lowered, name + " = function");
    }
    if (group == "lua.command") return IsLuaFile(file) && ContainsName(lowered, "obl.command") && ContainsName(lowered, name);
    if (group == "lua.command_field") {
        if (!IsLuaFile(file) || !ContainsName(lowered, "obl.command")) return false;
        const size_t separator = name.find('.');
        return separator != std::string::npos && ContainsName(lowered, name.substr(0, separator)) &&
                ContainsName(lowered, name.substr(separator + 1));
    }
    if (group == "world.function") return IsWorldFile(file) && ContainsName(lowered, "function " + name);
    if (group == "world.event") return IsWorldFile(file) && ContainsName(lowered, "onevent " + name);
    if (group == "world.value") return IsWorldFile(file) && ContainsName(lowered, name);
    if (group == "world.value_prefix") {
        if (!IsWorldFile(file)) return false;
        return IsNumericValuePrefix(name) ? ContainsNumericValuePrefix(lowered, name) : lowered.find(name) != std::string_view::npos;
    }
    if (group == "world.kind_alias") {
        if (!IsWorldFile(file)) return false;
        const size_t separator = name.find('.');
        return separator != std::string::npos && ContainsName(lowered, name.substr(separator + 1));
    }
    if (group == "object.function") return IsObjectFile(file) && ContainsName(lowered, "function " + name);
    if (group == "object.value") return IsObjectFile(file) && ContainsName(lowered, name);
    if (group == "manifest.field") return file.relative.filename() == "mod.json" && ContainsName(lowered, "\"" + name + "\"");
    if (group == "gui.operation") return IsGuiFile(file) && ContainsName(lowered, "\"op\"") && ContainsName(lowered, name);
    if (group == "gui.control") return IsGuiFile(file) && ContainsName(lowered, name);
    if (group == "gui.reference_prefix") return IsGuiFile(file) && lowered.find(name) != std::string_view::npos;
    if (group == "takeover.area") {
        if (file.relative.filename() != "mod.json") return false;
        if (name == "action.*") return ContainsName(lowered, "takes_over") && lowered.find("action.") != std::string_view::npos;
        return ContainsName(lowered, name);
    }
    if (group == "data.format")
        return file.relative.extension() == ".json" && ContainsName(lowered, "\"format\"") && ContainsName(lowered, name);
    return false;
}

} // namespace

std::vector<ApiSurfaceUse> FindApiSurfaceUses(const std::filesystem::path& directory)
{
    std::vector<ModSourceFile> files;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (!it->is_regular_file(fileError)) continue;
        const auto relative = it->path().lexically_relative(directory);
        const std::string extension = relative.extension().string();
        if (extension != ".lua" && extension != ".wsc" && extension != ".obs" && extension != ".json") continue;
        const uintmax_t size = it->file_size(fileError);
        if (fileError || size > (4u << 20)) continue;
        std::ifstream input(it->path(), std::ios::binary);
        if (!input) continue;
        files.push_back({relative, LowerAscii(std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>()))});
    }

    std::vector<ApiSurfaceUse> uses;
    for (const ApiSurfaceEntry& entry : kApiSurfaceEntries) {
        bool found = false;
        for (const ModSourceFile& file : files) {
            if (UsesSurfaceName(entry, file, file.lowered)) {
                found = true;
                break;
            }
        }
        if (found)
            uses.push_back({std::string(entry.group), std::string(entry.name), std::string(entry.stability), entry.deprecated,
                    std::string(entry.replacement)});
    }
    return uses;
}

} // namespace obl::mods
