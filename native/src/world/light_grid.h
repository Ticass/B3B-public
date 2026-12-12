#pragma once

#include "core/text.h"
#include "world/spatial_cell.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace w2b::world
{
    inline constexpr std::size_t gridPaletteSize = 168;

    struct GridEntry
    {
        std::uint16_t color;
        std::uint8_t primary;
        std::uint8_t trace;
    };

    struct LightGrid
    {
        bool hasLightRegions;
        std::uint32_t sun;
        std::array<std::uint16_t, 3> mins, maxs;
        unsigned rowAxis, colAxis;
        std::vector<std::uint16_t> rows;
        std::vector<std::uint8_t> packedRows;
        std::vector<GridEntry> entries;
        // Per entry, how much of its primary light reaches it (T6 GfxLightGridEntry.visibility, 255 = all); empty
        // until traced, and then written as full wherever a primary light is set.
        std::vector<std::uint8_t> visibility;
        std::vector<std::uint8_t> colors; // WaW's gamma-2 RGB bytes, whatever the source encoding
        std::unordered_map<Cell, std::uint32_t, CellHash> points;
        std::string_view colorSource; // how the source stored the colours (the grid report names it)
    };

    // One BO1 compressed grid colour (56 samples of 3 bytes) as WaW's gamma-2 RGB
    // bytes. The decode is BO1's, sub_70D690 (inverse of the compressor sub_6F0850):
    // luminance L = (bits 12-23 / 4095)^2 * 31.875, red and blue = 4L * (bits 6-11,
    // bits 0-5) / 63, green = 2(L - red/4 - blue/4). sub_70E540 hands them to
    // sub_70CF40, whose texel encoder sub_70C4D0 stores 255 * sqrt(min(c * 8/255, 1)):
    // the gamma-2 byte WaW's palette holds.
    void BlackOpsGridToWorldAtWar(std::span<const std::uint8_t, gridPaletteSize> source, std::span<std::uint8_t, gridPaletteSize> out);

    LightGrid ReadLightGrid(const std::filesystem::path& path);
    util::Json WriteLightGrid(const LightGrid& grid, const std::filesystem::path& path,
                            std::span<const std::uint8_t> extraColors, util::Json modelReport);
}
