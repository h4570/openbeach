#include "formats/mod_pack.h"

#include "formats/key_actions.h"
#include "core/ascii_case.h"
#include "core/log.h"
#include "core/mod_names.h"
#include "core/os.h"
#include "core/pack_path.h"
#include "core/settings_schema.h"
#include "formats/data_patch.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>

namespace obl::mod_pack {

namespace {

std::vector<ActiveMod> g_active;
std::optional<std::vector<ActiveMod>> g_override; // test support: what saves and replays see instead of g_active
OptionValues g_chosenOptions; // the next new game's choice
std::optional<OptionValues> g_loadOptions; // while a save loads: what it recorded

constexpr std::string_view kManifestFields[] = {"format", "version", "id", "title", "title_key", "description", "description_key", "author",
        "mod_version", "pack", "packs", "requires", "conflicts", "scope", "api", "engine_min", "settings", "world_options", "actions",
        "bindings", "world_actions", "object_params", "takes_over"};

auto FindManifestField(const nlohmann::json& doc, std::string_view key)
{
    if (std::find(std::begin(kManifestFields), std::end(kManifestFields), key) == std::end(kManifestFields)) return doc.end();
    return doc.find(key);
}

bool ReadManifestString(const nlohmann::json& doc, std::string_view key, std::string& out, std::string& error)
{
    const auto it = FindManifestField(doc, key);
    if (it == doc.end() || !it->is_string() || it->get<std::string>().empty()) {
        error = std::string("\"") + std::string(key) + "\" is missing or not a string";
        return false;
    }
    out = it->get<std::string>();
    return true;
}

bool ReadString(const nlohmann::json& doc, const char* key, std::string& out, std::string& error)
{
    const auto it = doc.find(key);
    if (it == doc.end() || !it->is_string() || it->get<std::string>().empty()) {
        error = std::string("\"") + key + "\" is missing or not a string";
        return false;
    }
    out = it->get<std::string>();
    return true;
}

// The pack ids of `pack` (one) or `packs` (a list, for a mod that does not depend on content), never both.
bool ReadPacks(const nlohmann::json& doc, std::vector<std::string>& packs, std::string& error)
{
    const auto one = FindManifestField(doc, "pack");
    const auto many = FindManifestField(doc, "packs");
    if (one != doc.end() && many != doc.end()) {
        error = "names both \"pack\" and \"packs\"";
        return false;
    }
    if (one != doc.end()) {
        std::string pack;
        if (!ReadString(doc, "pack", pack, error)) return false;
        packs.push_back(pack);
    } else if (many != doc.end()) {
        if (!many->is_array() || many->empty()) {
            error = "packs is not a non-empty array";
            return false;
        }
        for (const auto& item : *many) {
            if (!item.is_string()) {
                error = "packs holds something that is not a pack id";
                return false;
            }
            packs.push_back(item.get<std::string>());
        }
    } else {
        error = "\"pack\" or \"packs\" is missing";
        return false;
    }
    for (const std::string& pack : packs)
        if (!pack_path::PackDirectory(pack)) {
            error = "pack \"" + pack + "\" is not a pack id";
            return false;
        }
    return true;
}

// One entry of `settings`: {"id", "type": "toggle|choice|number", "label", "hint", "default", and per type "options" or
// "min"/"max"/"step"}. The default is optional (off, the first option, the minimum) but must be a value of the field when given.
bool ReadSetting(const nlohmann::json& item, settings_schema::Field& field, std::string& error)
{
    using settings_schema::Kind;
    if (!item.is_object()) {
        error = "settings holds something that is not an object";
        return false;
    }
    const auto text = [&](const char* key, std::string& out, bool required) {
        const auto it = item.find(key);
        if (it == item.end()) {
            if (required) error = std::string("a setting needs \"") + key + "\"";
            return !required;
        }
        if (!it->is_string() || it->get<std::string>().size() > settings_schema::kMaxText || (required && it->get<std::string>().empty())) {
            error = std::string("setting \"") + field.id + "\": \"" + key + "\" is not a text of 1 to " +
                    std::to_string(settings_schema::kMaxText) + " characters";
            return false;
        }
        out = it->get<std::string>();
        return true;
    };
    std::string type;
    if (!text("id", field.id, true)) return false;
    if (!settings_schema::IsValidId(field.id)) {
        error = "setting id \"" + field.id + "\" is not an id (lowercase letters, digits, _ and -)";
        return false;
    }
    if (!text("type", type, true) || !text("label", field.label, true) || !text("hint", field.hint, false)) return false;
    const std::string where = "setting \"" + field.id + "\": ";
    std::optional<std::string> given;
    if (const auto it = item.find("default"); it != item.end()) {
        if (it->is_boolean())
            given = it->get<bool>() ? "1" : "0";
        else if (it->is_number())
            given = settings_schema::NumberText(it->get<double>());
        else if (it->is_string())
            given = it->get<std::string>();
        else {
            error = where + "\"default\" is not a boolean, number or text";
            return false;
        }
    }
    if (type == "toggle") {
        field.kind = Kind::Toggle;
        field.defaultValue = "0";
    } else if (type == "choice") {
        field.kind = Kind::Choice;
        const auto it = item.find("options");
        if (it == item.end() || !it->is_array() || it->empty() || it->size() > settings_schema::kMaxChoices) {
            error = where + "\"options\" is not a list of 1 to " + std::to_string(settings_schema::kMaxChoices) + " choices";
            return false;
        }
        for (const auto& option : *it) {
            settings_schema::Option entry;
            if (option.is_string()) {
                entry.value = entry.label = option.get<std::string>();
            } else if (option.is_object() && option.contains("value") && option["value"].is_string() && option.contains("label") &&
                    option["label"].is_string()) {
                entry.value = option["value"].get<std::string>();
                entry.label = option["label"].get<std::string>();
            } else {
                error = where + "an option is not a text or {\"value\", \"label\"}";
                return false;
            }
            // The value lives in an ini file: no line break, no ';' (a comment) and no blanks the reader would trim.
            const bool usable = !entry.value.empty() && entry.value.size() <= settings_schema::kMaxText && !entry.label.empty() &&
                    entry.label.size() <= settings_schema::kMaxText && entry.value.find_first_of("\r\n;") == std::string::npos &&
                    entry.value.front() != ' ' && entry.value.front() != '\t' && entry.value.back() != ' ' && entry.value.back() != '\t';
            if (!usable) {
                error = where + "an option's value is empty, too long, padded or holds a line break or ';' (an ini file holds it)";
                return false;
            }
            for (const auto& other : field.options)
                if (other.value == entry.value) {
                    error = where + "the option \"" + entry.value + "\" is listed twice";
                    return false;
                }
            field.options.push_back(std::move(entry));
        }
        field.defaultValue = field.options.front().value;
    } else if (type == "number") {
        field.kind = Kind::Number;
        const std::pair<const char*, double*> bounds[] = {{"min", &field.min}, {"max", &field.max}, {"step", &field.step}};
        for (const auto& [key, out] : bounds) {
            const auto it = item.find(key);
            if (it == item.end() || !it->is_number() || !std::isfinite(it->get<double>())) {
                error = where + "\"" + key + "\" is missing or not a number";
                return false;
            }
            *out = it->get<double>();
        }
        if (field.min >= field.max || field.step <= 0 || field.step > field.max - field.min) {
            error = where + "needs min < max and 0 < step <= max - min";
            return false;
        }
        field.defaultValue = settings_schema::NumberText(field.min);
    } else {
        error = where + "\"type\" is not \"toggle\", \"choice\" or \"number\"";
        return false;
    }
    if (given) {
        const auto canonical = settings_schema::Canonical(field, *given);
        if (!canonical) {
            error = where + "\"default\" is not a value of the setting";
            return false;
        }
        field.defaultValue = *canonical;
    }
    return true;
}

// A key list in mod.json: "F9", "P, F5" or ["P", "F5"].
bool ReadKeyList(const nlohmann::json& value, key_actions::KeyList& keys, std::string& error)
{
    std::string text;
    if (value.is_string()) {
        text = value.get<std::string>();
    } else if (value.is_array()) {
        for (const auto& item : value) {
            if (!item.is_string()) {
                error = "a key list holds something that is not a key name";
                return false;
            }
            text += (text.empty() ? "" : ",") + item.get<std::string>();
        }
    } else {
        error = "a key list is not a string or a list of strings";
        return false;
    }
    return key_actions::ParseKeys(text, keys, error);
}

bool ReadInt32(const nlohmann::json& item, const char* name, int32_t& out)
{
    const auto field = item.find(name);
    if (field == item.end() || !field->is_number_integer() || field->get<int64_t>() < INT32_MIN || field->get<int64_t>() > INT32_MAX)
        return false;
    out = field->get<int32_t>();
    return true;
}

// Reads an action's or world action's `id` and builds the `"action \"id\": "` prefix its messages use.
bool ReadActionId(const nlohmann::json& item, const char* kind, std::string& id, std::string& where, std::string& error)
{
    if (!ReadString(item, "id", id, error)) return false;
    where = std::string(kind) + " \"" + id + "\": ";
    if (!mod_names::IsId(id)) {
        error = where + "expected an id (lowercase letters, digits, _ and -)";
        return false;
    }
    return true;
}

bool ReadActions(const nlohmann::json& doc, std::vector<key_actions::ModAction>& actions, std::string& error)
{
    const auto it = FindManifestField(doc, "actions");
    if (it == doc.end()) return true;
    if (!it->is_array() || it->size() > kMaxActions) {
        error = "actions is not a list of at most " + std::to_string(kMaxActions) + " actions";
        return false;
    }
    for (const auto& item : *it) {
        key_actions::ModAction action;
        if (!item.is_object()) {
            error = "an action is not an object";
            return false;
        }
        std::string where;
        if (!ReadActionId(item, "action", action.id, where, error)) return false;
        for (const auto& other : actions)
            if (other.id == action.id) {
                error = where + "listed twice";
                return false;
            }
        if (const auto label = item.find("label"); label != item.end()) {
            if (!label->is_string()) {
                error = where + "\"label\" is not a string";
                return false;
            }
            action.label = label->get<std::string>();
        }
        if (const auto keys = item.find("keys"); keys != item.end()) {
            std::string reason;
            if (!ReadKeyList(*keys, action.keys, reason)) {
                error = where + reason;
                return false;
            }
        }
        actions.push_back(std::move(action));
    }
    return true;
}

bool ReadWorldActions(const nlohmann::json& doc, std::vector<WorldAction>& actions, std::string& error)
{
    const auto it = FindManifestField(doc, "world_actions");
    if (it == doc.end()) return true;
    if (!it->is_array() || it->size() > kMaxWorldActions) {
        error = "world_actions is not a list of at most " + std::to_string(kMaxWorldActions) + " actions";
        return false;
    }
    for (const auto& item : *it) {
        WorldAction action;
        if (!item.is_object()) {
            error = "a world action is not an object";
            return false;
        }
        std::string where;
        if (!ReadActionId(item, "world action", action.id, where, error)) return false;
        for (const auto& other : actions)
            if (other.id == action.id) {
                error = where + "listed twice";
                return false;
            }
        for (const char* key : {"min", "max"}) {
            int32_t value = 0;
            if (!ReadInt32(item, key, value)) {
                error = where + "\"" + key + "\" is not a 32-bit integer";
                return false;
            }
            (key[1] == 'i' ? action.min : action.max) = value;
        }
        if (action.min > action.max) {
            error = where + "\"min\" is above \"max\"";
            return false;
        }
        actions.push_back(std::move(action));
    }
    return true;
}

bool ReadObjectParams(const nlohmann::json& doc, std::vector<ObjectParam>& params, std::string& error)
{
    const auto it = FindManifestField(doc, "object_params");
    if (it == doc.end()) return true;
    if (!it->is_array() || it->size() > kMaxObjectParams) {
        error = "object_params is not a list of at most " + std::to_string(kMaxObjectParams) + " parameters";
        return false;
    }
    for (const auto& item : *it) {
        ObjectParam param;
        if (!item.is_object()) {
            error = "an object parameter is not an object";
            return false;
        }
        std::string target;
        if (!ReadString(item, "object", target, error) || !ReadString(item, "key", param.key, error)) return false;
        const std::string where = "object parameter \"" + target + "\" \"" + param.key + "\": ";
        const size_t colon = target.find(':');
        param.kind = target.substr(0, colon);
        param.type = colon == std::string::npos ? std::string() : target.substr(colon + 1);
        if ((param.kind != "building" && param.kind != "staff" && param.kind != "guest") || param.type.empty() ||
                param.type.find_first_of(" \t:/\\") != std::string::npos) {
            error = where + "\"object\" must be building:<key>, staff:<key> or guest:<key>";
            return false;
        }
        if (!mod_names::IsId(param.key)) {
            error = where + "expected an object parameter id (lowercase letters, digits, _ and -)";
            return false;
        }
        for (const auto& other : params)
            if (other.key == param.key && other.kind == param.kind && other.type == param.type) {
                error = where + "listed twice";
                return false;
            }
        if (!ReadInt32(item, "min", param.min) || !ReadInt32(item, "max", param.max)) {
            error = where + "\"min\" and \"max\" must be 32-bit integers";
            return false;
        }
        if (param.min > param.max) {
            error = where + "\"min\" is above \"max\"";
            return false;
        }
        param.initial = std::clamp<int32_t>(0, param.min, param.max);
        if (item.contains("default") && !ReadInt32(item, "default", param.initial)) {
            error = where + "\"default\" is not a 32-bit integer";
            return false;
        }
        if (param.initial < param.min || param.initial > param.max) {
            error = where + "\"default\" is outside min..max";
            return false;
        }
        if (const auto player = item.find("player"); player != item.end()) {
            if (!player->is_boolean()) {
                error = where + "\"player\" is not true or false";
                return false;
            }
            param.player = player->get<bool>();
        }
        params.push_back(std::move(param));
    }
    return true;
}

bool ReadBindings(const nlohmann::json& doc, std::vector<key_actions::Binding>& bindings, std::string& error)
{
    const auto it = FindManifestField(doc, "bindings");
    if (it == doc.end()) return true;
    if (!it->is_object() || it->size() > kMaxActions) {
        error = "bindings is not an object of at most " + std::to_string(kMaxActions) + " entries";
        return false;
    }
    for (const auto& [name, value] : it->items()) {
        key_actions::Binding binding;
        binding.action = name;
        std::string reason;
        if (!ReadKeyList(value, binding.keys, reason)) {
            error = "binding \"" + name + "\": " + reason;
            return false;
        }
        bindings.push_back(std::move(binding));
    }
    return true;
}

bool ReadSettings(const nlohmann::json& doc, std::vector<settings_schema::Field>& settings, std::string& error)
{
    const auto it = FindManifestField(doc, "settings");
    if (it == doc.end()) return true;
    if (!it->is_array() || it->size() > kMaxSettings) {
        error = "settings is not a list of at most " + std::to_string(kMaxSettings) + " settings";
        return false;
    }
    for (const auto& item : *it) {
        settings_schema::Field field;
        if (!ReadSetting(item, field, error)) return false;
        for (const auto& other : settings)
            if (other.id == field.id) {
                error = "setting \"" + field.id + "\" is listed twice";
                return false;
            }
        settings.push_back(std::move(field));
    }
    return true;
}

// `world_options`: the entries of `settings`, every value a whole number because scripts read integers.
bool ReadWorldOptions(const nlohmann::json& doc, std::vector<settings_schema::Field>& options, std::string& error)
{
    const auto it = FindManifestField(doc, "world_options");
    if (it == doc.end()) return true;
    if (!it->is_array() || it->size() > kMaxWorldOptions) {
        error = "world_options is not a list of at most " + std::to_string(kMaxWorldOptions) + " options";
        return false;
    }
    for (const auto& item : *it) {
        settings_schema::Field field;
        if (!ReadSetting(item, field, error)) {
            error = "world_options: " + error;
            return false;
        }
        for (const auto& other : options)
            if (other.id == field.id) {
                error = "world_options: option \"" + field.id + "\" is listed twice";
                return false;
            }
        if (field.kind == settings_schema::Kind::Number &&
                (!settings_schema::IsWhole(field) || std::fabs(field.min) > 2147483647.0 || std::fabs(field.max) > 2147483647.0)) {
            error = "world_options: option \"" + field.id +
                    "\": min, max, step and default must be whole numbers a script can hold (32 bits)";
            return false;
        }
        options.push_back(std::move(field));
    }
    return true;
}

bool IsFile(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

// Whether a recipe file's declared output is a presentation-only image (overlay or menu screen PNG).
// Screen pictures and overlay images are only drawn by the UI and never read by the simulation or its RNG.
bool PresentationRecipeOutputAllowed(std::string_view text)
{
    const auto doc = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!doc.is_object() || doc.find("format") == doc.end() || doc["format"] != "obl.asset_recipe") return false;
    const auto out = doc.find("output");
    if (out == doc.end() || !out->is_string()) return false;
    const std::string output = out->get<std::string>();
    if (!output.ends_with(".png") || output.find("..") != std::string::npos) return false;
    if (output.starts_with("overlay/") && output.find('/', 8) == std::string::npos) return true;
    if (output.starts_with("images/screens/") && output.find('/', 15) == std::string::npos) return true;
    return false;
}

// The one refusal both content checks give for a file a presentation mod may not ship. PresentationMayShip is the rule;
// this text is what the player reads, so the two can never drift apart.
std::string PresentationFileRefusal(std::string_view file)
{
    return "a presentation mod may not ship \"" + std::string(file) +
            "\" (only validated sprites/, scripts/presentation/, music/, overlay/<name>.png, images/screens/<name>.png and "
            "<name>_wide.json, text/<lang>.patch.json, gui/<name>.patch.json, recipes of presentation data and documents at "
            "the top)";
}

// The files a presentation mod may not ship, in name order.
std::vector<std::string> RefusedFiles(const std::filesystem::path& directory)
{
    std::vector<std::string> refused;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) continue;
        const std::string relative = it->path().lexically_relative(directory).generic_string();
        const auto format =
                relative.starts_with("gui/") && relative.ends_with(".patch.json") ? data_patch::PatchFormat(it->path()) : std::string();
        std::string recipe;
        if (IsRecipePath(relative)) {
            std::ifstream in(it->path(), std::ios::binary);
            recipe.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        if (!PresentationMayShip(relative, format, recipe)) refused.push_back(relative);
    }
    std::sort(refused.begin(), refused.end());
    return refused;
}

bool HasPresentationScripts(const std::filesystem::path& directory)
{
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory / kPresentationScripts, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".lua" && IsFile(it->path())) return true;
    return false;
}

} // namespace

bool AreIncompatible(const Manifest& a, const Manifest& b)
{
    const auto names = [](const Manifest& m, const std::string& who) {
        return std::find(m.conflictingMods.begin(), m.conflictingMods.end(), who) != m.conflictingMods.end();
    };
    return names(a, b.id) || names(b, a.id);
}

const char* CheckObjectParamValue(const ObjectParam& param, int64_t value, bool fromPlayer)
{
    if (fromPlayer && !param.player) return "the parameter is script-only";
    if (value < param.min || value > param.max) return "value outside the parameter's range";
    return nullptr;
}

bool ParseManifest(std::string_view text, Manifest& manifest, std::string& error)
{
    nlohmann::json doc = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!doc.is_object()) {
        error = "mod.json is not a JSON object";
        return false;
    }
    std::string format;
    if (!ReadManifestString(doc, "format", format, error)) return false;
    if (format != kFormat) {
        error = "format \"" + format + "\" is not " + kFormat;
        return false;
    }
    const auto version = FindManifestField(doc, "version");
    if (version == doc.end() || !version->is_number_integer() || version->get<int64_t>() != kVersion) {
        error = "version is not " + std::to_string(kVersion);
        return false;
    }
    Manifest m;
    if (!ReadManifestString(doc, "id", m.id, error) || !ReadManifestString(doc, "title", m.title, error) ||
            !ReadManifestString(doc, "mod_version", m.modVersion, error) || !ReadPacks(doc, m.packs, error))
        return false;
    if (!pack_path::PackDirectory(m.id)) {
        error = "id \"" + m.id + "\" is not a mod id (lowercase letters, digits, _ and -)";
        return false;
    }
    if (const auto it = FindManifestField(doc, "description"); it != doc.end()) {
        if (!it->is_string() || it->get_ref<const std::string&>().empty() ||
                it->get_ref<const std::string&>().size() > kMaxDescriptionBytes) {
            error = "description is not a string of 1 to " + std::to_string(kMaxDescriptionBytes) + " bytes";
            return false;
        }
        m.description = it->get<std::string>();
    }
    if (const auto it = FindManifestField(doc, "author"); it != doc.end()) {
        if (!it->is_string() || !IsValidAuthor(it->get_ref<const std::string&>())) {
            error = "author is not one line of 1 to " + std::to_string(kMaxAuthorBytes) + " bytes";
            return false;
        }
        m.author = it->get<std::string>();
    }
    const auto readTextKey = [&](const char* field, std::string& out) {
        const auto it = FindManifestField(doc, field);
        if (it == doc.end()) return true;
        if (!it->is_string() || it->get_ref<const std::string&>().empty()) {
            error = std::string("\"") + field + "\" is not a non-empty string";
            return false;
        }
        const std::string& key = it->get_ref<const std::string&>();
        for (char c : key)
            if (static_cast<unsigned char>(c) >= 0x80) {
                error = std::string("\"") + field + "\" is not ASCII";
                return false;
            }
        out = key;
        return true;
    };
    if (!readTextKey("title_key", m.titleKey) || !readTextKey("description_key", m.descriptionKey)) return false;
    if (const auto it = FindManifestField(doc, "scope"); it != doc.end()) {
        const std::string scope = it->is_string() ? it->get<std::string>() : std::string();
        if (scope == "presentation")
            m.scope = Scope::Presentation;
        else if (scope != "world") {
            error = "scope is not \"world\" or \"presentation\"";
            return false;
        }
    }
    if (const auto it = FindManifestField(doc, "api"); it != doc.end()) {
        if (!it->is_number_integer() || it->get<int64_t>() < 1 || it->get<int64_t>() > 1000000) {
            error = "api is not a positive integer";
            return false;
        }
        m.api = it->get<int>();
    }
    if (const auto it = FindManifestField(doc, "engine_min"); it != doc.end()) {
        SemVer v;
        if (!it->is_string() || !ParseVersion(it->get_ref<const std::string&>(), v)) {
            error = "engine_min is not a MAJOR.MINOR.PATCH version";
            return false;
        }
        m.engineMin = v;
    }
    const auto readIds = [&](const char* key, std::vector<std::string>& out) {
        const auto it = FindManifestField(doc, key);
        if (it == doc.end()) return true;
        if (!it->is_array()) {
            error = std::string(key) + " is not an array";
            return false;
        }
        for (const auto& item : *it) {
            if (!item.is_string() || !pack_path::PackDirectory(item.get<std::string>())) {
                error = std::string(key) + " holds something that is not a mod id";
                return false;
            }
            out.push_back(item.get<std::string>());
        }
        return true;
    };
    if (!readIds("requires", m.requiredMods) || !readIds("conflicts", m.conflictingMods)) return false;
    if (std::find(m.conflictingMods.begin(), m.conflictingMods.end(), m.id) != m.conflictingMods.end()) {
        error = "conflicts names the mod itself";
        return false;
    }
    for (const std::string& need : m.requiredMods)
        if (std::find(m.conflictingMods.begin(), m.conflictingMods.end(), need) != m.conflictingMods.end()) {
            error = "\"" + need + "\" is both in requires and in conflicts";
            return false;
        }
    if (!ReadSettings(doc, m.settings, error)) return false;
    if (!ReadWorldOptions(doc, m.worldOptions, error)) return false;
    if (!ReadActions(doc, m.actions, error) || !ReadBindings(doc, m.bindings, error)) return false;
    if (!ReadWorldActions(doc, m.worldActions, error)) return false;
    if (!m.worldActions.empty() && m.scope != Scope::World) {
        error = "world_actions need a world mod (a presentation mod's simulation never hears them)";
        return false;
    }
    if (!ReadObjectParams(doc, m.objectParams, error)) return false;
    if (!m.objectParams.empty() && m.scope != Scope::World) {
        error = "object_params need a world mod (a presentation mod's simulation never reads them)";
        return false;
    }
    if (const auto it = FindManifestField(doc, "takes_over"); it != doc.end()) {
        if (!it->is_array()) {
            error = "takes_over is not an array";
            return false;
        }
        for (const auto& item : *it) {
            const std::string area = item.is_string() ? item.get<std::string>() : std::string();
            const bool action =
                    area.starts_with(kTakeOverActionPrefix) && key_actions::FindEngine(area.substr(kTakeOverActionPrefix.size()));
            if (!action && std::find(std::begin(kTakeOverAreas), std::end(kTakeOverAreas), area) == std::end(kTakeOverAreas)) {
                error = "takes_over names \"" + area + "\", which is not a default behavior a mod can take over";
                return false;
            }
            if (std::find(m.takesOver.begin(), m.takesOver.end(), area) == m.takesOver.end()) m.takesOver.push_back(area);
        }
    }
    manifest = std::move(m);
    return true;
}

std::span<const std::string_view> ManifestFields()
{
    return kManifestFields;
}

std::set<std::string> OwnTextKeys(const std::filesystem::path& modDirectory)
{
    std::set<std::string> keys;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(modDirectory / "text", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string name = it->path().filename().string();
        if (!name.ends_with(".patch.json")) continue;
        std::ifstream stream(it->path(), std::ios::binary);
        const nlohmann::json doc = nlohmann::json::parse(stream, nullptr, false);
        if (!doc.is_object()) continue;
        const auto entries = doc.find("entries");
        if (entries == doc.end() || !entries->is_object()) continue;
        for (const auto& item : entries->items()) {
            std::string key = item.key();
            for (char& c : key) c = ascii::Lower(c);
            keys.insert(std::move(key));
        }
    }
    return keys;
}

std::vector<std::string> ManifestTextKeyProblems(const Manifest& manifest, const std::filesystem::path& modDirectory)
{
    std::vector<std::string> problems;
    if (manifest.titleKey.empty() && manifest.descriptionKey.empty()) return problems;
    const std::set<std::string> keys = OwnTextKeys(modDirectory);
    const auto check = [&](const char* field, const std::string& key) {
        std::string lower = key;
        for (char& c : lower) c = ascii::Lower(c);
        if (keys.contains(lower)) return;
        problems.push_back(std::string(field) + " \"" + key + "\" has no text in the mod's text patches");
    };
    if (!manifest.titleKey.empty()) check("title_key", manifest.titleKey);
    if (!manifest.descriptionKey.empty()) check("description_key", manifest.descriptionKey);
    return problems;
}

// Whether `relative` (a generic path inside the mod) is a file a presentation mod may ship: the manifest, its scripts, text
// patches (the text loader lets them only add keys) and documents at the top. Anything else may reach the simulation: a sprite's
// frame count times an animation, a sound bank's size changes a random pick.
bool PresentationMayShip(std::string_view relative, std::string_view patchFormat, std::string_view recipeText)
{
    if (relative == "mod.json") return true;
    if (relative.starts_with("sprites/"))
        return relative.ends_with(".png") ||
                (relative.find('/', 8) == std::string_view::npos && relative.ends_with(".json") && !relative.ends_with(".patch.json"));
    if (relative.starts_with("music/") && relative.find('/', 6) == std::string_view::npos && relative.size() > 10 &&
            relative.ends_with(".mp3"))
        return true;
    // A GUI layout patch changes only what the screen shows; a JSON data patch under gui/ is judged by its target below.
    if (relative.starts_with("gui/") && relative.find('/', 4) == std::string::npos && relative.ends_with(".patch.json")) {
        if (patchFormat == data_patch::kGuiPatchFormat) return true;
        return !data_patch::IsSimulationDataPath(std::string(relative.substr(0, relative.size() - 11)) + ".json");
    }
    if (relative.starts_with(std::string(kPresentationScripts) + "/")) return true;
    if (relative.starts_with("text/") && relative.find('/', 5) == std::string::npos && relative.ends_with(".patch.json")) return true;
    // Images for the scripts' overlay: only obl.overlay.image reads overlay/, and no pack has that directory, so nothing is shadowed.
    if (relative.starts_with(std::string(kOverlayImages) + "/") && relative.find('/', 8) == std::string::npos && relative.ends_with(".png"))
        return true;
    // Menu and screen pictures are drawn only by the UI, so a mod may ship its own in place of the pack's (the same single-level
    // rule as a recipe's output, which is checked for recipes below).
    if (relative.starts_with("images/screens/") && relative.find('/', 15) == std::string_view::npos && relative.ends_with(".png"))
        return true;
    // The placement of a wide backdrop (docs/modding/reference/screen-backdrops.md): only the presenter reads it.
    if (relative.starts_with("images/screens/") && relative.find('/', 15) == std::string_view::npos && relative.ends_with("_wide.json"))
        return true;
    // Screen pictures and overlay PNGs cannot reach the simulation.
    if (IsRecipePath(relative)) return PresentationRecipeOutputAllowed(recipeText);
    if (relative.find('/') == std::string::npos) {
        const std::string extension = std::filesystem::path(relative).extension().string();
        return extension.empty() || extension == ".md" || extension == ".txt";
    }
    return false;
}

std::string EngineRefusal(const Manifest& manifest, const SemVer& engine)
{
    if (!manifest.engineMin || CompareVersion(engine, *manifest.engineMin) >= 0) return {};
    const SemVer& v = *manifest.engineMin;
    return "needs OpenBeach " + std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch) +
            " or newer; update the game";
}

bool CheckManifestContent(
        const Manifest& manifest, std::string_view packId, bool hasScripts, std::string_view refusedFile, std::string& error)
{
    const auto fail = [&](std::string reason) {
        error = std::move(reason);
        return false;
    };
    // First: a mod made for a newer game may use formats this one cannot read, so its other problems would only mislead.
    if (std::string reason = EngineRefusal(manifest); !reason.empty()) return fail(std::move(reason));
    const auto& packs = manifest.packs;
    if (std::find(packs.begin(), packs.end(), packId) == packs.end()) {
        std::string names;
        for (const std::string& pack : packs) names += (names.empty() ? "\"" : ", \"") + pack + "\"";
        return fail("made for the pack " + names + ", not \"" + std::string(packId) + "\"");
    }
    // Nothing in a world mod can read a setting, and world scripts must never see one: the simulation takes no setting.
    if (manifest.scope == Scope::World && !manifest.settings.empty())
        return fail("a world mod may not declare \"settings\" (no setting reaches the simulation; make it a presentation mod)");
    if (manifest.scope == Scope::Presentation && !manifest.worldOptions.empty())
        return fail("a presentation mod may not declare \"world_options\" (only a world mod is recorded in saves and replays)");
    if (!refusedFile.empty()) return fail(PresentationFileRefusal(refusedFile));
    if (manifest.api > kPresentationApi)
        return fail("needs the presentation script API " + std::to_string(manifest.api) + ", this game has " +
                std::to_string(kPresentationApi) + "; update the game");
    if (manifest.api == 0 && hasScripts) return fail("ships presentation scripts but names no \"api\" in mod.json");
    // Only a script can do what a taken-over default did.
    if (!manifest.takesOver.empty() && !hasScripts) return fail("takes over \"" + manifest.takesOver[0] + "\" but ships no scripts");
    // An action's press calls the mod's on_action.
    if (!manifest.actions.empty() && !hasScripts) return fail("declares actions but ships no scripts");
    return true;
}

static bool CheckActive(const std::filesystem::path& gameDirectory, std::string_view packId, std::span<const std::string> active,
        std::vector<ActiveMod>& mods, std::string& error, std::vector<std::string>* errors)
{
    mods.clear();
    bool valid = true;
    for (const std::string& id : active) {
        const size_t initialErrors = errors ? errors->size() : 0;
        const bool accepted = [&] {
            const auto fail = [&](const std::string& reason) {
                error = "mod \"" + id + "\": " + reason;
                return false;
            };
            const auto directory = pack_path::ModDirectory(gameDirectory, id);
            if (!directory) return fail("not a mod id (lowercase letters, digits, _ and -)");
            if (std::any_of(mods.begin(), mods.end(), [&](const ActiveMod& m) { return m.manifest.id == id; })) return fail("listed twice");
            std::ifstream in(*directory / "mod.json", std::ios::binary);
            if (!in) return fail("no mod.json in " + directory->generic_string());
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            ActiveMod mod;
            std::string reason;
            if (!ParseManifest(text, mod.manifest, reason)) return fail(reason);
            if (mod.manifest.id != id) return fail("mod.json names the id \"" + mod.manifest.id + "\"");
            bool usable = true;
            const auto refuse = [&](const std::string& reason) {
                usable = false;
                fail(reason);
                if (errors) errors->push_back(error);
                return !errors;
            };
            if (std::string why = EngineRefusal(mod.manifest); !why.empty() && refuse(why)) return false;
            const auto& packs = mod.manifest.packs;
            if (std::find(packs.begin(), packs.end(), packId) == packs.end()) {
                std::string names;
                for (const std::string& pack : packs) names += (names.empty() ? "\"" : ", \"") + pack + "\"";
                if (refuse("made for the pack " + names + ", not \"" + std::string(packId) + "\"")) return false;
            }
            // The simulation takes no setting.
            if (mod.manifest.scope == Scope::World && !mod.manifest.settings.empty() &&
                    refuse("a world mod may not declare \"settings\" (no setting reaches the simulation; make it a presentation mod)"))
                return false;
            if (mod.manifest.scope == Scope::Presentation && !mod.manifest.worldOptions.empty() &&
                    refuse("a presentation mod may not declare \"world_options\" (only a world mod is recorded in saves and replays)"))
                return false;
            if (mod.manifest.scope == Scope::Presentation)
                for (const std::string& file : RefusedFiles(*directory))
                    if (refuse(PresentationFileRefusal(file))) return false;
            if (mod.manifest.api > kPresentationApi &&
                    refuse("needs the presentation script API " + std::to_string(mod.manifest.api) + ", this game has " +
                            std::to_string(kPresentationApi) + "; update the game"))
                return false;
            const bool scripts = HasPresentationScripts(*directory);
            if (mod.manifest.api == 0 && scripts && refuse("ships presentation scripts but names no \"api\" in mod.json")) return false;
            // Only a script can do what a taken-over default did or handle a new action.
            if (!mod.manifest.takesOver.empty() && !scripts &&
                    refuse("takes over \"" + mod.manifest.takesOver[0] + "\" but ships no scripts"))
                return false;
            if (!mod.manifest.actions.empty() && !scripts && refuse("declares actions but ships no scripts")) return false;
            for (const std::string& need : mod.manifest.requiredMods) {
                const bool earlier = std::any_of(mods.begin(), mods.end(), [&](const ActiveMod& m) { return m.manifest.id == need; });
                if (!earlier) {
                    const bool listed = std::find(active.begin(), active.end(), need) != active.end();
                    if (refuse(listed ? "requires \"" + need + "\", which must come earlier in the list"
                                      : "requires \"" + need + "\", which is not active"))
                        return false;
                }
            }
            for (const ActiveMod& other : mods)
                if (AreIncompatible(mod.manifest, other.manifest) &&
                        refuse("does not work with \"" + other.manifest.id + "\" (\"conflicts\" in mod.json); remove one of them"))
                    return false;
            if (!usable) return false;
            mod.directory = *directory;
            mod.hash = pack_path::ModContentHash(*directory);
            if (mod.hash.empty()) return fail("a file cannot be read");
            mods.push_back(std::move(mod));
            return true;
        }();
        if (accepted) continue;
        if (!errors) return false;
        if (initialErrors == errors->size()) errors->push_back(error);
        valid = false;
    }
    return valid;
}

bool CheckActive(const std::filesystem::path& gameDirectory, std::string_view packId, std::span<const std::string> active,
        std::vector<ActiveMod>& mods, std::string& error)
{
    return CheckActive(gameDirectory, packId, active, mods, error, nullptr);
}

std::vector<std::string> TakeOverConflicts(std::span<const ActiveMod> mods)
{
    std::vector<std::string> lines;
    std::vector<std::string> names(std::begin(kTakeOverAreas), std::end(kTakeOverAreas));
    for (const auto& action : key_actions::EngineActions()) names.push_back(std::string(kTakeOverActionPrefix) + std::string(action.name));
    for (const std::string& area : names) {
        std::vector<std::string> takers;
        for (const ActiveMod& mod : mods)
            if (std::find(mod.manifest.takesOver.begin(), mod.manifest.takesOver.end(), area) != mod.manifest.takesOver.end())
                takers.push_back(mod.manifest.id);
        if (takers.size() < 2) continue;
        std::string list;
        for (const std::string& id : takers) list += (list.empty() ? "\"" : ", \"") + id + "\"";
        lines.push_back(
                "\"" + std::string(area) + "\" is taken over by " + list + "; \"" + takers.back() + "\" wins (later in load order)");
    }
    return lines;
}

std::vector<key_actions::ModKeys> ActionLayers(std::span<const ActiveMod> mods)
{
    std::vector<key_actions::ModKeys> layers;
    for (const ActiveMod& mod : mods) layers.push_back({mod.manifest.id, mod.manifest.actions, mod.manifest.bindings});
    return layers;
}

std::vector<std::string> KeyConflicts(std::span<const ActiveMod> mods, const key_actions::PlayerLookup& player)
{
    key_actions::Table table = key_actions::Resolve(ActionLayers(mods), player);
    table.conflicts.insert(table.conflicts.end(), table.problems.begin(), table.problems.end());
    return table.conflicts;
}

std::vector<InstalledMod> ListInstalled(const std::filesystem::path& gameDirectory)
{
    std::vector<InstalledMod> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(gameDirectory / "mods", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        InstalledMod mod;
        mod.id = it->path().filename().string();
        if (!pack_path::PackDirectory(mod.id)) continue;
        mod.directory = it->path();
        std::ifstream in(mod.directory / "mod.json", std::ios::binary);
        if (!in) {
            mod.error = "no mod.json";
        } else {
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            mod.valid = ParseManifest(text, mod.manifest, mod.error);
            if (mod.valid && mod.manifest.id != mod.id) {
                mod.valid = false;
                mod.error = "mod.json names the id \"" + mod.manifest.id + "\"";
            }
        }
        found.push_back(std::move(mod));
    }
    std::sort(found.begin(), found.end(), [](const InstalledMod& a, const InstalledMod& b) { return a.id < b.id; });
    return found;
}

const std::vector<ActiveMod>& Active()
{
    return g_override ? *g_override : g_active;
}

void OverrideActive(std::vector<ActiveMod> mods)
{
    g_override = std::move(mods);
}

void RestoreActive()
{
    g_override.reset();
}

std::optional<int32_t> WorldOptionValue(const settings_schema::Field& option, std::string_view text)
{
    const auto canonical = settings_schema::Canonical(option, text);
    if (!canonical) return std::nullopt;
    switch (option.kind) {
    case settings_schema::Kind::Toggle: return *canonical == "1" ? 1 : 0;
    case settings_schema::Kind::Choice:
        for (size_t i = 0; i < option.options.size(); ++i)
            if (option.options[i].value == *canonical) return static_cast<int32_t>(i);
        return std::nullopt;
    case settings_schema::Kind::Number: return static_cast<int32_t>(std::stoll(*canonical));
    }
    return std::nullopt;
}

int32_t WorldOptionDefault(const settings_schema::Field& option)
{
    return WorldOptionValue(option, option.defaultValue).value_or(0);
}

namespace {

// A value in the form a script reads it, if it is one the option takes: a toggle 0/1, a choice an index, a number within range.
bool ScriptValueFits(const settings_schema::Field& option, int32_t value)
{
    switch (option.kind) {
    case settings_schema::Kind::Toggle: return value == 0 || value == 1;
    case settings_schema::Kind::Choice: return value >= 0 && static_cast<size_t>(value) < option.options.size();
    case settings_schema::Kind::Number: return value >= option.min && value <= option.max;
    }
    return false;
}

const ActiveMod* FindWorldOptionMod(std::string_view id)
{
    for (const ActiveMod& mod : Active())
        if (mod.manifest.id == id && Recorded(mod)) return &mod;
    return nullptr;
}

} // namespace

OptionValues StartWorldOptions()
{
    const OptionValues& source = g_loadOptions ? *g_loadOptions : g_chosenOptions;
    OptionValues values;
    for (const ActiveMod& mod : Active()) {
        if (!Recorded(mod) || mod.manifest.worldOptions.empty()) continue;
        const auto modIt = source.find(mod.manifest.id);
        auto& own = values[mod.manifest.id];
        for (const settings_schema::Field& option : mod.manifest.worldOptions) {
            int32_t value = WorldOptionDefault(option);
            if (modIt != source.end())
                if (const auto it = modIt->second.find(option.id); it != modIt->second.end() && ScriptValueFits(option, it->second))
                    value = it->second;
            own[option.id] = value;
        }
    }
    return values;
}

bool ChooseWorldOption(std::string_view mod, std::string_view id, std::string_view text, std::string& error)
{
    const ActiveMod* found = FindWorldOptionMod(mod);
    if (!found) {
        error = "no active world mod \"" + std::string(mod) + "\"";
        return false;
    }
    for (const settings_schema::Field& option : found->manifest.worldOptions) {
        if (option.id != id) continue;
        const auto value = WorldOptionValue(option, text);
        if (!value) {
            error = "\"" + std::string(text) + "\" is not a value of the option";
            return false;
        }
        g_chosenOptions[std::string(mod)][std::string(id)] = *value;
        return true;
    }
    error = "the mod \"" + std::string(mod) + "\" declares no world option \"" + std::string(id) + "\"";
    return false;
}

void SetChosenWorldOptions(OptionValues values)
{
    g_chosenOptions = std::move(values);
}

void ClearChosenWorldOptions()
{
    g_chosenOptions.clear();
}

const OptionValues& ChosenWorldOptions()
{
    return g_chosenOptions;
}

std::string CheckWorldOptions(const OptionValues& values)
{
    for (const auto& [modId, options] : values) {
        const ActiveMod* mod = FindWorldOptionMod(modId);
        if (!mod) return "world options of mod " + modId + ", which is not active";
        for (const auto& [id, value] : options) {
            const auto it = std::find_if(mod->manifest.worldOptions.begin(), mod->manifest.worldOptions.end(),
                    [&](const settings_schema::Field& f) { return f.id == id; });
            if (it == mod->manifest.worldOptions.end()) return "mod " + modId + " declares no world option " + id;
            if (!ScriptValueFits(*it, value))
                return "world option " + modId + "." + id + " has the value " + std::to_string(value) + ", which it does not take";
        }
    }
    return {};
}

void BeginLoadWorldOptions(OptionValues values)
{
    g_loadOptions = std::move(values);
}

void EndLoadWorldOptions()
{
    g_loadOptions.reset();
}

bool Activate(const std::filesystem::path& gameDirectory, std::string_view packId, std::string_view configured, std::string& error,
        std::vector<std::string>* errors, const std::filesystem::path& source)
{
    // OBL_MODS replaces the setting for tests and tools, even when it is empty.
    const auto env = os::GetEnv("OBL_MODS");
    auto ids = pack_path::ParseModList(env ? std::string_view(*env) : configured);
    if (!source.empty()) {
        std::ifstream in(source / "mod.json", std::ios::binary);
        if (!in) {
            error = "no mod.json in " + source.generic_string();
            return false;
        }
        Manifest manifest;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!ParseManifest(text, manifest, error)) {
            error = (source / "mod.json").string() + ": " + error;
            return false;
        }
        ids = {manifest.id};
        pack_path::SetModDirectoryOverride(manifest.id, source);
    }
    return ActivateList(gameDirectory, packId, ids, error, errors);
}

static bool CheckTextureOverrides(
        const std::filesystem::path& pack, std::vector<ActiveMod>& mods, std::string& error, std::vector<std::string>* errors)
{
    bool valid = true;
    std::vector<std::string> world;
    for (const auto& mod : mods)
        if (Recorded(mod)) world.push_back(mod.manifest.id);
    const pack_path::DirectoryResolver underlying(pack / "sprites", world);
    for (auto it = mods.begin(); it != mods.end();) {
        bool accepted = true;
        if (!Recorded(*it)) {
            const auto directory = it->directory / "sprites";
            std::error_code ec;
            if (std::filesystem::is_directory(directory, ec)) {
                for (std::filesystem::directory_iterator file(directory, ec), end; !ec && file != end; file.increment(ec)) {
                    if (file->path().extension() != ".json") continue;
                    sprite_pack::TextureOverride texture;
                    if (sprite_pack::ReadTextureOverride(directory, underlying, file->path().stem().string(), texture, error)) {
                        it->spriteTextures.push_back(std::move(texture));
                    } else {
                        error = "mod \"" + it->manifest.id + "\": " + error;
                        if (!errors) return false;
                        errors->push_back(error);
                        accepted = false;
                    }
                }
                if (ec) {
                    error = "mod \"" + it->manifest.id + "\": " + directory.string() + ": " + ec.message();
                    if (!errors) return false;
                    errors->push_back(error);
                    accepted = false;
                }
            }
        }
        if (accepted)
            ++it;
        else {
            it = mods.erase(it);
            valid = false;
        }
    }
    return valid;
}

bool ActivateList(const std::filesystem::path& gameDirectory, std::string_view packId, std::span<const std::string> requested,
        std::string& error, std::vector<std::string>* errors)
{
    std::vector<std::string> ids(requested.begin(), requested.end());
    std::vector<ActiveMod> mods;
    const bool valid = CheckActive(gameDirectory, packId, ids, mods, error, errors);
    if (!valid && !errors) return false;
    if (!valid) {
        ids.clear();
        for (const auto& mod : mods) ids.push_back(mod.manifest.id);
    }
    std::vector<std::string> conflicts;
    const auto pack = pack_path::PackDirectory(packId);
    if (!pack) {
        error = "invalid pack id";
        return false;
    }
    std::vector<std::string> presentation;
    for (const auto& mod : mods)
        if (!Recorded(mod)) presentation.push_back(mod.manifest.id);
    bool texturesValid = true;
    const bool patched = data_patch::Prepare(gameDirectory / *pack, ids, conflicts, error, errors, presentation, [&] {
        texturesValid = CheckTextureOverrides(gameDirectory / *pack, mods, error, errors);
        return texturesValid || errors != nullptr;
    });
    if (!patched && !errors) return false;
    for (const auto& conflict : conflicts) OBL_LOG("mod patch: %s", conflict.c_str());
    for (const auto& conflict : TakeOverConflicts(mods)) OBL_LOG("mod takes_over: %s", conflict.c_str());
    if (!texturesValid) {
        ids.clear();
        for (const auto& mod : mods) ids.push_back(mod.manifest.id);
    }
    g_active = std::move(mods);
    pack_path::SetActiveMods(ids, std::move(presentation));
    error.clear();
    return valid && patched && texturesValid;
}

} // namespace obl::mod_pack
