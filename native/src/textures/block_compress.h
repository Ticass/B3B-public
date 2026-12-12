#pragma once

#include "textures/iwi.h"

#include <span>

namespace w2b::textures
{
    // one mip level of RGBA8 pixels as DXT1, DXT5 or DXN blocks
    std::string EncodeBlocks(std::span<const std::uint8_t> rgba, unsigned width, unsigned height, Format format);

    IwiImage EncodeMenuTexture(std::span<const std::uint8_t> rgba, unsigned width, unsigned height, Format format);
}
