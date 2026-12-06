// The presentation scripts of mods (src/game/mods/script_runtime.h): load order, errors that switch off one mod, the instruction
// budget, the memory cap, the sandbox, the command list, the store, and the reference page's lists against the engine's.

#include "unit_test.h"

#include "core/key_code.h"
#include "game/events/event_state.h"
#include "game/game/command.h"
#include "game/game/game_accessors.h"
#include "game/game/start_settings.h"
#include "core/key_names.h"
#include "game/map/grid_math.h"
#include "game/mods/game_queries.h"
#include "game/mods/mod_settings_file.h"
#include "game/mods/script_runtime.h"
#include "game/objects/object_building.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_scenery.h"
#include "game/objects/object_shark.h"
#include "game/objects/object_staff.h"
#include "temp_dir.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <utility>
#include <vector>

using namespace obl;

namespace {

struct FakeMusic : mods::MusicControl {
    std::vector<mods::MusicTrack> tracks = {{"day.mp3", mods::MusicMode::Day}, {"night.mp3", mods::MusicMode::Night}};
    std::optional<mods::MusicState> state = mods::MusicState{"day.mp3", true, mods::MusicMode::Auto};
    std::vector<std::string> calls;

    std::optional<mods::MusicState> Current() const override { return state; }
    std::vector<mods::MusicTrack> Tracks() const override { return tracks; }
    void Next() override
    {
        calls.push_back("next");
        if (state) state->track = "night.mp3";
    }
    void Previous() override
    {
        calls.push_back("prev");
        if (state) state->track = "day.mp3";
    }
    void Play(std::string_view name) override
    {
        calls.push_back("play " + std::string(name));
        if (state) {
            state->track = name;
            state->playing = true;
        }
    }
    void SetMode(mods::MusicMode mode) override
    {
        calls.push_back("mode " + std::string(mode == mods::MusicMode::Auto ? "auto" : mode == mods::MusicMode::Day ? "day" : "night"));
        if (state) state->mode = mode;
    }
};

struct FakeSound : mods::SoundControl {
    std::vector<std::string> samples = {"beep", "splash"};
    std::vector<std::string> played;

    bool Has(std::string_view name) const override { return std::find(samples.begin(), samples.end(), name) != samples.end(); }
    void Play(std::string_view name) override { played.emplace_back(name); }
};

struct FakeHost : mods::ScriptHost,
                  mods::ScriptCommandHost,
                  mods::ScriptStoreHost,
                  mods::ScriptAudioHost,
                  mods::ScriptInputHost,
                  mods::ScriptCameraHost,
                  mods::ScriptGuiHost,
                  mods::ScriptOverlayHost,
                  mods::ScriptActionHost,
                  mods::ScriptGameQueryHost {
    std::vector<std::string> lines;
    std::vector<std::string> commands; // text form
    bool inWorld = true;
    std::map<std::string, std::string> settings; // "<mod>.<key>" -> the text the player's openbeach.ini would hold
    mods::MusicControl* music = nullptr;
    mods::MusicControl* Music() override { return music; }
    mods::SoundControl* sound = nullptr;
    mods::SoundControl* Sound() override { return sound; }
    mods::GameStore gameStore;
    mods::GameStore* GameStoreValues() override { return &gameStore; }
    std::optional<std::string> ReadSetting(const std::string& mod, const std::string& key) const override
    {
        const auto it = settings.find(mod + "." + key);
        return it == settings.end() ? std::nullopt : std::optional<std::string>(it->second);
    }
    std::map<std::string, std::string> guiValues; // "<mod>.<name>" -> the presentation value obl.gui.value reads
    std::optional<std::string> GuiValue(const std::string& mod, const std::string& name) override
    {
        const auto it = guiValues.find(mod + "." + name);
        return it == guiValues.end() ? std::nullopt : std::optional<std::string>(it->second);
    }
    std::vector<mods::ActionInfo> actions;
    std::vector<std::pair<std::string, std::string>> binds;
    std::vector<mods::ActionInfo> Actions() override { return actions; }
    std::string BindAction(const std::string& name, const std::string& keys) override
    {
        binds.emplace_back(name, keys);
        return keys == "refused" ? "no way" : std::string();
    }
    std::vector<mods::SyntheticInput> inputs;
    std::optional<mods::CameraView> camera;
    std::optional<mods::PlacementView> placement;
    std::optional<mods::GuiControlView> control;
    std::optional<mods::GuiBoundsView> dialog;
    std::vector<std::string> releasedKeys;
    std::vector<mods::GuiRequest> gui;
    std::vector<mods::OverlayOp> overlay;
    std::optional<mods::GameSnapshot> snapshot;
    // The world queries: what the fake answers, and what the script asked for.
    std::vector<std::string> customStaffKeys;
    bool HasCustomStaff(std::string_view key) const override
    {
        return std::find(customStaffKeys.begin(), customStaffKeys.end(), key) != customStaffKeys.end();
    }
    bool world = false;
    std::vector<std::string> queries;
    mods::GuestQuery lastGuestQuery;
    static mods::ScriptData Sample(const std::string& what)
    {
        using D = mods::ScriptData;
        return D::Map()
                .Set("what", D::Text(what))
                .Set("n", D::Number(2.5))
                .Set("flag", D::Bool(true))
                .Set("list", D::List().Add(D::Number(1)).Add(D::Text("a")));
    }
    mods::ScriptData QueryFinances() override
    {
        queries.push_back("finances");
        return world ? Sample("finances") : mods::ScriptData{};
    }
    mods::ScriptData QueryResort() override
    {
        queries.push_back("resort");
        return world ? Sample("resort") : mods::ScriptData{};
    }
    mods::ScriptData QueryBuilding(uint32_t id) override
    {
        queries.push_back("building " + std::to_string(id));
        return world && id == 7 ? Sample("building") : mods::ScriptData{};
    }
    mods::ScriptData QueryGuests(const mods::GuestQuery& query) override
    {
        lastGuestQuery = query;
        queries.push_back("guests");
        return world ? mods::ScriptData::List().Add(Sample("guest")) : mods::ScriptData{};
    }
    mods::ScriptData QueryGuest(uint32_t id) override
    {
        queries.push_back("guest " + std::to_string(id));
        return world && id == 3 ? Sample("guest") : mods::ScriptData{};
    }
    mods::ScriptData QueryStaff() override
    {
        queries.push_back("staff");
        return world ? mods::ScriptData::List().Add(Sample("staff")) : mods::ScriptData{};
    }
    mods::ScriptData QueryModVar(const std::string& mod, const std::string& name) override
    {
        queries.push_back("mod_var " + mod + "." + name);
        return world && mod == "wm" && name == "score" ? mods::ScriptData::Number(41) : mods::ScriptData{};
    }
    mods::ScriptData QueryObjectParam(uint32_t object, const std::string& mod, const std::string& key) override
    {
        queries.push_back("object_param " + std::to_string(object) + " " + mod + "." + key);
        return world && object == 7 && mod == "wm" && key == "mode" ? mods::ScriptData::Number(2) : mods::ScriptData{};
    }
    void Log(const std::string& line) override { lines.push_back(line); }
    void SubmitCommand(command::Command command) override { commands.push_back(command::Format(command)); }
    bool InWorld() const override { return inWorld; }
    void SynthesizeInput(const mods::SyntheticInput& input) override { inputs.push_back(input); }
    void ReleaseSyntheticKeys(const std::string& mod) override { releasedKeys.push_back(mod); }
    std::optional<mods::PlacementView> Placement() const override { return placement; }
    std::optional<mods::GuiControlView> NearestControl(int x, int y, double radius) const override
    {
        return x == 12 && y == -3 && radius == 4.5 ? control : std::nullopt;
    }
    std::optional<mods::GuiBoundsView> FrontDialog() const override { return dialog; }
    std::optional<mods::CameraView> Camera() const override { return camera; }
    bool SetCameraPosition(int x, int y) override
    {
        if (!camera) return false;
        camera->x = std::max(0, x); // the game clamps to the map
        camera->y = std::max(0, y);
        return true;
    }
    bool SetZoomLevel(int level) override
    {
        if (!camera) return false;
        camera->zoomLevel = level;
        return true;
    }
    bool Gui(const mods::GuiRequest& request) override
    {
        gui.push_back(request);
        return std::visit(
                [](const auto& typed) {
                    if constexpr (requires { typed.control; })
                        return typed.control != "missing";
                    else if constexpr (requires { typed.dialog; })
                        return typed.dialog != "missing";
                    else if constexpr (requires { typed.catalogKey; })
                        return typed.catalogKey != "missing";
                    else
                        return true;
                },
                request);
    }
    void Draw(const mods::OverlayOp& op) override { overlay.push_back(op); }
    // The projection: a tile (x, y) is at (10 x, 20 y); a screen point maps back by division; object 7 is on screen, others are not.
    std::optional<mods::ScreenPoint> TileToScreen(int x, int y) const override
    {
        if (!camera || x < 0 || y < 0) return std::nullopt;
        return mods::ScreenPoint{10 * x, 20 * y};
    }
    std::optional<mods::ScreenPoint> ScreenToTile(int x, int y) const override
    {
        if (!camera || x < 0 || y < 0) return std::nullopt;
        return mods::ScreenPoint{x / 10, y / 20};
    }
    std::optional<mods::ScreenPoint> ObjectToScreen(uint32_t id) const override
    {
        if (!camera || id != 7) return std::nullopt;
        return mods::ScreenPoint{300, 200};
    }
    std::optional<mods::WorldPointView> TileToWorld(int x, int y) const override
    {
        if (!camera || x < 0 || y < 0) return std::nullopt;
        return mods::WorldPointView{100.0f * x, 200.0f * y, 5.0f};
    }
    std::optional<std::pair<int, int>> MeasureText(const std::string& text, const std::string& font) override
    {
        if (font != "guifont8") return std::nullopt;
        return std::pair<int, int>{static_cast<int>(text.size()) * 6, 9};
    }
    mods::ScreenInfo Screen() const override { return {800, 600, 0, 10, 0, 20}; }
    std::string LastPointer() const override { return "touch"; }
    const mods::GameSnapshot* Snapshot() override { return snapshot ? &*snapshot : nullptr; }
    bool Logged(const std::string& line) const { return std::find(lines.begin(), lines.end(), line) != lines.end(); }
    std::vector<std::string> ModLines() const
    {
        std::vector<std::string> out;
        for (const std::string& line : lines)
            if (line.rfind("mod ", 0) == 0) out.push_back(line);
        return out;
    }
};

mods::InputEvent Key(const std::string& phase, const std::string& key)
{
    mods::InputEvent event;
    event.kind = "key";
    event.phase = phase;
    event.key = key;
    return event;
}

mods::InputEvent Touch(const std::string& phase, int64_t finger, int x, int y)
{
    mods::InputEvent event;
    event.kind = "touch";
    event.phase = phase;
    event.finger = finger;
    event.x = x;
    event.y = y;
    return event;
}

void Write(const std::filesystem::path& file, const std::string& text)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// A mod with one script file `main.lua` under `game`/mods/`id`.
mods::ScriptMod Mod(
        const std::filesystem::path& game, const std::string& id, const std::string& script, const std::string& file = "main.lua")
{
    const auto directory = game / "mods" / id;
    Write(directory / "scripts" / "presentation" / file, script);
    return {id, directory, game / "mod-data" / (id + ".json")};
}

bool Contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct WorkingDirectory {
    std::filesystem::path previous = std::filesystem::current_path();
    explicit WorkingDirectory(const std::filesystem::path& path) { std::filesystem::current_path(path); }
    ~WorkingDirectory()
    {
        std::error_code ec;
        std::filesystem::current_path(previous, ec);
    }
};

// The `name` of every table row "| `name` |" in the section `heading` (up to the next "## ") of a reference page.
std::vector<std::string> ListedNames(const std::string& page, const std::string& heading, const std::regex& row)
{
    std::vector<std::string> names;
    bool inside = false;
    std::istringstream lines(page);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("## ", 0) == 0) inside = line == heading;
        std::smatch match;
        if (inside && std::regex_search(line, match, row)) names.push_back(match[1]);
    }
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace

OBL_TEST_CASE("script_runtime.mods_run_in_load_order")
{
    test::TempPath game("scripts-order");
    const std::string script = R"(
        local id = ...
        function on_start() print("start") end
        function on_frame(dt) print("frame " .. dt) end
        function on_input(e) print("input " .. e.kind .. " " .. e.phase .. " " .. e.key) end
        function on_stop() print("stop") end)";
    const std::vector<mods::ScriptMod> list = {
            Mod(game.path, "a", script), Mod(game.path, "b", script), {"no_scripts", game.path / "mods" / "no_scripts", {}}};
    FakeHost host;
    {
        mods::ScriptRuntime runtime(host);
        runtime.Start(list);
        const std::vector<std::string> running = {"a", "b"}; // a mod without scripts takes no state
        OBL_CHECK(runtime.RunningMods() == running);
        runtime.Frame(0.5f);
        runtime.Input({"key", "down", "F5", "", 0, 0});
    } // the destructor stops them
    std::vector<std::string> calls;
    for (const std::string& line : host.lines)
        if (line.rfind("mod ", 0) == 0) calls.push_back(line);
    const std::vector<std::string> expected = {"mod a: start", "mod b: start", "mod a: frame 0.5", "mod b: frame 0.5",
            // The later mod gets input first, and stops first.
            "mod b: input key down F5", "mod a: input key down F5", "mod b: stop", "mod a: stop"};
    OBL_CHECK(calls == expected);
}

OBL_TEST_CASE("script_runtime.files_load_in_name_order_into_one_state")
{
    test::TempPath game("scripts-files");
    Mod(game.path, "m", "names = (names or '') .. 'b'", "b.lua");
    Mod(game.path, "m", "names = (names or '') .. 'a'", "a.lua");
    const auto mod = Mod(game.path, "m", "function on_start() print(names) end", "c.lua");
    Write(mod.directory / "scripts" / "presentation" / "notes.txt", "not a script");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod m: ab"));
}

OBL_TEST_CASE("script_runtime.an_error_switches_off_only_its_mod")
{
    test::TempPath game("scripts-error");
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "broken", "function on_frame()\n  error('boom')\nend"),
            Mod(game.path, "syntax", "function on_frame(\n"), Mod(game.path, "fine", "function on_frame() print('ok') end")};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    const std::vector<std::string> afterLoad = {"broken", "fine"};
    OBL_CHECK(runtime.RunningMods() == afterLoad);
    runtime.Frame(0.02f);
    runtime.Frame(0.02f);
    const std::vector<std::string> left = {"fine"};
    OBL_CHECK(runtime.RunningMods() == left);
    OBL_REQUIRE(runtime.Failures().size() == 2u);
    // The message names the mod, the file and the line.
    OBL_CHECK(Contains(runtime.Failures()[0], "\"syntax\""));
    OBL_CHECK(Contains(runtime.Failures()[0], "scripts/presentation/main.lua:"));
    OBL_CHECK(Contains(runtime.Failures()[1], "\"broken\""));
    OBL_CHECK(Contains(runtime.Failures()[1], "scripts/presentation/main.lua:2: boom"));
    OBL_CHECK(std::count(host.lines.begin(), host.lines.end(), "mod fine: ok") == 2);
}

OBL_TEST_CASE("script_runtime.the_instruction_budget_stops_an_endless_loop")
{
    test::TempPath game("scripts-budget");
    mods::ScriptLimits limits;
    limits.instructionsPerCall = 100000;
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "loop", "function on_frame()\n  while true do end\nend"),
            // Catching the error does not help: every instruction after it fails as well.
            Mod(game.path, "catch", "function on_frame() while true do pcall(function() while true do end end) end end"),
            Mod(game.path, "tail", "function on_frame() return pcall(function() while true do end end) end"),
            Mod(game.path, "load", "while true do end"), Mod(game.path, "fine", "function on_frame() for i = 1, 1000 do end end")};
    FakeHost host;
    mods::ScriptRuntime runtime(host, limits);
    runtime.Start(list);
    runtime.Frame(0.02f);
    runtime.Frame(0.02f); // the budget is per call: the next frame starts afresh
    const std::vector<std::string> left = {"fine"};
    OBL_CHECK(runtime.RunningMods() == left);
    OBL_REQUIRE(runtime.Failures().size() == 4u);
    for (const std::string& failure : runtime.Failures()) OBL_CHECK(Contains(failure, "instruction budget"));
    OBL_CHECK(Contains(runtime.Failures()[1], "scripts/presentation/main.lua:2:"));
}

OBL_TEST_CASE("script_runtime.the_memory_cap_switches_off_a_greedy_mod")
{
    test::TempPath game("scripts-memory");
    mods::ScriptLimits limits;
    limits.memoryPerMod = 1u << 20;
    limits.instructionsPerCall = 1u << 30;
    const std::vector<mods::ScriptMod> list = {
            Mod(game.path, "greedy", "local t = {}\nfunction on_start() for i = 1, 1e7 do t[i] = string.rep('x', 64) .. i end end"),
            Mod(game.path, "rep", "function on_start() local s = string.rep('x', 1 << 24) end"),
            Mod(game.path, "fine", "local t = {}\nfunction on_start() for i = 1, 100 do t[i] = i end end")};
    FakeHost host;
    mods::ScriptRuntime runtime(host, limits);
    runtime.Start(list);
    const std::vector<std::string> left = {"fine"};
    OBL_CHECK(runtime.RunningMods() == left);
    OBL_REQUIRE(runtime.Failures().size() == 2u);
    for (const std::string& failure : runtime.Failures()) OBL_CHECK(Contains(failure, "memory cap"));
}

OBL_TEST_CASE("script_runtime.the_sandbox_has_no_files_processes_clock_or_code_loading")
{
    test::TempPath game("scripts-sandbox");
    const char* escapes[] = {"io.open('x')", "os.time()", "os.execute('x')", "require('x')", "package.loadlib('x', 'y')",
            "load('return 1')", "loadfile('x')", "dofile('x')", "string.dump(print)", "debug.getinfo(1)", "collectgarbage()",
            "math.randomseed(1)", "loadstring('return 1')"};
    std::vector<mods::ScriptMod> list;
    for (size_t i = 0; i < std::size(escapes); ++i)
        list.push_back(Mod(game.path, "escape" + std::to_string(i), std::string("function on_start() ") + escapes[i] + " end"));
    // What a script does need is there.
    list.push_back(Mod(game.path, "fine",
            "function on_start() print(string.format('%d', math.floor(2.5)), table.concat({'a', 'b'}), utf8.char(65), "
            "coroutine.wrap(function() return 'co' end)(), type(math.random()), obl.api) end"));
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    const std::vector<std::string> left = {"fine"};
    OBL_CHECK(runtime.RunningMods() == left);
    OBL_CHECK_EQ(runtime.Failures().size(), std::size(escapes));
    for (const std::string& failure : runtime.Failures()) OBL_CHECK(Contains(failure, "nil value"));
    OBL_CHECK(host.Logged("mod fine: 2\tab\tA\tco\tnumber\t1"));
}

OBL_TEST_CASE("script_runtime.a_precompiled_chunk_is_refused")
{
    test::TempPath game("scripts-binary");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{Mod(game.path, "binary", std::string("\x1bLua\x54\x00", 6) + "junk")});
    OBL_CHECK(runtime.RunningMods().empty());
    OBL_REQUIRE(runtime.Failures().size() == 1u);
    OBL_CHECK(Contains(runtime.Failures()[0], "binary"));
}

OBL_TEST_CASE("script_runtime.commands_off_the_list_are_refused")
{
    test::TempPath game("scripts-commands");
    const std::vector<mods::ScriptMod> list = {
            Mod(game.path, "speed",
                    "function on_frame() if obl.game.in_world() then obl.command('set-game-speed', { level = 2.0 }) end end"),
            Mod(game.path, "pause", "function on_start() obl.command('set-paused', { paused = true }) obl.command('resume-game') end"),
            Mod(game.path, "place",
                    "function on_start() obl.command('place-building', { key = 'Beach Bar', x = 40, y = 52, dir = 2 }) end"),
            Mod(game.path, "debug", "function on_start() obl.command('break-object', { object = 1 }) end"),
            Mod(game.path, "missing", "function on_start() obl.command('set-game-speed', {}) end"),
            Mod(game.path, "unknown", "function on_start() obl.command('set-game-speed', { level = 1, speed = 2 }) end")};
    FakeHost host;
    host.inWorld = false;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    host.inWorld = true;
    runtime.Frame(0.02f);
    const std::vector<std::string> sent = {
            "set-paused paused=1", "resume-game", "place-building key=Beach%20Bar x=40 y=52 dir=2", "set-game-speed level=2"};
    OBL_CHECK(host.commands == sent);
    const std::vector<std::string> left = {"speed", "pause", "place"};
    OBL_CHECK(runtime.RunningMods() == left);
    OBL_REQUIRE(runtime.Failures().size() == 3u);
    OBL_CHECK(Contains(runtime.Failures()[0], "\"break-object\" is not a command open to scripts"));
    OBL_CHECK(Contains(runtime.Failures()[1], "\"missing\""));
    OBL_CHECK(Contains(runtime.Failures()[2], "speed"));
}

OBL_TEST_CASE("script_runtime.music_calls_use_the_fake_player_and_validate_arguments")
{
    test::TempPath game("scripts-music");
    const auto mod = Mod(game.path, "radio", R"(
        function on_start()
          local current = obl.music.current()
          assert(current.track == "day.mp3" and current.playing and current.mode == "auto")
          local tracks = obl.music.tracks()
          assert(#tracks == 4 and tracks[1].name == "day.mp3" and tracks[1].mode == "day")
          assert(tracks[2].name == "night.mp3" and tracks[2].mode == "night")
          obl.music.next()
          assert(obl.music.current().track == "night.mp3")
          obl.music.previous()
          assert(obl.music.current().track == "day.mp3")
          assert(obl.music.play(tracks[2].name) == true)
          assert(obl.music.current().track == "night.mp3")
          obl.music.set_mode("day")
          assert(obl.music.current().mode == "day")
          obl.music.set_mode("night")
          assert(obl.music.current().mode == "night")
          obl.music.set_mode("auto")
          assert(obl.music.current().mode == "auto")
          assert(obl.music.play("missing.mp3") == false)
          assert(obl.music.play("dup.mp3") == false)
          local ok, err = pcall(obl.music.play, 1)
          assert(not ok and string.find(err, "track name must be a string", 1, true))
          ok, err = pcall(obl.music.play, "")
          assert(not ok and string.find(err, "track name must not be empty", 1, true))
          ok, err = pcall(obl.music.set_mode, 1)
          assert(not ok and string.find(err, "mode must be", 1, true))
          ok, err = pcall(obl.music.set_mode, "evening")
          assert(not ok and string.find(err, "mode must be", 1, true))
          obl.log("music calls and argument checks passed")
        end
    )");
    FakeMusic music;
    music.tracks.push_back({"dup.mp3", mods::MusicMode::Day});
    music.tracks.push_back({"dup.mp3", mods::MusicMode::Night});
    FakeHost host;
    host.music = &music;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});

    const std::vector<std::string> calls = {"next", "prev", "play night.mp3", "mode day", "mode night", "mode auto"};
    OBL_CHECK(music.calls == calls);
    OBL_CHECK(host.Logged("mod radio: music calls and argument checks passed"));

    music.state.reset();
    const auto nilMod = Mod(game.path, "nil", "function on_start() assert(obl.music.current() == nil); print('current is nil') end");
    mods::ScriptRuntime nilRuntime(host);
    nilRuntime.Start(std::vector<mods::ScriptMod>{nilMod});
    OBL_CHECK(host.Logged("mod nil: current is nil"));
}

OBL_TEST_CASE("script_runtime.music_calls_are_safe_without_a_player")
{
    test::TempPath game("scripts-music-headless");
    const auto mod = Mod(game.path, "headless", R"(
        function on_start()
          assert(obl.music.current() == nil)
          local tracks = obl.music.tracks()
          assert(type(tracks) == "table" and #tracks == 0)
          obl.music.next()
          obl.music.previous()
          assert(obl.music.play("day.mp3") == false)
          obl.music.set_mode("auto")
          obl.log("headless music calls passed")
        end
    )");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod headless: headless music calls passed"));
    OBL_CHECK(runtime.RunningMods() == std::vector<std::string>{"headless"});
}

OBL_TEST_CASE("script_runtime.game_store_values_belong_to_the_game_and_check_arguments")
{
    test::TempPath game("scripts-game-store");
    const auto mod = Mod(game.path, "keeper", R"(
        function on_start()
          assert(obl.game_store.get("missing") == nil)
          assert(obl.game_store.set("name", "beach") == true)
          obl.game_store.set("count", 7)
          obl.game_store.set("flag", true)
          obl.game_store.set("ratio", 0.25)
          assert(obl.game_store.get("name") == "beach")
          assert(math.type(obl.game_store.get("count")) == "integer")
          assert(obl.game_store.get("flag") == true)
          assert(math.type(obl.game_store.get("ratio")) == "float")
          assert(obl.game_store.set("ratio", nil) == true)
          assert(obl.game_store.get("ratio") == nil)
          local ok, err = pcall(obl.game_store.get, "")
          assert(not ok and string.find(err, "obl.game_store: a key is 1 to 256 bytes", 1, true))
          ok, err = pcall(obl.game_store.set, string.rep("k", 257), 1)
          assert(not ok and string.find(err, "obl.game_store: a key is 1 to 256 bytes", 1, true))
          ok, err = pcall(obl.game_store.set, "k", {})
          assert(not ok and string.find(err, "obl.game_store: a value is nil, a boolean, a number or a string", 1, true))
          obl.log("game store values and argument checks passed")
        end
    )");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod keeper: game store values and argument checks passed"));
    const nlohmann::json* values = host.gameStore.Find("keeper");
    OBL_REQUIRE(values != nullptr);
    OBL_CHECK((*values)["name"] == "beach");
    OBL_CHECK((*values)["count"] == 7);
    OBL_CHECK((*values)["flag"] == true);
    OBL_CHECK(!values->contains("ratio"));
    OBL_CHECK(host.gameStore.Write().dump() == R"({"keeper":{"count":7,"flag":true,"name":"beach"}})");

    mods::ScriptLimits limits;
    limits.storeBytes = 100;
    mods::ScriptRuntime small(host, limits);
    small.Start(
            std::vector<mods::ScriptMod>{Mod(game.path, "big", "function on_start() obl.game_store.set('k', string.rep('x', 200)) end")});
    OBL_REQUIRE(small.Failures().size() == 1u);
    OBL_CHECK(Contains(small.Failures()[0], "exceed 100 bytes"));
}

OBL_TEST_CASE("script_runtime.game_store_set_answers_false_without_a_world")
{
    struct NoStoreHost : FakeHost {
        mods::GameStore* GameStoreValues() override { return nullptr; }
    } host;
    test::TempPath game("scripts-game-store-none");
    const auto mod = Mod(game.path, "nobody", R"(
        function on_start()
          assert(obl.game_store.get("k") == nil)
          assert(obl.game_store.set("k", 1) == false)
          obl.log("no game store")
        end
    )");
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod nobody: no game store"));
}

OBL_TEST_CASE("script_runtime.game_store_save_section_round_trips_and_starts_empty")
{
    mods::GameStore store;
    store.Set("keeper", nlohmann::json{{"name", "beach"}, {"count", 7}, {"flag", true}});
    const nlohmann::ordered_json saved = store.Write();
    store.Clear();
    OBL_CHECK(store.IsEmpty());
    store.Read(saved);
    const nlohmann::json* values = store.Find("keeper");
    OBL_REQUIRE(values != nullptr);
    OBL_CHECK((*values)["name"] == "beach");
    OBL_CHECK((*values)["count"] == 7);
    OBL_CHECK((*values)["flag"] == true);
    store.Read(nlohmann::json());
    OBL_CHECK(store.IsEmpty());
}

OBL_TEST_CASE("script_runtime.sound_calls_use_the_fake_player_and_validate_arguments")
{
    test::TempPath game("scripts-sound");
    const auto mod = Mod(game.path, "noise", R"(
        function on_start()
          obl.sound.play("beep")
          local ok, err = pcall(obl.sound.play, 1)
          assert(not ok and string.find(err, "sound name must be a string", 1, true))
          ok, err = pcall(obl.sound.play, "")
          assert(not ok and string.find(err, "sound name must not be empty", 1, true))
          ok, err = pcall(obl.sound.play, "missing")
          assert(not ok and string.find(err, "no sound named", 1, true))
          obl.log("sound calls and argument checks passed")
        end
    )");
    FakeSound sound;
    FakeHost host;
    host.sound = &sound;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(sound.played == std::vector<std::string>{"beep"});
    OBL_CHECK(host.Logged("mod noise: sound calls and argument checks passed"));
}

OBL_TEST_CASE("script_runtime.sound_calls_are_safe_without_a_player")
{
    test::TempPath game("scripts-sound-headless");
    const auto mod = Mod(game.path, "headless", R"(
        function on_start()
          obl.sound.play("beep")
          obl.log("headless sound calls passed")
        end
    )");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod headless: headless sound calls passed"));
    OBL_CHECK(runtime.RunningMods() == std::vector<std::string>{"headless"});
}

OBL_TEST_CASE("script_runtime.hire_staff_preserves_the_optional_home_in_command_text")
{
    test::TempPath game("scripts-hire");
    const auto mod = Mod(game.path, "hire", R"(
        function on_start()
          obl.command("hire-staff", { profession = "Cleaner" })
          obl.command("hire-staff", { profession = "Cleaner", home = 42 })
        end)");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    const std::vector<std::string> sent = {"hire-staff profession=Cleaner", "hire-staff profession=Cleaner home=42"};
    OBL_CHECK(host.commands == sent);
    OBL_CHECK(!command::Parse("hire-staff home=42"));
    OBL_CHECK(!command::Parse("hire-staff profession=Cleaner home=-1"));
    OBL_CHECK(!command::Parse("hire-staff profession=Cleaner home=42 home=43"));
}

OBL_TEST_CASE("script_runtime.commands_accept_canonical_fields_and_professions")
{
    test::TempPath game("scripts-command-aliases");
    const auto mod = Mod(game.path, "aliases", R"(
        function on_start()
          obl.command("hire-staff", { profession = "security" })
          obl.command("hire-staff", { profession = "cleaner", home = 4 })
          obl.command("demolish", { building = 10 })
          obl.command("set-beer-price", { building = 11, price = 4.5 })
          obl.command("set-beer-strength", { building = 11, value = 0.75 })
          obl.command("set-repair-interval", { building = 11, value = 12 })
          obl.command("set-cleaner-litter", { staff = 20, value = 1 })
          obl.command("set-beach-open-policy", { building = 12, value = 0 })
          obl.command("set-beach-open-policy", { staff = 21, value = 1 })
          obl.command("set-beer-price", { object = 11, value = 5.5 })
          obl.command("dismiss-staff", { staff = 22 })
          obl.command("set-staff-wage", { staff = 22, wage = 15 })
          obl.command("copy-staff-wage", { staff = 22, wage = 15 })
          obl.command("set-staff-shift", { staff = 22, start = 8, ["end"] = 16 })
          obl.command("set-staff-work-area", { staff = 22, left = 3, top = 4, right = 9, bottom = 12 })
          obl.command("clear-staff-work-area", { staff = 22 })
          obl.command("send-staff", { staff = 22, x = 1, y = 2, z = 0 })
          obl.command("send-staff-to", { staff = 22, target = 12 })
          assert(not pcall(obl.command, "set-game-speed", { building = 1 }))
          assert(not pcall(obl.command, "demolish", { building = 10, object = 11 }))
        end)");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(runtime.Failures().empty());
    const std::vector<std::string> sent = {
            "hire-staff profession=SecurityGuard",
            "hire-staff profession=Cleaner home=4",
            "demolish object=10",
            "set-beer-price object=11 value=4.5",
            "set-beer-strength object=11 value=0.75",
            "set-repair-interval object=11 value=12",
            "set-cleaner-litter object=20 value=1",
            "set-beach-open-policy object=12 value=0",
            "set-beach-open-policy object=21 value=1",
            "set-beer-price object=11 value=5.5",
    };
    OBL_REQUIRE(host.commands.size() == sent.size() + 8);
    OBL_CHECK(std::equal(sent.begin(), sent.end(), host.commands.begin()));
    // The staff commands name their member "staff" all the way to the command.
    const char* staffCommands[] = {"dismiss-staff", "set-staff-wage", "copy-staff-wage", "set-staff-shift", "set-staff-work-area",
            "clear-staff-work-area", "send-staff", "send-staff-to"};
    for (size_t i = 0; i < 8; ++i) OBL_CHECK(host.commands[sent.size() + i].starts_with(std::string(staffCommands[i]) + " staff=22"));
}

OBL_TEST_CASE("script_runtime.hire_staff_does_not_shadow_custom_staff_keys")
{
    test::TempPath game("scripts-hire-custom-key");
    const auto mod = Mod(game.path, "custom_hire", R"(
        function on_start()
          obl.command("hire-staff", { profession = "cleaner" })
          obl.command("hire-staff", { profession = "security", home = 9 })
          obl.command("hire-staff", { profession = "Cleaner" })
          obl.command("hire-staff", { profession = "builder" })
        end)");
    FakeHost host;
    host.customStaffKeys = {"cleaner", "security"};
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(runtime.Failures().empty());
    const std::vector<std::string> sent = {
            "hire-staff profession=cleaner",
            "hire-staff profession=security home=9",
            "hire-staff profession=Cleaner",
            "hire-staff profession=Builder",
    };
    OBL_CHECK(host.commands == sent);
}

OBL_TEST_CASE("script_runtime.the_store_outlives_a_run_and_has_a_cap")
{
    test::TempPath game("scripts-store");
    const auto mod = Mod(game.path, "keeper", R"(
        function on_start()
          local runs = obl.store.get("runs") or 0
          print("runs " .. runs .. " " .. tostring(obl.store.get("name")) .. " " .. tostring(obl.store.get("flag")))
          obl.store.set("runs", runs + 1)
          obl.store.set("name", "beach")
          obl.store.set("flag", true)
          obl.store.set("ratio", 0.25)
          obl.store.set("ratio", nil)
        end)");
    FakeHost host;
    for (int run = 0; run < 2; ++run) {
        mods::ScriptRuntime runtime(host);
        runtime.Start(std::vector<mods::ScriptMod>{mod});
    }
    OBL_CHECK(host.Logged("mod keeper: runs 0 nil nil"));
    OBL_CHECK(host.Logged("mod keeper: runs 1 beach true"));
    OBL_CHECK(Contains(ReadText(mod.storeFile), "\"obl.mod_store\""));
    OBL_CHECK(!Contains(ReadText(mod.storeFile), "ratio"));

    mods::ScriptLimits limits;
    limits.storeBytes = 100;
    mods::ScriptRuntime small(host, limits);
    small.Start(std::vector<mods::ScriptMod>{Mod(game.path, "big", "function on_start() obl.store.set('k', string.rep('x', 200)) end"),
            Mod(game.path, "table", "function on_start() obl.store.set('k', {}) end")});
    OBL_REQUIRE(small.Failures().size() == 2u);
    OBL_CHECK(Contains(small.Failures()[0], "exceed 100 bytes"));
    OBL_CHECK(Contains(small.Failures()[1], "a value is nil, a boolean, a number or a string"));
}

namespace {

settings_schema::Field Setting(const std::string& id, settings_schema::Kind kind, const std::string& defaultValue)
{
    settings_schema::Field field;
    field.id = id;
    field.kind = kind;
    field.label = id;
    field.defaultValue = defaultValue;
    return field;
}

std::vector<settings_schema::Field> SampleSettings()
{
    auto theme = Setting("theme", settings_schema::Kind::Choice, "sand");
    theme.options = {{"sand", "Sand"}, {"sea", "Sea"}};
    auto zoom = Setting("zoom", settings_schema::Kind::Number, "2");
    zoom.min = 1;
    zoom.max = 4;
    zoom.step = 1;
    auto opacity = Setting("opacity", settings_schema::Kind::Number, "0.5");
    opacity.min = 0;
    opacity.max = 1;
    opacity.step = 0.25;
    return {Setting("wide", settings_schema::Kind::Toggle, "0"), theme, zoom, opacity};
}

} // namespace

OBL_TEST_CASE("script_runtime.settings_are_read_typed_with_the_default_for_a_bad_value")
{
    test::TempPath game("scripts-settings");
    auto mod = Mod(game.path, "m", R"(
        function on_start()
          print(type(obl.settings.get("wide")), tostring(obl.settings.get("wide")))
          print(obl.settings.get("theme"))
          print(math.type(obl.settings.get("zoom")), obl.settings.get("zoom"))
          print(math.type(obl.settings.get("opacity")), obl.settings.get("opacity"))
          print(pcall(obl.settings.get, "nope"))
        end)");
    mod.settings = SampleSettings();
    FakeHost host;
    host.settings = {{"m.wide", "true"}, {"m.theme", "purple"}, {"m.zoom", "3"}};
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod m: boolean\ttrue"));
    OBL_CHECK(host.Logged("mod m: sand")); // "purple" is not an option: the default
    OBL_CHECK(host.Logged("mod m: integer\t3"));
    OBL_CHECK(host.Logged("mod m: float\t0.5"));
    OBL_CHECK(host.Logged("mod m: the setting theme holds \"purple\", which is not a value of it; using the default"));
    bool refused = false;
    for (const std::string& line : host.lines) refused |= Contains(line, "\"nope\" is not a setting this mod declares");
    OBL_CHECK(refused);
}

OBL_TEST_CASE("script_runtime.on_setting_runs_once_for_each_changed_value")
{
    test::TempPath game("scripts-setting-change");
    auto mod = Mod(game.path, "m", R"(
        function on_setting(id, value) print("changed " .. id .. " " .. tostring(value)) end)");
    mod.settings = SampleSettings();
    auto other = Mod(game.path, "other", "function on_setting(id, value) print('never') end");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod, other});
    runtime.SettingsChanged(); // nothing changed since Start
    OBL_CHECK(!Contains(host.lines.empty() ? "" : host.lines.back(), "changed"));
    host.settings = {{"m.wide", "1"}, {"m.zoom", "4"}, {"m.theme", "sea"}};
    runtime.SettingsChanged();
    runtime.SettingsChanged(); // read again: no new change
    std::vector<std::string> changes;
    for (const std::string& line : host.lines)
        if (Contains(line, "changed ")) changes.push_back(line);
    const std::vector<std::string> expected = {"mod m: changed wide true", "mod m: changed theme sea", "mod m: changed zoom 4"};
    OBL_CHECK(changes == expected);
    OBL_CHECK(!host.Logged("mod other: never"));
    // A value that becomes invalid falls back to the default, which is a change from what the script saw.
    host.settings = {{"m.wide", "1"}, {"m.zoom", "9"}, {"m.theme", "sea"}};
    runtime.SettingsChanged();
    OBL_CHECK(host.Logged("mod m: changed zoom 2"));
}

OBL_TEST_CASE("script_runtime.mod_settings_live_in_their_own_section_of_openbeach_ini")
{
    test::TempPath game("scripts-setting-ini");
    const auto file = game.path / "openbeach.ini";
    Write(file, "[Display]\r\nWindowed=0\r\nScale=2\r\n\r\n[Mod.m]\r\nzoom = 3 \r\nempty=\r\n");
    OBL_CHECK_EQ(mods::ReadModSettingFile(file, "m", "zoom").value_or("?"), std::string("3"));
    OBL_CHECK_EQ(mods::ReadModSettingFile(file, "m", "empty").value_or("?"), std::string()); // present but empty
    OBL_CHECK(!mods::ReadModSettingFile(file, "m", "missing"));
    OBL_CHECK(!mods::ReadModSettingFile(file, "other", "zoom")); // another mod's section
    OBL_CHECK(!mods::ReadModSettingFile(game.path / "none.ini", "m", "zoom"));

    const game::start_settings::Values before = game::start_settings::Load(game.path, game.path);
    OBL_CHECK(mods::WriteModSettingFile(file, "m", "theme", "sea"));
    OBL_CHECK(mods::WriteModSettingFile(file, "m", "zoom", "4"));
    OBL_CHECK_EQ(mods::ReadModSettingFile(file, "m", "theme").value_or("?"), std::string("sea"));
    OBL_CHECK_EQ(mods::ReadModSettingFile(file, "m", "zoom").value_or("?"), std::string("4"));
    // The engine's own keys read as before: a mod's section is no setting of the game.
    OBL_CHECK(game::start_settings::Load(game.path, game.path) == before);
    OBL_CHECK(!before.windowed);
    OBL_CHECK_EQ(before.scale, 2.0);
}

OBL_TEST_CASE("script_runtime.actions_are_listed_and_rebound_through_the_host")
{
    test::TempPath game("scripts-actions");
    auto mod = Mod(game.path, "m", R"(
        function on_start()
          local list = obl.actions.list()
          print(#list, list[1].name, list[1].label, list[1].held, table.concat(list[1].keys, "+"), table.concat(list[1].defaults, "+"))
          print(obl.actions.bind("game.pause", "F10"))
          print(obl.actions.bind("game.pause", {"F10", "F11"}))
          print(obl.actions.bind("game.pause", {}))
          print(obl.actions.bind("game.pause", "refused"))
          print(pcall(obl.actions.bind, "game.pause", {1}))
          print(pcall(obl.actions.bind, "game.pause"))
        end)");
    FakeHost host;
    host.actions = {{"camera.left", "Scroll left", "", true, {"Left", "A"}, {"Left"}}};
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{mod});
    OBL_CHECK(host.Logged("mod m: 1	camera.left	Scroll left	true	Left+A	Left"));
    OBL_CHECK(host.Logged("mod m: true"));
    OBL_CHECK(host.Logged("mod m: false	no way"));
    const std::vector<std::pair<std::string, std::string>> binds = {
            {"game.pause", "F10"}, {"game.pause", "F10, F11"}, {"game.pause", "none"}, {"game.pause", "refused"}};
    OBL_CHECK(host.binds == binds); // a list becomes a `[Keys]` line, an empty list unbinds
    OBL_CHECK(runtime.RunningMods().size() == 1); // the bad calls were caught by their pcall
}

OBL_TEST_CASE("script_runtime.a_failing_on_setting_switches_off_only_its_mod")
{
    test::TempPath game("scripts-setting-error");
    auto bad = Mod(game.path, "bad", "function on_setting(id, value) error('boom') end");
    bad.settings = SampleSettings();
    auto good = Mod(game.path, "good", "function on_setting(id, value) print('ok ' .. id) end");
    good.settings = SampleSettings();
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(std::vector<mods::ScriptMod>{bad, good});
    host.settings = {{"bad.wide", "1"}, {"good.wide", "1"}};
    runtime.SettingsChanged();
    const std::vector<std::string> running = {"good"};
    OBL_CHECK(runtime.RunningMods() == running);
    OBL_CHECK(host.Logged("mod good: ok wide"));
}

OBL_TEST_CASE("script_runtime.the_reference_lists_the_registered_api_and_commands")
{
    const auto reference = std::filesystem::path(OBL_REPO_DIR) / "docs/modding/reference";
    const std::string page = ReadText(reference / "scripting.md");
    OBL_REQUIRE(!page.empty());
    const std::vector<std::string> registered = mods::RegisteredApi();
    OBL_CHECK(!registered.empty());
    const std::vector<std::string> listed = ListedNames(page, "## API", std::regex(R"(^\| `(obl\.[a-z_.]+))"));
    OBL_CHECK(listed == registered);
    std::vector<std::string> commands(mods::ScriptCommands().begin(), mods::ScriptCommands().end());
    std::sort(commands.begin(), commands.end());
    const std::string commandPage = ReadText(reference / "script-commands.md");
    OBL_CHECK(ListedNames(commandPage, "## Commands", std::regex(R"(^\| `([a-z-]+)`)")) == commands);
    const auto engineCommands = []<size_t... I>(std::index_sequence<I...>) {
        return std::vector<std::string>{std::string(std::variant_alternative_t<I, command::Command>::kName)...};
    }(std::make_index_sequence<std::variant_size_v<command::Command>>{});
    for (const std::string& name : commands) OBL_CHECK(std::ranges::find(engineCommands, name) != engineCommands.end());
}

OBL_TEST_CASE("script_runtime.every_key_code_has_its_name")
{
    const std::string header = ReadText(std::filesystem::path(OBL_REPO_DIR) / "src/core/key_code.h");
    const std::regex row(R"(^\s+(\w+) = 0x([0-9a-f]+),)");
    int count = 0;
    std::istringstream lines(header);
    for (std::string line; std::getline(lines, line);) {
        std::smatch match;
        if (!std::regex_search(line, match, row) || match[1] == "None") continue;
        ++count;
        OBL_CHECK_EQ(std::string(input::KeyName(static_cast<uint8_t>(std::stoi(match[2], nullptr, 16)))), std::string(match[1]));
    }
    OBL_CHECK(count > 100);
    OBL_CHECK(input::KeyName(0).empty());
}

OBL_TEST_CASE("script_runtime.a_consumed_event_stops_at_its_mod_and_every_mod_observes_it")
{
    test::TempPath game("scripts-consume");
    const std::string observer = R"(
        function on_input(e) print("input " .. e.kind .. " " .. e.phase) end
        function on_input_observe(e) print("observe " .. e.key .. " by " .. tostring(e.consumed_by)) end)";
    const std::string consumer = R"(
        function on_input(e)
          print("input " .. e.key)
          if e.key == "F5" then e:consume() end
        end
        function on_input_observe(e) print("observe " .. e.key .. " by " .. tostring(e.consumed_by)) end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "early", observer), Mod(game.path, "late", consumer)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_CHECK_EQ(runtime.Input(Key("down", "F5")), std::string("late"));
    OBL_CHECK_EQ(runtime.Input(Key("down", "F6")), std::string());
    const std::vector<std::string> expected = {"mod late: input F5", "mod late: observe F5 by late", "mod early: observe F5 by late",
            // Not consumed: both get it, then both observe it.
            "mod late: input F6", "mod early: input key down", "mod late: observe F6 by nil", "mod early: observe F6 by nil"};
    OBL_CHECK(host.ModLines() == expected);

    // An observer cannot consume: trying is its error and switches it off.
    const std::vector<mods::ScriptMod> greedy = {Mod(game.path, "greedy", "function on_input_observe(e) e:consume() end")};
    runtime.Start(greedy);
    OBL_CHECK_EQ(runtime.Input(Key("down", "F5")), std::string());
    OBL_CHECK(runtime.RunningMods().empty());
    OBL_REQUIRE(runtime.Failures().size() == 1);
    OBL_CHECK(Contains(runtime.Failures()[0], "on_input_observe cannot consume"));
}

OBL_TEST_CASE("script_runtime.the_owner_of_an_area_gets_its_events_first_and_gives_it_back_when_it_fails")
{
    test::TempPath game("scripts-take-over");
    const std::string script = R"(
        function on_input(e)
          print("touch " .. e.finger .. " " .. e.phase .. " " .. e.x .. "," .. e.y)
          if e.finger == 9 then error("on purpose") end
        end)";
    const std::string calm = R"(function on_input(e) print("touch " .. e.finger .. " " .. e.phase .. " " .. e.x .. "," .. e.y) end)";
    std::vector<mods::ScriptMod> list = {Mod(game.path, "owner", script), Mod(game.path, "other", calm)};
    list[0].takesOver = {"input.touch"};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string("owner"));
    OBL_CHECK_EQ(runtime.AreaOwner("camera.edge_scroll"), std::string());
    runtime.Input(Touch("down", 3, 10, 20));
    // The owner first although it is earlier in load order.
    OBL_CHECK(host.ModLines() == (std::vector<std::string>{"mod owner: touch 3 down 10,20", "mod other: touch 3 down 10,20"}));
    // The safety net: the owner fails, the area is free at once.
    runtime.Input(Touch("down", 9, 0, 0));
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string());
    OBL_CHECK(runtime.RunningMods() == std::vector<std::string>{"other"});

    // Two takers: the later wins; when it fails the earlier has it; Stop frees it.
    list[1].takesOver = {"input.touch"};
    runtime.Start(list);
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string("other"));
    runtime.Action("other", "x"); // no on_action: nothing happens
    const std::vector<mods::ScriptMod> failing = {list[0], Mod(game.path, "other", "function on_action() error('on purpose') end")};
    std::vector<mods::ScriptMod> takers = failing;
    takers[1].takesOver = {"input.touch"};
    runtime.Start(takers);
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string("other"));
    runtime.Action("other", "fail");
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string("owner"));
    runtime.Stop();
    OBL_CHECK_EQ(runtime.AreaOwner("input.touch"), std::string());
}

OBL_TEST_CASE("script_runtime.a_gui_action_reaches_only_its_mod")
{
    test::TempPath game("scripts-action");
    const std::string script = "function on_action(event) print('action ' .. event) end";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "a", script), Mod(game.path, "b", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Action("b", "ping");
    runtime.Action("c", "ping");
    OBL_CHECK(host.ModLines() == std::vector<std::string>{"mod b: action ping"});
}

OBL_TEST_CASE("script_runtime.input_camera_gui_and_overlay_calls_reach_the_host")
{
    test::TempPath game("scripts-calls");
    const std::string script = R"(
        function on_start()
          obl.input.click(10.7, 20, "right")
          obl.input.press(1, 2)
          obl.input.release(1, 2)
          obl.input.move(5, 6)
          obl.input.move()
          print("pointer " .. obl.input.last_pointer())
          print("camera " .. tostring(obl.camera.position()))
          obl.gui.open("BuildPanel")
          obl.gui.move("btn", 3, 4)
          print("missing " .. tostring(obl.gui.hide("missing")))
          obl.gui.select(42)
          assert(obl.gui.select(-1) == false)
          assert(not pcall(obl.gui.select, "x"))
          obl.gui.place("building", "kiosk")
          obl.gui.cancel()
          obl.gui.set_bar_offset(240.5, -3)
          obl.gui.set_bar_visible(false)
          obl.gui.set_bar_width(800.9)
          obl.gui.set_bar_width(nil)
          print("negwidth " .. tostring(pcall(obl.gui.set_bar_width, -1)))
          print("bar " .. tostring(obl.gui.bar_bounds()))
        end
        function on_frame(dt)
          local x, y = obl.camera.position()
          obl.camera.pan(-50, 5)
          local nx, ny = obl.camera.position()
          print("pan " .. x .. "," .. y .. " -> " .. nx .. "," .. ny)
          obl.camera.set_zoom(1.6)
          print("zoom " .. obl.camera.zoom())
          obl.camera.set_zoom(0.3)
          print("zoom " .. obl.camera.zoom())
          local w, h = obl.overlay.measure("FPS", "guifont8")
          obl.overlay.rect(0, 0, w + 4, h + 2, 0x80000000)
          obl.overlay.text(2, 1, "FPS", "guifont8", 0xFFFFFFFF)
          obl.overlay.frame(0, 0, 10, 10, 0xFF00FF00)
          obl.overlay.image(5, 5, "icon.png", 32, 32)
          obl.overlay.view(0, 0, 10, 10, 100, 100, 40, 40)
          local sw, sh = obl.screen.size()
          local safe = obl.screen.safe_area()
          print(string.format("screen %dx%d %.3f safe %d %d", sw, sh, obl.screen.aspect(), safe.top, safe.bottom))
          print("platform " .. type(obl.platform))
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "calls", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_REQUIRE(host.inputs.size() == 5);
    using Kind = mods::SyntheticInput::Kind;
    OBL_CHECK(host.inputs[0].kind == Kind::Click && host.inputs[0].button == 1 && host.inputs[0].x == 10 && host.inputs[0].y == 20);
    OBL_CHECK(host.inputs[1].kind == Kind::Press && host.inputs[1].button == 0);
    OBL_CHECK(host.inputs[2].kind == Kind::Release);
    OBL_CHECK(host.inputs[3].kind == Kind::Move && host.inputs[3].x == 5);
    OBL_CHECK(host.inputs[4].kind == Kind::Free);
    OBL_CHECK(host.Logged("mod calls: pointer touch"));
    OBL_CHECK(host.Logged("mod calls: camera nil")); // outside a world
    OBL_CHECK(host.Logged("mod calls: missing false"));
    OBL_REQUIRE(host.gui.size() == 10);
    OBL_CHECK(std::get<mods::OpenDialogRequest>(host.gui[0]).dialog == "BuildPanel");
    OBL_CHECK(std::get<mods::MoveControlRequest>(host.gui[1]).x == 3 && std::get<mods::MoveControlRequest>(host.gui[1]).y == 4);
    OBL_CHECK(std::get<mods::SelectObjectRequest>(host.gui[3]).objectId == 42);
    OBL_CHECK(std::get<mods::PlaceToolRequest>(host.gui[4]).kind == mods::PlacementKind::Building &&
            std::get<mods::PlaceToolRequest>(host.gui[4]).catalogKey == "kiosk");
    OBL_CHECK(std::holds_alternative<mods::CancelToolRequest>(host.gui[5]));
    OBL_CHECK(std::get<mods::SetBarOffsetRequest>(host.gui[6]).offsetX == 240 &&
            std::get<mods::SetBarOffsetRequest>(host.gui[6]).offsetY == -3 &&
            std::get<mods::SetBarOffsetRequest>(host.gui[6]).mod == "calls");
    OBL_CHECK(!std::get<mods::SetBarVisibilityRequest>(host.gui[7]).visible &&
            std::get<mods::SetBarVisibilityRequest>(host.gui[7]).mod == "calls");
    OBL_CHECK(
            std::get<mods::SetBarWidthRequest>(host.gui[8]).width == 800 && std::get<mods::SetBarWidthRequest>(host.gui[8]).mod == "calls");
    OBL_CHECK(std::get<mods::SetBarWidthRequest>(host.gui[9]).width == 0 && std::get<mods::SetBarWidthRequest>(host.gui[9]).mod == "calls");
    OBL_CHECK(host.Logged("mod calls: negwidth false"));
    OBL_CHECK(host.Logged("mod calls: bar nil"));

    host.camera = mods::CameraView{30, 40, 1};
    runtime.Frame(0.02f);
    OBL_CHECK(runtime.RunningMods() == std::vector<std::string>{"calls"});
    OBL_CHECK(host.Logged("mod calls: pan 30,40 -> 0,45")); // the host clamps
    OBL_CHECK(host.Logged("mod calls: zoom 2")); // 1.6 is nearest to 2
    OBL_CHECK(host.Logged("mod calls: zoom 0.5"));
    OBL_CHECK(host.Logged("mod calls: screen 800x600 1.333 safe 10 20"));
    OBL_CHECK(host.Logged("mod calls: platform string"));
    OBL_REQUIRE(host.overlay.size() == 5);
    OBL_CHECK(host.overlay[0].kind == mods::OverlayOp::Kind::Rect && host.overlay[0].w == 22 && host.overlay[0].color == 0x80000000u);
    OBL_CHECK(host.overlay[1].kind == mods::OverlayOp::Kind::Text && host.overlay[1].text == "FPS" && host.overlay[1].font == "guifont8");
    OBL_CHECK(host.overlay[3].image == game.path / "mods" / "calls" / "overlay" / "icon.png" && host.overlay[3].w == 32);
    OBL_CHECK(host.overlay[4].kind == mods::OverlayOp::Kind::View && host.overlay[4].sw == 10 && host.overlay[4].w == 40);
}

OBL_TEST_CASE("script_runtime.caches_overlay_image_paths_until_restart")
{
    test::TempPath game("scripts-overlay-image-cache");
    std::filesystem::create_directories(game.path);
    WorkingDirectory workingDirectory(game.path);
    const std::string id = "image_cache";
    const auto source = game.path / "alternate" / "nested";
    const auto shipped = source / "mods" / id / "overlay" / "icon.png";
    const auto cached = game.path / "mod-cache" / id / "overlay" / "icon.png";
    Write(shipped, "shipped");
    const std::string script = R"(
        function on_frame()
          obl.overlay.image(0, 0, "icon.png")
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(source, id, script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    OBL_REQUIRE(host.overlay.size() == 1);
    OBL_CHECK(host.overlay[0].image == shipped);

    std::filesystem::remove(shipped);
    Write(cached, "cached");
    host.overlay.clear();
    runtime.Frame(0.02f);
    OBL_REQUIRE(host.overlay.size() == 1);
    OBL_CHECK(host.overlay[0].image == shipped);

    runtime.Stop();
    runtime.Start(list);
    host.overlay.clear();
    runtime.Frame(0.02f);
    OBL_REQUIRE(host.overlay.size() == 1);
    OBL_CHECK(host.overlay[0].image == std::filesystem::path("mod-cache") / id / "overlay" / "icon.png");
}

OBL_TEST_CASE("script_runtime.gui_values_validate_their_name_and_value")
{
    test::TempPath game("scripts-gui-values");
    const std::string script = R"(
        function on_start()
          obl.gui.set_value("Hud-2", 12)
          obl.gui.set_value("label", "ready")
          obl.gui.set_value("label", nil)
          print("badname " .. tostring(pcall(obl.gui.set_value, "Bad Name", 1)))
          print("badtype " .. tostring(pcall(obl.gui.set_value, "hud", true)))
          print("big " .. tostring(pcall(obl.gui.set_value, "hud", string.rep("x", 1025))))
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "values", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_REQUIRE(host.gui.size() == 3u);
    OBL_CHECK(std::get<mods::SetGuiValueRequest>(host.gui[0]).variableName == "Hud-2" &&
            std::get<mods::SetGuiValueRequest>(host.gui[0]).value == std::optional<std::string>("12"));
    OBL_CHECK(std::get<mods::SetGuiValueRequest>(host.gui[0]).mod == "values");
    OBL_CHECK(std::get<mods::SetGuiValueRequest>(host.gui[1]).variableName == "label" &&
            std::get<mods::SetGuiValueRequest>(host.gui[1]).value == std::optional<std::string>("ready"));
    OBL_CHECK(std::get<mods::SetGuiValueRequest>(host.gui[2]).variableName == "label" &&
            !std::get<mods::SetGuiValueRequest>(host.gui[2]).value);
    OBL_CHECK(host.Logged("mod values: badname false"));
    OBL_CHECK(host.Logged("mod values: badtype false"));
    OBL_CHECK(host.Logged("mod values: big false"));
}

OBL_TEST_CASE("script_runtime.gui_value_reads_the_presentation_value_and_text_events_reach_their_mod")
{
    test::TempPath game("scripts-gui-value");
    const std::string script = R"(
        function on_start()
          print("value " .. tostring(obl.gui.value("name")))
          print("missing " .. tostring(obl.gui.value("none")))
          print("badname " .. tostring(pcall(obl.gui.value, "Bad Name")))
          print("big " .. tostring(pcall(obl.gui.value, string.rep("x", 33))))
        end
        function on_input(e)
          if e.kind == "text" then
            print("text " .. e.phase .. " " .. e.name .. "=" .. e.text .. "/" .. tostring(obl.gui.value(e.name)))
            e:consume()
          end
        end)";
    const std::string other = R"(
        function on_input(e)
          if e.kind == "text" then print("other " .. e.name) end
        end
        function on_input_observe(e)
          if e.kind == "text" then print("observe " .. e.name .. " by " .. tostring(e.consumed_by)) end
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "values", script), Mod(game.path, "other", other)};
    FakeHost host;
    host.guiValues["values.name"] = "stored";
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_CHECK(host.Logged("mod values: value stored"));
    OBL_CHECK(host.Logged("mod values: missing nil"));
    OBL_CHECK(host.Logged("mod values: badname false"));
    OBL_CHECK(host.Logged("mod values: big false"));
    runtime.TextConfirmed("values", "name", "typed");
    OBL_CHECK(host.Logged("mod values: text confirm name=typed/stored"));
    OBL_CHECK(!host.Logged("mod other: other name"));
    OBL_CHECK(host.Logged("mod other: observe name by values"));
}

OBL_TEST_CASE("script_runtime.world_projection_calls_and_the_overlay_layer_reach_the_host")
{
    test::TempPath game("scripts-world-calls");
    const std::string script = R"(
        local function pair(x, y)
          return tostring(x) .. "," .. tostring(y)
        end
        function on_frame(dt)
          print("tile " .. tostring(obl.camera.tile_to_screen(3, 4)))
          print("tile2 " .. pair(obl.camera.tile_to_screen(3, 4)))
          print("back " .. pair(obl.camera.screen_to_tile(35, 85)))
          print("off " .. tostring(obl.camera.tile_to_screen(-1, 0)))
          print("object " .. pair(obl.camera.object_to_screen(7)))
          print("gone " .. tostring(obl.camera.object_to_screen(8)))
          local wx, wy, wz = obl.camera.tile_to_world(3, 4)
          if wx then print("world " .. wx .. "," .. wy .. "," .. wz) end
          assert(obl.camera.object_to_screen(-1) == nil)
          obl.overlay.rect(0, 0, 1, 1, 0xFF000000)
          obl.overlay.set_layer("world")
          obl.overlay.tile(3, 4, 0x80FF00FF)
          obl.overlay.rect(1, 1, 2, 2, 0xFF000000)
          obl.overlay.set_layer("screen")
          obl.overlay.tile(4, 5, 0x8000FF00)
          obl.overlay.rect(2, 2, 3, 3, 0xFF000000)
          obl.overlay.tint(0x40102030)
          obl.overlay.line(-1, 2, 10, 20, 0xFFFFFFFF)
          obl.overlay.set_layer("world")
          obl.overlay.line(10, 20, -1, 2, 0x80FFFFFF)
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "world", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    OBL_CHECK(runtime.Failures().empty());
    OBL_CHECK(host.Logged("mod world: tile nil")); // outside a world
    OBL_CHECK(host.Logged("mod world: gone nil"));
    host.lines.clear();
    host.overlay.clear();
    host.camera = mods::CameraView{0, 0, 1};
    runtime.Frame(0.02f);
    OBL_CHECK(host.Logged("mod world: tile2 30,80"));
    OBL_CHECK(host.Logged("mod world: back 3,4"));
    OBL_CHECK(host.Logged("mod world: off nil"));
    OBL_CHECK(host.Logged("mod world: object 300,200"));
    OBL_CHECK(host.Logged("mod world: gone nil"));
    OBL_CHECK(host.Logged("mod world: world 300.0,800.0,5.0"));
    OBL_REQUIRE(host.overlay.size() == 8);
    OBL_CHECK(!host.overlay[0].world); // the screen layer is the default each frame
    OBL_CHECK(host.overlay[1].kind == mods::OverlayOp::Kind::Tile && host.overlay[1].world && host.overlay[1].x == 3 &&
            host.overlay[1].y == 4);
    OBL_CHECK(host.overlay[2].world);
    OBL_CHECK(host.overlay[3].kind == mods::OverlayOp::Kind::Tile && host.overlay[3].world && host.overlay[3].x == 4 &&
            host.overlay[3].y == 5); // a tile is always in the world, even after set_layer("screen")
    OBL_CHECK(!host.overlay[4].world);
    OBL_CHECK(host.overlay[5].kind == mods::OverlayOp::Kind::Tint && host.overlay[5].world && host.overlay[5].color == 0x40102030u);
    OBL_CHECK(host.overlay[6].kind == mods::OverlayOp::Kind::Line && !host.overlay[6].world && host.overlay[6].x == -1 &&
            host.overlay[6].y == 2 && host.overlay[6].w == 10 && host.overlay[6].h == 20);
    OBL_CHECK(host.overlay[7].kind == mods::OverlayOp::Kind::Line && host.overlay[7].world);
}

OBL_TEST_CASE("script_runtime.synthesizes_named_keys_and_reads_placement_state")
{
    test::TempPath game("scripts-keys");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "keys", R"(
        function on_start()
          assert(obl.gui.placement() == nil)
          obl.input.key_down("left")
          obl.input.key_up("LEFT")
          obl.input.key_press("Space")
        end
        function on_frame()
          local preview = assert(obl.gui.placement())
          assert(preview.kind == "building" and preview.key == "LOO" and preview.direction == 0)
          preview.direction = 3
          assert(obl.gui.placement().direction == 0)
        end
    )")};
    runtime.Start(list);
    host.placement = mods::PlacementView{"building", "LOO", 0};
    runtime.Frame(0.02f);
    OBL_CHECK(runtime.Failures().empty());
    OBL_REQUIRE(host.inputs.size() == 3);
    using Kind = mods::SyntheticInput::Kind;
    OBL_CHECK(host.inputs[0].kind == Kind::KeyDown && host.inputs[0].key == input::KeyCode::Left);
    OBL_CHECK(host.inputs[1].kind == Kind::KeyUp && host.inputs[1].key == input::KeyCode::Left);
    OBL_CHECK(host.inputs[2].kind == Kind::KeyPress && host.inputs[2].key == input::KeyCode::Space);
    for (const auto& event : host.inputs) OBL_CHECK_EQ(event.mod, std::string("keys"));
}

OBL_TEST_CASE("script_runtime.reads_gui_control_and_dialog_bounds")
{
    test::TempPath game("scripts-gui-bounds");
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "bounds", R"(
        function on_start()
          assert(obl.gui.nearest_control(12.9, -2.1, 4.5) == nil)
          assert(obl.gui.front_dialog() == nil)
        end
        function on_frame()
          local button = assert(obl.gui.nearest_control(12.9, -2.1, 4.5))
          assert(button.name == "exit" and button.kind == "button")
          assert(button.x == 13 and button.y == 1 and button.w == 24 and button.h == 16)
          button.w = 0
          assert(obl.gui.nearest_control(12, -3, 4.5).w == 24)
          assert(obl.gui.nearest_control(12, -3, 4) == nil)
          local dialog = assert(obl.gui.front_dialog())
          assert(dialog.name == "Options" and dialog.kind == nil)
          assert(dialog.x == 8 and dialog.y == 0 and dialog.w == 320 and dialog.h == 200)
          dialog.x = 0
          assert(obl.gui.front_dialog().x == 8)
        end
    )")};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    host.control = mods::GuiControlView{{"exit", 13, 1, 24, 16}, "button"};
    host.dialog = mods::GuiBoundsView{"Options", 8, 0, 320, 200};
    runtime.Frame(0.02f);
    OBL_CHECK(runtime.Failures().empty());
    OBL_CHECK(host.inputs.empty() && host.gui.empty() && host.commands.empty());
}

OBL_TEST_CASE("script_runtime.bad_overlay_input_and_gui_arguments_are_errors")
{
    test::TempPath game("scripts-bad-calls");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    const auto fails = [&](const std::string& call, const std::string& message) {
        const std::vector<mods::ScriptMod> list = {Mod(game.path, "bad", "function on_frame() " + call + " end")};
        runtime.Start(list);
        runtime.Frame(0.02f);
        OBL_CHECK(runtime.RunningMods().empty());
        OBL_CHECK(runtime.Failures().size() == 1 && Contains(runtime.Failures()[0], message));
    };
    fails("obl.overlay.text(0, 0, 'x', 'nofont')", "no font \"nofont\"");
    fails("obl.overlay.image(0, 0, '../mod.json')", "an image is a file name");
    fails("obl.input.click(0, 0, 'middle')", "\"left\" or \"right\"");
    fails("obl.input.click(1e9, 0)", "out of range");
    fails("obl.input.key_down('NOT_A_KEY')", "key name not recognized");
    fails("obl.input.key_up('Space\\0suffix')", "key name not recognized");
    fails("obl.input.key_press('place.rotate')", "key name not recognized");
    fails("obl.input.key_press(1)", "string expected");
    OBL_CHECK(host.inputs.empty());
    OBL_CHECK(!host.releasedKeys.empty() && host.releasedKeys.back() == "bad");
    fails("obl.gui.place('vehicle', 'boat')", "\"building\" or \"scenery\"");
    fails("obl.gui.nearest_control(0, 0, -0.5)", "a radius out of range");
    fails("obl.gui.nearest_control(0, 0, 0/0)", "a radius out of range");
    fails("obl.gui.nearest_control(0, 1e9, 0)", "a coordinate out of range");
    fails("obl.overlay.rect(0, 0, 1, 1, -1)", "0xAARRGGBB");
    fails("for i = 1, 5000 do obl.overlay.rect(0, 0, 1, 1, 0) end", "more than 4096 drawing calls");
    fails("obl.camera.set_zoom(0)", "above 0");
    fails("obl.overlay.tint(-1)", "0xAARRGGBB");
    fails("obl.overlay.line(0, 0, 1, 1, -1)", "0xAARRGGBB");
    fails("obl.overlay.set_layer('gui')", "\"screen\" or \"world\"");
}

OBL_TEST_CASE("script_runtime.scripts_read_the_game_state_and_frame_statistics")
{
    test::TempPath game("scripts-state");
    const std::string script = R"(
        function on_frame(dt)
          local s = obl.game.state()
          if not s then print("no world") return end
          print(string.format("money %.0f day %d hour %.1f speed %d paused %s weather %s guests %d mood %.1f",
            s.money, s.day, s.hour, s.speed, tostring(s.paused), s.weather, s.guests, s.mood))
          for _, b in ipairs(obl.game.buildings()) do print("building " .. b.id .. " " .. b.key .. " " .. b.x .. "," .. b.y) end
          local sel = obl.game.selected()
          print("selected " .. (sel and (sel.kind .. " " .. sel.id) or "none") .. " hovered " .. tostring(obl.game.hovered()))
          print(string.format("frame %.0f ms fps %.0f", obl.stats.frame_ms(), obl.stats.fps()))
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "reader", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    OBL_CHECK(host.Logged("mod reader: no world"));
    mods::GameSnapshot snapshot;
    snapshot.money = 25000;
    snapshot.day = 3;
    snapshot.hour = 9.5;
    snapshot.speedLevel = 1;
    snapshot.weather = "normal";
    snapshot.guests = 2;
    snapshot.mood = 61.5;
    snapshot.buildings = {{7, "building", "kiosk", 10, 12, 1}};
    snapshot.selected = mods::ObjectInfo{9, "guest", "", 1, 2, 0};
    host.snapshot = snapshot;
    runtime.Frame(0.05f);
    OBL_CHECK(host.Logged("mod reader: money 25000 day 3 hour 9.5 speed 1 paused false weather normal guests 2 mood 61.5"));
    OBL_CHECK(host.Logged("mod reader: building 7 kiosk 10,12"));
    OBL_CHECK(host.Logged("mod reader: selected guest 9 hovered nil"));
    OBL_CHECK(host.Logged("mod reader: frame 50 ms fps 29")); // two frames in 0.07 s
}

OBL_TEST_CASE("script_runtime.scripts_read_the_world_queries")
{
    test::TempPath game("scripts-queries");
    const std::string script = R"(
        function on_frame(dt)
          local f, r, b = obl.game.finances(), obl.game.resort(), obl.game.building(7)
          if not f then print("no world") print("no building " .. tostring(obl.game.building(8))) return end
          print(string.format("%s %s %.1f %s %d %s", f.what, r.what, b.n, tostring(b.flag), #b.list, b.list[2]))
          print("guests " .. #obl.game.guests() .. " " .. #obl.game.guests({ offset = 4, limit = 9999, ill = true, leaving = true }))
          print("guest " .. obl.game.guest(3).what .. " " .. tostring(obl.game.guest(4)))
          print("staff " .. obl.game.staff()[1].what)
          print("mod_var " .. tostring(obl.game.mod_var("wm", "score")) .. " " .. tostring(obl.game.mod_var("wm", "other")))
          print("object_param " .. tostring(obl.game.object_param(7, "wm", "mode")) .. " " .. tostring(obl.game.object_param(7, "wm", "other")) ..
            " " .. tostring(obl.game.object_param(-1, "wm", "mode")))
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "reader", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    OBL_CHECK(host.Logged("mod reader: no world"));
    OBL_CHECK(host.Logged("mod reader: no building nil"));
    host.world = true;
    runtime.Frame(0.02f);
    OBL_CHECK(host.Logged("mod reader: finances resort 2.5 true 2 a"));
    OBL_CHECK(host.Logged("mod reader: guests 1 1"));
    OBL_CHECK_EQ(host.lastGuestQuery.offset, 4);
    OBL_CHECK_EQ(host.lastGuestQuery.limit, mods::kMaxQueryPage); // a page is capped
    OBL_CHECK(host.lastGuestQuery.ill && host.lastGuestQuery.leaving && !host.lastGuestQuery.drunk);
    OBL_CHECK(host.Logged("mod reader: guest guest nil"));
    OBL_CHECK(host.Logged("mod reader: staff staff"));
    OBL_CHECK(host.Logged("mod reader: mod_var 41 nil"));
    OBL_CHECK(host.Logged("mod reader: object_param 2 nil nil"));
    OBL_CHECK(runtime.RunningMods().size() == 1);
}

OBL_TEST_CASE("script_runtime.reads_presentation_objects_from_the_world")
{
    struct QueryHost : FakeHost {
        mods::ScriptData QueryResort() override { return mods::QueryResort(); }
        mods::ScriptData QueryBuilding(uint32_t id) override { return mods::QueryBuilding(id); }
        mods::ScriptData QueryGuests(const mods::GuestQuery& query) override { return mods::QueryGuests(query); }
        mods::ScriptData QueryGuest(uint32_t id) override { return mods::QueryGuest(id); }
        mods::ScriptData QueryStaff() override { return mods::QueryStaff(); }
        mods::ScriptData QuerySharks() override { return mods::QuerySharks(); }
        mods::ScriptData QueryLitter(const mods::QueryPage& page) override { return mods::QueryLitter(page); }
        mods::ScriptData QueryScenery(const mods::QueryPage& page) override { return mods::QueryScenery(page); }
    } host;

    test::TempPath gameDir("scripts-presentation-objects");
    const auto list = std::vector{Mod(gameDir.path, "reader", R"(
        function on_frame()
          local r = obl.game.resort()
          if r == nil then
            assert(obl.game.sharks() == nil and obl.game.litter() == nil and obl.game.scenery() == nil)
            print("no world")
            return
          end
          assert(r.gender_counts.male == 1 and r.gender_counts.female == 2)
          assert(r.opinions.attractiveness ~= nil and r.opinions.totty == nil)
          assert(#r.shortage_beers == 1 and r.shortage_beers[1] == "ALE")
          assert(r.disasters[1] == "beer_shortage" and r.disasters[3] == "festival")
          local post = obl.game.building(10)
          assert(post.kind == "building")
          assert(obl.game.guest(10) == nil)
          assert(post.repair_interval == 32 and post.beach_open and post.swimming_area == 1)
          assert(post.beer_key == nil and post.beer_strength == nil and post.beer_price == nil)
          local bar = obl.game.building(11)
          assert(bar.repair_interval == 20 and bar.beach_open == nil and bar.swimming_area == nil)
          assert(bar.beer_key == "CIDER" and bar.beer_strength == 0.75 and bar.beer_price == 9.5)
          assert(obl.game.building(12).swimming_area == nil and obl.game.building(12).beach_open == false)

          local guests = obl.game.guests()
          assert(#guests == 3 and guests[1].gender == "m" and guests[2].gender == "f")
          local g20 = obl.game.guest(20)
          assert(g20.key ~= nil and g20.type == nil)
          assert(obl.game.building(20) == nil)
          assert(g20.desire == "ACCOMDTN" and math.abs(g20.desire_value - 0.5) < 1e-5)
          local g21 = obl.game.guest(21)
          assert(g21.gender == "f" and g21.opinions.attractiveness ~= nil and g21.opinions.totty == nil)
          assert(g21.desire == "yoga" and math.abs(g21.desire_value - 0.8) < 1e-5)
          local staff = obl.game.staff()
          assert(#staff == 3)
          assert(staff[1].profession == "cleaner" and staff[1].custom == false and staff[1].home == nil and staff[1].directed_to == nil)
          assert(staff[2].profession == "spa" and staff[2].custom == true and staff[2].key == "spa_attendant" and
            staff[2].home == 10 and staff[2].directed_to == 11)
          assert(staff[3].profession == "lifeguard_jr" and staff[3].custom == true and staff[3].key == "lifeguard_jr")
          local sharks = obl.game.sharks()
          assert(#sharks == 1)
          local shark = sharks[1]
          assert(shark.id == 31 and shark.x == 4 and shark.y == 5)
          assert(shark.area.left == 2 and shark.area.top == 3 and shark.area.right == 9 and shark.area.bottom == 10)

          local litter = obl.game.litter({ offset = 1, limit = 1 })
          assert(#litter == 1 and litter[1].id == 35 and litter[1].x == 8 and litter[1].y == 9)
          assert(#obl.game.litter({ offset = -1, limit = 2 }) == 2 and #obl.game.litter({ limit = -1 }) == 0)
          local scenery = obl.game.scenery({ limit = 2 })
          assert(#scenery == 2 and #obl.game.scenery(nil) == 100)
          local bin = scenery[1]
          assert(bin.id == 30 and bin.key == "BIN" and bin.x == 6 and bin.y == 7 and bin.vandalised and bin.full)
          assert(scenery[2].key == "LAMP" and scenery[2].vandalised == false and scenery[2].full == false)
          assert(#obl.game.scenery({ offset = 9999 }) == 0)
          assert(#obl.game.scenery({ limit = 9999 }) == 500 and #obl.game.litter({ limit = 9999 }) == 500)
          print("checked presentation objects")
        end)")};
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    runtime.Frame(0.02f);
    OBL_CHECK(host.Logged("mod reader: no world"));

    world::World world{};
    tables::WorldParams params{};
    params.m_beers.resize(3);
    params.m_beers[0].m_key = "ALE";
    params.m_beers[1].m_key = "CIDER";
    params.m_beers[2].m_key = "STOUT";
    params.m_commodities.resize(2);
    params.m_commodities[0].m_name = "Snack";
    params.m_commodities[1].m_name = "Beer";
    params.m_disasters.resize(1);
    params.m_disasters[0].m_key = "festival";
    disaster::Manager events;
    events.schedule = {
            {.type = 2, .beerType = 0}, {.type = 2, .beerType = 0}, {.type = tables::kFirstModDisaster}, {.type = 2, .beerType = 2}};
    events.active = {0, 1, 2, 99};
    world.m_eventManager.reset(&events);
    world.m_worldParams.reset(&params);

    map::Grid grid{};
    grid.m_tileSize = 64;
    grid.m_width = grid.m_height = 64;
    grid.m_beachAreas.resize(2);
    grid.m_seaAreas.resize(2);
    grid.m_seaAreas[0].m_shut = true;
    const auto place = [&](object::Base& obj, unsigned x, unsigned y) {
        const auto tile = grid_math::TileToWorldCenter(grid.m_tileSize, x, y);
        obj.m_WorldXYZ[0] = tile.x;
        obj.m_WorldXYZ[1] = tile.y;
    };

    tables::BuildingDef postDef{}, barDef{};
    postDef.m_Traits.ownsSwimmingArea = true;
    barDef.m_NumCommodities = 2;
    barDef.m_Commodity[1] = 1;
    object::Building post{}, bar{}, unfinished{};
    post.m_type = bar.m_type = unfinished.m_type = object::ObjectType::Building;
    post.m_id = 10;
    post.m_definition = &postDef;
    post.m_InfluenceArea = 1;
    post.m_RepairInterval = 32;
    bar.m_id = 11;
    bar.m_definition = &barDef;
    bar.m_RepairInterval = 20;
    bar.m_BeerType = 1;
    bar.m_BeerStrength = 0.75f;
    bar.m_Commod_Price[1] = 9.5f;
    unfinished.m_id = 12;
    unfinished.m_definition = &postDef;
    unfinished.m_InfluenceArea = -1;
    tables::GuestDef maleDef{}, femaleDef{};
    femaleDef.m_Gender = 1;
    maleDef.m_Needs = {{.m_key = "yoga", .m_named = true}};
    femaleDef.m_Needs = {{.m_key = "yoga", .m_named = true}};
    object::Guest male{}, female{}, otherGuest{};
    male.m_type = female.m_type = otherGuest.m_type = object::ObjectType::Guest;
    male.m_id = 20;
    male.m_definition = &maleDef;
    male.m_desires[0] = 0.5f;
    male.m_needs[0] = 0.5f; // tie goes to pack desire
    female.m_id = 21;
    female.m_definition = otherGuest.m_definition = &femaleDef;
    female.m_desires[0] = 0.4f;
    female.m_needs[0] = 0.8f; // strictly stronger mod need wins
    otherGuest.m_id = 22;

    tables::StaffDef spaDef{}, jrDef{};
    spaDef.m_key = "spa_attendant";
    spaDef.m_ProfessionGroup = "spa";
    jrDef.m_key = "lifeguard_jr";
    object::Staff cleaner{};
    cleaner.m_type = object::ObjectType::Cleaner;
    cleaner.m_id = 40;
    cleaner.m_HomeID = -1;
    cleaner.m_GotoObject = -1;
    object::CustomStaff spa{}, jr{};
    spa.m_type = object::ObjectType::CustomStaff;
    spa.m_id = 41;
    spa.m_staffDefinition = &spaDef;
    spa.m_HomeID = 10;
    spa.m_DirectStaff = 1;
    spa.m_GotoObject = 11;
    jr.m_type = object::ObjectType::CustomStaff;
    jr.m_id = 42;
    jr.m_staffDefinition = &jrDef;
    jr.m_HomeID = -1;
    jr.m_GotoObject = -1;

    tables::SceneryDef binDef{}, lampDef{};
    binDef.m_key = "BIN";
    binDef.m_Capacity = 4;
    lampDef.m_key = "LAMP";
    object::Scenery bin{}, lamp{}, firstLitter{}, secondLitter{};
    bin.m_type = lamp.m_type = firstLitter.m_type = secondLitter.m_type = object::ObjectType::Scenery;
    bin.m_id = 30;
    bin.m_definition = &binDef;
    std::strcpy(bin.m_Name, "Bin");
    bin.m_NumItems = 4;
    bin.m_vandalised = 1;
    place(bin, 6, 7);
    lamp.m_id = 32;
    lamp.m_definition = &lampDef;
    firstLitter.m_id = 33;
    secondLitter.m_id = 35;
    std::strcpy(firstLitter.m_Name, "Litter");
    std::strcpy(secondLitter.m_Name, "litter");
    place(secondLitter, 8, 9);
    object::Shark shark{};
    shark.m_type = object::ObjectType::Shark;
    shark.m_id = 31;
    // The rectangle is in world units; the query answers it in tiles.
    const auto leftTop = grid_math::TileToWorldCenter(grid.m_tileSize, 2, 3);
    const auto rightBottom = grid_math::TileToWorldCenter(grid.m_tileSize, 9, 10);
    shark.m_SwimCircleRect[0] = static_cast<int32_t>(leftTop.x);
    shark.m_SwimCircleRect[1] = static_cast<int32_t>(leftTop.y);
    shark.m_SwimCircleRect[2] = static_cast<int32_t>(rightBottom.x);
    shark.m_SwimCircleRect[3] = static_cast<int32_t>(rightBottom.y);
    place(shark, 4, 5);

    object::Manager manager;
    manager.m_buildings = {&post, &bar, &unfinished};
    manager.m_buildingIds = {10, 11, 12};
    manager.m_guests = {&male, &female, &otherGuest};
    manager.m_guestIds = {20, 21, 22};
    manager.Index(10, &post);
    manager.Index(11, &bar);
    manager.Index(12, &unfinished);
    manager.Index(20, &male);
    manager.Index(21, &female);
    manager.Index(22, &otherGuest);
    manager.m_others = {&bin, &shark, &firstLitter, nullptr, &lamp, &secondLitter, &cleaner, &spa, &jr};
    // Populate more than one maximum-size page to check the Lua cap.
    manager.m_others.insert(manager.m_others.end(), 501, &lamp);
    manager.m_others.insert(manager.m_others.end(), 501, &secondLitter);
    world.m_objectManager.reset(&manager);

    auto& context = game::GetContext();
    const auto previousWorld = std::exchange(context.world, &world);
    const auto previousGrid = std::exchange(context.grid, &grid);
    const auto previousManager = std::exchange(context.objectManager, &manager);
    runtime.Frame(0.02f);
    context.objectManager = previousManager;
    context.grid = previousGrid;
    context.world = previousWorld;

    for (const auto& error : runtime.Failures()) unit::ReportFailure(__FILE__, __LINE__, error);
    OBL_CHECK(host.Logged("mod reader: checked presentation objects"));
}

OBL_TEST_CASE("script_runtime.bad_world_query_arguments_are_errors")
{
    test::TempPath game("scripts-bad-queries");
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    const auto fails = [&](const std::string& call, const std::string& message) {
        const std::vector<mods::ScriptMod> list = {Mod(game.path, "bad", "function on_frame() " + call + " end")};
        runtime.Start(list);
        runtime.Frame(0.02f);
        OBL_CHECK(runtime.RunningMods().empty());
        OBL_CHECK(runtime.Failures().size() == 1 && Contains(runtime.Failures()[0], message));
    };
    fails("obl.game.building('x')", "number expected");
    fails("obl.game.guest()", "number expected");
    fails("obl.game.mod_var('wm')", "string expected");
    fails("obl.game.object_param('x', 'wm', 'mode')", "number expected");
    fails("obl.game.object_param(7, 'wm')", "string expected");
    fails("obl.game.guests(5)", "table expected");
    fails("obl.game.guests({ limit = 'many' })", "'limit' must be an integer");
    fails("obl.game.litter(5)", "table expected");
    fails("obl.game.litter({ limit = 'many' })", "obl.game.litter: 'limit' must be an integer");
    fails("obl.game.scenery({ offset = 1.5 })", "obl.game.scenery: 'offset' must be an integer");
}

OBL_TEST_CASE("script_runtime.stores_preserve_embedded_nul_bytes")
{
    test::TempPath game("scripts-store-nul");
    const std::string script = R"(
        function on_start()
          local s = "a\0b"
          obl.store.set("k", s)
          assert(obl.store.get("k") == s and #obl.store.get("k") == 3)
          obl.game_store.set("gk", s)
          assert(obl.game_store.get("gk") == s and #obl.game_store.get("gk") == 3)
        end)";
    const std::vector<mods::ScriptMod> list = {Mod(game.path, "nul_mod", script)};
    FakeHost host;
    mods::ScriptRuntime runtime(host);
    runtime.Start(list);
    OBL_CHECK(runtime.Failures().empty());
    OBL_REQUIRE(host.gameStore.Find("nul_mod") != nullptr);
    OBL_CHECK_EQ(host.gameStore.Find("nul_mod")->at("gk").get<std::string>(), std::string("a\0b", 3));
}
