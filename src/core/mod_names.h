#pragma once

#include <string_view>

namespace obl::mod_names {

inline constexpr size_t kMaxSettingId = 64;
inline constexpr size_t kMaxGuiValueName = 32;
inline constexpr size_t kMaxGuiBindingKey = 127;

inline bool IsId(std::string_view name)
{
    return !name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
}

inline bool IsVariableName(std::string_view name)
{
    return !name.empty() &&
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
}

inline bool IsTextKey(std::string_view name)
{
    return !name.empty() &&
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == std::string_view::npos;
}

inline bool IsOverlayImageName(std::string_view name)
{
    return name.size() > 4 && name.size() <= 128 && name.ends_with(".png") &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-.") == std::string_view::npos &&
            name.find("..") == std::string_view::npos;
}

} // namespace obl::mod_names
