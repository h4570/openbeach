#pragma once

#include "core/char16.h"
#include "core/code_page.h"
#include "game/tables/text_table.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace obl::guest_query_details {

struct Thought {
    std::string key;
    std::string text;
};

inline std::string Name(const Char16* name)
{
    return name ? code_page::Utf16ToUtf8(Text16View(name)) : std::string();
}

inline std::vector<Thought> Thoughts(std::span<const int32_t> ids, const text::Table* table)
{
    std::vector<Thought> thoughts;
    if (!table) return thoughts;
    for (const int32_t id : ids) {
        if (id < 0 || static_cast<size_t>(id) >= table->entries.size()) continue;
        const text::Entry& entry = table->entries[static_cast<size_t>(id)];
        thoughts.push_back({entry.key, code_page::Utf16ToUtf8(entry.value)});
    }
    return thoughts;
}

} // namespace obl::guest_query_details
