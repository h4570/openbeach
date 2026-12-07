#pragma once

#include "core/settings_schema.h"
#include "game/game/command.h"
#include "game/mods/game_store.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The runtime of the presentation scripts of mods (docs/modding/reference/scripting.md): one sandboxed Lua state per mod, outside
// the simulation. A script reaches the world only through the game commands of ScriptCommands, which the host submits like the GUI
// does, so a replay holds what a script did and plays back without the mod. Pure logic over a ScriptHost: no game, no Windows API.
namespace obl::mods {

// An input the script makes up (docs/modding/reference/scripting.md, obl.input): the game sees it like the device's own.
struct SyntheticInput {
    enum class Kind {
        Press, // the button goes down at (x, y)
        Release, // the button goes up at (x, y)
        Click, // down and up at (x, y): the game sees the press in one update and the release in the next
        Move, // the pointer is at (x, y) until the device moves it or Free
        Free, // the pointer is the device's again
        KeyDown,
        KeyUp,
        KeyPress,
    };
    Kind kind = Kind::Move;
    int button = 0; // 0 left, 1 right
    int x = 0;
    int y = 0;
    uint8_t key = 0;
    std::string mod{}; // owner of a synthetic key
};

struct PlacementView {
    const char* kind; // "building", "scenery", "pavement" or "grass"
    std::string key;
    std::optional<int> direction;
};

struct GuiBoundsView {
    std::string name;
    int x, y, w, h;
};

// The bottom bar's controls as one rectangle, where they are on the screen (or would be, while the bar is hidden).
struct GuiBarView {
    GuiBoundsView bounds;
    bool visible;
};

struct GuiControlView {
    GuiBoundsView bounds;
    const char* kind;
};

// The map view's camera: the top-left corner in map pixels and the zoom level (0 in, 1 normal, 2 out).
struct CameraView {
    int x = 0;
    int y = 0;
    int zoomLevel = 1;
};

// Small, typed calls made by obl.gui. Their fields describe the value they carry.
struct ShowControlRequest {
    std::string control;
};

struct HideControlRequest {
    std::string control;
};

struct MoveControlRequest {
    std::string control;
    int x = 0;
    int y = 0;
};

struct OpenDialogRequest {
    std::string dialog;
};

struct CloseDialogRequest {
    std::string dialog;
};

struct MoveDialogRequest {
    std::string dialog;
    int x = 0;
    int y = 0;
};

struct SelectObjectRequest {
    uint32_t objectId = 0;
};

enum class PlacementKind { Building, Scenery };

struct PlaceToolRequest {
    PlacementKind kind = PlacementKind::Building;
    std::string catalogKey;
};

struct CancelToolRequest {};

struct SetBarOffsetRequest {
    int offsetX = 0;
    int offsetY = 0;
    std::string mod;
};

struct SetBarVisibilityRequest {
    bool visible = true;
    std::string mod;
};

struct SetBarWidthRequest {
    int width = 0;
    std::string mod;
};

struct SetGuiValueRequest {
    std::string mod;
    std::string variableName;
    std::optional<std::string> value;
};

using GuiRequest = std::variant<ShowControlRequest, HideControlRequest, MoveControlRequest, OpenDialogRequest, CloseDialogRequest,
        MoveDialogRequest, SelectObjectRequest, PlaceToolRequest, CancelToolRequest, SetBarOffsetRequest, SetBarVisibilityRequest,
        SetBarWidthRequest, SetGuiValueRequest>;

// One drawing call of the overlay, in game pixels. Colors are 0xAARRGGBB.
struct OverlayOp {
    // Tile: a filled tile. The script gives the tile in x, y; the host turns it into the diamond's top corner (x, y) and size (w, h).
    enum class Kind { Rect, Frame, Line, Tint, Text, Image, View, Tile };
    Kind kind = Kind::Rect;
    bool world = false; // drawn after the world and before the GUI instead of over everything
    int x = 0, y = 0, w = 0, h = 0; // the destination
    int sx = 0, sy = 0, sw = 0, sh = 0; // View: the source region of the frame
    uint32_t color = 0;
    std::string text; // Text: UTF-8
    std::string font; // Text: the pack font
    std::filesystem::path image; // Image: a PNG under the mod's overlay/
};

// A point of the game's image, in pixels.
struct ScreenPoint {
    int x = 0;
    int y = 0;
};

// A point of the world, in world units and on the terrain height.
struct WorldPointView {
    float x = 0;
    float y = 0;
    float z = 0;
};

struct ScreenInfo {
    int width = 0;
    int height = 0;
    // The parts of the screen a phone's notch or rounded corners cover, in game pixels.
    int safeLeft = 0, safeTop = 0, safeRight = 0, safeBottom = 0;
};

// An object of the world as scripts read it.
struct ObjectInfo {
    uint32_t id = 0;
    std::string kind; // "building", "guest", "scenery", "vehicle", "staff", "other"
    std::string key; // buildings: the catalog key
    int x = 0; // tile
    int y = 0;
    int state = 0;
};

// What scripts read of the world: a copy taken after the simulation's tick, so reading it cannot change the simulation.
struct GameSnapshot {
    double money = 0;
    int day = 0;
    double hour = 0;
    int speedLevel = 0;
    bool paused = false;
    std::string weather;
    int guests = 0;
    double mood = 0; // the guests' mean happiness; 0 without guests
    std::vector<ObjectInfo> buildings;
    std::optional<ObjectInfo> selected;
    std::optional<ObjectInfo> hovered;
};

// A tree of plain values the host builds for the world queries (obl.game.finances and the calls beside it): the runtime turns it
// into Lua tables. A map keeps its fields in insertion order, so a test can compare two trees.
struct ScriptData {
    enum class Kind { Nil, Bool, Number, Text, List, Map };
    Kind kind = Kind::Nil;
    bool flag = false;
    double number = 0;
    std::string text;
    std::vector<ScriptData> items; // List
    // A named field of a map. Defined after ScriptData, and so are the members below: a field holds a ScriptData, which must be
    // complete there, and the vector of fields needs a complete Field wherever it is built or destroyed.
    struct Field;
    std::vector<Field> fields; // Map

    static ScriptData Bool(bool value);
    static ScriptData Number(double value);
    static ScriptData Text(std::string value);
    static ScriptData List();
    static ScriptData Map();
    ScriptData& Set(std::string name, ScriptData value);
    ScriptData& Add(ScriptData value);
};

struct ScriptData::Field {
    std::string name;
    ScriptData value;
};

inline ScriptData ScriptData::Bool(bool value)
{
    ScriptData d;
    d.kind = Kind::Bool;
    d.flag = value;
    return d;
}
inline ScriptData ScriptData::Number(double value)
{
    ScriptData d;
    d.kind = Kind::Number;
    d.number = value;
    return d;
}
inline ScriptData ScriptData::Text(std::string value)
{
    ScriptData d;
    d.kind = Kind::Text;
    d.text = std::move(value);
    return d;
}
inline ScriptData ScriptData::List()
{
    ScriptData d;
    d.kind = Kind::List;
    return d;
}
inline ScriptData ScriptData::Map()
{
    ScriptData d;
    d.kind = Kind::Map;
    return d;
}
inline ScriptData& ScriptData::Set(std::string name, ScriptData value)
{
    fields.push_back(Field{std::move(name), std::move(value)});
    return *this;
}
inline ScriptData& ScriptData::Add(ScriptData value)
{
    items.push_back(std::move(value));
    return *this;
}

// Pagination for world queries that return objects in object-list order.
struct QueryPage {
    int offset = 0; // matches to skip
    int limit = 100;
};
inline constexpr int kMaxQueryPage = 500;

struct GuestQuery : QueryPage {
    bool ill = false;
    bool drunk = false;
    bool leaving = false;
};

// One named action as the key table settles it (formats/key_actions.h), for obl.actions.list.
struct ActionInfo {
    std::string name; // "game.pause", "<mod>.<id>"
    std::string label; // the engine's summary or the mod's label
    std::string mod; // empty for an engine action
    bool held = false;
    std::vector<std::string> keys; // key names that act now
    std::vector<std::string> defaults; // key names with no player binding
};

enum class MusicMode { Auto, Day, Night };

struct MusicTrack {
    std::string name; // playlist filename, e.g. "day1.mp3"
    MusicMode mode = MusicMode::Day;
};

struct MusicState {
    std::string track;
    bool playing = false;
    MusicMode mode = MusicMode::Auto;
};

// Presentation-only access to the live playlist. Tests supply a fake without creating audio or a game window.
class MusicControl {
public:
    virtual ~MusicControl() = default;
    virtual std::optional<MusicState> Current() const = 0;
    virtual std::vector<MusicTrack> Tracks() const = 0;
    virtual void Next() = 0;
    virtual void Previous() = 0;
    virtual void Play(std::string_view name) = 0;
    virtual void SetMode(MusicMode mode) = 0;
};

// Presentation-only one-shot sounds: the samples of the pack and its active mod layers. Tests supply a fake; outside the game the
// host answers none, so a script's call does nothing.
class SoundControl {
public:
    virtual ~SoundControl() = default;
    virtual bool Has(std::string_view name) const = 0;
    virtual void Play(std::string_view name) = 0;
};

// Services for runtime logging and settings, which are not owned by a particular Lua table.
class ScriptHost {
public:
    virtual ~ScriptHost() = default;
    // A line for the game log (print, obl.log, the runtime's own messages).
    virtual void Log(const std::string& line) = 0;
    // The text of the setting `key` of `mod` as the player's openbeach.ini holds it (`[Mod.<mod>] <key>`); nullopt when it has none.
    // The runtime checks it against the mod's declared setting and falls back to the default (docs/modding/reference/mods.md#settings).
    virtual std::optional<std::string> ReadSetting(const std::string& mod, const std::string& key) const = 0;
};

// A script command is parsed and checked against the allowed list before it reaches this host.
class ScriptCommandHost {
public:
    virtual ~ScriptCommandHost() = default;
    virtual void SubmitCommand(command::Command) {}
};

// The per-game store (obl.game_store): null means calls do nothing because there is no active world.
class ScriptStoreHost {
public:
    virtual ~ScriptStoreHost() = default;
    virtual GameStore* GameStoreValues() { return nullptr; }
};

// Presentation-only access to the live playlist and one-shot sounds.
class ScriptAudioHost {
public:
    virtual ~ScriptAudioHost() = default;
    virtual MusicControl* Music() { return nullptr; }
    virtual SoundControl* Sound() { return nullptr; }
};

// Input events presented to the game as if they came from its device layer.
class ScriptInputHost {
public:
    virtual ~ScriptInputHost() = default;
    virtual void SynthesizeInput(const SyntheticInput&) {}
    virtual void ReleaseSyntheticKeys(const std::string&) {}
    // "mouse", "touch" or empty: what moved the pointer last.
    virtual std::string LastPointer() const { return {}; }
};

// Camera position, zoom and map projection for obl.camera.
class ScriptCameraHost {
public:
    virtual ~ScriptCameraHost() = default;
    virtual std::optional<CameraView> Camera() const { return std::nullopt; }
    // False when there is no map view to move (outside a world).
    virtual bool SetCameraPosition(int, int) { return false; }
    virtual bool SetZoomLevel(int) { return false; }
    // The projection of the map view: tile centers, the tile under a screen point, and an object's screen position.
    virtual std::optional<ScreenPoint> TileToScreen(int, int) const { return std::nullopt; }
    virtual std::optional<ScreenPoint> ScreenToTile(int, int) const { return std::nullopt; }
    virtual std::optional<ScreenPoint> ObjectToScreen(uint32_t) const { return std::nullopt; }
    // The center of a tile in world coordinates, for calls that take a world point (obl.camera.tile_to_world).
    virtual std::optional<WorldPointView> TileToWorld(int, int) const { return std::nullopt; }
};

// Named GUI controls, dialogs, bottom bar and presentation values.
class ScriptGuiHost {
public:
    virtual ~ScriptGuiHost() = default;
    virtual bool Gui(const GuiRequest&) { return false; }
    virtual std::optional<PlacementView> Placement() const { return std::nullopt; }
    virtual std::optional<GuiControlView> NearestControl(int, int, double) const { return std::nullopt; }
    virtual std::optional<GuiBoundsView> FrontDialog() const { return std::nullopt; }
    virtual std::optional<GuiBarView> BarBounds() const { return std::nullopt; }
    // The presentation value `ModValue:<mod>.<name>` of that mod (obl.gui.value).
    virtual std::optional<std::string> GuiValue(const std::string&, const std::string&) { return std::nullopt; }
};

// Script drawing and screen information (obl.overlay and obl.screen).
class ScriptOverlayHost {
public:
    virtual ~ScriptOverlayHost() = default;
    virtual void Draw(const OverlayOp&) {}
    // The size of `text` in the pack font `font`; nullopt when the pack has no such font.
    virtual std::optional<std::pair<int, int>> MeasureText(const std::string&, const std::string&) { return std::nullopt; }
    virtual ScreenInfo Screen() const { return {}; }
};

// The key table (obl.actions): all actions and the player's binding for one.
class ScriptActionHost {
public:
    virtual ~ScriptActionHost() = default;
    // The key table (obl.actions): every action with its keys, and the player's binding for one. `keys` is a list of key names like
    // "F5, F6", "none" to unbind or "default" for the action's own keys; the answer is empty on success, else the reason.
    virtual std::vector<ActionInfo> Actions() { return {}; }
    virtual std::string BindAction(const std::string&, const std::string&) { return "key bindings are not available"; }
};

// Immutable game state and world queries exposed through obl.game.
class ScriptGameQueryHost {
public:
    virtual ~ScriptGameQueryHost() = default;
    // Whether a world is in settled gameplay, so a command submitted now runs at the next tick.
    virtual bool InWorld() const { return false; }
    // The game state after the last tick; null outside a world.
    virtual const GameSnapshot* Snapshot() { return nullptr; }
    // The world queries (obl.game.finances, resort, building, guests, guest, staff, mod_var): each builds its answer when called, from
    // the world after the last tick, so a mod that does not call it costs nothing. Nil when there is no world or no such object.
    virtual ScriptData QueryFinances() { return {}; }
    virtual ScriptData QueryResort() { return {}; }
    virtual ScriptData QueryBuilding(uint32_t /*id*/) { return {}; }
    virtual ScriptData QueryGuests(const GuestQuery&) { return {}; }
    virtual ScriptData QueryGuest(uint32_t /*id*/) { return {}; }
    virtual ScriptData QueryStaff() { return {}; }
    // True when the active catalog defines a "script": "CUSTOM" staff entry with key `key`, so hire-staff keeps that key instead of
    // translating built-in profession aliases.
    virtual bool HasCustomStaff(std::string_view /*key*/) const { return false; }
    virtual ScriptData QuerySharks() { return {}; }
    virtual ScriptData QueryLitter(const QueryPage&) { return {}; }
    virtual ScriptData QueryScenery(const QueryPage&) { return {}; }
    // The shared variable `ModVar.<mod>.<name>` of a world mod; nil when no world mod has set it.
    virtual ScriptData QueryModVar(const std::string& /*mod*/, const std::string& /*name*/) { return {}; }
    // The value of the mod parameter `key` (`object_params`) of one object; nil when the object or the declaration does not exist.
    virtual ScriptData QueryObjectParam(uint32_t /*object*/, const std::string& /*mod*/, const std::string& /*key*/) { return {}; }
};

// A binding asks only for the domain it uses; absent domains answer with their default implementation. A game host can implement
// every domain, while a test fake inherits just the domains its case exercises.
template<class Domain> Domain& ScriptHostDomain(ScriptHost& host)
{
    if (auto* domain = dynamic_cast<Domain*>(&host)) return *domain;
    static Domain unavailable;
    return unavailable;
}

struct ScriptLimits {
    // Lua VM instructions one call into a mod may run (a lifecycle function, or loading its files) before it is stopped.
    uint64_t instructionsPerCall = 10'000'000;
    // Bytes the mod's Lua state may hold.
    size_t memoryPerMod = 32u << 20;
    // Bytes of keys and values each store of the mod may hold (obl.store and obl.game_store).
    size_t storeBytes = 64u << 10;
};

// A mod whose scripts to run: `directory` holds scripts/presentation/*.lua, `storeFile` its obl.store (kept outside saves; the
// per-game store lives in the game and its save).
struct ScriptMod {
    std::string id;
    std::filesystem::path directory;
    std::filesystem::path storeFile;
    std::vector<settings_schema::Field> settings; // what mod.json declares; a script reads them with obl.settings.get
    std::vector<std::string> takesOver; // mod_pack::kTakeOverAreas names from the manifest
};

// An input event for on_input and on_input_observe (docs/modding/reference/scripting.md, "Input events").
struct InputEvent {
    std::string kind; // "key", "mouse", "wheel", "touch", "pad", or "text" for a confirmed TextField
    std::string phase; // "down", "up"; "move" (mouse, touch, pad); "cancel" (touch); "confirm" (text)
    std::string key; // key: a key_names.h name; a pad key is "PadA" .. "PadRight"
    std::string button; // mouse down and up: "left" or "right"
    int x = 0; // mouse, wheel and touch: game pixels
    int y = 0;
    int64_t finger = 0; // touch: tells the fingers apart
    double delta = 0; // wheel: notches, positive away from the player
    std::string axis; // pad: the axis's name, platform/pad_input.h ("PadLeftX", "PadL2")
    double value = 0; // pad: sticks -1..1, triggers 0..1
    std::string name; // text: the field's value name
    std::string text; // text: the entered UTF-8 text
};

class ScriptRuntime {
public:
    explicit ScriptRuntime(ScriptHost& host, ScriptLimits limits = {});
    ~ScriptRuntime(); // Stop
    ScriptRuntime(const ScriptRuntime&) = delete;
    ScriptRuntime& operator=(const ScriptRuntime&) = delete;

    // Loads the scripts of every mod in load order (each mod's files in name order), then calls each mod's on_start in load order.
    // A mod whose files do not load, or whose call fails, is switched off with a message naming the mod, the file and the line;
    // the others keep running. Mods without scripts are skipped.
    void Start(std::span<const ScriptMod> mods, bool checking = false);
    // on_frame(dt) of every running mod in load order.
    void Frame(float dt);
    // on_input(event) of the running mods, the last in load order first, until one consumes the event; the mod that took over the
    // event's area (input.touch for touch, input.mouse_drag for mouse, input.pad for the pad's keys and axes) gets it before the
    // others. Then on_input_observe(event) of every running mod, the last first, with consumed_by. Returns the id of the mod that
    // consumed it, or empty.
    std::string Input(const InputEvent& event);
    // on_action(event) of the mod `modId`: a GUI patch button with the action `Mod:<id>.<event>`.
    void Action(std::string_view modId, std::string_view event);
    // on_input of `modId` with a TextField confirmation: kind "text", phase "confirm", `name` and the entered `text`. Only the
    // owning mod hears it; nothing is consumed from the game.
    void TextConfirmed(std::string_view modId, std::string_view name, std::string_view text);
    // Reads every mod's settings again from the host and calls on_setting(id, value) of each mod for each setting whose value
    // changed since the last read (Start reads them first), in load order. The game calls it after the player changed one.
    void SettingsChanged();
    // on_stop of every running mod from the last to the first, then the stores are written. Start may follow again.
    void Stop();

    // The ids of the mods still running, in load order.
    std::vector<std::string> RunningMods() const;
    // The running mod that has taken over `area` (a kTakeOverAreas name): the last in load order that lists it; empty when none,
    // so the default comes back at once when that mod is switched off.
    std::string AreaOwner(std::string_view area) const;
    // Why mods were switched off since Start, one message each.
    const std::vector<std::string>& Failures() const { return m_failures; }

    struct Mod; // script_runtime.cpp

private:
    // Runs the request's lifecycle function in every running mod; a mod whose call fails is switched off.
    template<class Request> void CallAll(bool reverse, const Request& request);
    void SwitchOff(Mod& mod, const std::string& why);

    ScriptHost& m_host;
    ScriptLimits m_limits;
    // The frame times of the last frames (seconds, the newest last), for obl.stats.
    std::vector<float> m_frameTimes;
    std::vector<std::unique_ptr<Mod>> m_mods;
    std::vector<std::string> m_failures;
};

// The commands scripts may send by their text name (docs/modding/reference/scripting.md, "Commands"); obl.command refuses others.
std::span<const std::string_view> ScriptCommands();
struct ScriptCommandField {
    std::string_view command;
    std::string_view name;
    std::string_view engineName;
    bool deprecated;
};
std::span<const ScriptCommandField> ScriptCommandFields();
std::span<const std::string_view> ScriptCallbacks();

struct ApiSurfaceEntry {
    std::string_view group;
    std::string_view name;
    std::string_view stability;
    bool deprecated;
    std::string_view replacement;
};

struct ApiSurfaceUse {
    std::string group;
    std::string name;
    std::string stability;
    bool deprecated = false;
    std::string replacement;
};

// Finds experimental or deprecated surface names present in a mod's source and JSON files.
std::vector<ApiSurfaceUse> FindApiSurfaceUses(const std::filesystem::path& directory);

// The script API as the engine registers it: every function and value under `obl` by its full name ("obl.command", "obl.api"),
// sorted. The reference page's list is compared with this (script_runtime_test).
std::vector<std::string> RegisteredApi();

} // namespace obl::mods
