// BC endpoint selection and indices compatible with Pillow's BcnEncode.c.
// Pillow copyright and license are in native/licenses/Pillow.txt.
#include "textures/block_compress.h"

#include "core/parallel.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace w2b::textures
{
    namespace
    {
        using Block = std::array<const std::uint8_t*, 16>;
        using Color = std::array<int, 3>;

        unsigned PackColor(const std::uint8_t* pixel)
        {
            return (static_cast<unsigned>(pixel[0] >> 3) << 11) |
                   (static_cast<unsigned>(pixel[1] >> 2) << 5) | (pixel[2] >> 3);
        }

        Color UnpackColor(unsigned value)
        {
            const int red = static_cast<int>((value >> 11) << 3);
            const int green = static_cast<int>(((value >> 5) & 63) << 2);
            const int blue = static_cast<int>((value & 31) << 3);
            return {red | (red >> 5), green | (green >> 6), blue | (blue >> 5)};
        }

        void WriteIndices(char* output, std::uint64_t indices, unsigned count)
        {
            for (unsigned i = 0; i < count; ++i)
                output[i] = static_cast<char>((indices >> (8 * i)) & 255);
        }

        void ColorBlock(const Block& pixels, char* output)
        {
            const auto [min, max] = std::ranges::minmax_element(pixels, {}, PackColor);
            const auto low = PackColor(*min), high = PackColor(*max);
            WriteIndices(output, high | (low << 16), 4);
            const auto from = UnpackColor(low), to = UnpackColor(high);
            Color differences{};
            for (std::size_t c = 0; c < from.size(); ++c)
                differences[c] = std::abs(from[c] - to[c]);
            const int channels = static_cast<int>(std::ranges::count_if(differences, [](int value) { return value > 0; }));
            std::uint32_t indices = 0;
            if (channels != 0)
                for (unsigned i = 0; i < pixels.size(); ++i)
                {
                    float distance = 0;
                    for (std::size_t c = 0; c < from.size(); ++c)
                        if (differences[c] != 0)
                            distance += static_cast<float>(std::abs(pixels[i][c] - from[c])) / static_cast<float>(differences[c]);
                    distance *= static_cast<float>(6 / channels);
                    const unsigned index = distance < 1 ? 1 : distance < 3 ? 3 : distance < 5 ? 2 : 0;
                    indices |= index << (2 * i);
                }
            WriteIndices(output + 4, indices, 4);
        }

        unsigned AlphaIndex(unsigned alpha, unsigned low, unsigned high)
        {
            if (alpha == 0)
                return 6;
            if (alpha == 255)
                return 7;
            const auto distance = high == low ? 0.0f : static_cast<float>(alpha - low) / static_cast<float>(high - low) * 10.0f;
            return distance < 3 ? 2 : distance < 5 ? 3 : distance < 7 ? 4 : 5;
        }

        // one BC4-style block of a channel: DXT5's alpha (3), DXN's red (0) and green (1)
        void ChannelBlock(const Block& pixels, unsigned channel, char* output)
        {
            const auto [min, max] = std::ranges::minmax_element(pixels, {}, [channel](const std::uint8_t* pixel) { return pixel[channel]; });
            const auto low = (*min)[channel], high = (*max)[channel];
            output[0] = static_cast<char>(low);
            output[1] = static_cast<char>(high);
            std::uint64_t indices = 0;
            for (unsigned i = 0; i < pixels.size(); ++i)
                indices |= static_cast<std::uint64_t>(AlphaIndex(pixels[i][channel], low, high)) << (i * 3);
            WriteIndices(output + 2, indices, 6);
        }

        void EncodeBlock(const Block& block, Format format, char* output)
        {
            switch (format)
            {
            case Format::dxt1: ColorBlock(block, output); return;
            case Format::dxt5: ChannelBlock(block, 3, output); ColorBlock(block, output + 8); return;
            case Format::dxn: ChannelBlock(block, 0, output); ChannelBlock(block, 1, output + 8); return;
            default: throw TextureError("block encoding supports DXT1, DXT5 and DXN only");
            }
        }
    }

    std::string EncodeBlocks(std::span<const std::uint8_t> rgba, unsigned width, unsigned height, Format format)
    {
        if (width == 0 || height == 0 || rgba.size() != static_cast<std::size_t>(width) * height * 4)
            throw TextureError("block encoding needs a complete RGBA canvas");
        const unsigned blockBytes = format == Format::dxt1 ? 8 : 16;
        const auto widthBlocks = (width + 3) / 4;
        const auto heightBlocks = (height + 3) / 4;
        std::string payload(static_cast<std::size_t>(widthBlocks) * heightBlocks * blockBytes, '\0');
        parallel::For(heightBlocks, [&](std::size_t row)
        {
            auto* output = payload.data() + row * widthBlocks * blockBytes;
            for (unsigned col = 0; col < widthBlocks; ++col, output += blockBytes)
            {
                // a level narrower than a block repeats its last column and row
                Block block;
                for (unsigned y = 0; y < 4; ++y)
                    for (unsigned x = 0; x < 4; ++x)
                        block[y * 4 + x] = rgba.data() + (std::min<std::size_t>(4 * row + y, height - 1) * width + std::min(4 * col + x, width - 1)) * 4;
                EncodeBlock(block, format, output);
            }
        }, 4);
        return payload;
    }

    IwiImage EncodeMenuTexture(std::span<const std::uint8_t> rgba, unsigned width, unsigned height, Format format)
    {
        if (format != Format::dxt1 && format != Format::dxt5)
            throw TextureError("Menu textures must use DXT1 or DXT5.");
        if (width == 0 || height == 0 || width % 4 != 0 || height % 4 != 0 ||
            rgba.size() != static_cast<std::size_t>(width) * height * 4)
            throw TextureError("Menu textures require a complete RGBA canvas sized in 4-pixel blocks.");
        const auto bytes = static_cast<std::size_t>(width / 4) * (height / 4) * (format == Format::dxt5 ? 16 : 8);
        if (bytes + 64 >= 16 * 1024 * 1024)
            throw TextureError("Each menu texture must be smaller than 16 MiB.");
        return BlockCompressedToIwi(width, height, format, EncodeBlocks(rgba, width, height, format));
    }
}
