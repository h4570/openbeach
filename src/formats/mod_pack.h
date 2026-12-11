#pragma once

#include "formats/sprite_pack.h"

#include "formats/key_actions.h"
#include "core/engine_version.h"
#include "core/settings_schema.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Mods as packages (docs/modding/reference/mods.md): a directory `<game dir>/mods/<id>/` with a `mod.json` manifest next to the files
// it adds or replaces under their logical paths. Pure logic: no Windows APIs.
namespace obl::mod_pack {

inline constexpr const char* kFormat = "obl.mod";
inline constexpr int kVersion = 1;
// The newest presentation script API the game offers (docs/modding/reference/scripting.md); a mod naming a newer one is refused.
inline constexpr int kPresentationApi = 1;
// Where a mod's presentation scripts live, relative to its directory.
inline constexpr const char* kPresentationScripts = "scripts/presentation";
// Where the images of a mod's overlay drawing live (PNG), relative to its directory.
inline constexpr const char* kOverlayImages = "overlay";

// Settings a mod may declare in mod.json (docs/modding/reference/mods.md#settings).
inline constexpr size_t kMaxSettings = 32;
// World options a world mod may declare in mod.json (docs/modding/reference/world-options.md).
inline constexpr size_t kMaxWorldOptions = 32;
// Actions a mod may declare in mod.json (docs/modding/reference/actions.md).
inline constexpr size_t kMaxActions = 64;
// Player actions a world mod may declare in mod.json (`world_actions`, docs/modding/reference/world-scripts.md#player-actions).
inline constexpr size_t kMaxWorldActions = 64;
// Object parameters a world mod may declare in mod.json (`object_params`, docs/modding/reference/object-scripts.md#object-parameters).
inline constexpr size_t kMaxObjectParams = 64;
// `description` in mod.json and in a catalog entry: a few lines the mods screen shows, in UTF-8 bytes.
inline constexpr size_t kMaxDescriptionBytes = 500;
// `author` in mod.json and in a catalog entry: one short line next to the version, in UTF-8 bytes.
inline constexpr size_t kMaxAuthorBytes = 64;
// takes_over names for the engine's actions: "action." and the action's name from formats/key_actions.h.
inline constexpr std::string_view kTakeOverActionPrefix = "action.";

// What a mod may change. A world mod is recorded in saves and replays; a presentation mod reaches the simulation only through
// game commands, so it ships no data the simulation reads and saves and replays leave it out (docs/architecture/mods/index.md).
enum class Scope { World, Presentation };

// The default behaviors a mod's scripts may take over (`takes_over` in mod.json, docs/modding/reference/scripting.md): while the
// mod runs, the engine skips that default and the mod handles it. The order is game/mods/input_routing.h's `Area`.
inline constexpr std::string_view kTakeOverAreas[] = {"input.touch", "input.mouse_drag", "camera.edge_scroll", "input.pad"};

// A player action of a world mod (`world_actions`): the `mod-action` command names it and carries a value in min..max.
struct WorldAction {
    std::string id;
    int32_t min = 0;
    int32_t max = 0;
};

// A named integer parameter a world mod adds to the objects of one catalog type (`object_params`). `kind` is "building", "staff" or "guest",
// `type` the catalog key of the type. A parameter with `player` false can be changed by scripts only, never by the `set-object-param` command.
struct ObjectParam {
    std::string kind;
    std::string type;
    std::string key;
    int32_t min = 0;
    int32_t max = 0;
    int32_t initial = 0; // `default`: the value of an object that was never given one
    bool player = true;
};

// The reason `value` is not a value of `param` (a literal), or null. `fromPlayer` is true for the command and false for a script.
const char* CheckObjectParamValue(const ObjectParam& param, int64_t value, bool fromPlayer);

struct Manifest {
    std::string id;
    std::string title;
    std::string description; // optional, what the mod does in the player's words; empty when the manifest names none
    std::string titleKey; // optional `title_key`: the text table key that translates `title` in the player's language
    std::string descriptionKey; // optional `description_key`: as `titleKey`, for `description`
    std::string author; // optional who made the mod, shown as-is; empty when the manifest names none
    std::string modVersion;
    std::vector<std::string> packs; // the pack ids the mod starts on (`pack` or `packs`)
    std::vector<std::string> requiredMods; // mod ids that must be active and earlier in the load order
    std::vector<std::string> conflictingMods; // `conflicts`: mod ids this mod does not work with; never active together
    Scope scope = Scope::World;
    std::vector<settings_schema::Field> settings; // `settings`: kept in openbeach.ini under [Mod.<id>], never read by the simulation
    std::vector<settings_schema::Field>
            worldOptions; // `world_options`: chosen at a new game, then fixed for the world and recorded in saves and replays
    std::optional<SemVer> engineMin; // `engine_min`: the oldest game version the mod works on; there is no engine_max (see mods.md)
    int api = 0; // the presentation API version the scripts were written for; 0 when the manifest names none
    std::vector<std::string> takesOver; // names from kTakeOverAreas, or "action.<engine action>"
    std::vector<key_actions::ModAction> actions; // `actions`: named, bindable; a press calls on_action(id)
    std::vector<key_actions::Binding> bindings; // `bindings`: moves any action to other keys
    std::vector<WorldAction> worldActions; // `world_actions`: what the player may send to the mod's world scripts (world mods only)
    std::vector<ObjectParam> objectParams; // `object_params`: integer parameters of building, staff and guest types (world mods only)
};

// What the start-up check learned about an active mod.
struct ActiveMod {
    Manifest manifest;
    std::string hash; // pack_path::ModContentHash, computed once
    std::filesystem::path directory; // `<game dir>/mods/<id>`
    std::vector<sprite_pack::TextureOverride> spriteTextures;
};

// Whether saves and replays record the mod: only world mods change what the simulation computes.
inline bool Recorded(const ActiveMod& mod)
{
    return mod.manifest.scope == Scope::World;
}

// Whether `a` and `b` refuse to run together: either names the other in `conflicts`, so a mod need not know every mod that
// refuses to run beside it.
bool AreIncompatible(const Manifest& a, const Manifest& b);

// Whether `author` fits mod.json and a catalog entry: 1 to kMaxAuthorBytes bytes on one line, so a name cannot push the
// card's other lines away. Inline: obl_catalog_sign reads catalogs without linking the rest of this module.
inline bool IsValidAuthor(std::string_view author)
{
    if (author.empty() || author.size() > kMaxAuthorBytes) return false;
    for (const char c : author)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
    return true;
}

// False with `error` when `text` is not a valid mod.json.
bool ParseManifest(std::string_view text, Manifest& manifest, std::string& error);
std::span<const std::string_view> ManifestFields();

// The text keys the mod's own `text/<language>.patch.json` files define, lowercased. A malformed patch (reported by the document
// check) adds nothing. Used by `--check-mods`.
std::set<std::string> OwnTextKeys(const std::filesystem::path& modDirectory);
// One message per `title_key`/`description_key` that none of the mod's own text patches define; empty when every key is covered or
// the manifest names none.
std::vector<std::string> ManifestTextKeyProblems(const Manifest& manifest, const std::filesystem::path& modDirectory);

// Shared by start-up and the archive reader, which checks bytes before writing any files.
inline bool IsRecipePath(std::string_view relative)
{
    return relative.starts_with("recipes/") && relative.ends_with(".json") && relative.find('/', 8) == std::string_view::npos;
}
bool PresentationMayShip(std::string_view relative, std::string_view patchFormat, std::string_view recipeText);
// The refusal text for a mod whose `engine_min` is newer than `engine` ("needs OpenBeach X or newer; update the game"), or empty.
std::string EngineRefusal(const Manifest& manifest, const SemVer& engine = EngineVersion());
bool CheckManifestContent(
        const Manifest& manifest, std::string_view packId, bool hasScripts, std::string_view refusedFile, std::string& error);

// Checks that every id in `active` names an existing mod directory with a valid manifest whose id is the directory name,
// lists `packId`, and whose `requires` are active and earlier; a presentation mod ships only what that scope allows, and a mod
// with presentation scripts names an API version the game has. On success `mods` holds them in load order; on failure
// `error` names the mod and the reason.
bool CheckActive(const std::filesystem::path& gameDirectory, std::string_view packId, std::span<const std::string> active,
        std::vector<ActiveMod>& mods, std::string& error);

// One line per default behavior that more than one of `mods` (in load order) takes over: the later mod wins it.
std::vector<std::string> TakeOverConflicts(std::span<const ActiveMod> mods);

// The mods' actions and bindings as the resolver takes them, in load order (formats/key_actions.h).
std::vector<key_actions::ModKeys> ActionLayers(std::span<const ActiveMod> mods);

// One line per key that actions of `mods` (in load order) and the engine's share, naming the winner; lines for bindings that name no
// action or no key come after them. The later mod wins, the player's `[Keys]` (`player`, may be empty) beats every mod. A source for
// the mods screen's conflict list.
std::vector<std::string> KeyConflicts(std::span<const ActiveMod> mods, const key_actions::PlayerLookup& player);

// A directory under `<game dir>/mods/`, valid or not, for the mods screen.
struct InstalledMod {
    std::string id; // the directory name
    std::filesystem::path directory;
    bool valid = false; // mod.json was read and parsed
    Manifest manifest; // when valid
    std::string error; // why not, when not valid
};

// Every directory of `<game dir>/mods/` whose name is a mod id, sorted by id. Reads only the manifests.
std::vector<InstalledMod> ListInstalled(const std::filesystem::path& gameDirectory);

// World options (docs/modding/reference/world-options.md): the integer a world script reads as `ModOption.<id>` (a toggle 0/1, a choice
// the option's index, a number as it is), by mod id then option id. Only mods that declare options appear.
using OptionValues = std::map<std::string, std::map<std::string, int32_t>>;

// The script value of `text` for the option: a toggle takes what a setting does, a choice an option's value, a number a whole
// number within its range. Nullopt when it is not a value of the option.
std::optional<int32_t> WorldOptionValue(const settings_schema::Field& option, std::string_view text);
// The option's default as a script value.
int32_t WorldOptionDefault(const settings_schema::Field& option);

// What a new game starts with: for every active world mod that declares options, the chosen values (`ChooseWorldOption`, `world-option`
// in a test script, the new-game picker) with defaults for the rest. While a save loads, its recorded values stand in for the choice
// (BeginLoadWorldOptions). Empty when no active mod declares options.
OptionValues StartWorldOptions();
// Chooses `text` for option `id` of the active world mod `mod` for the next new game. False with `error` for an unknown mod or option
// or a value it does not take.
bool ChooseWorldOption(std::string_view mod, std::string_view id, std::string_view text, std::string& error);
// Replaces the choice with `values` (a replay's header), after CheckWorldOptions accepted them.
void SetChosenWorldOptions(OptionValues values);
void ClearChosenWorldOptions();
const OptionValues& ChosenWorldOptions();
// Why `values` do not fit the active mods (naming the mod and option), or empty.
std::string CheckWorldOptions(const OptionValues& values);
// A save's recorded values stand for the choice until EndLoadWorldOptions.
void BeginLoadWorldOptions(OptionValues values);
void EndLoadWorldOptions();

// The result of the last successful start-up check (SetActive), in load order.
const std::vector<ActiveMod>& Active();
// Test support (`claim-mods`): replaces what saves and replays record and compare as the active mods, without touching the
// layers. RestoreActive brings back the start-up check's own result.
void OverrideActive(std::vector<ActiveMod> mods);
void RestoreActive();

// The start-up step: reads the mod list (OBL_MODS, else `configured`), checks it, and makes the mods layers of pack_path.
// False with `error` when the check fails; the game stops then.
bool Activate(const std::filesystem::path& gameDirectory, std::string_view packId, std::string_view configured, std::string& error,
        std::vector<std::string>* errors = nullptr, const std::filesystem::path& source = {});

// Activate with a list instead of the setting (the mods screen applies a new list of presentation mods at once). On failure
// nothing changes.
bool ActivateList(const std::filesystem::path& gameDirectory, std::string_view packId, std::span<const std::string> ids, std::string& error,
        std::vector<std::string>* errors = nullptr);

} // namespace obl::mod_pack
