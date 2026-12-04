#include "game/mods/game_store.h"

#include <cstddef>
#include <utility>

namespace obl::mods {
namespace {
bool IsStoreValue(const nlohmann::json& value)
{
    return value.is_boolean() || value.is_number() || value.is_string();
}
} // namespace

const nlohmann::json* GameStore::Find(std::string_view mod) const
{
    const auto it = m_values.find(mod);
    return it == m_values.end() ? nullptr : &it->second;
}

void GameStore::Set(std::string_view mod, nlohmann::json values)
{
    if (values.empty()) {
        m_values.erase(std::string(mod));
        return;
    }
    m_values[std::string(mod)] = std::move(values);
}

void GameStore::Clear()
{
    m_values.clear();
}

nlohmann::ordered_json GameStore::Write() const
{
    nlohmann::ordered_json section = nlohmann::ordered_json::object();
    for (const auto& [mod, values] : m_values) section[mod] = values;
    return section;
}

void GameStore::Read(const nlohmann::json& section)
{
    m_values.clear();
    if (!section.is_object()) return;
    for (const auto& [mod, values] : section.items()) {
        if (!values.is_object()) continue;
        nlohmann::json kept = nlohmann::json::object();
        for (const auto& [key, value] : values.items())
            if (!key.empty() && key.size() <= kStoreKeyBytes && IsStoreValue(value)) kept[key] = value;
        if (!kept.empty()) m_values[mod] = std::move(kept);
    }
}

GameStore& CurrentGameStore()
{
    static GameStore store;
    return store;
}

} // namespace obl::mods
