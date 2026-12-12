#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace w2b::textures
{
    // An IWI file's header: WaW writes version 6 (28 bytes), BO1 version 13 (48 bytes, with per-mip gloss
    // values). Both keep format, flags and dimensions at the same offsets, and the formats and flags share values.
    struct IwiFileHeader
    {
        unsigned format, flags, width, height, depth;
        std::size_t dataOffset;
    };

    std::optional<IwiFileHeader> ReadIwiFile(std::string_view blob);
    bool IsWaveletIwi(std::string_view blob);
    std::optional<std::string> CompressedIwiToDds(std::string_view blob);

    struct DdsHeader
    {
        unsigned flags, width, height, pitch, mips, caps, caps2;
        // Flags, FourCC, bit count, and RGBA masks.
        std::array<unsigned, 7> pixelFormat;
    };
    std::string PackDdsHeader(const DdsHeader& header);
    // a 2D DXT1, DXT5 or DXN DDS of the mip levels, largest first
    std::string BlockCompressedDds(unsigned format, unsigned width, unsigned height, const std::vector<std::string>& levels);
    // an uncompressed A8R8G8B8 DDS of RGBA8 mip levels, largest first
    std::string RgbaDds(unsigned width, unsigned height, const std::vector<std::vector<std::uint8_t>>& levels);
}
