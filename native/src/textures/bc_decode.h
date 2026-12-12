#pragma once
// RGBA8 from the DXGI-format mip levels Black Ops III keeps in memory (GfxImage pixels): T6 loads only
// DXT1/3/5, DXN and uncompressed IWIs (OAT IwiTypes.h, IWI version 27), so BC4 and BC7 are decoded and
// re-encoded. bcdec (vendor/bcdec, native/licenses/bcdec.txt) decodes the blocks.

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace w2b::textures
{
    // the byte size of one mip level; none for a format this decoder does not read
    [[nodiscard]] std::optional<std::size_t> DxgiLevelSize(std::uint32_t dxgi, unsigned width, unsigned height);

    // width * height RGBA8 pixels, rows top to bottom; R8 and BC4 replicate red into RGB, R8G8 and BC5 leave blue 0
    [[nodiscard]] std::vector<std::uint8_t> DecodeDxgiLevel(std::uint32_t dxgi, unsigned width, unsigned height, std::span<const std::uint8_t> level);
}
