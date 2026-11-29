#include "core/cursor_file.h"

#include "core/byte_reader.h"

namespace obl::cursor_file {
namespace {

// Rows of a DIB are padded to 4 bytes.
size_t Stride(int width, int bpp)
{
    return ((static_cast<size_t>(width) * bpp + 31) / 32) * 4;
}

bool DecodeEntry(std::span<const uint8_t> file, int entryIndex, bool cursor, Image& out)
{
    const auto entry = file.subspan(6 + static_cast<size_t>(entryIndex) * 16, 16);
    const uint32_t bytes = Read<uint32_t>(entry, 8).value(), offset = Read<uint32_t>(entry, 12).value();
    if (offset > file.size() || bytes > file.size() - offset || bytes < 40) return false;
    const auto dib = file.subspan(offset, bytes);
    const uint32_t headerSize = Read<uint32_t>(dib, 0).value();
    const auto width = Read<int32_t>(dib, 4).value();
    const auto doubleHeight = Read<int32_t>(dib, 8).value();
    const uint32_t bpp = Read<uint16_t>(dib, 14).value(), compression = Read<uint32_t>(dib, 16).value();
    uint32_t colors = Read<uint32_t>(dib, 32).value();
    if (headerSize < 40 || headerSize > bytes || width <= 0 || width > 256 || doubleHeight <= 0 || doubleHeight % 2 || doubleHeight > 512)
        return false;
    if (compression != 0 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) return false;
    const int height = doubleHeight / 2;
    if (bpp <= 8 && colors == 0) colors = 1u << bpp;
    if (bpp > 8) colors = 0;
    if (colors > 256) return false;
    const size_t paletteAt = headerSize, xorAt = paletteAt + colors * 4;
    const size_t xorStride = Stride(width, static_cast<int>(bpp)), andStride = Stride(width, 1);
    const size_t andAt = xorAt + xorStride * height;
    if (andAt + andStride * height > bytes) return false;

    out.width = width;
    out.height = height;
    // An icon entry keeps planes and bit count where a cursor entry keeps its hot spot.
    out.hotX = cursor ? static_cast<int>(Read<uint16_t>(entry, 4).value()) : 0;
    out.hotY = cursor ? static_cast<int>(Read<uint16_t>(entry, 6).value()) : 0;
    out.argb.assign(static_cast<size_t>(width) * height, 0);
    bool alpha = false;
    if (bpp == 32)
        for (int y = 0; y < height && !alpha; ++y)
            for (int x = 0; x < width && !alpha; ++x) alpha = dib[xorAt + y * xorStride + x * 4 + 3] != 0;
    for (int y = 0; y < height; ++y) {
        // DIB rows are stored bottom-up.
        const uint8_t* xorRow = dib.data() + xorAt + (height - 1 - y) * xorStride;
        const uint8_t* andRow = dib.data() + andAt + (height - 1 - y) * andStride;
        for (int x = 0; x < width; ++x) {
            const bool transparent = (andRow[x / 8] >> (7 - x % 8)) & 1;
            uint32_t rgb = 0, a = transparent ? 0 : 255;
            if (bpp <= 8) {
                const unsigned bit = static_cast<unsigned>(x) * bpp;
                const unsigned index = (xorRow[bit / 8] >> (8 - bpp - bit % 8)) & ((1u << bpp) - 1);
                if (index >= colors) return false;
                const uint8_t* entryColor = dib.data() + paletteAt + index * 4;
                rgb = (entryColor[2] << 16) | (entryColor[1] << 8) | entryColor[0];
                // Monochrome "invert screen" (mask and colour set) cannot be expressed in ARGB: opaque black.
                if (transparent && index != 0 && bpp == 1) {
                    rgb = 0;
                    a = 255;
                }
            } else {
                const uint8_t* p = xorRow + x * (bpp / 8);
                rgb = (p[2] << 16) | (p[1] << 8) | p[0];
                if (alpha) a = p[3];
            }
            out.argb[static_cast<size_t>(y) * width + x] = a ? (a << 24) | rgb : 0;
        }
    }
    return true;
}

// The directory header: reserved 0, the type (1 icon, 2 cursor) and `count` 16-byte entries inside the file.
bool CheckDirectory(std::span<const uint8_t> file, uint16_t type)
{
    if (file.size() < 6 || Read<uint16_t>(file, 0) != 0 || Read<uint16_t>(file, 2) != type) return false;
    const uint32_t count = Read<uint16_t>(file, 4).value();
    return count != 0 && 6 + static_cast<size_t>(count) * 16 <= file.size();
}

} // namespace

bool Decode(const uint8_t* data, size_t size, Image& out)
{
    const std::span<const uint8_t> file(data, size);
    return CheckDirectory(file, 2) && DecodeEntry(file, 0, true, out);
}

bool DecodeIcon(const uint8_t* data, size_t size, Image& out)
{
    const std::span<const uint8_t> file(data, size);
    if (!CheckDirectory(file, 1)) return false;
    // The richest entry: largest size (0 means 256), then most bits per pixel.
    const int count = static_cast<int>(Read<uint16_t>(file, 4).value());
    int best = 0;
    uint32_t bestScore = 0;
    for (int i = 0; i < count; ++i) {
        const auto entry = file.subspan(6 + static_cast<size_t>(i) * 16, 16);
        const uint32_t width = entry[0] ? entry[0] : 256;
        const uint32_t score = width * 64 + Read<uint16_t>(entry, 6).value();
        if (score > bestScore) {
            best = i;
            bestScore = score;
        }
    }
    return DecodeEntry(file, best, false, out);
}

} // namespace obl::cursor_file
