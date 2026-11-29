#include "unit_test.h"

#include "core/byte_reader.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

using obl::Read;

OBL_TEST_CASE("byte reader: integers are little-endian")
{
    const std::array<uint8_t, 8> bytes{0x01, 0x02, 0x03, 0x84, 0x05, 0x06, 0x07, 0x88};
    OBL_CHECK(Read<uint8_t>(bytes, 7) == 0x88);
    OBL_CHECK(Read<uint16_t>(bytes, 0) == 0x0201);
    OBL_CHECK(Read<uint32_t>(bytes, 0) == 0x84030201u);
    OBL_CHECK(Read<uint64_t>(bytes, 0) == 0x8807060584030201ull);
    OBL_CHECK(Read<int16_t>(bytes, 6) == -30713);
    OBL_CHECK(Read<int32_t>(bytes, 0) == -2080177663);
}

OBL_TEST_CASE("byte reader: misaligned float and double preserve the wire bits")
{
    const std::array<uint8_t, 13> bytes{0xff, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80};
    const auto single = Read<float>(bytes, 1);
    const auto real = Read<double>(std::as_bytes(std::span(bytes)), 5);
    OBL_CHECK(single.has_value());
    OBL_CHECK(real.has_value());
    OBL_CHECK(std::bit_cast<uint32_t>(single.value()) == 0x3f800000u);
    OBL_CHECK(std::bit_cast<uint64_t>(real.value()) == 0x8000000000000000ull);
}

OBL_TEST_CASE("byte reader: checked reads reject truncated and out-of-range offsets")
{
    const std::array<uint8_t, 4> bytes{};
    OBL_CHECK(Read<uint32_t>(bytes, 0) == 0);
    OBL_CHECK(Read<uint16_t>(bytes, 2) == 0);
    OBL_CHECK(!Read<uint32_t>(bytes, 1));
    OBL_CHECK(!Read<uint8_t>(bytes, bytes.size()));
    OBL_CHECK(!Read<uint8_t>(bytes, bytes.size() + 1));
    OBL_CHECK(!Read<uint32_t>(bytes, uint64_t{1} << 32));
    OBL_CHECK(!Read<uint32_t>(bytes, std::numeric_limits<uint64_t>::max()));
    OBL_CHECK(!Read<uint8_t>(std::span<const std::byte>{}, 0));
}

static_assert(Read<uint16_t>(std::array<std::byte, 2>{std::byte{0x34}, std::byte{0x12}}, 0) == 0x1234);
