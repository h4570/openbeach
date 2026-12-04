#pragma once

#include "game/game/game.h"
#include "game/game/game_accessors.h"
#include "game/objects/guest_lookups.h"
#include "game/tables/text_table.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace obl::guest_leave_reason {

enum class Reason : uint8_t { None, HolidayOver, Unhappy, NoBed, Safety, Other };

inline const text::Table* TextTable()
{
    const game::Game* active = game::GetGame();
    return active ? active->m_textTable.get() : nullptr;
}

inline const char* Name(Reason reason)
{
    switch (reason) {
    case Reason::HolidayOver: return "holiday_over";
    case Reason::Unhappy: return "unhappy";
    case Reason::NoBed: return "no_bed";
    case Reason::Safety: return "safety";
    case Reason::Other: return "other";
    case Reason::None: return "none";
    }
    return "other";
}

inline std::string_view ThoughtKey(const object::Guest& guest, size_t slot)
{
    const int32_t id = guest.m_Thoughts[slot];
    const text::Table* table = TextTable();
    if (!table || id < 0 || static_cast<size_t>(id) >= table->entries.size()) return {};
    return table->entries[static_cast<size_t>(id)].key;
}

// A thought is stored with one variant digit appended (Thought in guest_opinion_helpers.cpp, Think in guest_script_functions.h),
// so a reason matches the base key alone or with that single 1..9 digit, never a different key that merely starts with it.
inline bool MatchesThought(std::string_view key, std::string_view base)
{
    if (key == base) return true;
    return key.size() == base.size() + 1 && key.starts_with(base) && key.back() >= '1' && key.back() <= '9';
}

inline Reason ForThoughts(bool leavingEarly, bool souvenirsDecided, const std::array<std::string_view, 3>& thoughts)
{
    if (leavingEarly) {
        bool noBed = false;
        bool safety = false;
        bool unhappy = false;
        for (const std::string_view key : thoughts) {
            noBed |= MatchesThought(key, "GUEST_THOUGHT_NO_SPACE");
            safety |= key.starts_with("GUEST_THOUGHT_UNSAFE_");
            unhappy |= MatchesThought(key, "GUEST_THOUGHT_THIS_IS_CRAP");
        }
        if (noBed) return Reason::NoBed;
        if (safety) return Reason::Safety;
        if (unhappy) return Reason::Unhappy;
        return Reason::Other;
    }
    if (souvenirsDecided || MatchesThought(thoughts[0], "GUEST_THOUGHT_GO_HOME")) return Reason::HolidayOver;
    return Reason::Other;
}

inline Reason ForDeparture(const object::Guest& guest)
{
    return ForThoughts(
            guest.m_leavingEarly != 0, guest.m_souvenirsDecided != 0, {ThoughtKey(guest, 0), ThoughtKey(guest, 1), ThoughtKey(guest, 2)});
}

inline bool IsLeaving(const object::Guest& guest)
{
    return guest.m_leavingEarly != 0 || guest.m_state == guest_lookup::kStateLeavingWorld;
}

inline Reason ForQuery(const object::Guest& guest)
{
    return IsLeaving(guest) ? ForDeparture(guest) : Reason::None;
}

} // namespace obl::guest_leave_reason
