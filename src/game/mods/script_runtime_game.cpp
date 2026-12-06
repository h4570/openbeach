#include "game/mods/script_runtime_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace obl::mods {

namespace {

using Mod = ScriptRuntime::Mod;

int ApiInWorld(lua_State* L)
{
    lua_pushboolean(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).InWorld());
    return 1;
}

void PushObject(lua_State* L, const ObjectInfo& object)
{
    lua_createtable(L, 0, 6);
    SetInteger(L, "id", object.id);
    SetText(L, "kind", object.kind);
    if (!object.key.empty()) SetText(L, "key", object.key);
    SetInteger(L, "x", object.x);
    SetInteger(L, "y", object.y);
    SetInteger(L, "state", object.state);
}

int ApiGameState(lua_State* L)
{
    const GameSnapshot* game = ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).Snapshot();
    if (!game) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 8);
    SetNumber(L, "money", game->money);
    SetInteger(L, "day", game->day);
    SetNumber(L, "hour", game->hour);
    SetInteger(L, "speed", game->speedLevel);
    lua_pushboolean(L, game->paused);
    lua_setfield(L, -2, "paused");
    SetText(L, "weather", game->weather);
    SetInteger(L, "guests", game->guests);
    SetNumber(L, "mood", game->mood);
    return 1;
}

int ApiGameBuildings(lua_State* L)
{
    const GameSnapshot* game = ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).Snapshot();
    if (!game) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, static_cast<int>(game->buildings.size()), 0);
    for (size_t i = 0; i < game->buildings.size(); ++i) {
        PushObject(L, game->buildings[i]);
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

int PushOptionalObject(lua_State* L, const std::optional<ObjectInfo> GameSnapshot::* field)
{
    const GameSnapshot* game = ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).Snapshot();
    if (!game || !(game->*field)) {
        lua_pushnil(L);
        return 1;
    }
    PushObject(L, *(game->*field));
    return 1;
}

int ApiGameSelected(lua_State* L)
{
    return PushOptionalObject(L, &GameSnapshot::selected);
}

int ApiGameHovered(lua_State* L)
{
    return PushOptionalObject(L, &GameSnapshot::hovered);
}

// A host answer as a Lua value: nil, boolean, number, string, list (1-based) or table.
void PushData(lua_State* L, const ScriptData& data)
{
    switch (data.kind) {
    case ScriptData::Kind::Nil: lua_pushnil(L); break;
    case ScriptData::Kind::Bool: lua_pushboolean(L, data.flag); break;
    case ScriptData::Kind::Number:
        // A whole number is a Lua integer (ids, counts, hours), so it prints as `7` and not `7.0`.
        if (std::floor(data.number) == data.number && std::fabs(data.number) < 9e15)
            lua_pushinteger(L, static_cast<lua_Integer>(data.number));
        else
            lua_pushnumber(L, data.number);
        break;
    case ScriptData::Kind::Text: lua_pushlstring(L, data.text.data(), data.text.size()); break;
    case ScriptData::Kind::List:
        lua_createtable(L, static_cast<int>(data.items.size()), 0);
        for (size_t i = 0; i < data.items.size(); ++i) {
            PushData(L, data.items[i]);
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        break;
    case ScriptData::Kind::Map:
        lua_createtable(L, 0, static_cast<int>(data.fields.size()));
        for (const auto& [name, value] : data.fields) {
            PushData(L, value);
            lua_setfield(L, -2, name.c_str());
        }
        break;
    }
}

int ApiGameFinances(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryFinances());
    return 1;
}

int ApiGameResort(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryResort());
    return 1;
}

int ApiGameBuilding(lua_State* L)
{
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 0 || id > UINT32_MAX)
        lua_pushnil(L);
    else
        PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryBuilding(static_cast<uint32_t>(id)));
    return 1;
}

int ApiGameGuest(lua_State* L)
{
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 0 || id > UINT32_MAX)
        lua_pushnil(L);
    else
        PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryGuest(static_cast<uint32_t>(id)));
    return 1;
}

bool OptionalFlag(lua_State* L, int table, const char* field)
{
    lua_getfield(L, table, field);
    const bool value = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return value;
}

int OptionalCount(lua_State* L, int table, const char* field, int fallback, int most, const char* api)
{
    lua_getfield(L, table, field);
    int value = fallback;
    if (!lua_isnil(L, -1)) {
        if (!lua_isinteger(L, -1)) luaL_error(L, "%s: '%s' must be an integer", api, field);
        value = static_cast<int>(std::clamp<lua_Integer>(lua_tointeger(L, -1), 0, most));
    }
    lua_pop(L, 1);
    return value;
}

QueryPage ReadQueryPage(lua_State* L, const char* api)
{
    QueryPage page;
    if (!lua_isnoneornil(L, 1)) {
        luaL_checktype(L, 1, LUA_TTABLE);
        page.offset = OptionalCount(L, 1, "offset", page.offset, INT32_MAX, api);
        page.limit = OptionalCount(L, 1, "limit", page.limit, kMaxQueryPage, api);
    }
    return page;
}

// obl.game.guests{offset, limit, ill, drunk, leaving}: a page, never the whole list, so a frame's cost stays bounded.
int ApiGameGuests(lua_State* L)
{
    GuestQuery query{ReadQueryPage(L, "obl.game.guests")};
    if (!lua_isnoneornil(L, 1)) {
        query.ill = OptionalFlag(L, 1, "ill");
        query.drunk = OptionalFlag(L, 1, "drunk");
        query.leaving = OptionalFlag(L, 1, "leaving");
    }
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryGuests(query));
    return 1;
}

int ApiGameStaff(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryStaff());
    return 1;
}

int ApiGameSharks(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QuerySharks());
    return 1;
}

int ApiGameLitter(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryLitter(ReadQueryPage(L, "obl.game.litter")));
    return 1;
}

int ApiGameScenery(lua_State* L)
{
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryScenery(ReadQueryPage(L, "obl.game.scenery")));
    return 1;
}

int ApiGameModVar(lua_State* L)
{
    const std::string mod = luaL_checkstring(L, 1);
    const std::string name = luaL_checkstring(L, 2);
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryModVar(mod, name));
    return 1;
}

int ApiGameObjectParam(lua_State* L)
{
    const lua_Integer object = luaL_checkinteger(L, 1);
    const std::string mod = luaL_checkstring(L, 2);
    const std::string key = luaL_checkstring(L, 3);
    if (object < 0 || object > UINT32_MAX) {
        lua_pushnil(L);
        return 1;
    }
    PushData(L, ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host).QueryObjectParam(static_cast<uint32_t>(object), mod, key));
    return 1;
}

} // namespace

void RegisterGameBindings(lua_State* L)
{
    SetTable(L, "game",
            {{"in_world", ApiInWorld}, {"state", ApiGameState}, {"buildings", ApiGameBuildings}, {"selected", ApiGameSelected},
                    {"hovered", ApiGameHovered}, {"finances", ApiGameFinances}, {"resort", ApiGameResort}, {"building", ApiGameBuilding},
                    {"guests", ApiGameGuests}, {"guest", ApiGameGuest}, {"staff", ApiGameStaff}, {"sharks", ApiGameSharks},
                    {"litter", ApiGameLitter}, {"scenery", ApiGameScenery}, {"mod_var", ApiGameModVar},
                    {"object_param", ApiGameObjectParam}});
}

} // namespace obl::mods
