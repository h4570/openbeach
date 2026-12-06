#include "unit_test.h"

#include "core/json_schema.h"
#include "formats/mod_pack.h"
#include "formats/schemas.h"
#include "game/mods/script_runtime.h"
#include "game/objects/script_program_api.h"
#include "game/ui/gui_patch.h"
#include "game/world/world_script_api.h"
#include "temp_dir.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Names = std::set<std::string>;
using Inventory = std::map<std::string, Names>;

Inventory ReadInventory()
{
    const auto path = std::filesystem::path(OBL_REPO_DIR) / "docs/modding/reference/api-surface.json";
    std::ifstream input(path, std::ios::binary);
    OBL_REQUIRE(static_cast<bool>(input));
    const nlohmann::json doc = nlohmann::json::parse(input);
    OBL_REQUIRE(doc.is_object() && doc.value("schema_version", 0) == 1 && doc["entries"].is_array());
    Inventory inventory;
    for (const auto& entry : doc["entries"]) {
        OBL_REQUIRE(entry.is_object() && entry["group"].is_string() && entry["name"].is_string());
        const std::string group = entry["group"].get<std::string>();
        const std::string name = entry["name"].get<std::string>();
        OBL_CHECK(!name.empty());
        OBL_CHECK(inventory[group].insert(name).second);
    }
    return inventory;
}

template<class Range> Names NamesOf(const Range& range)
{
    Names names;
    for (const auto& item : range) names.insert(std::string(item));
    return names;
}

template<class Range> void AddNamedIds(Names& names, const Range& rows)
{
    for (const auto& row : rows) names.insert(row.name);
}

void Compare(const Inventory& expected, const std::string& group, const Names& actual)
{
    const auto found = expected.find(group);
    OBL_REQUIRE(found != expected.end());
    OBL_CHECK(found->second == actual);
}

std::map<std::string, int> ExpectedFormatVersions(const nlohmann::json& inventory)
{
    std::map<std::string, int> versions;
    for (const auto& entry : inventory["entries"])
        if (entry["group"] == "data.format") versions.emplace(entry["name"].get<std::string>(), entry["format_version"].get<int>());
    return versions;
}

} // namespace

OBL_TEST_CASE("api_surface.inventory_matches_readers_and_frozen_stable_names")
{
    const auto path = std::filesystem::path(OBL_REPO_DIR) / "docs/modding/reference/api-surface.json";
    std::ifstream inventoryFile(path, std::ios::binary);
    OBL_REQUIRE(static_cast<bool>(inventoryFile));
    const nlohmann::json doc = nlohmann::json::parse(inventoryFile);
    const Inventory expected = ReadInventory();

    Compare(expected, "lua.api", NamesOf(obl::mods::RegisteredApi()));
    Compare(expected, "lua.callback", NamesOf(obl::mods::ScriptCallbacks()));
    Compare(expected, "lua.command", NamesOf(obl::mods::ScriptCommands()));
    Names commandFields;
    for (const auto& field : obl::mods::ScriptCommandFields())
        commandFields.insert(std::string(field.command) + "." + std::string(field.name));
    Compare(expected, "lua.command_field", commandFields);

    Names worldFunctions;
    AddNamedIds(worldFunctions, obl::world_script_parse::EngineFunctions());
    AddNamedIds(worldFunctions, obl::world_script_parse::ModFunctions());
    Compare(expected, "world.function", worldFunctions);
    Names worldValues;
    AddNamedIds(worldValues, obl::world_script_parse::EngineValues());
    AddNamedIds(worldValues, obl::world_script_parse::ModValues());
    Compare(expected, "world.value", worldValues);
    Compare(expected, "world.event", [&] {
        Names names;
        for (const auto& event : obl::world_script_parse::WorldEvents()) names.insert(event.name);
        return names;
    }());
    Compare(expected, "world.value_prefix", NamesOf(obl::world_script_parse::WorldValuePrefixes()));
    Names worldAliases;
    for (const auto& alias : obl::world_script_parse::WorldKindAliases())
        worldAliases.insert(std::string(alias.domain) + "." + std::string(alias.name));
    Compare(expected, "world.kind_alias", worldAliases);

    Names objectFunctions;
    for (const auto& function : obl::script_program::EngineFunctions())
        if (function.id >= 1000) objectFunctions.insert(function.name);
    Compare(expected, "object.function", objectFunctions);
    Names objectValues;
    for (const auto& value : obl::script_program::EngineValues())
        if (value.id >= 280 && value.id <= 284) objectValues.insert(value.name);
    Compare(expected, "object.value", objectValues);

    Compare(expected, "manifest.field", NamesOf(obl::mod_pack::ManifestFields()));
    Compare(expected, "gui.operation", NamesOf(obl::gui_patch::PatchOperations()));
    Compare(expected, "gui.control", NamesOf(obl::gui_patch::PatchControlTypes()));
    Compare(expected, "gui.reference_prefix", NamesOf(obl::gui_patch::ModReferencePrefixes()));

    Names takeovers;
    for (std::string_view area : obl::mod_pack::kTakeOverAreas) takeovers.insert(std::string(area));
    for (const auto& action : obl::key_actions::EngineActions())
        takeovers.insert(std::string(obl::mod_pack::kTakeOverActionPrefix) + std::string(action.name));
    Compare(expected, "takeover.area", takeovers);

    obl::json_schema::Registry schemas;
    std::string error;
    OBL_REQUIRE(obl::formats::LoadEmbeddedSchemas(schemas, error));
    std::map<std::string, int> actualFormats;
    for (const std::string& id : schemas.Ids()) {
        if (id == "obl.pack" || id == "obl.save" || id == "obl.mod_catalog") continue;
        const auto* schema = schemas.Find(id);
        if (!schema || !schema->contains("properties") || !(*schema)["properties"].contains("format") ||
                !(*schema)["properties"]["format"].contains("const"))
            continue;
        OBL_CHECK((*schema)["properties"]["format"]["const"] == id);
        OBL_REQUIRE((*schema)["properties"].contains("version") && (*schema)["properties"]["version"].contains("const"));
        actualFormats.emplace(id, (*schema)["properties"]["version"]["const"].get<int>());
    }
    OBL_CHECK(ExpectedFormatVersions(doc) == actualFormats);

    Names stableInventory;
    for (const auto& entry : doc["entries"])
        if (entry["stability"] == "stable")
            stableInventory.insert(entry["group"].get<std::string>() + ":" + entry["name"].get<std::string>());
    const auto frozenPath = std::filesystem::path(OBL_REPO_DIR) / "tests/unit/mod_api_surface_frozen.txt";
    std::ifstream frozenFile(frozenPath, std::ios::binary);
    OBL_REQUIRE(static_cast<bool>(frozenFile));
    const std::string frozenText((std::istreambuf_iterator<char>(frozenFile)), std::istreambuf_iterator<char>());
    std::istringstream frozenLines(frozenText);
    Names frozen;
    for (std::string line; std::getline(frozenLines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() != '#') frozen.insert(line);
    }
    OBL_CHECK(stableInventory == frozen);

    std::map<std::string, Names> live;
    live["lua.api"] = NamesOf(obl::mods::RegisteredApi());
    live["lua.callback"] = NamesOf(obl::mods::ScriptCallbacks());
    live["lua.command"] = NamesOf(obl::mods::ScriptCommands());
    live["lua.command_field"] = commandFields;
    live["world.function"] = worldFunctions;
    live["world.value"] = worldValues;
    live["world.event"] = NamesOf([&] {
        std::vector<std::string_view> names;
        for (const auto& event : obl::world_script_parse::WorldEvents()) names.emplace_back(event.name);
        return names;
    }());
    live["world.value_prefix"] = NamesOf(obl::world_script_parse::WorldValuePrefixes());
    live["world.kind_alias"] = worldAliases;
    live["object.function"] = objectFunctions;
    live["object.value"] = objectValues;
    live["manifest.field"] = NamesOf(obl::mod_pack::ManifestFields());
    live["gui.operation"] = NamesOf(obl::gui_patch::PatchOperations());
    live["gui.control"] = NamesOf(obl::gui_patch::PatchControlTypes());
    live["gui.reference_prefix"] = NamesOf(obl::gui_patch::ModReferencePrefixes());
    live["takeover.area"] = takeovers;
    for (const auto& [id, version] : actualFormats) live["data.format"].insert(id);
    for (const std::string& item : frozen) {
        const size_t separator = item.find(':');
        OBL_REQUIRE(separator != std::string::npos);
        const std::string group = item.substr(0, separator);
        const std::string name = item.substr(separator + 1);
        OBL_CHECK(live[group].contains(name));
    }
}

OBL_TEST_CASE("api_surface.experimental_uses_are_reported_from_mod_sources")
{
    obl::test::TempPath temp("api-surface-scan");
    const auto& directory = temp.path;
    std::filesystem::create_directories(directory / "scripts/presentation");
    std::filesystem::create_directories(directory / "scripts/world");
    {
        std::ofstream manifest(directory / "mod.json", std::ios::binary);
        manifest
                << R"({"format":"obl.mod","version":1,"id":"surface_test","title":"Surface test","world_options":[{"id":"mode"}],"world_actions":[{"id":"ping"}]})";
        std::ofstream lua(directory / "scripts/presentation/main.lua", std::ios::binary);
        lua << "function on_start() obl.gui.value('mode') end\nfunction on_input_observe() end\n";
        std::ofstream world(directory / "scripts/world/main.wsc", std::ios::binary);
        world << "State STATE_WORLD_STARTUP OnEvent DayStarted Set ModVar.ready 1; Function RandomInt; End End\n";
    }
    const auto uses = obl::mods::FindApiSurfaceUses(directory);
    const auto has = [&](std::string_view group, std::string_view name) {
        return std::any_of(uses.begin(), uses.end(), [&](const auto& use) { return use.group == group && use.name == name; });
    };
    OBL_CHECK(!has("manifest.field", "world_options"));
    OBL_CHECK(has("manifest.field", "world_actions"));
    OBL_CHECK(has("lua.api", "obl.gui.value"));
    OBL_CHECK(!has("lua.callback", "on_start"));
    OBL_CHECK(has("lua.callback", "on_input_observe"));
    OBL_CHECK(has("world.value_prefix", "ModVar."));
    // RandomInt is its own function, not a use of the legacy Random<n> prefix.
    OBL_CHECK(has("world.function", "RandomInt"));
    OBL_CHECK(!has("world.value_prefix", "Random"));
}
