#include "textures/bc_decode.h"

#include "textures/dds.h"

#include <algorithm>
#include <array>
#include <format>

#define BCDEC_IMPLEMENTATION
#pragma warning(push, 0) // vendored code: its narrowing conversions are by design
#include "bcdec.h"
#pragma warning(pop)

namespace w2b::textures
{
    namespace
    {
        // the DXGI_FORMAT values of t7 GfxImage +0xF0 measured over zm_zod's image pool
        enum class Dxgi : std::uint32_t
        {
            rgba8 = 28, rgba8Srgb = 29, rg8 = 49, r8 = 61,
            bc1 = 71, bc1Srgb = 72, bc2 = 74, bc2Srgb = 75, bc3 = 77, bc3Srgb = 78,
            bc4 = 80, bc5 = 83, bc7 = 98, bc7Srgb = 99,
        };

        enum class Layout { block8, block16, pixel1, pixel2, pixel4 };

        std::optional<Layout> LayoutOf(std::uint32_t dxgi)
        {
            switch (static_cast<Dxgi>(dxgi))
            {
            case Dxgi::bc1: case Dxgi::bc1Srgb: case Dxgi::bc4: return Layout::block8;
            case Dxgi::bc2: case Dxgi::bc2Srgb: case Dxgi::bc3: case Dxgi::bc3Srgb: case Dxgi::bc5: case Dxgi::bc7: case Dxgi::bc7Srgb: return Layout::block16;
            case Dxgi::r8: return Layout::pixel1;
            case Dxgi::rg8: return Layout::pixel2;
            case Dxgi::rgba8: case Dxgi::rgba8Srgb: return Layout::pixel4;
            }
            return std::nullopt;
        }

        // one 4x4 block decoded into RGBA8 rows of 16 bytes
        void DecodeBlock(Dxgi format, const std::uint8_t* block, std::array<std::uint8_t, 64>& rgba)
        {
            std::array<std::uint8_t, 32> channels{};
            switch (format)
            {
            case Dxgi::bc1: case Dxgi::bc1Srgb: bcdec_bc1(block, rgba.data(), 16); return;
            case Dxgi::bc2: case Dxgi::bc2Srgb: bcdec_bc2(block, rgba.data(), 16); return;
            case Dxgi::bc3: case Dxgi::bc3Srgb: bcdec_bc3(block, rgba.data(), 16); return;
            case Dxgi::bc7: case Dxgi::bc7Srgb: bcdec_bc7(block, rgba.data(), 16); return;
            case Dxgi::bc4:
                bcdec_bc4(block, channels.data(), 4);
                for (std::size_t i = 0; i < 16; ++i)
                    rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = channels[i], rgba[i * 4 + 3] = 255;
                return;
            case Dxgi::bc5:
                bcdec_bc5(block, channels.data(), 8);
                for (std::size_t i = 0; i < 16; ++i)
                    rgba[i * 4] = channels[i * 2], rgba[i * 4 + 1] = channels[i * 2 + 1], rgba[i * 4 + 2] = 0, rgba[i * 4 + 3] = 255;
                return;
            default:
                throw TextureError(std::format("DXGI format {} is not block compressed", static_cast<std::uint32_t>(format)));
            }
        }

        std::vector<std::uint8_t> DecodeBlocks(Dxgi format, unsigned width, unsigned height, std::span<const std::uint8_t> level, unsigned blockBytes)
        {
            std::vector<std::uint8_t> rgba(std::size_t(width) * height * 4);
            const unsigned columns = (width + 3) / 4, rows = (height + 3) / 4;
            std::array<std::uint8_t, 64> block{};
            for (unsigned row = 0; row < rows; ++row)
                for (unsigned column = 0; column < columns; ++column)
                {
                    DecodeBlock(format, level.data() + (std::size_t(row) * columns + column) * blockBytes, block);
                    for (unsigned y = 0; y < 4 && row * 4 + y < height; ++y)
                        for (unsigned x = 0; x < 4 && column * 4 + x < width; ++x)
                            std::copy_n(block.data() + (y * 4 + x) * 4, 4, rgba.data() + ((std::size_t(row) * 4 + y) * width + column * 4 + x) * 4);
                }
            return rgba;
        }

        std::vector<std::uint8_t> DecodePixels(unsigned width, unsigned height, std::span<const std::uint8_t> level, unsigned pixelBytes)
        {
            std::vector<std::uint8_t> rgba(std::size_t(width) * height * 4);
            for (std::size_t i = 0; i < std::size_t(width) * height; ++i)
            {
                const auto* pixel = level.data() + i * pixelBytes;
                auto* out = rgba.data() + i * 4;
                out[0] = pixel[0];
                out[1] = pixelBytes == 1 ? pixel[0] : pixel[1];
                out[2] = pixelBytes == 1 ? pixel[0] : pixelBytes == 2 ? 0 : pixel[2];
                out[3] = pixelBytes == 4 ? pixel[3] : 255;
            }
            return rgba;
        }
    } // namespace

    std::optional<std::size_t> DxgiLevelSize(std::uint32_t dxgi, unsigned width, unsigned height)
    {
        const auto layout = LayoutOf(dxgi);
        if (!layout)
            return std::nullopt;
        const auto blocks = std::size_t((width + 3) / 4) * ((height + 3) / 4);
        const auto pixels = std::size_t(width) * height;
        switch (*layout)
        {
        case Layout::block8: return blocks * 8;
        case Layout::block16: return blocks * 16;
        case Layout::pixel1: return pixels;
        case Layout::pixel2: return pixels * 2;
        case Layout::pixel4: return pixels * 4;
        }
        return std::nullopt;
    }

    std::vector<std::uint8_t> DecodeDxgiLevel(std::uint32_t dxgi, unsigned width, unsigned height, std::span<const std::uint8_t> level)
    {
        const auto size = DxgiLevelSize(dxgi, width, height);
        if (!size)
            throw TextureError(std::format("DXGI format {} is not decoded", dxgi));
        if (level.size() < *size)
            throw TextureError(std::format("DXGI format {} level {}x{} needs {} bytes, has {}", dxgi, width, height, *size, level.size()));
        switch (*LayoutOf(dxgi))
        {
        case Layout::block8: return DecodeBlocks(static_cast<Dxgi>(dxgi), width, height, level, 8);
        case Layout::block16: return DecodeBlocks(static_cast<Dxgi>(dxgi), width, height, level, 16);
        case Layout::pixel1: return DecodePixels(width, height, level, 1);
        case Layout::pixel2: return DecodePixels(width, height, level, 2);
        case Layout::pixel4: return DecodePixels(width, height, level, 4);
        }
        return {};
    }
}
