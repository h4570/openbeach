#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>

namespace obl {

namespace detail {

// The host's byte order, read from a value rather than named, so the check stays a constant expression.
inline constexpr bool kLittleEndianHost = std::bit_cast<std::array<uint8_t, 2>>(uint16_t{1})[0] == 1;

template<class T, class Byte> constexpr std::optional<T> ReadLittleEndian(std::span<const Byte> bytes, uint64_t offset)
{
    static_assert(std::is_same_v<T, std::remove_cv_t<T>>);
    static_assert((std::is_integral_v<T> && !std::is_same_v<T, bool>) || std::is_same_v<T, float> || std::is_same_v<T, double>);
    if constexpr (std::is_same_v<T, float>) static_assert(std::numeric_limits<T>::is_iec559 && sizeof(T) == 4);
    if constexpr (std::is_same_v<T, double>) static_assert(std::numeric_limits<T>::is_iec559 && sizeof(T) == 8);
    if (offset > bytes.size() || sizeof(T) > bytes.size() - offset) return std::nullopt;

    std::array<Byte, sizeof(T)> raw{};
    const auto start = static_cast<size_t>(offset);
    for (size_t i = 0; i < raw.size(); ++i) {
        const size_t from = kLittleEndianHost ? i : raw.size() - 1 - i;
        raw[i] = bytes[start + from];
    }
    return std::bit_cast<T>(raw);
}

} // namespace detail

// A truncated read returns std::nullopt. Keep file offsets wide so a malformed offset cannot wrap into the buffer on 32-bit hosts.
template<class T> constexpr std::optional<T> Read(std::span<const std::byte> bytes, uint64_t offset)
{
    return detail::ReadLittleEndian<T>(bytes, offset);
}

template<class T> constexpr std::optional<T> Read(std::span<const uint8_t> bytes, uint64_t offset)
{
    return detail::ReadLittleEndian<T>(bytes, offset);
}

} // namespace obl
