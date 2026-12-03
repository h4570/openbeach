#pragma once

#include <string>

// Disaster kinds added by mods (catalog/disasters/<key>.json, docs/modding/reference/disasters.md). The built-in kinds keep their
// numbers; a mod kind follows them in load order, and what it does is up to the world scripts that hear its events.
namespace obl::tables {

inline constexpr int kMaxDisasterKinds = 32;
// The disaster type of mod kind 0 in the schedule: the built-in kinds are 0..4.
inline constexpr int kFirstModDisaster = 5;

struct DisasterDef {
    bool operator==(const DisasterDef&) const = default;
    int m_id{};
    std::string m_key;
    std::string m_name; // text key of the line in the message list
    std::string m_warning; // text key of the warning dialog
    std::string m_icon; // reserved sprite key
    float m_duration{}; // game hours, when the schedule line gives none
};

} // namespace obl::tables
