#include "formats/sprite_pack.h"

#include "core/pack_path.h"
#include "core/png_read.h"
#include "formats/data_patch.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <system_error>

namespace obl::sprite_pack {
namespace {

using json = nlohmann::json;

bool ReadFile(const std::filesystem::path& file, std::vector<uint8_t>& bytes, std::string& error)
{
    data_patch::Input in(file);
    if (!in) {
        error = file.string() + ": cannot open (Import the game data again)";
        return false;
    }
    // One read of the whole size: stream iterators take a sheet a byte at a time, which costs tens of milliseconds a megabyte
    // in the browser, on the game's thread.
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(0);
    if (size >= 0) {
        bytes.resize(static_cast<size_t>(size));
        in.read(reinterpret_cast<char*>(bytes.data()), size);
    }
    if (size < 0 || in.gcount() != size) {
        error = file.string() + ": cannot read (Import the game data again)";
        return false;
    }
    return true;
}

uint32_t TypeOf(const std::string& kind)
{
    if (kind == "ui") return 1;
    if (kind == "special") return 2;
    if (kind == "character") return 3;
    if (kind == "building") return 5;
    if (kind == "object_variants") return 6;
    return 0;
}

template<class T> T Integer(const json& value)
{
    if (!value.is_number_integer() || value.get<double>() < std::numeric_limits<T>::min() ||
            value.get<double>() > std::numeric_limits<T>::max())
        throw std::runtime_error("sprite has a non-integer or out-of-range field");
    return value.get<T>();
}

void ReadAnim(const json& a, Anim& anim)
{
    anim.name = a.at("name").get<std::string>();
    anim.plane = a.value("plane", std::string());
    anim.frames = Integer<uint16_t>(a.at("frames"));
    anim.directions = Integer<uint8_t>(a.at("directions"));
    anim.width = Integer<uint16_t>(a.at("size").at(0));
    anim.height = Integer<uint16_t>(a.at("size").at(1));
    anim.hotspotX = Integer<int16_t>(a.at("hotspot").at(0));
    anim.hotspotY = Integer<int16_t>(a.at("hotspot").at(1));
    anim.uniqueFrames = Integer<uint16_t>(a.at("unique_frames"));
    anim.columns = Integer<int>(a.at("columns"));
    anim.runLength = a.value("run_length", kDefaultRunLength);
    anim.sheets = a.at("sheets").get<std::vector<std::string>>();
    if (anim.frames == 0 || anim.directions == 0 || anim.width == 0 || anim.height == 0 || anim.uniqueFrames == 0 || anim.columns <= 0 ||
            anim.runLength < 1 || anim.runLength > 127)
        throw std::runtime_error("animation " + anim.name + ": empty or out-of-range counts");
    const int totalRows = 1 + (anim.uniqueFrames - 1) / anim.columns;
    const int64_t pageSize = int64_t{anim.columns} * a.value("rows", totalRows);
    if (pageSize <= 0 || pageSize > INT32_MAX) throw std::runtime_error("animation " + anim.name + ": empty sheet page");
    anim.framesPerPage = static_cast<int>(pageSize);
    const size_t pages = 1 + (anim.uniqueFrames - 1) / anim.framesPerPage;
    if (anim.sheets.size() != pages)
        throw std::runtime_error(
                "animation " + anim.name + ": " + std::to_string(anim.sheets.size()) + " sheets for " + std::to_string(pages) + " pages");
    const size_t logical = static_cast<size_t>(anim.frames) * anim.directions;
    if (a.contains("frame_map")) {
        anim.frameMap = a.at("frame_map").get<std::vector<uint16_t>>();
        if (anim.frameMap.size() != logical) throw std::runtime_error("animation " + anim.name + ": frame_map size");
        for (uint16_t u : anim.frameMap)
            if (u >= anim.uniqueFrames) throw std::runtime_error("animation " + anim.name + ": frame_map outside the unique frames");
    } else {
        if (logical != anim.uniqueFrames) throw std::runtime_error("animation " + anim.name + ": no frame_map, but frames differ");
        anim.frameMap.resize(logical);
        for (size_t i = 0; i < logical; ++i) anim.frameMap[i] = static_cast<uint16_t>(i);
    }
}

} // namespace

size_t PaletteSize(uint32_t type)
{
    switch (type) {
    case 3:
    case 6: return 64;
    case 1:
    case 2:
    case 5:
    case 11: return 256;
    default: throw std::runtime_error("unsupported sprite type");
    }
}

uint16_t PaletteColor(uint8_t r, uint8_t g, uint8_t b, bool is555)
{
    return static_cast<uint16_t>(is555 ? ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3) : ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

namespace {

// Four gray + alpha pixels as one word, the gray bytes in the even lanes.
constexpr uint64_t kGrayLanes = 0x00ff00ff00ff00ffull;
static_assert(std::bit_cast<std::array<uint8_t, 2>>(uint16_t{1})[0] == 1, "the word arithmetic needs a little-endian host");

uint64_t FourPixels(const uint8_t* at)
{
    uint64_t word;
    std::memcpy(&word, at, sizeof(word));
    return word;
}

// The end of the run of pixels from `x` that are all opaque, or all transparent.
int RunEnd(const uint8_t* row, int x, int width, bool opaque)
{
    for (; x + 4 <= width; x += 4) {
        const uint64_t word = FourPixels(row + x * 2);
        if (opaque) {
            // With the gray lanes filled, a zero byte is a zero alpha.
            const uint64_t filled = word | kGrayLanes;
            if ((filled - 0x0101010101010101ull) & ~filled & 0x8080808080808080ull) break;
        } else if (word & ~kGrayLanes) {
            break;
        }
    }
    while (x < width && (row[x * 2 + 1] != 0) == opaque) ++x;
    return x;
}

// Copies the gray bytes of `count` pixels to `to`; returns the end of what it wrote.
uint8_t* CopyGray(const uint8_t* from, int count, uint8_t* to)
{
    int i = 0;
    for (; i + 4 <= count; i += 4, to += 4) {
        uint64_t word = FourPixels(from + i * 2) & kGrayLanes;
        word = (word | (word >> 8)) & 0x0000ffff0000ffffull;
        const auto packed = static_cast<uint32_t>(word | (word >> 16));
        std::memcpy(to, &packed, sizeof(packed));
    }
    for (; i < count; ++i) *to++ = from[i * 2];
    return to;
}

} // namespace

void EncodeFrame(const uint8_t* pixels, int width, int height, size_t rowStrideBytes, bool mask, int runLength, std::vector<uint8_t>& out)
{
    // A row is written through a pointer and appended whole: a push_back per pixel costs more than finding the runs. At worst
    // every pixel is a run of its own, two bytes.
    std::vector<uint8_t> encoded(static_cast<size_t>(std::max(width, 0)) * 2);
    for (int y = 0; y < height; ++y) {
        const uint8_t* row = pixels + static_cast<size_t>(y) * rowStrideBytes;
        uint8_t* to = encoded.data();
        int x = 0;
        while (x < width) {
            const bool opaque = row[x * 2 + 1] != 0;
            const int end = RunEnd(row, x + 1, width, opaque);
            for (int start = x; start < end; start += runLength) {
                const int length = std::min(runLength, end - start);
                *to++ = static_cast<uint8_t>(opaque ? length : -length);
                if (opaque && !mask) to = CopyGray(row + start * 2, length, to);
            }
            x = end;
        }
        out.insert(out.end(), encoded.data(), to);
    }
}

void EncodeFrame(std::span<const uint8_t> pixels, int width, int height, bool mask, int runLength, std::vector<uint8_t>& out)
{
    EncodeFrame(pixels.data(), width, height, static_cast<size_t>(width) * 2, mask, runLength, out);
}

bool ListSprites(const std::filesystem::path& spritesDir, std::vector<std::string>& keys, std::string& error)
{
    keys.clear();
    auto directory = spritesDir;
    if (!directory.has_filename()) directory = directory.parent_path();
    for (const auto& stem : pack_path::ListStems(directory.parent_path(), directory.filename(), ".json")) {
        // The palette modifiers share the directory (obl.palette_modifiers); every other JSON there is a sprite.
        if (stem == "palette_modifiers") continue;
        keys.push_back(stem);
    }
    if (keys.empty()) {
        error = spritesDir.string() + ": no converted sprites (Import the game data again)";
        return false;
    }
    std::sort(keys.begin(), keys.end());
    return true;
}

namespace {

template<class Resolve>
bool ReadSpriteWith(
        Resolve resolve, std::string_view key, bool is555, Sprite& sprite, std::string& error, ReadMode mode, bool allowRgba = false)
{
    const std::filesystem::path file = resolve(std::string(key) + ".json");
    std::vector<uint8_t> bytes;
    if (!ReadFile(file, bytes, error)) return false;
    try {
        const json doc = json::parse(bytes.begin(), bytes.end());
        if (doc.at("format").get<std::string>() != "obl.sprite" || doc.at("version").get<int>() != 1)
            throw std::runtime_error("not an obl.sprite version 1 document");
        const std::string pixels = doc.at("pixels").get<std::string>();
        const bool rgba = allowRgba && pixels == "rgba";
        if (!rgba && pixels != "indexed") throw std::runtime_error("only indexed sprites are supported");
        sprite = {};
        sprite.name = doc.at("name").get<std::string>();
        sprite.type = TypeOf(doc.at("kind").get<std::string>());
        if (!sprite.type) throw std::runtime_error("unrecognized kind");
        sprite.toneGroup = doc.contains("tone_group") ? Integer<int>(doc.at("tone_group")) : 0;
        if (const auto scale = doc.find("scale"); scale != doc.end()) {
            if (!scale->is_number()) throw std::runtime_error("scale must be a positive finite number");
            sprite.m_scale = scale->get<double>();
            if (!std::isfinite(sprite.m_scale) || sprite.m_scale <= 0) throw std::runtime_error("scale must be a positive finite number");
        }
        if (doc.contains("autotile")) {
            auto& tiles = sprite.autotile.emplace();
            if (doc.at("autotile").at("masks").size() != 256) throw std::runtime_error("autotile requires 256 masks");
            const auto masks = doc.at("autotile").at("masks").get<std::array<int, 256>>();
            for (size_t mask = 0; mask < masks.size(); ++mask) {
                if (masks[mask] < -1 || masks[mask] > 255) throw std::runtime_error("autotile mask frame outside -1..255");
                tiles.masks[mask] = static_cast<uint8_t>(masks[mask]);
            }
            tiles.full = doc.at("autotile").at("full").get<int>();
            if (tiles.full < 0 || tiles.full > 255) throw std::runtime_error("autotile full frame outside 0..255");
        }
        if (doc.contains("depth_extents")) sprite.depthExtents = doc.at("depth_extents").get<std::array<uint8_t, 4>>();
        const int colors = rgba ? static_cast<int>(PaletteSize(sprite.type)) : Integer<int>(doc.at("palette_colors"));
        if (static_cast<size_t>(colors) != PaletteSize(sprite.type)) throw std::runtime_error("palette_colors does not fit the kind");
        if (rgba &&
                (doc.contains("palettes") || doc.contains("palette_colors") || doc.contains("palette_count") || doc.contains("tone_group")))
            throw std::runtime_error("RGBA color planes inherit the underlying palette structure");
        sprite.paletteCount = doc.contains("palette_count") ? Integer<int>(doc.at("palette_count")) : 0;
        if (sprite.paletteCount < 0 || (mode == ReadMode::Metadata && !rgba && sprite.paletteCount == 0))
            throw std::runtime_error("metadata requires a positive palette_count (Import the game data again)");
        if (mode == ReadMode::Palettes && !rgba) {
            const std::filesystem::path paletteFile = resolve(doc.at("palettes").get<std::string>());
            std::vector<uint8_t> png;
            png_read::Image image;
            if (!ReadFile(paletteFile, png, error)) return false;
            if (!png_read::Decode(png, image, error)) {
                error = paletteFile.string() + ": " + error;
                return false;
            }
            if (image.channels != 3 || image.bitDepth != 8 || image.width != colors)
                throw std::runtime_error(paletteFile.string() + ": not an RGB palette of " + std::to_string(colors) + " colors");
            if (sprite.paletteCount && sprite.paletteCount != image.height)
                throw std::runtime_error("palette_count does not match the palette PNG");
            sprite.paletteCount = image.height;
            for (int p = 0; p < image.height; ++p) {
                auto& palette = sprite.palettes.emplace_back(colors);
                const uint8_t* rgb = image.bytes.data() + static_cast<size_t>(p) * colors * 3;
                for (int c = 0; c < colors; ++c) palette[c] = PaletteColor(rgb[c * 3], rgb[c * 3 + 1], rgb[c * 3 + 2], is555);
            }
        }
        for (const json& a : doc.at("animations")) ReadAnim(a, sprite.anims.emplace_back());
    } catch (const std::exception& e) {
        error = file.string() + ": " + e.what();
        return false;
    }
    return true;
}

} // namespace

bool ReadSprite(
        const std::filesystem::path& spritesDir, std::string_view key, bool is555, Sprite& sprite, std::string& error, ReadMode mode)
{
    return ReadSpriteWith(
            [&](const std::filesystem::path& file) { return pack_path::ResolveIn(spritesDir, file); }, key, is555, sprite, error, mode);
}

bool ReadSprite(
        const pack_path::DirectoryResolver& directory, std::string_view key, bool is555, Sprite& sprite, std::string& error, ReadMode mode)
{
    return ReadSpriteWith([&](const std::filesystem::path& file) { return directory.Resolve(file); }, key, is555, sprite, error, mode);
}

bool ValidateSheetPage(const std::filesystem::path& file, const Anim& anim, int pageIndex, const png_read::Image& page, std::string& error,
        bool rgba = false)
{
    const int count = std::min(anim.framesPerPage, anim.uniqueFrames - pageIndex * anim.framesPerPage);
    const int rows = 1 + (count - 1) / anim.columns;
    if (page.indexed || page.channels != (rgba ? 4 : 2) || page.bitDepth != 8 ||
            static_cast<size_t>(page.width) != static_cast<size_t>(anim.columns) * anim.width ||
            static_cast<size_t>(page.height) != static_cast<size_t>(rows) * anim.height) {
        error = file.string() + (rgba ? ": not an RGBA sheet of " : ": not a gray + alpha sheet of ") + std::to_string(rows) + " rows of " +
                std::to_string(anim.columns) + " frames";
        return false;
    }
    return true;
}

bool ReadTextureOverride(const std::filesystem::path& directory, const pack_path::DirectoryResolver& underlying, std::string_view key,
        TextureOverride& result, std::string& error)
{
    Sprite base;
    if (!ReadSprite(underlying, key, false, base, error, ReadMode::Metadata)) {
        error = "presentation sprite \"" + std::string(key) + "\" has no readable underlying sprite: " + error;
        return false;
    }
    const auto local = [&](const std::filesystem::path& file) {
        if (file.empty() || file.has_root_path()) throw std::runtime_error("sprite assets must be under sprites/");
        for (const auto& part : file)
            if (part == "." || part == ".." || part.string().find(':') != std::string::npos)
                throw std::runtime_error("sprite assets must be under sprites/");
        return directory / file;
    };
    Sprite& visual = result.sprite;
    const auto fail = [&](const std::string& reason) {
        error = "presentation sprite \"" + std::string(key) + "\": " + reason;
        return false;
    };
    try {
        if (!ReadSpriteWith(local, key, false, visual, error, ReadMode::Metadata, true)) return false;
        const bool rgba = visual.paletteCount == 0;
        if (visual.m_scale <= 1.0) return fail("scale must be greater than 1");
        if (visual.name != key || visual.name != base.name || visual.type != base.type || visual.anims.size() != base.anims.size() ||
                visual.depthExtents != base.depthExtents || visual.autotile != base.autotile ||
                (!rgba && (visual.paletteCount != base.paletteCount || visual.toneGroup != base.toneGroup)))
            return fail("sprite structure differs from the underlying sprite");
        result.rgba.resize(visual.anims.size());
        for (size_t i = 0; i < visual.anims.size(); ++i) {
            Anim& a = visual.anims[i];
            const Anim& b = base.anims[i];
            const auto logical = [](int v, double scale) { return std::round(v / scale); };
            const auto size = [&](int v, double scale) { return std::max(1.0, logical(v, scale)); };
            if (a.name != b.name || a.plane != b.plane || a.frames != b.frames || a.directions != b.directions ||
                    size(a.width, visual.m_scale) != size(b.width, base.m_scale) ||
                    size(a.height, visual.m_scale) != size(b.height, base.m_scale) ||
                    logical(a.hotspotX, visual.m_scale) != logical(b.hotspotX, base.m_scale) ||
                    logical(a.hotspotY, visual.m_scale) != logical(b.hotspotY, base.m_scale))
                return fail("animation structure differs from the underlying sprite at \"" + b.name + "\"");
            const bool color = rgba && (a.plane.empty() || a.plane == "color");
            auto& pixels = result.rgba[i];
            for (size_t pageIndex = 0; pageIndex < a.sheets.size(); ++pageIndex) {
                const auto file = local(a.sheets[pageIndex]);
                std::vector<uint8_t> bytes;
                png_read::Image page;
                if (!ReadFile(file, bytes, error)) return false;
                if (!png_read::Decode(bytes, page, error)) return fail(file.string() + ": " + error);
                if (!ValidateSheetPage(file, a, static_cast<int>(pageIndex), page, error, color)) return false;
                if (color) {
                    const int count = std::min(a.framesPerPage, a.uniqueFrames - static_cast<int>(pageIndex) * a.framesPerPage);
                    for (int u = 0; u < count; ++u) {
                        const int x0 = (u % a.columns) * a.width, y0 = (u / a.columns) * a.height;
                        for (int y = 0; y < a.height; ++y)
                            for (int x = 0; x < a.width; ++x) {
                                const uint8_t* p = page.bytes.data() + (static_cast<size_t>(y0 + y) * page.width + x0 + x) * 4;
                                pixels.push_back(uint32_t{p[3]} << 24 | uint32_t{p[0]} << 16 | uint32_t{p[1]} << 8 | p[2]);
                            }
                    }
                }
                a.sheets[pageIndex] = std::filesystem::absolute(file).generic_string();
            }
        }
        // Palette variants and toning are inherited even when the color plane supplies its own RGB.
        visual.paletteCount = base.paletteCount;
        visual.toneGroup = base.toneGroup;
    } catch (const std::exception& e) {
        return fail(e.what());
    }
    return true;
}

bool EncodeFrames(const std::filesystem::path& spritesDir, const Anim& anim, int first, int end, uint32_t base, std::vector<uint8_t>& data,
        std::vector<uint32_t>& offsets, std::string& error)
{
    const size_t w = anim.width, h = anim.height;
    std::vector<uint8_t> png;
    png_read::Image page;
    int loaded = -1;
    for (int u = first; u < end; ++u) {
        const int pageIndex = u / anim.framesPerPage, i = u % anim.framesPerPage;
        if (pageIndex != loaded) {
            const std::filesystem::path sheet = anim.sheets[pageIndex];
            const auto file = sheet.is_absolute() ? sheet : pack_path::ResolveIn(spritesDir, sheet);
            if (!ReadFile(file, png, error)) return false;
            if (!png_read::Decode(png, page, error)) {
                error = file.string() + ": " + error;
                return false;
            }
            if (!ValidateSheetPage(file, anim, pageIndex, page, error)) return false;
            loaded = pageIndex;
        }
        const size_t x0 = static_cast<size_t>(i % anim.columns) * w, y0 = static_cast<size_t>(i / anim.columns) * h;
        const size_t pageStride = static_cast<size_t>(page.width) * 2;
        const uint8_t* origin = page.bytes.data() + y0 * pageStride + x0 * 2;
        offsets[u] = base + static_cast<uint32_t>(data.size());
        EncodeFrame(origin, anim.width, anim.height, pageStride, anim.Mask(), anim.runLength, data);
    }
    return true;
}

struct FrameEncoder::Impl {
    std::filesystem::path spritesDir;
    Anim anim;
    int u = 0;
    int end = 0;
    uint32_t base = 0;
    int loadedPage = -1;
    bool pageReady = false;
    std::filesystem::path pageFile;
    png_read::Image page;
    png_read::StreamDecoder decoder;
};

FrameEncoder::FrameEncoder(std::filesystem::path spritesDir, Anim anim, int first, int end, uint32_t base)
    : m_impl(std::make_unique<Impl>())
{
    m_impl->spritesDir = std::move(spritesDir);
    m_impl->anim = std::move(anim);
    m_impl->u = first;
    m_impl->end = end;
    m_impl->base = base;
}

FrameEncoder::~FrameEncoder() = default;
FrameEncoder::FrameEncoder(FrameEncoder&&) noexcept = default;
FrameEncoder& FrameEncoder::operator=(FrameEncoder&&) noexcept = default;

EncodeStep FrameEncoder::Step(
        std::chrono::steady_clock::time_point deadline, std::vector<uint8_t>& data, std::vector<uint32_t>& offsets, std::string& error)
{
    Impl& s = *m_impl;
    const size_t w = s.anim.width, h = s.anim.height;
    const bool unbounded = deadline == std::chrono::steady_clock::time_point::max();
    constexpr size_t kDecodeSliceBytes = 128u << 10; // about half a millisecond of inflate

    while (s.u < s.end) {
        const int pageIndex = s.u / s.anim.framesPerPage;
        if (pageIndex != s.loadedPage) {
            const std::filesystem::path sheet = s.anim.sheets[pageIndex];
            s.pageFile = sheet.is_absolute() ? sheet : pack_path::ResolveIn(s.spritesDir, sheet);
            std::vector<uint8_t> png;
            if (!ReadFile(s.pageFile, png, error)) return EncodeStep::Error;
            if (!s.decoder.Start(png, s.page, error)) {
                error = s.pageFile.string() + ": " + error;
                return EncodeStep::Error;
            }
            if (!ValidateSheetPage(s.pageFile, s.anim, pageIndex, s.page, error)) return EncodeStep::Error;
            s.loadedPage = pageIndex;
            s.pageReady = false;
            if (!unbounded && std::chrono::steady_clock::now() >= deadline) return EncodeStep::More;
        }
        if (!s.pageReady) {
            const size_t rowStride = static_cast<size_t>(s.page.width) * 2;
            const size_t sliceRows = unbounded ? static_cast<size_t>(s.page.height)
                                               : std::clamp<size_t>(kDecodeSliceBytes / std::max<size_t>(rowStride, 1), 4, 128);
            while (!s.pageReady) {
                const png_read::StepResult res = s.decoder.Step(sliceRows, s.page, error);
                if (res == png_read::StepResult::Error) {
                    error = s.pageFile.string() + ": " + error;
                    return EncodeStep::Error;
                }
                if (res == png_read::StepResult::Done) {
                    s.pageReady = true;
                    break;
                }
                if (!unbounded && std::chrono::steady_clock::now() >= deadline) return EncodeStep::More;
            }
        }
        const size_t pageStride = static_cast<size_t>(s.page.width) * 2;
        while (s.u < s.end && s.u / s.anim.framesPerPage == s.loadedPage) {
            const int i = s.u % s.anim.framesPerPage;
            const size_t x0 = static_cast<size_t>(i % s.anim.columns) * w, y0 = static_cast<size_t>(i / s.anim.columns) * h;
            const uint8_t* origin = s.page.bytes.data() + y0 * pageStride + x0 * 2;
            offsets[s.u] = s.base + static_cast<uint32_t>(data.size());
            EncodeFrame(origin, s.anim.width, s.anim.height, pageStride, s.anim.Mask(), s.anim.runLength, data);
            ++s.u;
            if (!unbounded && s.u < s.end && std::chrono::steady_clock::now() >= deadline) return EncodeStep::More;
        }
    }
    return EncodeStep::Done;
}

bool FrameEncoder::Finish(std::vector<uint8_t>& data, std::vector<uint32_t>& offsets, std::string& error)
{
    return Step(std::chrono::steady_clock::time_point::max(), data, offsets, error) == EncodeStep::Done;
}

} // namespace obl::sprite_pack
