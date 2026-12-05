#include "game/ui/gui_patch.h"
#include "game/ui/gui_variable.h"
#include "game/ui/own_layer.h"

#include "core/pack_path.h"
#include "temp_dir.h"
#include "unit_test.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

namespace gp = obl::gui_patch;
namespace fs = std::filesystem;

constexpr std::string_view kSampleMenu = R"(
Font(GuiFont8)
DialogItem MainMenu(0, 0, 800, 600, None, 0, 0)
{
	TGA(0, 0, 800, 600, l0_welcome.tga)
	Button(310, 314, 490, 354, l0_menu_start, None, ShowScenSel, None, L0_MENU_TIP_START)
	Button(300, 363, 480, 403, l0_menu_sandbox, None, PlaySandBox, None, L0_MENU_TIP_SANDBOX)
	Button(290, 412, 470, 452, l0_menu_load, None, LoadGameMenu, None, L0_MENU_TIP_LOAD)
	Slot(extra_buttons, 270, 560, 450, 600, column, 6)
}
)";

void WriteFile(const fs::path& path, std::string_view content)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string ReadL0Gui(const char* name)
{
    const fs::path path = fs::path(OBL_REPO_DIR) / "data" / "packs" / "l0" / "gui" / name;
    std::ifstream in(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    constexpr std::string_view kHeader = "#obl-gui 1";
    if (text.compare(0, kHeader.size(), kHeader) == 0) {
        size_t nl = text.find('\n');
        text = nl == std::string::npos ? std::string() : text.substr(nl + 1);
    }
    return text;
}

bool Contains(std::string_view haystack, std::string_view needle)
{
    return haystack.find(needle) != std::string_view::npos;
}

} // namespace

OBL_TEST_CASE("gui_patch.derive_ids_deterministic_on_all_l0_layouts")
{
    for (const char* file : {"main_menu.gui", "in_game.gui", "intro.gui", "game_won.gui"}) {
        const std::string text = ReadL0Gui(file);
        std::vector<std::string> first, second;
        std::string error;
        OBL_REQUIRE(gp::DeriveControlIds(text, first, error));
        OBL_REQUIRE(gp::DeriveControlIds(text, second, error));
        OBL_CHECK(first == second);
        if (std::string_view(file) == "main_menu.gui") {
            OBL_CHECK(std::find(first.begin(), first.end(), "MainMenu.Button.ShowScenSel") != first.end());
            OBL_CHECK(std::find(first.begin(), first.end(), "MainMenu.TGA.l0_welcome.tga") != first.end());
            OBL_CHECK(std::find(first.begin(), first.end(), "LoadGameMenu.Button.LoadGame") != first.end());
        }
        if (std::string_view(file) == "in_game.gui") {
            OBL_CHECK(std::find(first.begin(), first.end(), "MainItem.Button.BuildList") != first.end());
            OBL_CHECK(std::find(first.begin(), first.end(), "MainItem640.Button.BuildList") != first.end());
            OBL_CHECK(std::find(first.begin(), first.end(), "L0Building.Button.CloseBuilding") != first.end());
        }
    }
}

OBL_TEST_CASE("gui_patch.refuses_colliding_derived_ids_and_supports_explicit_id")
{
    const std::string colliding = R"(
DialogItem Dup(0, 0, 800, 600, None, 0, 0)
{
	Button(10, 10, 110, 34, btn, None, ExitDialog, None)
	Button(10, 50, 110, 74, btn, None, ExitDialog, None)
}
)";
    std::vector<std::string> ids;
    std::string error;
    OBL_CHECK(!gp::DeriveControlIds(colliding, ids, error));
    OBL_CHECK(Contains(error, "Dup.Button.ExitDialog"));

    const std::string disambiguated = R"(
DialogItem Dup(0, 0, 800, 600, None, 0, 0)
{
	Button(10, 10, 110, 34, btn, None, ExitDialog, None) id=first_exit
	Button(10, 50, 110, 74, btn, None, ExitDialog, None) id=second_exit
}
)";
    OBL_REQUIRE(gp::DeriveControlIds(disambiguated, ids, error));
    OBL_REQUIRE(ids.size() == 2u);
    OBL_CHECK_EQ(ids[0], "first_exit");
    OBL_CHECK_EQ(ids[1], "second_exit");
}

OBL_TEST_CASE("gui_patch.operations_add_hide_move_and_anchor")
{
    const std::vector<std::string> active = {"mod_a"};
    const gp::PatchSource patch{
            "mod_a",
            "mods/mod_a/gui/main_menu.patch.json",
            R"json({
                "format": "obl.gui_patch",
                "version": 1,
                "ops": [
                    { "op": "hide_control", "id": "MainMenu.Button.LoadGameMenu" },
                    { "op": "move_control", "id": "MainMenu.Button.ShowScenSel", "x": 100, "y": 200 },
                    { "op": "add_control", "dialog": "MainMenu", "at": "back", "id": "wide_bg",
                      "control": "TGA(0, 0, 1066, 600, wide_bg.tga)", "anchor": "stretch" },
                    { "op": "add_control", "dialog": "MainMenu", "slot": "extra_buttons", "id": "mod_btn",
                      "control": "Button(0, 0, 180, 40, l0_menu_start, None, Mod:mod_a.open, None, TIP_MOD)" },
                    { "op": "add_dialog",
                      "dialog": "DialogItem ModPanel(0, 0, 400, 300, l0_play_panel, 99, 1) { Button(10, 10, 110, 34, l0_play_button, CLOSE, ExitDialog, None) }",
                      "anchor": "center" },
                    { "op": "set_anchor", "dialog": "MainMenu", "anchor": "stretch" }
                ]
            })json",
    };

    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kSampleMenu, std::span(&patch, 1), active, 1066, 600, out, error));

    // Hidden control is omitted from emitted script.
    OBL_CHECK(!Contains(out.scriptText, "LoadGameMenu"));
    // Moved control keeps its 180x40 size at (100, 200).
    OBL_CHECK(Contains(out.scriptText, "Button(100, 200, 280, 240, l0_menu_start"));
    // MainMenu stretched to 1066x600 and background TGA stretched to 1066x600 at the back (before l0_welcome.tga).
    OBL_CHECK(Contains(out.scriptText, "DialogItem MainMenu(0, 0, 1066, 600, None, 0, 0)"));
    const size_t widePos = out.scriptText.find("TGA(0, 0, 1066, 600, wide_bg.tga)");
    const size_t origPos = out.scriptText.find("TGA(0, 0, 800, 600, l0_welcome.tga)");
    OBL_CHECK(widePos != std::string::npos);
    OBL_CHECK(origPos != std::string::npos);
    OBL_CHECK(widePos < origPos);
    // Slot placed mod_btn at (270, 560, 450, 600).
    OBL_CHECK(Contains(out.scriptText, "Button(270, 560, 450, 600, l0_menu_start, None, Mod:mod_a.open"));
    // Added dialog centered at 1066x600: x0 = (1066 - 400)/2 = 333, y0 = (600 - 300)/2 = 150.
    OBL_CHECK(Contains(out.scriptText, "DialogItem ModPanel(333, 150, 733, 450, l0_play_panel, 99, 1)"));
    // Bindings contain mod_btn and wide_bg.
    const auto hasBinding = [&](std::string_view id) {
        return std::any_of(out.bindings.begin(), out.bindings.end(), [&](const gp::ControlBinding& b) { return b.id == id; });
    };
    OBL_CHECK(hasBinding("mod_btn"));
    OBL_CHECK(hasBinding("wide_bg"));
    OBL_CHECK(hasBinding("ModPanel.Button.ExitDialog"));
}

OBL_TEST_CASE("gui_patch.adds_dialog_to_layout_with_slash_separators")
{
    constexpr std::string_view kBase = "/\r\n"
                                       "/ Layout comments may include text\r\n"
                                       "Define SharedPanel\r\n"
                                       "{\r\n"
                                       "  Image(0, 0, 10, 10, panel_image)\r\n"
                                       "}\r\n"
                                       "MainItem {\n"
                                       "  / \t\n"
                                       "  SharedPanel\r\n"
                                       "  Button(10, 20, 110, 60, build_button, None, BuildList, None)\n"
                                       "}\n"
                                       "/";
    const gp::PatchSource patch{
            "mod_a",
            "mods/mod_a/gui/in_game.patch.json",
            R"json({
                "format": "obl.gui_patch",
                "version": 1,
                "ops": [
                    { "op": "add_dialog",
                      "dialog": "DialogItem ModPanel(0, 0, 200, 100, None, 0, 0) { Button(10, 10, 110, 34, close_button, None, ExitDialog, None) }" }
                ]
            })json",
    };
    const std::vector<std::string> active = {"mod_a"};
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kBase, std::span(&patch, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "Define SharedPanel\r\n{"));
    OBL_CHECK(Contains(out.scriptText, "\tSharedPanel\r\n"));
    OBL_CHECK(Contains(out.scriptText, "Button(10, 20, 110, 60, build_button, None, BuildList, None)"));
    OBL_CHECK(Contains(out.scriptText, "DialogItem ModPanel(0, 0, 200, 100, None, 0, 0)"));
    OBL_CHECK(Contains(out.scriptText, "Button(10, 10, 110, 34, close_button, None, ExitDialog, None)"));

    std::vector<std::string> ids;
    OBL_REQUIRE(gp::DeriveControlIds(out.scriptText, ids, error));
    OBL_CHECK(std::find(ids.begin(), ids.end(), "MainItem.Button.BuildList") != ids.end());
    OBL_CHECK(std::find(ids.begin(), ids.end(), "ModPanel.Button.ExitDialog") != ids.end());

    OBL_CHECK(!gp::ApplyPatches("/\nUnexpected\n", std::span(&patch, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(error, "base GUI layout: unexpected top-level command \"Unexpected\""));
}

OBL_TEST_CASE("gui_patch.preserves_existing_controls_with_ambiguous_ids")
{
    constexpr std::string_view kBase = R"(
DialogItem Options(0, 0, 400, 200, None, 0, 0)
{
    Image(0, 0, 10, 10, divider)
    Image(20, 0, 30, 10, divider)
    CheckBox(40, 0, 60, 20 check_box, SampleSetting)
    ComboBox(80, 0, 130, 20, SampleList, 5, 0, 0, 1, 0, )
}
)";
    const std::vector<std::string> active = {"mod_a"};
    gp::PatchSource patch{
            "mod_a",
            "mods/mod_a/gui/in_game.patch.json",
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"set_anchor","dialog":"Options","anchor":"top_left"}]})json",
    };
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kBase, std::span(&patch, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "Image(0, 0, 10, 10, divider)"));
    OBL_CHECK(Contains(out.scriptText, "Image(20, 0, 30, 10, divider)"));
    OBL_CHECK(Contains(out.scriptText, "CheckBox(40, 0, 60, 20, check_box, SampleSetting)"));
    OBL_CHECK(Contains(out.scriptText, "ComboBox(80, 0, 130, 20, SampleList, 5, 0, 0, 1, 0, )"));
    OBL_REQUIRE(out.bindings.size() == 2u);
    OBL_CHECK_EQ(out.bindings.front().id, "Options.CheckBox.SampleSetting");
    OBL_CHECK_EQ(out.bindings.front().childIndex, 2u);

    patch.jsonText = R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"hide_control","id":"Options.Image.divider"}]})json";
    OBL_CHECK(!gp::ApplyPatches(kBase, std::span(&patch, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(error, "ambiguous control id \"Options.Image.divider\""));
}

OBL_TEST_CASE("gui_patch.reads_nested_control_names_for_inspection")
{
    constexpr std::string_view kBase = R"(
DialogItem Options(0, 0, 400, 200, None, 0, 0)
{
    TabWindow(0, 0, 400, 200, 0)
    {
        <TABFirst(0, 0, 100, 24, tab_sprite)> {}
        <TABSecond(100, 0, 200, 24, tab_sprite)>
        {
            CheckBox(0, 30, 20, 50, checkbox_sprite, SampleSetting)
        }
    }
}
)";
    std::vector<gp::ControlBinding> bindings;
    gp::ReadControlNames(kBase, bindings);
    OBL_REQUIRE(bindings.size() == 4u);
    OBL_CHECK_EQ(bindings[2].id, "Options.TabWindow.TabWindow.TABSecond");
    OBL_CHECK_EQ(bindings[3].id, "Options.TabWindow.TabWindow.TABSecond.CheckBox.SampleSetting");
    OBL_CHECK_EQ(bindings[3].containerName, "Options");
    OBL_CHECK_EQ(bindings[3].childIndex, 0u);
    OBL_CHECK((bindings[3].descendants == std::vector<size_t>{1, 0}));
    for (const auto& binding : bindings) OBL_CHECK(binding.inspectionOnly);
}

OBL_TEST_CASE("gui_patch.bindings_skip_nodes_without_a_widget")
{
    constexpr std::string_view kBase = R"(
MainItem {
    Button(0, 0, 10, 10, graphic, None, BuildList, None)
    TickerText(0, 20, 100, 30)
    Button(20, 0, 30, 10, graphic, None, ShowGoal, None)
    TabWindow(0, 40, 100, 80, 0)
    {
        TickerText(0, 50, 100, 60)
        <TABFirst(0, 40, 50, 50, tab_sprite)> {}
    }
}
)";
    std::vector<gp::ControlBinding> bindings;
    gp::ReadControlNames(kBase, bindings);
    OBL_REQUIRE(bindings.size() == 4u);
    OBL_CHECK_EQ(bindings[0].id, "MainItem.Button.BuildList");
    OBL_CHECK_EQ(bindings[0].childIndex, 0u);
    OBL_CHECK_EQ(bindings[1].id, "MainItem.Button.ShowGoal");
    OBL_CHECK_EQ(bindings[1].childIndex, 1u);
    OBL_CHECK_EQ(bindings[2].childIndex, 2u);
    OBL_CHECK_EQ(bindings[3].id, "MainItem.TabWindow.TabWindow.TABFirst");
    OBL_CHECK((bindings[3].descendants == std::vector<size_t>{0}));

    const std::vector<std::string> active = {"mod_a"};
    const gp::PatchSource patch{
            "mod_a",
            "mods/mod_a/gui/in_game.patch.json",
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"hide_control","id":"MainItem.Button.BuildList"}]})json",
    };
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kBase, std::span(&patch, 1), active, 800, 600, out, error));
    // The strip itself stays in the script; it only takes no child index.
    OBL_CHECK(Contains(out.scriptText, "TickerText(0, 20, 100, 30)"));
    OBL_REQUIRE(!out.bindings.empty());
    OBL_CHECK_EQ(out.bindings.front().id, "MainItem.Button.ShowGoal");
    OBL_CHECK_EQ(out.bindings.front().childIndex, 0u);
}

OBL_TEST_CASE("gui_patch.slot_order_across_two_mods_column_and_row")
{
    const std::string base = R"(
DialogItem Menu(0, 0, 800, 600, None, 0, 0)
{
	Slot(col_slot, 100, 200, 280, 400, column, 10)
	Slot(row_slot, 50, 500, 750, 540, row, 8)
}
)";
    const std::vector<std::string> active = {"first_mod", "second_mod"};
    const std::vector<gp::PatchSource> patches = {
            {"first_mod", "mods/first_mod/gui/main_menu.patch.json", R"json({
                "format": "obl.gui_patch", "version": 1, "ops": [
                    { "op": "add_control", "dialog": "Menu", "slot": "col_slot", "id": "c1",
                      "control": "Button(0, 0, 120, 30, b, None, Mod:first_mod.c1, None)" },
                    { "op": "add_control", "dialog": "Menu", "slot": "row_slot", "id": "r1",
                      "control": "Button(0, 0, 80, 24, b, None, Mod:first_mod.r1, None)" }
                ]
            })json"},
            {"second_mod", "mods/second_mod/gui/main_menu.patch.json", R"json({
                "format": "obl.gui_patch", "version": 1, "ops": [
                    { "op": "add_control", "dialog": "Menu", "slot": "col_slot", "id": "c2",
                      "control": "Button(0, 0, 120, 30, b, None, Mod:second_mod.c2, None)" },
                    { "op": "add_control", "dialog": "Menu", "slot": "row_slot", "id": "r2",
                      "control": "Button(0, 0, 90, 24, b, None, Mod:second_mod.r2, None)" }
                ]
            })json"},
    };

    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(base, patches, active, 800, 600, out, error));
    // Column: c1 at y=200..230, c2 at y=240..270 (30 + 10 spacing).
    OBL_CHECK(Contains(out.scriptText, "Button(100, 200, 220, 230, b, None, Mod:first_mod.c1"));
    OBL_CHECK(Contains(out.scriptText, "Button(100, 240, 220, 270, b, None, Mod:second_mod.c2"));
    // Row: r1 at x=50..130, r2 at x=138..228 (80 + 8 spacing).
    OBL_CHECK(Contains(out.scriptText, "Button(50, 500, 130, 524, b, None, Mod:first_mod.r1"));
    OBL_CHECK(Contains(out.scriptText, "Button(138, 500, 228, 524, b, None, Mod:second_mod.r2"));
}

OBL_TEST_CASE("gui_patch.anchors_at_4_3_and_16_9")
{
    const gp::Rect box{680, 540, 780, 580}; // 100x40, right margin 20, bottom margin 20 at 800x600
    // 4:3 (800x600): all anchors keep the reference coordinates.
    OBL_CHECK(gp::ApplyAnchor(box, gp::Anchor::Left, 800, 600, 800, 600) == box);
    OBL_CHECK(gp::ApplyAnchor(box, gp::Anchor::Right, 800, 600, 800, 600) == box);
    OBL_CHECK(gp::ApplyAnchor(box, gp::Anchor::BottomRight, 800, 600, 800, 600) == box);
    OBL_CHECK(gp::ApplyAnchor({0, 0, 800, 600}, gp::Anchor::Center, 800, 600, 800, 600) == (gp::Rect{0, 0, 800, 600}));
    OBL_CHECK(gp::ApplyAnchor({0, 0, 800, 600}, gp::Anchor::Stretch, 800, 600, 800, 600) == (gp::Rect{0, 0, 800, 600}));

    // 16:9 (1066x600 and 1280x720).
    OBL_CHECK(gp::ApplyAnchor(box, gp::Anchor::Right, 800, 600, 1066, 600) == (gp::Rect{946, 540, 1046, 580}));
    OBL_CHECK(gp::ApplyAnchor(box, gp::Anchor::BottomRight, 800, 600, 1280, 720) == (gp::Rect{1160, 660, 1260, 700}));
    OBL_CHECK(gp::ApplyAnchor({0, 0, 800, 600}, gp::Anchor::Center, 800, 600, 1066, 600) == (gp::Rect{133, 0, 933, 600}));
    OBL_CHECK(gp::ApplyAnchor({0, 0, 800, 600}, gp::Anchor::Center, 800, 600, 1280, 720) == (gp::Rect{240, 60, 1040, 660}));
    OBL_CHECK(gp::ApplyAnchor({0, 0, 800, 600}, gp::Anchor::Stretch, 800, 600, 1280, 720) == (gp::Rect{0, 0, 1280, 720}));
    OBL_CHECK(gp::ApplyAnchor({20, 10, 780, 590}, gp::Anchor::Stretch, 800, 600, 1066, 600) == (gp::Rect{20, 10, 1046, 590}));

    gp::Anchor parsed = gp::Anchor::None;
    OBL_CHECK(gp::ParseAnchor("centre", parsed) && parsed == gp::Anchor::Center);
    OBL_CHECK(gp::ParseAnchor("center", parsed) && parsed == gp::Anchor::Center);
    OBL_CHECK(gp::ParseAnchor("stretch", parsed) && parsed == gp::Anchor::Stretch);
    OBL_CHECK(!gp::ParseAnchor("diagonal", parsed));
}

OBL_TEST_CASE("gui_patch.mod_world_actions_are_split_and_the_mod_must_be_active")
{
    std::string mod, action, error;
    int32_t value = 0;
    OBL_CHECK(gp::IsModWorldAction("ModWorld:a.b=1"));
    OBL_CHECK(!gp::IsModWorldAction("Mod:a.b"));
    OBL_REQUIRE(gp::ParseModWorldAction("ModWorld:my_mod.loan-2=-3", mod, action, value, error));
    OBL_CHECK(mod == "my_mod" && action == "loan-2" && value == -3);
    for (const char* bad : {"ModWorld:my_mod.loan", "ModWorld:my_mod=1", "ModWorld:.loan=1", "ModWorld:my_mod.=1",
                 "ModWorld:my_mod.loan=", "ModWorld:my_mod.loan=x", "ModWorld:my_mod.loan=1.5", "ModWorld:my_mod.loan=2147483648",
                 "ModWorld:My Mod.loan=1", "ModWorld:my_mod.Loan=1"})
        OBL_CHECK(!gp::ParseModWorldAction(bad, mod, action, value, error));

    const std::vector<std::string> active = {"my_mod"};
    OBL_CHECK(gp::ValidateModWorldAction("ModWorld:my_mod.loan=1", active, mod, action, value, error));
    OBL_CHECK(!gp::ValidateModWorldAction("ModWorld:other.loan=1", active, mod, action, value, error) && Contains(error, "not active"));

    // A patch button with the action loads when its mod is active and is refused when it is not.
    const std::string patch = R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu",
        "control":"Button(0,0,10,10,b,None,ModWorld:my_mod.loan=2,None)"}]})json";
    const gp::PatchSource source{"my_mod", "mods/my_mod/gui/main_menu.patch.json", patch};
    gp::ApplyResult out;
    OBL_CHECK(gp::ApplyPatches(kSampleMenu, std::span(&source, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "ModWorld:my_mod.loan=2"));
    const std::vector<std::string> none;
    OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&source, 1), none, 800, 600, out, error) && Contains(error, "not active"));

    // HireStaff:<staff_key> parses and validates in patch buttons.
    std::string staffKey;
    OBL_CHECK(gp::IsHireStaffAction("HireStaff:spa_attendant"));
    OBL_CHECK(!gp::IsHireStaffAction("HireNewStaff"));
    OBL_REQUIRE(gp::ParseHireStaffAction("HireStaff:spa_attendant", staffKey, error));
    OBL_CHECK(staffKey == "spa_attendant");
    for (const char* bad : {"HireStaff:", "HireStaff:bad key", "HireStaff:../evil"})
        OBL_CHECK(!gp::ParseHireStaffAction(bad, staffKey, error));
    const std::string hirePatch = R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu",
        "control":"Button(0,0,10,10,b,None,HireStaff:spa_attendant,None)"}]})json";
    const gp::PatchSource hireSource{"my_mod", "mods/my_mod/gui/main_menu.patch.json", hirePatch};
    OBL_CHECK(gp::ApplyPatches(kSampleMenu, std::span(&hireSource, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "HireStaff:spa_attendant"));
}

OBL_TEST_CASE("gui_patch.variable_mod_bindings_need_an_active_mod_and_a_valid_key")
{
    namespace gv = obl::gui_variable;
    gv::ModBinding binding;
    OBL_REQUIRE(gv::ParseModBinding("ModVar:my_mod.score", binding));
    OBL_CHECK(binding.kind == gv::ModBindingKind::WorldVariable);
    OBL_CHECK(binding.mod == "my_mod" && binding.name == "score");
    OBL_REQUIRE(gv::ParseModBinding("ModValue:my_mod.Status-2", binding));
    OBL_CHECK(binding.kind == gv::ModBindingKind::PresentationValue);
    OBL_CHECK(binding.mod == "my_mod" && binding.name == "Status-2");
    for (const char* bad : {"ModVar:my_mod", "ModVar:my_mod.", "ModVar:.score", "ModVar:my_mod.a.b", "ModVar:my mod.score",
                 "ModVar:my_mod.sc ore", "ModVar:My-Mod.score", "ModValue:my_mod", "Other:my_mod.score"})
        OBL_CHECK(!gv::ParseModBinding(bad, binding));
    OBL_CHECK(gv::HasModBindingPrefix("ModValue:broken"));
    OBL_CHECK(!gv::HasModBindingPrefix("GuiValue:my_mod.score"));
    OBL_CHECK(!gv::HasModBindingPrefix("PlayerMoney"));

    const std::vector<std::string> active = {"my_mod"};
    const std::string maxName(32, 'a');
    const std::string patch = R"json({"format":"obl.gui_patch","version":1,"ops":[
        {"op":"add_control","dialog":"MainMenu","control":"Variable(0,0,10,10,ModVar:my_mod.score,0,16777215,0) id=world_value"},
        {"op":"add_control","dialog":"MainMenu","control":"Variable(0,0,10,10,ModValue:my_mod.)json" +
            maxName + R"json(,0,16777215,0) id=script_value"}]})json";
    const gp::PatchSource source{"my_mod", "mods/my_mod/gui/main_menu.patch.json", patch};
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kSampleMenu, std::span(&source, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "ModVar:my_mod.score"));
    OBL_CHECK(Contains(out.scriptText, "ModValue:my_mod." + maxName));
    const std::vector<std::string> none;
    OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&source, 1), none, 800, 600, out, error) && Contains(error, "not active"));

    auto expectFail = [&](std::string_view control, std::string_view expected) {
        const std::string jsonText =
                std::string(R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","control":")json") +
                std::string(control) + R"json("}]})json";
        const gp::PatchSource bad{"my_mod", "mods/my_mod/gui/main_menu.patch.json", jsonText};
        OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&bad, 1), active, 800, 600, out, error));
        OBL_CHECK(Contains(error, expected));
    };
    expectFail("Variable(0,0,10,10,ModVar:my_mod,0,16777215,0)", "expected");
    expectFail("Variable(0,0,10,10,ModVar:my_mod." + std::string(33, 'a') + ",0,16777215,0)", "longer than 32");
}

OBL_TEST_CASE("gui_patch.text_fields_edit_an_active_mod_presentation_value")
{
    const std::vector<std::string> active = {"my_mod"};
    auto expectFail = [&](std::string_view control, std::string_view expected) {
        const std::string jsonText =
                std::string(R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","control":")json") +
                std::string(control) + R"json("}]})json";
        const gp::PatchSource bad{"my_mod", "mods/my_mod/gui/main_menu.patch.json", jsonText};
        gp::ApplyResult out;
        std::string error;
        OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&bad, 1), active, 800, 600, out, error));
        OBL_CHECK(Contains(error, expected));
    };
    expectFail("TextField(0,0,10,10,ModVar:my_mod.score,0,16777215)", "ModValue");
    expectFail("TextField(0,0,10,10,PlayerMoney,0,16777215)", "ModValue");
    expectFail("TextField(0,0,10,10,ModValue:my_mod,0,16777215)", "expected");
    expectFail("TextField(0,0,10,10,ModValue:my_mod.a.b,0,16777215)", "expected");
    expectFail("TextField(0,0,10,10,ModValue:my_mod." + std::string(33, 'a') + ",0,16777215)", "longer than 32");

    const std::string maxName(32, 'b');
    const std::string patch = R"json({"format":"obl.gui_patch","version":1,"ops":[
        {"op":"add_control","dialog":"MainMenu","control":"TextField(0,0,10,10,ModValue:my_mod.)json" +
            maxName + R"json(,0,16777215) id=name_field"}]})json";
    const gp::PatchSource source{"my_mod", "mods/my_mod/gui/main_menu.patch.json", patch};
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kSampleMenu, std::span(&source, 1), active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "ModValue:my_mod." + maxName));
    const std::vector<std::string> none;
    OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&source, 1), none, 800, 600, out, error) && Contains(error, "not active"));
}

OBL_TEST_CASE("gui_patch.errors_name_mod_file_and_operation")
{
    const std::vector<std::string> active = {"good_mod"};
    auto expectFail = [&](std::string_view jsonText, std::string_view expect1, std::string_view expect2) {
        const gp::PatchSource patch{"good_mod", "mods/good_mod/gui/main_menu.patch.json", std::string(jsonText)};
        gp::ApplyResult out;
        std::string error;
        OBL_CHECK(!gp::ApplyPatches(kSampleMenu, std::span(&patch, 1), active, 800, 600, out, error));
        OBL_CHECK(Contains(error, "good_mod"));
        OBL_CHECK(Contains(error, "main_menu.patch.json"));
        OBL_CHECK(Contains(error, expect1));
        OBL_CHECK(Contains(error, expect2));
    };

    expectFail("{bad", "invalid JSON", "good_mod");
    expectFail(R"({"format":"other","version":1,"ops":[]})", "unknown format", "obl.gui_patch");
    expectFail(R"({"format":"obl.gui_patch","version":9,"ops":[]})", "unsupported version", "1");
    expectFail(R"({"format":"obl.gui_patch","version":1,"ops":[{"op":"teleport"}]})", "op #0", "teleport");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"NoSuch","control":"Button(0,0,10,10,b,None,ExitDialog,None)"}]})json",
            "add_control", "NoSuch");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","slot":"missing_slot","control":"Button(0,0,10,10,b,None,ExitDialog,None)"}]})json",
            "add_control", "missing_slot");
    expectFail(R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"hide_control","id":"NoSuch.Control"}]})json", "hide_control",
            "NoSuch.Control");
    expectFail(R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"NoSuch.Control","x":1,"y":2}]})json",
            "move_control", "NoSuch.Control");
    expectFail(R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"set_anchor","dialog":"MainMenu","anchor":"bogus"}]})json",
            "set_anchor", "bogus");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","control":"Button(0,0,10,10,b,None,Mod:inactive_mod.ping,None)"}]})json",
            "add_control", "inactive_mod");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_dialog","dialog":"DialogItem MainMenu(0,0,100,100,None,0,0){}"}]})json",
            "add_dialog", "already exists");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","control":"Button(3000000000,0,10,10,b,None,ExitDialog,None)"}]})json",
            "add_control", "invalid bounds coordinate");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_dialog","dialog":"DialogItem OverflowSlot(0,0,100,100,None,0,0){ Slot(s,0,0,10,10,column,3000000000) }"}]})json",
            "add_dialog", "invalid spacing");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"MainMenu.Button.ShowScenSel","x":3000000000,"y":0}]})json",
            "move_control", "integer");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"MainMenu.Button.ShowScenSel","x":-3000000000,"y":0}]})json",
            "move_control", "integer");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","at":[0,0,3000000000,10],"control":"Button(0,0,10,10,b,None,ExitDialog,None)"}]})json",
            "add_control", "\"at\"");
    expectFail(
            R"json({"format":"obl.gui_patch","version":1,"ops":[{"op":"add_control","dialog":"MainMenu","id":"bad id!","control":"Button(0,0,10,10,b,None,ExitDialog,None)"}]})json",
            "add_control", "invalid \"id\"");
}

OBL_TEST_CASE("gui_patch.no_patches_returns_base_text_byte_identical")
{
    const obl::test::TempPath tmp("obl-gui-patch-noop");
    const fs::path pack = tmp.path / "packs" / "l0";
    fs::create_directories(pack / "gui");
    const std::vector<std::string> savedMods = obl::pack_path::ActiveMods();
    obl::pack_path::SetActiveMods({});

    const std::string base = ReadL0Gui("main_menu.gui");
    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPackPatches(pack, "main_menu", base, {}, 800, 600, out, error));
    OBL_CHECK_EQ(out.scriptText, base);
    OBL_CHECK(out.bindings.empty());

    // Now add a mod with a patch and verify load-order discovery works.
    WriteFile(tmp.path / "mods" / "alpha" / "gui" / "main_menu.patch.json",
            R"({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"MainMenu.Button.ShowScenSel","x":12,"y":34}]})");
    WriteFile(tmp.path / "mods" / "beta" / "gui" / "main_menu.patch.json",
            R"({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"MainMenu.Button.ShowScenSel","x":56,"y":78}]})");
    obl::pack_path::SetActiveMods({"alpha", "beta"});

    OBL_REQUIRE(gp::ApplyPackPatches(pack, "main_menu", base, obl::pack_path::ActiveMods(), 800, 600, out, error));
    // Later mod ("beta") wins on move_control of the same control.
    OBL_CHECK(Contains(out.scriptText, "Button(56, 78, 236, 118, l0_menu_start"));

    obl::pack_path::SetActiveMods(savedMods);
}

OBL_TEST_CASE("gui_patch.own_layer_adds_mods_button_and_screen_under_mods")
{
    const auto own = obl::own_layer::GuiPatches("main_menu");
    OBL_REQUIRE(own.size() == 1);
    OBL_CHECK(obl::own_layer::GuiPatches("play_gui").empty());

    gp::ApplyResult out;
    std::string error;
    OBL_REQUIRE(gp::ApplyPatches(kSampleMenu, own, {}, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "OwnButton(290, 0, 530, 38, OBL_MENU_MODS, ModsScreen)"));
    OBL_CHECK(Contains(out.scriptText, "DialogItem ModsScreen"));
    OBL_CHECK(Contains(out.scriptText, "ModsPanel(0, 0, 800, 600)"));

    // A mod sitting above the own layer can move the Mods button by its id.
    const std::vector<gp::PatchSource> both = {
            own[0],
            {"restyle", "main_menu.patch.json",
                    R"({"format":"obl.gui_patch","version":1,"ops":[{"op":"move_control","id":"mods_button","x":10,"y":20}]})"},
    };
    const std::vector<std::string> active = {"restyle"};
    OBL_REQUIRE(gp::ApplyPatches(kSampleMenu, both, active, 800, 600, out, error));
    OBL_CHECK(Contains(out.scriptText, "OwnButton(10, 20, 250, 58, OBL_MENU_MODS, ModsScreen)"));
}

OBL_TEST_CASE("gui_patch.bar_width_resolves_main_item_anchors_without_moving_dialogs")
{
    constexpr const char* kHudScript = "MainItem {\n"
                                       "\tImage(B0, 88, 800, 0, l0_play_bar, None)\n"
                                       "}\n"
                                       "DialogItem HudDialog(0, 0, 400, 300, l0_play_panel, 0, 0) {\n"
                                       "\tButton(10, 10, 110, 34, l0_play_button, L0_PLAY_SHOWGOAL, ShowGoal, None, L0_PLAY_SHOWGOAL)\n"
                                       "}\n";
    const std::vector<gp::PatchSource> patches = {{
            "bar_mod",
            "in_game.patch.json",
            R"json({"format":"obl.gui_patch","version":1,"ops":[
                {"op":"add_control","dialog":"MainItem","id":"bar_right","anchor":"bottom_right",
                 "control":"Button(692, 568, 792, 592, l0_play_button, L0_PLAY_SHOWGOAL, ShowGoal, None, L0_PLAY_SHOWGOAL)"},
                {"op":"set_anchor","dialog":"HudDialog","anchor":"bottom_right"}
            ]})json",
    }};
    const std::vector<std::string> active = {"bar_mod"};
    gp::ApplyResult wideOut, barOut;
    std::string error;

    // Without barWidth, MainItem anchors resolve against 1280x720.
    OBL_REQUIRE(gp::ApplyPatches(kHudScript, patches, active, 1280, 720, wideOut, error));
    OBL_CHECK(Contains(wideOut.scriptText, "Button(1172, 688, 1272, 712, l0_play_button"));
    OBL_CHECK(Contains(wideOut.scriptText, "DialogItem HudDialog(480, 120, 880, 420,"));

    // With barWidth = 800, MainItem anchors resolve against 800x720 while dialogs keep 1280x720.
    OBL_REQUIRE(gp::ApplyPatches(kHudScript, patches, active, 1280, 720, barOut, error, nullptr, 800));
    OBL_CHECK(Contains(barOut.scriptText, "Button(692, 688, 792, 712, l0_play_button"));
    OBL_CHECK(Contains(barOut.scriptText, "DialogItem HudDialog(480, 120, 880, 420,"));
}
