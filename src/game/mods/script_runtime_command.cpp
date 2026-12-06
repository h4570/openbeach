#include "game/mods/script_runtime_internal.h"

#include "core/mod_names.h"
#include "game/game/command.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace obl::mods {

namespace {

// Explicit opt-in so debug and future engine commands stay private until they have a scripting contract.
constexpr std::string_view kCommands[] = {"set-paused", "resume-game", "set-game-speed", "place-building", "place-scenery", "paint-surface",
        "dozer", "demolish", "hire-staff", "dismiss-staff", "set-staff-wage", "copy-staff-wage", "set-staff-shift", "set-staff-work-area",
        "clear-staff-work-area", "send-staff", "send-staff-to", "set-cleaner-toilets", "set-cleaner-bins", "set-cleaner-litter",
        "set-mechanic-repair", "set-mechanic-vandals", "set-mechanic-water", "set-rep-guest-time", "set-security-harshness",
        "set-building-open", "call-repair", "call-cleaner", "set-price", "set-event-price", "set-beer", "set-beer-strength",
        "set-beer-price", "set-show", "set-repair-interval", "set-beach-open-policy", "mod-action", "set-object-param"};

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

// obl.command(name, fields): the command's text form built from the table, then the parser the replays use, so a script's command
// is checked exactly like a test script's `command` line.
std::string_view CanonicalCommandField(std::string_view command, std::string_view field)
{
    for (const ScriptCommandField& item : kCommandFields)
        if (item.command == command && item.name == field) return item.engineName;
    return field;
}

std::string_view CanonicalCommandString(
        const ScriptGameQueryHost& host, std::string_view command, std::string_view field, std::string_view value)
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
                value = command::EncodeString(CanonicalCommandString(
                        ScriptHostDomain<ScriptGameQueryHost>(*Of(L).host), name, canonicalField, std::string_view(bytes, size)));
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
    ScriptHostDomain<ScriptCommandHost>(*Of(L).host).SubmitCommand(std::move(*parsed));
    return 0;
}

} // namespace

void RegisterCommandBindings(lua_State* L)
{
    SetFunctions(L, {{"command", ApiCommand}});
}

std::span<const std::string_view> ScriptCommands()
{
    return kCommands;
}

std::span<const ScriptCommandField> ScriptCommandFields()
{
    return kCommandFields;
}

} // namespace obl::mods
