// A mod's catalog/index.patch.json appends records to the pack's catalog (src/game/tables/catalog_load.cpp, docs/modding/reference/mods.md).

#include "unit_test.h"

#include "core/pack_path.h"
#include "game/tables/catalog_load.h"
#include "temp_dir.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace obl;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

struct ModsGuard {
    ~ModsGuard() { pack_path::SetActiveMods({}); }
};

json ReadJson(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return json::parse(in);
}

void WriteJson(const fs::path& file, const json& doc)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << doc.dump(2);
}

// A game directory with the L0 pack's catalog in packs/l0.
struct Game {
    test::TempPath dir{"obl_catalog_patch"};
    fs::path pack = dir.path / "packs" / "l0";
    Game()
    {
        fs::create_directories(pack);
        fs::copy(fs::path(OBL_REPO_DIR) / "data/packs/l0/catalog", pack / "catalog", fs::copy_options::recursive);
    }

    // A record of the pack under a new key, written into the mod.
    void Record(const std::string& mod, const std::string& kind, const std::string& from, const std::string& key,
            const json& changes = json::object())
    {
        json doc = ReadJson(pack / "catalog" / kind / (from + ".json"));
        doc["key"] = key;
        doc.update(changes);
        WriteJson(dir.path / "mods" / mod / "catalog" / kind / (key + ".json"), doc);
    }
    void Patch(const std::string& mod, const json& add)
    {
        WriteJson(dir.path / "mods" / mod / "catalog" / "index.patch.json",
                {{"format", "obl.catalog_index_patch"}, {"version", 1}, {"add", add}});
    }
    bool Load(tables::WorldParams& params, std::string& error) { return catalog::LoadPack(pack, params, error); }
};

} // namespace

OBL_TEST_CASE("catalog_patch.records_are_appended_in_load_order")
{
    ModsGuard guard;
    Game game;
    game.Record("mod_a", "buildings", "kiosk", "kiosk_a");
    game.Record("mod_a", "buildings", "kiosk", "kiosk_b");
    game.Patch("mod_a", {{"buildings", {"kiosk_a", "kiosk_b"}}});
    game.Record("mod_b", "buildings", "kiosk", "kiosk_c");
    game.Patch("mod_b", {{"buildings", {"kiosk_c"}}});

    auto plain = std::make_unique<tables::WorldParams>();
    std::string error;
    OBL_REQUIRE(game.Load(*plain, error));
    const int base = plain->m_numBuildings;

    pack_path::SetActiveMods({"mod_a", "mod_b"});
    auto params = std::make_unique<tables::WorldParams>();
    OBL_REQUIRE(game.Load(*params, error));
    OBL_CHECK_EQ(params->m_numBuildings, base + 3);
    // The pack's records keep their indices; the mods' records follow in load order.
    OBL_CHECK_EQ(std::string(params->m_buildings[0].m_key), std::string(plain->m_buildings[0].m_key));
    OBL_CHECK_EQ(std::string(params->m_buildings[base - 1].m_key), std::string(plain->m_buildings[base - 1].m_key));
    OBL_CHECK_EQ(std::string(params->m_buildings[base].m_key), std::string("kiosk_a"));
    OBL_CHECK_EQ(std::string(params->m_buildings[base + 1].m_key), std::string("kiosk_b"));
    OBL_CHECK_EQ(std::string(params->m_buildings[base + 2].m_key), std::string("kiosk_c"));
    OBL_CHECK_EQ(params->m_buildings[base + 2].m_id, base + 2);

    // The other order gives the other indices.
    pack_path::SetActiveMods({"mod_b", "mod_a"});
    OBL_REQUIRE(game.Load(*params, error));
    OBL_CHECK_EQ(std::string(params->m_buildings[base].m_key), std::string("kiosk_c"));
    OBL_CHECK_EQ(std::string(params->m_buildings[base + 1].m_key), std::string("kiosk_a"));
}

OBL_TEST_CASE("catalog_patch.a_mod_record_may_use_a_record_of_another_mod")
{
    ModsGuard guard;
    Game game;
    game.Record("mod_a", "staff", "builder", "mod_builder");
    game.Patch("mod_a", {{"staff", {"mod_builder"}}});
    json operation = ReadJson(game.pack / "catalog/buildings/kiosk.json")["operation"];
    operation["staff"] = {{"types", {"mod_builder"}}, {"max", 1}};
    game.Record("mod_b", "buildings", "kiosk", "staffed_stand", {{"operation", operation}});
    game.Patch("mod_b", {{"buildings", {"staffed_stand"}}});

    pack_path::SetActiveMods({"mod_a", "mod_b"});
    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    const bool loaded = game.Load(*params, error);
    if (!loaded) std::printf("  %s\n", error.c_str());
    OBL_REQUIRE(loaded);
    const auto& stand = params->m_buildings[params->m_numBuildings - 1];
    OBL_CHECK_EQ(std::string(stand.m_key), std::string("staffed_stand"));
    OBL_CHECK_EQ(stand.m_NumStaff, 1);
    OBL_CHECK_EQ(stand.m_Staff[0], params->m_numStaff - 1);
    OBL_CHECK_EQ(std::string(params->m_staff[stand.m_Staff[0]].m_key), std::string("mod_builder"));

    // Without the staff member's mod the reference has nothing to resolve to.
    pack_path::SetActiveMods({"mod_b"});
    OBL_CHECK(!game.Load(*params, error));
    OBL_CHECK(error.find("missing staff reference") != std::string::npos);
}

OBL_TEST_CASE("catalog_patch.refuses_a_bad_patch_and_names_the_mod")
{
    ModsGuard guard;
    Game game;
    pack_path::SetActiveMods({"mod_a"});
    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    const auto refuse = [&](const char* reason) {
        OBL_CHECK(!game.Load(*params, error));
        OBL_CHECK(error.find("mod mod_a") != std::string::npos);
        OBL_CHECK(error.find(reason) != std::string::npos);
    };

    // A name the pack already lists.
    game.Record("mod_a", "buildings", "kiosk", "hut");
    game.Patch("mod_a", {{"buildings", {"hut"}}});
    refuse("already exists");

    // A name listed twice in one patch.
    game.Record("mod_a", "buildings", "kiosk", "twin");
    game.Patch("mod_a", {{"buildings", {"twin", "twin"}}});
    refuse("already exists");

    // A record with no file.
    game.Patch("mod_a", {{"buildings", {"ghost"}}});
    refuse("missing file");

    // A file under another key than the name added.
    game.Record("mod_a", "buildings", "kiosk", "other");
    fs::copy_file(game.dir.path / "mods/mod_a/catalog/buildings/other.json", game.dir.path / "mods/mod_a/catalog/buildings/named.json");
    game.Patch("mod_a", {{"buildings", {"named"}}});
    refuse("key differs");

    // Exceeding the opening hours mod headroom (the pack already fills kMaxOpeningHours).
    json extraHours = json::array();
    for (int i = 0; i < tables::WorldParams::kModOpeningHours + 1; ++i) {
        const std::string key = "late_" + std::to_string(i);
        game.Record("mod_a", "opening_hours", "day", key);
        extraHours.push_back(key);
    }
    game.Patch("mod_a", {{"opening_hours", extraHours}});
    refuse("engine capacity exceeded");

    // A malformed patch file.
    const auto patchFile = game.dir.path / "mods/mod_a/catalog/index.patch.json";
    WriteJson(patchFile, {{"format", "obl.other"}, {"version", 1}, {"add", json::object()}});
    refuse("unknown format");
    WriteJson(patchFile, {{"format", "obl.catalog_index_patch"}, {"version", 2}, {"add", json::object()}});
    refuse("unsupported version");
    WriteJson(patchFile, {{"format", "obl.catalog_index_patch"}, {"version", 1}, {"add", {{"buildings", "hut"}}}});
    refuse("not a list");
    std::ofstream(patchFile, std::ios::binary) << "{";
    refuse("invalid JSON");
}

OBL_TEST_CASE("catalog_patch.no_active_mod_leaves_the_catalog_alone")
{
    ModsGuard guard;
    Game game;
    game.Record("mod_a", "buildings", "kiosk", "kiosk_a");
    game.Patch("mod_a", {{"buildings", {"kiosk_a"}}});
    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    OBL_REQUIRE(game.Load(*params, error));
    OBL_CHECK_EQ(params->m_numBuildings, 9);
}

OBL_TEST_CASE("catalog_patch.building_optional_icon_and_own_icon_sprites_load")
{
    ModsGuard guard;
    Game game;
    game.Record("mod_a", "buildings", "kiosk", "ice_stand");
    const auto file = game.dir.path / "mods/mod_a/catalog/buildings/ice_stand.json";
    auto doc = json::parse(std::ifstream(file, std::ios::binary));
    doc.erase("icon");
    doc["icon_sprite"] = "ice_stand_icon";
    doc["icon_locked_sprite"] = "ice_stand_icon_locked";
    doc["preview_sprite"] = "ice_stand_preview";
    WriteJson(file, doc);
    game.Patch("mod_a", {{"buildings", {"ice_stand"}}});
    pack_path::SetActiveMods({"mod_a"});

    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    OBL_REQUIRE(game.Load(*params, error));
    OBL_REQUIRE(params->m_numBuildings == 10);
    const auto& added = params->m_buildings[9];
    OBL_CHECK_EQ(added.m_Icon, 0);
    OBL_CHECK_EQ(added.m_IconSprite, "ice_stand_icon");
    OBL_CHECK_EQ(added.m_IconLockedSprite, "ice_stand_icon_locked");
    OBL_CHECK_EQ(added.m_PreviewSprite, "ice_stand_preview");

    json index;
    OBL_REQUIRE(catalog::LoadIndex(game.pack, index, error));
    OBL_REQUIRE(index.at("buildings").size() == 10u);
    OBL_CHECK_EQ(index.at("buildings").at(9).get<std::string>(), "ice_stand");
}

OBL_TEST_CASE("catalog_patch.scenery_optional_icon_and_own_icon_sprite_load")
{
    ModsGuard guard;
    Game game;
    game.Record("mod_a", "scenery", "l0_wind_marker", "mod_marker", {{"icon", 4}, {"icon_sprite", "mod_marker_icon"}});
    // Without icon_sprite the record keeps the shared sheet; without icon it takes frame 0.
    auto plain = ReadJson(game.pack / "catalog" / "scenery" / "l0_wind_marker.json");
    plain.erase("icon");
    plain["key"] = "mod_plain";
    WriteJson(game.dir.path / "mods" / "mod_a" / "catalog" / "scenery" / "mod_plain.json", plain);
    game.Patch("mod_a", {{"scenery", {"mod_marker", "mod_plain"}}});
    pack_path::SetActiveMods({"mod_a"});

    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    OBL_REQUIRE(game.Load(*params, error));
    const tables::SceneryDef* marker = nullptr;
    const tables::SceneryDef* plainDef = nullptr;
    for (int i = 0; i < params->m_numScenery; ++i) {
        if (params->m_scenery[i].m_key == "mod_marker") marker = &params->m_scenery[i];
        if (params->m_scenery[i].m_key == "mod_plain") plainDef = &params->m_scenery[i];
    }
    OBL_REQUIRE(marker != nullptr);
    OBL_REQUIRE(plainDef != nullptr);
    OBL_CHECK_EQ(marker->m_Icon, 4);
    OBL_CHECK_EQ(marker->m_IconSprite, "mod_marker_icon");
    OBL_CHECK_EQ(plainDef->m_Icon, 0);
    OBL_CHECK(plainDef->m_IconSprite.empty());
}

OBL_TEST_CASE("catalog_patch.guest_needs_load_headroom_and_refusals")
{
    ModsGuard guard;
    Game game;
    // A pack index without `guest_needs` loads with no needs.
    {
        auto params = std::make_unique<tables::WorldParams>();
        std::string error;
        OBL_REQUIRE(game.Load(*params, error));
        OBL_CHECK(params->m_guestNeeds.empty());
    }

    auto writeFamily = [&](const std::string& mod, const std::string& key) {
        WriteJson(game.dir.path / "mods" / mod / "catalog/commodity_families" / (key + ".json"),
                {{"format", "obl.commodity_family"}, {"version", 2}, {"key", key}, {"name", key}});
    };
    auto writeCommodity = [&](const std::string& mod, const std::string& key, const std::string& family) {
        WriteJson(game.dir.path / "mods" / mod / "catalog/commodities" / (key + ".json"),
                {{"format", "obl.commodity"}, {"version", 2}, {"key", key}, {"name", key}, {"family", family}});
    };
    auto writeNeed = [&](const std::string& mod, const std::string& key, const std::string& name, const std::string& family) {
        WriteJson(game.dir.path / "mods" / mod / "catalog/guest_needs" / (key + ".json"),
                {{"format", "obl.guest_need"}, {"version", 1}, {"key", key}, {"name", name}, {"family", family}});
    };

    // Valid need plus a new family and commodity (L0 is already at the pack caps of 24 families and 41 commodities).
    writeFamily("mod_a", "yoga");
    writeCommodity("mod_a", "yoga_class", "yoga");
    writeNeed("mod_a", "yoga", "GUEST_DESIRE_YOGA", "yoga");
    game.Patch("mod_a", {{"commodity_families", {"yoga"}}, {"commodities", {"yoga_class"}}, {"guest_needs", {"yoga"}}});
    pack_path::SetActiveMods({"mod_a"});

    auto params = std::make_unique<tables::WorldParams>();
    std::string error;
    OBL_REQUIRE(game.Load(*params, error));
    OBL_REQUIRE(params->m_guestNeeds.size() == 1u);
    OBL_CHECK_EQ(params->m_guestNeeds[0].m_id, 0);
    OBL_CHECK_EQ(params->m_guestNeeds[0].m_key, std::string("yoga"));
    OBL_CHECK_EQ(params->m_guestNeeds[0].m_name, std::string("GUEST_DESIRE_YOGA"));
    OBL_CHECK_EQ(params->m_guestNeeds[0].m_familyKey, std::string("yoga"));
    OBL_CHECK_EQ(params->m_guestNeeds[0].m_family, params->m_numCommodityFamilies - 1);

    const auto refuse = [&](const char* needle) {
        auto out = std::make_unique<tables::WorldParams>();
        std::string err;
        OBL_CHECK(!game.Load(*out, err));
        OBL_CHECK(err.find(needle) != std::string::npos);
    };

    // Family is "none".
    writeNeed("mod_a", "yoga", "GUEST_DESIRE_YOGA", "none");
    refuse("family none serves nothing");

    // Family already serves a pack desire.
    writeNeed("mod_a", "yoga", "GUEST_DESIRE_YOGA", "snacks");
    refuse("already serves a desire of the pack");

    // Key collides with a desire slot.
    writeNeed("mod_a", "snacks", "GUEST_DESIRE_SNACKS", "yoga");
    game.Patch("mod_a", {{"commodity_families", {"yoga"}}, {"guest_needs", {"snacks"}}});
    refuse("desire slot");

    // Two needs share one family.
    writeNeed("mod_a", "yoga", "GUEST_DESIRE_YOGA", "yoga");
    writeNeed("mod_a", "pilates", "GUEST_DESIRE_PILATES", "yoga");
    game.Patch("mod_a", {{"commodity_families", {"yoga"}}, {"guest_needs", {"yoga", "pilates"}}});
    refuse("already serves the need yoga");

    // Same key added twice.
    game.Patch("mod_a", {{"commodity_families", {"yoga"}}, {"guest_needs", {"yoga", "yoga"}}});
    refuse("already exists");
}

OBL_TEST_CASE("catalog_patch.mod_headroom_beyond_full_pack_for_every_kind")
{
    ModsGuard guard;
    Game game;
    using tables::WorldParams;

    // Pad every catalog category in the pack to 100% of its base kMax* capacity, matching a full pack.
    const fs::path indexFile = game.pack / "catalog" / "index.json";
    json index = ReadJson(indexFile);
    struct Spec {
        const char* kind;
        int packCap;
    };
    constexpr Spec kSpecs[] = {
            {"opening_hours", WorldParams::kMaxOpeningHours},
            {"desires", WorldParams::kMaxDesires},
            {"staff", WorldParams::kMaxStaff},
            {"events", WorldParams::kMaxEvents},
            {"beers", WorldParams::kMaxBeers},
            {"fines", WorldParams::kMaxFines},
            {"vehicles", WorldParams::kMaxVehicles},
            {"tables", WorldParams::kMaxTables},
            {"scenery", WorldParams::kMaxScenery},
            {"buildings", WorldParams::kMaxBuildings},
    };
    auto templateFor = [&](const char* kind) -> json {
        const auto& keys = index.at(kind);
        if (!keys.empty()) return ReadJson(game.pack / "catalog" / kind / (keys.at(0).get<std::string>() + ".json"));
        const std::string_view k(kind);
        if (k == "events")
            return {{"format", "obl.event"}, {"version", 2}, {"key", ""}, {"cost", 100}, {"price", 10}, {"intensity", {1.0, 2.0}}};
        if (k == "beers")
            return {{"format", "obl.beer"}, {"version", 2}, {"key", ""}, {"brand", "B"}, {"cocktail", "C"}, {"base_cost", 1},
                    {"strength_cost", 1}, {"alcohol_strength", 5}, {"price", 5}, {"effect", "happy"}};
        if (k == "fines") return {{"format", "obl.fine"}, {"version", 2}, {"key", ""}, {"cost", 50}};
        if (k == "tables")
            return {{"format", "obl.table"}, {"version", 2}, {"key", ""}, {"name", "T"}, {"table_sprite", "s"}, {"chair_sprite", "c"},
                    {"sit_down_anim", "a"}, {"get_up_anim", "b"}, {"size", {1, 1}}, {"walk_points", {{0.0, 0.0}}},
                    {"chairs", {{{"pos", {0.0, 0.0}}, {"dir", "n"}, {"walk_points", {0}}}}}};
        return {{"format", "obl.scenery"}, {"version", 2}, {"key", ""}, {"name", "S"}, {"sprite", "s"}, {"anim", "a"}, {"menu", "m"},
                {"category", "other"}, {"size", {1, 1}}, {"cost", 10}, {"icon", 0}, {"capacity", 0}, {"rating", 1.0}, {"path_flag", 0},
                {"build_on", {"land"}}, {"collide", false}, {"clean", false}, {"repair", false}, {"burn", false}, {"user_remove", true},
                {"vegetation", false}, {"water", false}};
    };
    json modAdd = json::object();
    for (const Spec& spec : kSpecs) {
        auto& keys = index.at(spec.kind);
        const json templateDoc = templateFor(spec.kind);
        for (int i = static_cast<int>(keys.size()); i < spec.packCap; ++i) {
            const std::string padKey = std::string("pad_") + spec.kind + "_" + std::to_string(i);
            json doc = templateDoc;
            doc["key"] = padKey;
            WriteJson(game.pack / "catalog" / spec.kind / (padKey + ".json"), doc);
            keys.push_back(padKey);
        }
        const std::string modKey = std::string("mod_") + spec.kind + "_extra";
        json modDoc = templateDoc;
        modDoc["key"] = modKey;
        WriteJson(game.dir.path / "mods" / "mod_full" / "catalog" / spec.kind / (modKey + ".json"), modDoc);
        modAdd[spec.kind] = json::array({modKey});
    }
    WriteJson(indexFile, index);
    game.Patch("mod_full", modAdd);

    // Without active mods, the full pack loads at exact kMax* capacities.
    std::string error;
    auto plain = std::make_unique<WorldParams>();
    const bool plainOk = game.Load(*plain, error);
    if (!plainOk) std::printf("  plain full pack failed: %s\n", error.c_str());
    OBL_REQUIRE(plainOk);
    OBL_CHECK_EQ(plain->m_numOpeningHours, WorldParams::kMaxOpeningHours);
    OBL_CHECK_EQ(plain->m_numDesires, WorldParams::kMaxDesires);
    OBL_CHECK_EQ(plain->m_numStaff, WorldParams::kMaxStaff);
    OBL_CHECK_EQ(plain->m_numEvents, WorldParams::kMaxEvents);
    OBL_CHECK_EQ(plain->m_numBeers, WorldParams::kMaxBeers);
    OBL_CHECK_EQ(plain->m_numFines, WorldParams::kMaxFines);
    OBL_CHECK_EQ(plain->m_numVehicles, WorldParams::kMaxVehicles);
    OBL_CHECK_EQ(plain->m_numTables, WorldParams::kMaxTables);
    OBL_CHECK_EQ(plain->m_numScenery, WorldParams::kMaxScenery);
    OBL_CHECK_EQ(plain->m_numBuildings, WorldParams::kMaxBuildings);

    // With the mod active, every category grows past kMax* into its kMod* headroom.
    pack_path::SetActiveMods({"mod_full"});
    auto patched = std::make_unique<WorldParams>();
    const bool patchedOk = game.Load(*patched, error);
    if (!patchedOk) std::printf("  patched full pack failed: %s\n", error.c_str());
    OBL_REQUIRE(patchedOk);
    OBL_CHECK_EQ(patched->m_numOpeningHours, WorldParams::kMaxOpeningHours + 1);
    OBL_CHECK_EQ(patched->m_numDesires, WorldParams::kMaxDesires + 1);
    OBL_CHECK_EQ(patched->m_numStaff, WorldParams::kMaxStaff + 1);
    OBL_CHECK_EQ(patched->m_numEvents, WorldParams::kMaxEvents + 1);
    OBL_CHECK_EQ(patched->m_numBeers, WorldParams::kMaxBeers + 1);
    OBL_CHECK_EQ(patched->m_numFines, WorldParams::kMaxFines + 1);
    OBL_CHECK_EQ(patched->m_numVehicles, WorldParams::kMaxVehicles + 1);
    OBL_CHECK_EQ(patched->m_numTables, WorldParams::kMaxTables + 1);
    OBL_CHECK_EQ(patched->m_numScenery, WorldParams::kMaxScenery + 1);
    OBL_CHECK_EQ(patched->m_numBuildings, WorldParams::kMaxBuildings + 1);
    OBL_CHECK_EQ(patched->m_buildings[WorldParams::kMaxBuildings].m_id, WorldParams::kMaxBuildings);
    OBL_CHECK_EQ(patched->m_buildings[WorldParams::kMaxBuildings].m_key, std::string("mod_buildings_extra"));
    OBL_CHECK_EQ(patched->m_scenery[WorldParams::kMaxScenery].m_id, WorldParams::kMaxScenery);
    OBL_CHECK_EQ(patched->m_scenery[WorldParams::kMaxScenery].m_key, std::string("mod_scenery_extra"));
}
