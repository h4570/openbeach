// The pack path resolver (src/core/pack_path.h): the pack selection (OBL_PACK) and the layer order mod/ > packs/<id>.

#include "unit_test.h"

#include "core/pack_path.h"

#include "core/mod_names.h"
#include "temp_dir.h"

#include <filesystem>
#include <fstream>
#include <utility>

using namespace obl;

namespace {

void Touch(const std::filesystem::path& file)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << "x";
}

void SetPackEnv(const char* value)
{
#ifdef _WIN32
    _putenv_s("OBL_PACK", value); // "" removes it
#else
    if (*value)
        setenv("OBL_PACK", value, 1);
    else
        unsetenv("OBL_PACK");
#endif
}

} // namespace

OBL_TEST_CASE("pack_path.mod_layer_shadows_the_converted_pack")
{
    test::TempPath game("pack-path");
    const auto pack = game.path / "packs" / "base";
    Touch(pack / "gui" / "a.json");
    Touch(pack / "gui" / "b.json");
    Touch(game.path / "mod" / "gui" / "b.json");

    OBL_CHECK(pack_path::ModLayer(pack) == game.path / "mod");
    // Only the converted file exists: the pack answers.
    OBL_CHECK(pack_path::Resolve(pack, "gui/a.json") == pack / "gui" / "a.json");
    // Both exist: the mod file shadows.
    OBL_CHECK(pack_path::Resolve(pack, "gui/b.json") == game.path / "mod" / "gui" / "b.json");
    // Neither exists: the pack's path, so the loader names the converted file in its error.
    OBL_CHECK(pack_path::Resolve(pack, "gui/c.json") == pack / "gui" / "c.json");
    // A loader handed `packs/base/gui` (with or without a trailing separator) gets the same answer.
    OBL_CHECK(pack_path::ResolveIn(pack / "gui", "b.json") == game.path / "mod" / "gui" / "b.json");
    OBL_CHECK(pack_path::ResolveIn((pack / "gui").string() + "/", "a.json") == pack / "gui" / "a.json");
    // A directory in the mod layer does not shadow a file.
    std::filesystem::create_directories(game.path / "mod" / "gui" / "a.json");
    OBL_CHECK(pack_path::Resolve(pack, "gui/a.json") == pack / "gui" / "a.json");
}

OBL_TEST_CASE("pack_path.directory_resolver_filters_layers_and_keeps_precedence")
{
    test::TempPath game("pack-path-sprite-layers");
    const auto sprites = game.path / "packs" / "base" / "sprites";
    const auto user = game.path / "mod" / "sprites";
    const auto early = game.path / "mods" / "early" / "sprites";
    const auto late = game.path / "mods" / "late" / "sprites";
    const auto cache = game.path / "mod-cache" / "late" / "sprites";
    const auto rulesOnly = game.path / "mods" / "rules-only";
    Touch(rulesOnly / "rules" / "parameters.json");
    for (const auto& layer : {sprites, user, early, cache, late}) Touch(layer / "hut.json");
    for (const auto& layer : {sprites, user, early, cache}) Touch(layer / "hut.png");
    for (const auto& layer : {sprites, user, early}) Touch(layer / "stand.json");
    for (const auto& layer : {sprites, user}) Touch(layer / "user.json");
    Touch(sprites / "base.json");
    std::filesystem::create_directories(late / "base.json");

    struct RestoreMods {
        std::vector<std::string> m_ids = pack_path::ActiveMods();
        ~RestoreMods() { pack_path::SetActiveMods(std::move(m_ids)); }
    } restoreMods;
    pack_path::SetActiveMods({"early", "late", "rules-only"});
    const pack_path::DirectoryResolver directory(sprites.string() + "/");
    OBL_CHECK(directory.Resolve("hut.json") == late / "hut.json");
    OBL_CHECK(directory.Resolve("hut.png") == cache / "hut.png");
    OBL_CHECK(directory.Resolve("stand.json") == early / "stand.json");
    OBL_CHECK(directory.Resolve("user.json") == user / "user.json");
    OBL_CHECK(directory.Resolve("base.json") == sprites / "base.json");
    OBL_CHECK(directory.Resolve("missing.json") == sprites / "missing.json");

    // A layer without a sprite directory is skipped for this batch.
    Touch(rulesOnly / "sprites" / "hut.json");
    OBL_CHECK(directory.Resolve("hut.json") == late / "hut.json");
    OBL_CHECK(pack_path::DirectoryResolver(sprites).Resolve("hut.json") == rulesOnly / "sprites" / "hut.json");
}

OBL_TEST_CASE("pack_path.list_stems_union_both_layers_once_and_sorted")
{
    test::TempPath game("pack-path-list");
    const auto pack = game.path / "packs" / "base";
    Touch(pack / "fonts" / "b.json");
    Touch(pack / "fonts" / "c.png"); // another extension
    Touch(pack / "fonts" / "c.json");
    Touch(game.path / "mod" / "fonts" / "b.json"); // a shadowing name is listed once
    Touch(game.path / "mod" / "fonts" / "a.json");
    const std::vector<std::string> expected = {"a", "b", "c"};
    OBL_CHECK(pack_path::ListStems(pack, "fonts", ".json") == expected);
    OBL_CHECK(pack_path::ListStems(pack, "sounds", ".wav").empty()); // no such directory in either layer
}

OBL_TEST_CASE("pack_path.selection_names_a_directory_under_packs")
{
    OBL_CHECK(pack_path::PackDirectory("base") == std::filesystem::path("packs") / "base");
    OBL_CHECK(pack_path::PackDirectory("l0") == std::filesystem::path("packs") / "l0");
    OBL_CHECK(pack_path::PackDirectory("my_pack-2").has_value());
    // Nothing that could leave packs/ or differ by case on another file system.
    for (const char* bad : {"", "..", "a/b", "a\\b", "L0", "a.b", " base"}) OBL_CHECK(!pack_path::PackDirectory(bad).has_value());

    test::TempPath game("pack-select");
    Touch(game.path / "packs" / "base" / "pack.json");
    Touch(game.path / "packs" / "l0" / "pack.json");
    std::string error;

    SetPackEnv("");
    // The default pack is left to its loaders: a game directory without packs still starts (standalone_no_exe).
    OBL_CHECK(pack_path::CheckSelected(game.path / "empty", error));
    OBL_CHECK(pack_path::SelectedId() == "base");
    OBL_CHECK(pack_path::Selected() == std::filesystem::path("packs") / "base");
    OBL_CHECK(pack_path::CheckSelected(game.path, error));

    SetPackEnv("l0");
    OBL_CHECK(pack_path::Selected() == std::filesystem::path("packs") / "l0");
    OBL_CHECK(pack_path::CheckSelected(game.path, error));
    // The mod layer of any pack is the same `mod/`.
    OBL_CHECK(pack_path::ModLayer(game.path / pack_path::Selected()) == game.path / "mod");

    SetPackEnv("missing");
    OBL_CHECK(!pack_path::CheckSelected(game.path, error));
    OBL_CHECK(error.find("pack.json") != std::string::npos);

    SetPackEnv("../base");
    OBL_CHECK(pack_path::Selected().empty());
    OBL_CHECK(!pack_path::CheckSelected(game.path, error));
    OBL_CHECK(error.find("not a pack id") != std::string::npos);
    SetPackEnv("");
}

OBL_TEST_CASE("pack_path.mod_cache_layer_resolves_after_shipped_mod_files")
{
    test::TempPath game("pack-path-mod-cache");
    const auto pack = game.path / "packs" / "l0";
    Touch(pack / "images" / "screens" / "title.png");
    Touch(game.path / "mod-cache" / "wide" / "images" / "screens" / "title.png");
    Touch(game.path / "mod-cache" / "wide" / "images" / "screens" / "other.png");
    Touch(game.path / "mods" / "wide" / "images" / "screens" / "other.png");

    const std::vector<std::string> active = {"wide"};
    // Cached recipe output shadows the pack.
    OBL_CHECK(pack_path::Resolve(pack, "images/screens/title.png", active) ==
            game.path / "mod-cache" / "wide" / "images" / "screens" / "title.png");
    // Shipped mod file still beats cached recipe output.
    OBL_CHECK(pack_path::Resolve(pack, "images/screens/other.png", active) ==
            game.path / "mods" / "wide" / "images" / "screens" / "other.png");
    // Without active mods, mod-cache is ignored.
    OBL_CHECK(pack_path::Resolve(pack, "images/screens/title.png", {}) == pack / "images" / "screens" / "title.png");
}

OBL_TEST_CASE("mod_names.identifier_classes")
{
    namespace names = obl::mod_names;
    OBL_CHECK(names::IsId("beach-tweaks_2"));
    OBL_CHECK(!names::IsId("Beach-Tweaks_2"));
    OBL_CHECK(names::IsVariableName("Status-2"));
    OBL_CHECK(!names::IsVariableName("Status.2"));
    OBL_CHECK(names::IsTextKey("Loan_2"));
    OBL_CHECK(!names::IsTextKey("Loan-2"));
    OBL_CHECK(names::IsOverlayImageName("hud.icon-2.png"));
    OBL_CHECK(!names::IsOverlayImageName("hud..icon-2.png"));
    OBL_CHECK(!names::IsOverlayImageName(std::string_view("hud.png\0extra", 13)));
}
