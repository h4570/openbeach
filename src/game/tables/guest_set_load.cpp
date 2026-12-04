#include "game/tables/guest_set_load.h"
#include "catalog_schemas.h"
#include "core/json_schema.h"
#include "core/pack_path.h"
#include "formats/data_patch.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace obl::guest_set {
namespace {
using nlohmann::json;
using tables::GuestDef;
using tables::WorldParams;

// The engine's pools in WorldParams::m_names (AddNameData): male names from 0, female names from 0x8c, surnames from 0x118.
constexpr size_t kMaleBase = 0, kFemaleBase = 0x8c, kSurnameBase = 0x118, kNameEnd = 0x370;
constexpr size_t kMaxTypes = WorldParams::kMaxGuests;
constexpr size_t kTextKeyCapacity = 0x40; // WorldParams::m_names[..][0x40]

// Index order of the engine's two-value arrays (GuestDef::m_Pref, the seven opinions) and of GuestDef::m_Max (MAX_<name>).
constexpr const char* kPreferenceNames[] = {"alcohol", "amusement", "meals", "party_fun", "snacks", "soft_drinks", "souvenirs",
        "sports_fun", "sunbathe", "swimming", "water_fun", "stroll", "sleep"};
constexpr const char* kOpinionNames[] = {"beauty", "crowding", "attractiveness", "price", "variety", "cleanliness", "safety"};
constexpr const char* kMaxNames[] = {"accommodation", "alcohol", "amusement", "first_aid", "headache", "meals", "party_fun", "shower",
        "snacks", "soft_drinks", "souvenirs", "sports_fun", "sunbathe", "swim_fun", "toilet", "water_sports_fun", "stroll", "leave",
        "vandalise", "fight", "flirt", "umbrellas", "suntan", "intimacy", "sleep", "scared"};
constexpr const char* kDrunkTypeNames[] = {"none", "tired", "flirt", "fight", "vandalise"};

json Read(const std::filesystem::path& path, const json_schema::Registry& schemas)
{
    data_patch::Input file(path);
    if (!file) throw std::runtime_error("cannot open " + path.string());
    json doc = json::parse(file, nullptr, false);
    if (doc.is_discarded()) throw std::runtime_error(path.string() + ": invalid JSON");
    const auto errors = schemas.Validate("obl.guest_set", doc);
    if (!errors.empty()) throw std::runtime_error(path.string() + ": " + errors.front());
    return doc;
}

// The readers copy a guest's text into the engine's fixed buffers (the ferry's keyword, for one), so the file's text must fit them.
constexpr size_t kGuestKeyCapacity = 0x40, kGuestNameCapacity = 0x80, kGuestSpriteCapacity = 0x100; // the NUL included

void Text(std::string& out, const std::string& text, size_t capacity, const std::string& what)
{
    if (text.size() >= capacity) throw std::runtime_error(what + ": engine string capacity exceeded");
    out = text;
}

void CopyText(char* out, size_t capacity, const std::string& text, const std::string& what)
{
    if (text.size() >= capacity) throw std::runtime_error(what + ": engine string capacity exceeded");
    std::memcpy(out, text.c_str(), text.size() + 1);
}

float Float(const json& value)
{
    return static_cast<float>(value.get<double>());
}

void Pair(std::array<float, 2>& out, const json& value)
{
    out[0] = Float(value.at(0));
    out[1] = Float(value.at(1));
}

void Scalar(const json& group, const char* name, float& out)
{
    if (group.contains(name)) out = Float(group[name]);
}

// A group of two-value members, placed by the engine's index order. A missing group or member is 0 (the record starts zeroed).
// The record's lists are sized to the engine's counts when the record is made, so `out` has one entry per name.
template<size_t N> void Pairs(std::vector<std::array<float, 2>>& out, const json& group, const char* const (&names)[N])
{
    if (!group.is_object()) return;
    for (size_t i = 0; i < N; ++i)
        if (group.contains(names[i])) Pair(out[i], group[names[i]]);
}

template<size_t N> bool Contains(const char* const (&names)[N], const std::string& name)
{
    for (const char* known : names)
        if (name == known) return true;
    return false;
}

// The needs mods added (catalog guest_needs): a member of `preferences` or `max` that is not one of the pack's names must name one of
// them. A type that gives a need no `preferences` range never wants it, so guest sets written before the need keep working.
void Needs(GuestDef& d, const json& type, const std::vector<tables::GuestNeedDef>& needs)
{
    d.m_Needs.resize(needs.size());
    for (size_t i = 0; i < needs.size(); ++i) {
        d.m_Needs[i].m_key = needs[i].m_key;
        d.m_Needs[i].m_family = needs[i].m_familyKey;
        d.m_Needs[i].m_name = needs[i].m_name;
    }
    const auto find = [&](const std::string& name) -> tables::GuestNeedPref* {
        for (auto& need : d.m_Needs)
            if (need.m_key == name) return &need;
        return nullptr;
    };
    const json preferences = type.value("preferences", json::object());
    for (const auto& [name, value] : preferences.items()) {
        if (Contains(kPreferenceNames, name)) continue;
        tables::GuestNeedPref* need = find(name);
        if (!need) throw std::runtime_error("guest " + d.m_key + ": preferences." + name + " is neither a preference nor a guest need");
        Pair(need->m_pref, value);
        need->m_named = true;
    }
    const json max = type.value("max", json::object());
    for (const auto& [name, value] : max.items()) {
        if (Contains(kMaxNames, name)) continue;
        tables::GuestNeedPref* need = find(name);
        if (!need) throw std::runtime_error("guest " + d.m_key + ": max." + name + " is neither a desire nor a guest need");
        need->m_max = value.get<int>();
    }
}

void AddExtension(GuestDef& d, const json& type, const std::string& mod)
{
    if (!d.m_Script.empty()) throw std::runtime_error("guest " + d.m_key + ": cannot set both script and extend_script");
    tables::GuestExtension extension;
    extension.m_mod = mod;
    if (type.contains("extend_script")) {
        const std::string script = type["extend_script"].get<std::string>();
        for (char c : script)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
                throw std::runtime_error("guest extend_script \"" + script + "\": must be a script name without path separators");
        Text(extension.m_script, script, kGuestKeyCapacity, "guest extend_script");
    }
    if (type.contains("script_takeovers")) {
        if (extension.m_script.empty()) throw std::runtime_error("script_takeovers requires extend_script");
        const json& takeovers = type["script_takeovers"];
        auto readTakeover = [&](const char* field, std::string& out) {
            if (!takeovers.contains(field)) return;
            Text(out, takeovers[field].get<std::string>(), kGuestKeyCapacity, std::string("guest script_takeovers.") + field);
        };
        readTakeover("arrival", extension.m_takeovers[0]);
        readTakeover("idle", extension.m_takeovers[1]);
        readTakeover("missed_desire", extension.m_takeovers[2]);
        readTakeover("before_leaving", extension.m_takeovers[3]);
        readTakeover("after_visit", extension.m_takeovers[4]);
    }
    d.m_extensions.push_back(std::move(extension));
}

void Guest(GuestDef& d, int index, const json& type, const std::vector<tables::GuestNeedDef>& needs, const std::string& sourceMod)
{
    d.m_id = index;
    Text(d.m_key, type["key"].get<std::string>(), kGuestKeyCapacity, "guest key");
    Text(d.m_Name, type["name"].get<std::string>(), kGuestNameCapacity, "guest name");
    Text(d.m_Sprite, type["sprite"].get<std::string>(), kGuestSpriteCapacity, "guest sprite");
    if (type.contains("script")) {
        const std::string script = type["script"].get<std::string>();
        for (char c : script)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
                throw std::runtime_error("guest script \"" + script + "\": must be a script name without path separators");
        Text(d.m_Script, script, kGuestKeyCapacity, "guest script");
    }
    if (type.contains("extend_script") || type.contains("script_takeovers")) AddExtension(d, type, sourceMod);
    std::set<std::string> owners;
    for (const auto& extension : type.value("script_extensions", json::array())) {
        const auto mod = extension.at("mod").get<std::string>();
        if (!owners.insert(mod).second || (owners.size() == 1 && !d.m_extensions.empty()))
            throw std::runtime_error("guest " + d.m_key + ": duplicate extension entries");
        AddExtension(d, extension, mod);
    }
    d.m_Gender = type["gender"] == "f" ? 1 : 0;
    d.m_DefSprite = type.value("default_sprite", 0);
    if (type.contains("arrival_weight")) d.m_ArrivalWeight = type["arrival_weight"].get<int32_t>();
    d.m_Colour = static_cast<uint8_t>(type.value("colour", 0));
    const std::string drunk = type.value("drunk_type", std::string("none"));
    for (uint8_t code = 0; code < std::size(kDrunkTypeNames); ++code)
        if (drunk == kDrunkTypeNames[code]) d.m_DrunkType = code;
    Scalar(type, "money", d.m_Money);
    Scalar(type, "litter", d.m_Litter);
    Scalar(type, "attractive", d.m_Attractive);
    Scalar(type, "attractive_pref", d.m_AttractivePref);
    Scalar(type, "swim_energy", d.m_SwimEnergy);
    Scalar(type, "swim_dist", d.m_SwimDist);
    Scalar(type, "sunburn_time", d.m_SunburnTime);
    if (type.contains("nights")) {
        d.m_NightsMin = static_cast<uint8_t>(type["nights"][0].get<int>());
        d.m_NightsMax = static_cast<uint8_t>(type["nights"][1].get<int>());
    }
    if (type.contains("sleep_time")) Pair(d.m_SleepTime, type["sleep_time"]);
    if (type.contains("wake_time")) Pair(d.m_WakeTime, type["wake_time"]);
    Pairs(d.m_Pref, type.value("preferences", json::object()), kPreferenceNames);
    Pairs(d.m_OpinionTol, type.value("tolerances", json::object()), kOpinionNames);
    Pairs(d.m_OpinionEffect, type.value("opinion_effects", json::object()), kOpinionNames);
    Pairs(d.m_OpinionStart, type.value("opinion_start", json::object()), kOpinionNames);

    const json start = type.value("start", json::object());
    Scalar(start, "bladder", d.m_StartBladder);
    Scalar(start, "fight", d.m_StartFight);
    Scalar(start, "flirt", d.m_StartFlirt);
    Scalar(start, "ill", d.m_StartIll);
    Scalar(start, "drunk", d.m_StartDrunk);
    Scalar(start, "sunburn", d.m_StartSunburn);
    Scalar(start, "vandalise", d.m_StartVandalise);

    const json decay = type.value("decay", json::object());
    Scalar(decay, "drunk", d.m_DrunkDecay);
    Scalar(decay, "flirt", d.m_FlirtDecay);
    Scalar(decay, "fight", d.m_FightDecay);
    Scalar(decay, "vandalise", d.m_VandaliseDecay);
    Scalar(decay, "ill", d.m_IllDecay);

    const json max = type.value("max", json::object());
    for (size_t i = 0; i < std::size(kMaxNames); ++i)
        if (max.contains(kMaxNames[i])) d.m_Max[i] = max[kMaxNames[i]].get<int>();
    Needs(d, type, needs);
}

// Name pools: the text keys of one pool, from `base`, and the pool's count.
void Pool(WorldParams& p, size_t base, size_t capacity, const json& names, int& count, const std::string& what)
{
    if (names.size() > capacity) throw std::runtime_error(what + ": engine name pool capacity exceeded");
    for (size_t i = 0; i < names.size(); ++i) CopyText(p.m_names[base + i], kTextKeyCapacity, names[i].get<std::string>(), what);
    count = static_cast<int>(names.size());
}

void Groups(WorldParams& p, const json& document)
{
    if (!document.contains("groups")) return;
    const json& groups = document["groups"];
    if (groups.size() > static_cast<size_t>(WorldParams::kMaxGuestGroups))
        throw std::runtime_error("more than " + std::to_string(WorldParams::kMaxGuestGroups) + " guest groups");
    std::set<std::string> groupKeys;
    p.m_guestGroups.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        const json& entry = groups[i];
        tables::GuestGroupDef group{};
        group.m_id = static_cast<int>(i);
        Text(group.m_key, entry["key"].get<std::string>(), kGuestKeyCapacity, "guest group key");
        if (!groupKeys.insert(group.m_key).second) throw std::runtime_error("guest group key \"" + group.m_key + "\" appears twice");
        group.m_weight = entry.value("weight", 1);
        const json& members = entry["members"];
        int totalMax = 0;
        group.m_members.reserve(members.size());
        for (const json& member : members) {
            tables::GuestGroupMemberDef spec{};
            Text(spec.m_typeKey, member["type"].get<std::string>(), kGuestKeyCapacity, "guest group member type");
            for (const auto& guest : p.m_guests) {
                if (guest.m_key == spec.m_typeKey) {
                    spec.m_typeId = guest.m_id;
                    break;
                }
            }
            if (spec.m_typeId < 0)
                throw std::runtime_error("guest group \"" + group.m_key + "\": undefined guest type \"" + spec.m_typeKey + "\"");
            spec.m_minCount = member["count"].at(0).get<int>();
            spec.m_maxCount = member["count"].at(1).get<int>();
            if (spec.m_minCount > spec.m_maxCount)
                throw std::runtime_error("guest group \"" + group.m_key + "\": member \"" + spec.m_typeKey + "\" count min exceeds max");
            totalMax += spec.m_maxCount;
            group.m_members.push_back(std::move(spec));
        }
        if (totalMax < 1 || totalMax > WorldParams::kMaxGuestGroupMembers)
            throw std::runtime_error("guest group \"" + group.m_key + "\": maximum member count must be between 1 and " +
                    std::to_string(WorldParams::kMaxGuestGroupMembers));
        p.m_guestGroups.push_back(std::move(group));
    }
}

// Fills `p` (zeroed) from the document; every check the file needs beyond the schema is here.
void Fill(WorldParams& p, const json& document, const std::vector<tables::GuestNeedDef>& needs, const std::string& sourceMod)
{
    for (const auto& need : needs)
        if (Contains(kPreferenceNames, need.m_key) || Contains(kMaxNames, need.m_key))
            throw std::runtime_error("guest need " + need.m_key + ": a preference or desire of the pack has that name");
    const json& types = document["types"];
    if (types.size() > kMaxTypes) throw std::runtime_error("more than 20 guest types");
    std::set<std::string> keys;
    p.m_guests.resize(types.size());
    for (size_t i = 0; i < types.size(); ++i) {
        const json& type = types[i];
        if (!keys.insert(type["key"].get<std::string>()).second) throw std::runtime_error("guest key appears twice");
        Guest(p.m_guests[i], static_cast<int>(i), type, needs, sourceMod);
    }
    p.m_numGuests = static_cast<int>(types.size());
    Groups(p, document);

    const json& names = document["names"];
    Pool(p, kMaleBase, kFemaleBase - kMaleBase, names["male"], p.m_nameCounts[0], "male names");
    Pool(p, kFemaleBase, kSurnameBase - kFemaleBase, names["female"], p.m_nameCounts[1], "female names");
    Pool(p, kSurnameBase, kNameEnd - kSurnameBase, names["surnames"], p.m_nameCounts[2], "surnames");
}

} // namespace

bool LoadPack(const std::filesystem::path& pack, const char* set, WorldParams& out, std::string& error)
{
    error.clear();
    const auto file = pack_path::Resolve(pack, "guests/" + std::string(set) + ".json");
    try {
        json_schema::Registry schemas;
        std::string schemaError;
        for (const char* schema : catalog::kSchemas)
            if (!schemas.Add(json::parse(schema), schemaError)) throw std::runtime_error(schemaError);
        const json document = Read(file, schemas);
        // Heap-allocated: a WorldParams is far too large for the stack. Value-initialization zeroes it, like the constructor's reset.
        auto scratch = std::make_unique<WorldParams>();
        std::string sourceMod;
        for (const auto& id : pack_path::ActiveMods()) {
            const auto directory = pack_path::ModDirectory(pack_path::GameDirectory(pack), id);
            if (directory && *directory / "guests" / file.filename() == file) sourceMod = id;
        }
        Fill(*scratch, document, out.m_guestNeeds, sourceMod);
        // Only the guest part is replaced: the catalog loaded before the guests stays as it is.
        out.m_numGuests = scratch->m_numGuests;
        out.m_guests = scratch->m_guests;
        out.m_guestGroups = scratch->m_guestGroups;
        std::memcpy(out.m_names, scratch->m_names, sizeof(out.m_names));
        std::memcpy(out.m_nameCounts, scratch->m_nameCounts, sizeof(out.m_nameCounts));
        return true;
    } catch (const std::exception& failure) {
        error = file.string() + ": " + failure.what();
        return false;
    }
}

} // namespace obl::guest_set
