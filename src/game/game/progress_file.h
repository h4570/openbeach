#pragma once

#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

// The campaign progress of the user, kept outside the packs as `progress.json` in the game directory:
// {"format": "obl.progress", "version": 1, "scenarios": [12 flag values], "extra": {"<id>": <flags>},
//  "set_variables": {"<set id>": {"<name>": <int32>}}}. The flags are game_core.h's (1 locked, 2 unlocked,
// 4 always available, 8 completed). The 48-byte `sp.bin` of the installed game is only read, once, when
// `progress.json` is absent.
namespace obl::progress_file {

inline constexpr const char* kFileName = "progress.json";
inline constexpr const char* kSeedFileName = "sp.bin";
inline constexpr size_t kSeedSize = 48;

using SetVarTable = std::map<std::string, std::map<std::string, int32_t>>;

inline std::string ToJson(const int32_t (&progress)[12], const std::map<std::string, int32_t>& extra = {}, const SetVarTable& setVars = {})
{
    nlohmann::json document = {{"format", "obl.progress"}, {"version", 1}, {"scenarios", nlohmann::json::array()}};
    for (const int32_t value : progress) document["scenarios"].push_back(value);
    if (!extra.empty()) {
        nlohmann::json extraObj = nlohmann::json::object();
        for (const auto& [id, flags] : extra) extraObj[id] = flags;
        document["extra"] = std::move(extraObj);
    }
    if (!setVars.empty()) {
        nlohmann::json setsObj = nlohmann::json::object();
        for (const auto& [setId, vars] : setVars) {
            if (vars.empty()) continue;
            nlohmann::json varsObj = nlohmann::json::object();
            for (const auto& [name, value] : vars) varsObj[name] = value;
            setsObj[setId] = std::move(varsObj);
        }
        if (!setsObj.empty()) document["set_variables"] = std::move(setsObj);
    }
    return document.dump(2) + "\n";
}

// False (and outputs untouched) for anything but a version-1 document with 12 flag values of 0 to 15 (and optional "extra" object of 0 to 15
// and optional "set_variables" map of set id -> variable name -> int32).
inline bool FromJson(
        std::string_view text, int32_t (&progress)[12], std::map<std::string, int32_t>* extra = nullptr, SetVarTable* setVars = nullptr)
{
    const nlohmann::json document = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!document.is_object() || document.value("format", "") != "obl.progress" || document.value("version", 0) != 1) return false;
    const auto found = document.find("scenarios");
    if (found == document.end() || !found->is_array() || found->size() != 12) return false;
    int32_t parsed[12];
    for (size_t i = 0; i < 12; ++i) {
        const nlohmann::json& value = (*found)[i];
        if (!value.is_number_integer() || value.get<int64_t>() < 0 || value.get<int64_t>() > 15) return false;
        parsed[i] = value.get<int32_t>();
    }
    std::map<std::string, int32_t> parsedExtra;
    if (const auto extraIt = document.find("extra"); extraIt != document.end()) {
        if (!extraIt->is_object()) return false;
        for (const auto& [key, value] : extraIt->items()) {
            if (!value.is_number_integer() || value.get<int64_t>() < 0 || value.get<int64_t>() > 15) return false;
            parsedExtra[key] = value.get<int32_t>();
        }
    }
    SetVarTable parsedSetVars;
    if (const auto setVarsIt = document.find("set_variables"); setVarsIt != document.end()) {
        if (!setVarsIt->is_object()) return false;
        for (const auto& [setId, varsObj] : setVarsIt->items()) {
            if (!varsObj.is_object()) return false;
            std::map<std::string, int32_t> vars;
            for (const auto& [name, value] : varsObj.items()) {
                if (!value.is_number_integer()) return false;
                const int64_t v = value.get<int64_t>();
                if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max()) return false;
                vars[name] = static_cast<int32_t>(v);
            }
            if (!vars.empty()) parsedSetVars[setId] = std::move(vars);
        }
    }
    std::memcpy(progress, parsed, sizeof(parsed));
    if (extra) *extra = std::move(parsedExtra);
    if (setVars) *setVars = std::move(parsedSetVars);
    return true;
}

// The installed game's `sp.bin`: 12 little-endian int32 values. Same range rule as the JSON.
inline bool FromSeedFile(std::string_view bytes, int32_t (&progress)[12])
{
    if (bytes.size() != kSeedSize) return false;
    int32_t parsed[12];
    std::memcpy(parsed, bytes.data(), kSeedSize);
    for (const int32_t value : parsed)
        if (value < 0 || value > 15) return false;
    std::memcpy(progress, parsed, sizeof(parsed));
    return true;
}

} // namespace obl::progress_file
