#pragma once

#include "core/text16.h"
#include "game/objects/object_building.h"

#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <memory>

// AddBuildingThought and RemoveBuildingThoughts on the thought list m_ThoughtList (a std::deque of std::unique_ptr<ThoughtEntry>,
// the newest at the front; building thoughts, docs/architecture/objects.md).
namespace obl {

namespace thought_ops {

using object::ThoughtList;

inline constexpr size_t kMaxThoughts = 8; // a new thought makes room first when the list already holds this many

// Every entry deleted; the list is left empty.
inline void Clear(ThoughtList& list)
{
    list.clear();
}

// Thought `index` from the front, or null past either end (an index out of range is tolerated).
inline const object::ThoughtEntry* At(const ThoughtList& list, int64_t index)
{
    if (index < 0 || static_cast<uint64_t>(index) >= list.size()) return nullptr;
    return list[static_cast<size_t>(index)].get();
}

} // namespace thought_ops

// AddThought: a building remembers the last eight thoughts. At eight the oldest (the back) is dropped first; the new thought is an
// entry {text copy, guest id} pushed to the front.
inline void AddBuildingThought(object::ThoughtList& list, const Char16* text, int32_t guestId)
{
    if (list.size() >= thought_ops::kMaxThoughts) {
        list.pop_back();
    }
    auto entry = std::make_unique<object::ThoughtEntry>();
    entry->m_objectId = guestId;
    const size_t length = text16::Length(text);
    entry->m_text = std::make_unique<Char16[]>(length + 1);
    text16::Copy(entry->m_text.get(), text);
    list.push_front(std::move(entry));
}

// RemoveBuildingThoughts: every thought of one object leaves; the order of the others is kept. A null entry in the list is
// skipped.
inline void RemoveBuildingThoughts(object::ThoughtList& list, int32_t objectId)
{
    for (auto it = list.begin(); it != list.end();) {
        if (*it && (*it)->m_objectId == objectId) {
            it = list.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace obl
