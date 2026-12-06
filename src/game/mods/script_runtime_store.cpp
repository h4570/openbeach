#include "game/mods/script_runtime_internal.h"

#include "game/mods/game_store.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace obl::mods {

namespace {

using Mod = ScriptRuntime::Mod;

size_t StoreSize(const nlohmann::json& store)
{
    size_t size = 0;
    for (const auto& [key, value] : store.items())
        size += key.size() + (value.is_string() ? value.get_ref<const std::string&>().size() : 8);
    return size;
}

std::string StoreKey(lua_State* L, const char* api)
{
    size_t size = 0;
    const char* key = luaL_checklstring(L, 1, &size);
    if (size == 0 || size > kStoreKeyBytes) luaL_error(L, "%s: a key is 1 to %d bytes", api, static_cast<int>(kStoreKeyBytes));
    return std::string(key, size);
}

void PushStoreValue(lua_State* L, const nlohmann::json& value)
{
    if (value.is_boolean())
        lua_pushboolean(L, value.get<bool>());
    else if (value.is_number_integer())
        lua_pushinteger(L, value.get<lua_Integer>());
    else if (value.is_number())
        lua_pushnumber(L, value.get<lua_Number>());
    else {
        const auto& s = value.get_ref<const std::string&>();
        lua_pushlstring(L, s.data(), s.size());
    }
}

void PushStoreEntry(lua_State* L, const nlohmann::json& values, const std::string& key)
{
    const auto it = values.find(key);
    if (it == values.end())
        lua_pushnil(L);
    else
        PushStoreValue(L, *it);
}

// Stores the Lua value at `index` as `key` of `values`; nil removes the key. A wrong type or an oversized store is a Lua error
// naming `api`, so both stores answer their errors the same way.
void SetStoreValue(lua_State* L, int index, nlohmann::json& values, const std::string& key, size_t maxBytes, const char* api)
{
    nlohmann::json value;
    switch (lua_type(L, index)) {
    case LUA_TNIL:
    case LUA_TNONE: values.erase(key); return;
    case LUA_TBOOLEAN: value = static_cast<bool>(lua_toboolean(L, index)); break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, index))
            value = static_cast<int64_t>(lua_tointeger(L, index));
        else
            value = static_cast<double>(lua_tonumber(L, index));
        break;
    case LUA_TSTRING: {
        size_t size = 0;
        const char* bytes = lua_tolstring(L, index, &size);
        value = std::string(bytes, size);
        break;
    }
    default: luaL_error(L, "%s: a value is nil, a boolean, a number or a string", api); return;
    }
    values[key] = std::move(value);
    if (StoreSize(values) > maxBytes) luaL_error(L, "%s: the store would exceed %d bytes", api, static_cast<int>(maxBytes));
}

int ApiStoreGet(lua_State* L)
{
    const std::string key = StoreKey(L, "obl.store");
    PushStoreEntry(L, Of(L).store, key);
    return 1;
}

int ApiStoreSet(lua_State* L)
{
    const std::string key = StoreKey(L, "obl.store");
    Mod& mod = Of(L);
    nlohmann::json changed = mod.store;
    SetStoreValue(L, 2, changed, key, mod.limits->storeBytes, "obl.store");
    mod.store = std::move(changed);
    mod.storeDirty = true;
    return 0;
}

int ApiGameStoreGet(lua_State* L)
{
    const std::string key = StoreKey(L, "obl.game_store");
    const Mod& mod = Of(L);
    GameStore* store = ScriptHostDomain<ScriptStoreHost>(*mod.host).GameStoreValues();
    if (!store) {
        lua_pushnil(L);
        return 1;
    }
    const nlohmann::json* values = store->Find(mod.id);
    if (!values) {
        lua_pushnil(L);
        return 1;
    }
    PushStoreEntry(L, *values, key);
    return 1;
}

// obl.game_store.set(key, value): true when the value was stored or removed, false outside a world (there is no game store).
int ApiGameStoreSet(lua_State* L)
{
    const std::string key = StoreKey(L, "obl.game_store");
    Mod& mod = Of(L);
    GameStore* store = ScriptHostDomain<ScriptStoreHost>(*mod.host).GameStoreValues();
    if (!store) {
        lua_pushboolean(L, false);
        return 1;
    }
    const nlohmann::json* found = store->Find(mod.id);
    nlohmann::json values = found ? *found : nlohmann::json::object();
    SetStoreValue(L, 2, values, key, mod.limits->storeBytes, "obl.game_store");
    store->Set(mod.id, std::move(values));
    lua_pushboolean(L, true);
    return 1;
}

// obl.settings.get(id): the mod's own setting, the player's value or the default; an id the mod did not declare is an error.
int ApiSettingsGet(lua_State* L)
{
    const std::string id = luaL_checkstring(L, 1);
    const Mod& mod = Of(L);
    const settings_schema::Field* field = FindSettingField(mod, id);
    if (!field) return luaL_error(L, "obl.settings.get: \"%s\" is not a setting this mod declares in mod.json", id.c_str());
    PushSetting(L, *field, mod.settings.at(id));
    return 1;
}

const char* MusicModeName(MusicMode mode)
{
    switch (mode) {
    case MusicMode::Auto: return "auto";
    case MusicMode::Day: return "day";
    case MusicMode::Night: return "night";
    }
    return "auto";
}

int ApiMusicCurrent(lua_State* L)
{
    MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music();
    const std::optional<MusicState> state = music ? music->Current() : std::nullopt;
    if (!state) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 3);
    SetText(L, "track", state->track);
    lua_pushboolean(L, state->playing);
    lua_setfield(L, -2, "playing");
    SetText(L, "mode", MusicModeName(state->mode));
    return 1;
}

int ApiMusicTracks(lua_State* L)
{
    MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music();
    const std::vector<MusicTrack> tracks = music ? music->Tracks() : std::vector<MusicTrack>{};
    lua_createtable(L, static_cast<int>(tracks.size()), 0);
    for (size_t i = 0; i < tracks.size(); ++i) {
        lua_createtable(L, 0, 2);
        SetText(L, "name", tracks[i].name);
        SetText(L, "mode", MusicModeName(tracks[i].mode));
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

int ApiMusicNext(lua_State* L)
{
    if (MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music()) music->Next();
    return 0;
}

int ApiMusicPrevious(lua_State* L)
{
    if (MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music()) music->Previous();
    return 0;
}

int ApiMusicPlay(lua_State* L)
{
    if (lua_type(L, 1) != LUA_TSTRING) return luaL_error(L, "obl.music.play: track name must be a string");
    size_t size = 0;
    const char* text = lua_tolstring(L, 1, &size);
    if (size == 0) return luaL_error(L, "obl.music.play: track name must not be empty");
    MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music();
    if (!music) {
        lua_pushboolean(L, false);
        return 1;
    }
    const std::string_view name(text, size);
    const std::vector<MusicTrack> tracks = music->Tracks();
    const size_t matches =
            static_cast<size_t>(std::count_if(tracks.begin(), tracks.end(), [&](const MusicTrack& track) { return track.name == name; }));
    if (matches != 1) {
        lua_pushboolean(L, false);
        return 1;
    }
    music->Play(name);
    lua_pushboolean(L, true);
    return 1;
}

int ApiMusicSetMode(lua_State* L)
{
    if (lua_type(L, 1) != LUA_TSTRING) return luaL_error(L, "obl.music.set_mode: mode must be \"auto\", \"day\" or \"night\"");
    size_t size = 0;
    const char* text = lua_tolstring(L, 1, &size);
    const std::string_view name(text, size);
    MusicMode mode;
    if (name == "auto")
        mode = MusicMode::Auto;
    else if (name == "day")
        mode = MusicMode::Day;
    else if (name == "night")
        mode = MusicMode::Night;
    else
        return luaL_error(L, "obl.music.set_mode: mode must be \"auto\", \"day\" or \"night\"");
    if (MusicControl* music = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Music()) music->SetMode(mode);
    return 0;
}

// obl.sound.play(name): a one-shot sound of the pack or an active mod, by its sample name (the file name without ".wav").
int ApiSoundPlay(lua_State* L)
{
    if (lua_type(L, 1) != LUA_TSTRING) return luaL_error(L, "obl.sound.play: sound name must be a string");
    size_t size = 0;
    const char* text = lua_tolstring(L, 1, &size);
    if (size == 0) return luaL_error(L, "obl.sound.play: sound name must not be empty");
    SoundControl* sound = ScriptHostDomain<ScriptAudioHost>(*Of(L).host).Sound();
    if (!sound) return 0;
    const std::string_view name(text, size);
    if (!sound->Has(name)) return luaL_error(L, "obl.sound.play: no sound named \"%s\"", text);
    sound->Play(name);
    return 0;
}

} // namespace

void RegisterStoreBindings(lua_State* L)
{
    SetTable(L, "store", {{"get", ApiStoreGet}, {"set", ApiStoreSet}});
    SetTable(L, "game_store", {{"get", ApiGameStoreGet}, {"set", ApiGameStoreSet}});
    SetTable(L, "settings", {{"get", ApiSettingsGet}});
    SetTable(L, "music",
            {{"current", ApiMusicCurrent}, {"tracks", ApiMusicTracks}, {"next", ApiMusicNext}, {"previous", ApiMusicPrevious},
                    {"play", ApiMusicPlay}, {"set_mode", ApiMusicSetMode}});
    SetTable(L, "sound", {{"play", ApiSoundPlay}});
}

} // namespace obl::mods
