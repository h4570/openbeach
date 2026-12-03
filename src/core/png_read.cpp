#include "core/png_read.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>

namespace obl::png_read {
namespace {

constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
constexpr uint32_t kMaxSide = 16384;
constexpr uint8_t kColorGray = 0;
constexpr uint8_t kColorRgb = 2;
constexpr uint8_t kColorIndexed = 3;
constexpr uint8_t kColorGrayAlpha = 4;
constexpr uint8_t kColorRgba = 6;
constexpr size_t kInflateChunkBytes = 512u << 10;

uint32_t BigEndian32(const uint8_t* at)
{
    return (uint32_t(at[0]) << 24) | (uint32_t(at[1]) << 16) | (uint32_t(at[2]) << 8) | at[3];
}

bool Fail(std::string& error, std::string_view message)
{
    error.assign(message);
    return false;
}

// The predictor of PNG's Paeth filter: the neighbour nearest to a + b - c, ties taken in the order a, b, c.
uint8_t Paeth(int a, int b, int c)
{
    const int p = a + b - c;
    const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return static_cast<uint8_t>(a);
    if (pb <= pc) return static_cast<uint8_t>(b);
    return static_cast<uint8_t>(c);
}

// The sheets are megabytes of two-byte pixels and the browser decodes them on the game's thread, so the common filters work on
// eight bytes at a time (Up, Sub) or keep their neighbours in registers (Paeth).
static_assert(std::bit_cast<std::array<uint8_t, 2>>(uint16_t{1})[0] == 1, "the word arithmetic needs a little-endian host");

uint64_t EightBytes(const uint8_t* at)
{
    uint64_t word;
    std::memcpy(&word, at, sizeof(word));
    return word;
}

// Eight sums modulo 256, byte by byte: no carry crosses into the next byte.
uint64_t AddBytes(uint64_t a, uint64_t b)
{
    constexpr uint64_t kTop = 0x8080808080808080ull;
    return ((a & ~kTop) + (b & ~kTop)) ^ ((a ^ b) & kTop);
}

void UndoUp(const uint8_t* line, uint8_t* out, const uint8_t* up, size_t stride)
{
    size_t x = 0;
    for (; x + 8 <= stride; x += 8) {
        const uint64_t sum = AddBytes(EightBytes(line + x), EightBytes(up + x));
        std::memcpy(out + x, &sum, sizeof(sum));
    }
    for (; x < stride; ++x) out[x] = static_cast<uint8_t>(line[x] + up[x]);
}

// Sub with two bytes a pixel: the running sum of each of the two lanes, four pixels at a time.
void UndoSubPairs(const uint8_t* line, uint8_t* out, size_t stride)
{
    size_t x = 0;
    uint64_t left = 0; // the previous pixel in all four places
    for (; x + 8 <= stride; x += 8) {
        uint64_t sum = EightBytes(line + x);
        sum = AddBytes(sum, sum << 16);
        sum = AddBytes(sum, sum << 32);
        sum = AddBytes(sum, left);
        std::memcpy(out + x, &sum, sizeof(sum));
        left = (sum >> 48) * 0x0001000100010001ull;
    }
    for (; x < stride; ++x) out[x] = static_cast<uint8_t>(line[x] + (x >= 2 ? out[x - 2] : 0));
}

// `stride` is a multiple of Bpp. Before the first pixel the left and upper-left neighbours are zero.
template<size_t Bpp> void UndoPaeth(const uint8_t* line, uint8_t* out, const uint8_t* up, size_t stride)
{
    int left[Bpp]{}, corner[Bpp]{};
    for (size_t x = 0; x < stride; x += Bpp) {
        for (size_t i = 0; i < Bpp; ++i) {
            const int above = up[x + i];
            const uint8_t value = static_cast<uint8_t>(line[x + i] + Paeth(left[i], above, corner[i]));
            out[x + i] = value;
            left[i] = value;
            corner[i] = above;
        }
    }
}

bool DecodeRow(uint8_t filter, const uint8_t* line, uint8_t* out, const uint8_t* up, size_t stride, size_t bpp)
{
    // The filter is constant for the entire row. Straight-line loops also allow copying or vectorizing the independent bytes.
    switch (filter) {
    case 0: std::memcpy(out, line, stride); break;
    case 1:
        if (bpp == 2) {
            UndoSubPairs(line, out, stride);
            break;
        }
        std::memcpy(out, line, bpp);
        for (size_t x = bpp; x < stride; ++x) out[x] = static_cast<uint8_t>(line[x] + out[x - bpp]);
        break;
    case 2: UndoUp(line, out, up, stride); break;
    case 3:
        for (size_t x = 0; x < bpp; ++x) out[x] = static_cast<uint8_t>(line[x] + up[x] / 2);
        for (size_t x = bpp; x < stride; ++x) out[x] = static_cast<uint8_t>(line[x] + (out[x - bpp] + up[x]) / 2);
        break;
    case 4:
        if (bpp == 2) {
            UndoPaeth<2>(line, out, up, stride);
            break;
        }
        for (size_t x = 0; x < bpp; ++x) out[x] = static_cast<uint8_t>(line[x] + up[x]);
        for (size_t x = bpp; x < stride; ++x) out[x] = static_cast<uint8_t>(line[x] + Paeth(out[x - bpp], up[x], up[x - bpp]));
        break;
    default: return false;
    }
    return true;
}

} // namespace

struct StreamDecoder::Impl {
    std::vector<uint8_t> compressed;
    std::vector<uint8_t> scratch;
    std::vector<uint8_t> firstAbove;
    z_stream stream{};
    bool streamInit = false;
    bool streamEnd = false;
    size_t bpp = 0;
    size_t stride = 0;
    int height = 0;
    int row = 0;

    ~Impl()
    {
        if (streamInit) inflateEnd(&stream);
    }
};

StreamDecoder::StreamDecoder() = default;
StreamDecoder::~StreamDecoder() = default;
StreamDecoder::StreamDecoder(StreamDecoder&&) noexcept = default;
StreamDecoder& StreamDecoder::operator=(StreamDecoder&&) noexcept = default;

bool StreamDecoder::Start(std::span<const uint8_t> bytes, Image& image, std::string& error)
{
    // The decoder and the image keep their buffers between images: a sheet is megabytes, and a fresh allocation of that size is
    // mapped and zero-faulted every time, which costs about as much as a tenth of the inflate itself.
    if (m_impl && m_impl->streamInit) {
        inflateEnd(&m_impl->stream);
        m_impl->streamInit = false;
    }
    std::vector<uint8_t> samples = std::move(image.bytes);
    samples.clear();
    image = {};
    image.bytes = std::move(samples);
    if (bytes.size() < sizeof(kSignature) || std::memcmp(bytes.data(), kSignature, sizeof(kSignature)) != 0)
        return Fail(error, "not a PNG file");

    // Chunks: length, type, data, CRC. The CRC is not checked; a damaged image fails in the inflater or the filters.
    size_t position = sizeof(kSignature);
    bool haveHeader = false, haveEnd = false;
    int channels = 0, bitDepth = 0;
    std::vector<uint8_t> compressed;
    while (!haveEnd) {
        if (bytes.size() - position < 12) return Fail(error, "truncated PNG chunk");
        const uint32_t length = BigEndian32(bytes.data() + position);
        if (length > bytes.size() - position - 12) return Fail(error, "truncated PNG chunk");
        const std::string_view type(reinterpret_cast<const char*>(bytes.data() + position + 4), 4);
        const uint8_t* data = bytes.data() + position + 8;
        position += 12 + length;
        if (type == "IHDR") {
            if (haveHeader || length != 13) return Fail(error, "bad PNG header chunk");
            const uint32_t w = BigEndian32(data), h = BigEndian32(data + 4);
            if (w == 0 || h == 0 || w > kMaxSide || h > kMaxSide) return Fail(error, "PNG size out of range");
            bitDepth = data[8];
            const uint8_t colourType = data[9];
            if (colourType == kColorGray && (bitDepth == 8 || bitDepth == 16))
                channels = 1;
            else if (colourType == kColorRgb && bitDepth == 8)
                channels = 3;
            else if (colourType == kColorIndexed && bitDepth == 8)
                channels = 1;
            else if (colourType == kColorRgba && bitDepth == 8)
                channels = 4;
            else if (colourType == kColorGrayAlpha && bitDepth == 8)
                channels = 2;
            else
                return Fail(error, "unsupported PNG bit depth or colour type");
            if (data[10] != 0 || data[11] != 0 || data[12] != 0)
                return Fail(error, "unsupported PNG compression, filter method or interlace");
            image.width = static_cast<int>(w);
            image.height = static_cast<int>(h);
            image.channels = channels;
            image.bitDepth = bitDepth;
            image.indexed = colourType == kColorIndexed;
            haveHeader = true;
        } else if (type == "PLTE") {
            if (!haveHeader || length == 0 || length > 768 || length % 3) return Fail(error, "bad PNG palette");
            image.palette.assign(data, data + length);
            image.palette.resize(768, 0);
        } else if (type == "IDAT") {
            if (!haveHeader) return Fail(error, "PNG image data before the header");
            compressed.insert(compressed.end(), data, data + length);
        } else if (type == "IEND") {
            haveEnd = true;
        }
    }
    if (!haveHeader || compressed.empty()) return Fail(error, "PNG without image data");
    if (compressed.size() > 0x7fffffff) return Fail(error, "PNG image data too large");

    std::unique_ptr<Impl> impl = m_impl ? std::move(m_impl) : std::make_unique<Impl>();
    impl->stream = {};
    impl->streamEnd = false;
    impl->row = 0;
    impl->bpp = static_cast<size_t>(channels) * static_cast<size_t>(bitDepth) / 8;
    impl->stride = static_cast<size_t>(image.width) * impl->bpp;
    impl->height = image.height;
    impl->compressed = std::move(compressed);
    impl->firstAbove.assign(impl->stride, 0);
    if (impl->scratch.size() < kInflateChunkBytes) impl->scratch.resize(kInflateChunkBytes);
    impl->stream.next_in = impl->compressed.data();
    impl->stream.avail_in = static_cast<uInt>(impl->compressed.size());
    if (inflateInit(&impl->stream) != Z_OK) {
        m_impl = std::move(impl);
        return Fail(error, "PNG image data does not inflate to the image size");
    }
    impl->streamInit = true;

    image.bytes.resize(impl->stride * static_cast<size_t>(image.height));
    m_impl = std::move(impl);
    return true;
}

StepResult StreamDecoder::Step(size_t maxRows, Image& image, std::string& error)
{
    if (!m_impl || !m_impl->streamInit) {
        Fail(error, "PNG decoder not started");
        return StepResult::Error;
    }
    Impl& d = *m_impl;
    const size_t rowBytes = d.stride + 1;
    const size_t maxChunkRows = std::max<size_t>(1, kInflateChunkBytes / rowBytes);
    size_t remaining = maxRows > 0 ? std::min(maxRows, static_cast<size_t>(d.height - d.row)) : static_cast<size_t>(d.height - d.row);

    while (remaining > 0) {
        const size_t chunkRows = std::min(remaining, maxChunkRows);
        const size_t need = chunkRows * rowBytes;
        if (d.scratch.size() < need) d.scratch.resize(need);

        d.stream.next_out = d.scratch.data();
        d.stream.avail_out = static_cast<uInt>(need);
        while (d.stream.avail_out > 0) {
            const int ret = inflate(&d.stream, Z_NO_FLUSH);
            if (ret == Z_STREAM_END) {
                d.streamEnd = true;
                if (d.stream.avail_out > 0) {
                    Fail(error, "PNG image data does not inflate to the image size");
                    return StepResult::Error;
                }
                break;
            }
            if (ret != Z_OK || (d.stream.avail_in == 0 && d.stream.avail_out > 0)) {
                Fail(error, "PNG image data does not inflate to the image size");
                return StepResult::Error;
            }
        }

        for (size_t r = 0; r < chunkRows; ++r) {
            const uint8_t* line = d.scratch.data() + r * rowBytes;
            uint8_t* out = image.bytes.data() + static_cast<size_t>(d.row) * d.stride;
            const uint8_t* up = d.row == 0 ? d.firstAbove.data() : out - d.stride;
            if (!DecodeRow(*line, line + 1, out, up, d.stride, d.bpp)) {
                Fail(error, "unrecognized PNG filter");
                return StepResult::Error;
            }
            ++d.row;
        }
        remaining -= chunkRows;
    }

    if (d.row < d.height) return StepResult::More;

    if (!d.streamEnd) {
        uint8_t extra = 0;
        d.stream.next_out = &extra;
        d.stream.avail_out = 1;
        const int ret = inflate(&d.stream, Z_NO_FLUSH);
        if (ret != Z_STREAM_END || d.stream.avail_out != 1) {
            Fail(error, "PNG image data does not inflate to the image size");
            return StepResult::Error;
        }
        d.streamEnd = true;
    }
    return StepResult::Done;
}

bool Decode(std::span<const uint8_t> bytes, Image& image, std::string& error)
{
    StreamDecoder decoder;
    if (!decoder.Start(bytes, image, error)) return false;
    return decoder.Step(static_cast<size_t>(image.height), image, error) == StepResult::Done;
}

bool DecodeSamples(std::span<const uint8_t> bytes, int& width, int& height, std::vector<uint8_t>& samples, std::string& error)
{
    Image image;
    if (!Decode(bytes, image, error)) return false;
    if (image.channels != 1 || image.bitDepth != 8) return Fail(error, "PNG is not an 8-bit gray or palette image");
    width = image.width;
    height = image.height;
    samples = std::move(image.bytes);
    return true;
}

} // namespace obl::png_read
