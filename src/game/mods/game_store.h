#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace obl::mods {

// The longest key obl.store and obl.game_store take, in bytes.
inline constexpr size_t kStoreKeyBytes = 256;

// The values one mod keeps for the current game (obl.game_store): booleans, numbers and strings by key. It is presentation data:
// the simulation, replays and world hashes never read it. The save writer puts it in the optional `game_store` section and the
// loader restores it; a new game clears it.
class GameStore {
public:
    // The values of `mod`, or null when it keeps none.
    const nlohmann::json* Find(std::string_view mod) const;
    // Replaces the values of `mod`; an empty object removes the mod.
    void Set(std::string_view mod, nlohmann::json values);
    bool IsEmpty() const { return m_values.empty(); }
    void Clear();
    // The `game_store` section of a save: an object by mod id, empty when the store is empty.
    nlohmann::ordered_json Write() const;
    // Replaces the store with a save's `game_store` section; an absent or malformed section clears it.
    void Read(const nlohmann::json& section);

private:
    std::map<std::string, nlohmann::json, std::less<>> m_values;
};

// The store of the running game; the presentation scripts, the save writer and the loader share it.
GameStore& CurrentGameStore();

} // namespace obl::mods
