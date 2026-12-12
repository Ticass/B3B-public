#include "textures/lightmap.h"

#include "core/files.h"
#include "textures/pillow_decode.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace w2b::textures
{
    namespace
    {
        using Color = std::array<unsigned, 4>;
        using Linear = std::array<double, 3>;

        struct BaseImage
        {
            unsigned width, height, stride;
            std::string pixels;

            unsigned Get(std::size_t offset, unsigned channel = 0) const
            {
                return static_cast<unsigned char>(pixels[offset * stride + (stride == 1 ? 0 : channel)]);
            }

            double Unit(std::size_t offset, unsigned channel) const { return Get(offset, channel) / 255.0; }
        };

        std::string ReadFile(const files::fs::path& path)
        {
            std::string bytes;
            if (!files::ReadBytes(path, bytes))
                throw std::runtime_error("could not read " + files::Utf8(path));
            return bytes;
        }

        DdsImage ReadPlane(std::string_view bytes, const files::fs::path& path)
        {
            auto image = ReadDds(bytes);
            if (image.faces != 1 || image.depth != 1)
                throw TextureError(files::Utf8(path.filename()) + ": lightmap requires a 2D DDS");
            return image;
        }

        // D3D expands 5- and 6-bit channels by bit replication, as the GPU samples them.
        std::string ExpandR5G6B5(std::string_view packed)
        {
            std::string rgba(packed.size() * 2, '\xff');
            for (std::size_t i = 0; i < packed.size() / 2; ++i)
            {
                const unsigned texel = static_cast<unsigned char>(packed[i * 2]) | static_cast<unsigned char>(packed[i * 2 + 1]) << 8;
                const unsigned r = texel >> 11, g = texel >> 5 & 63, b = texel & 31;
                rgba[i * 4] = static_cast<char>(r << 3 | r >> 2);
                rgba[i * 4 + 1] = static_cast<char>(g << 2 | g >> 4);
                rgba[i * 4 + 2] = static_cast<char>(b << 3 | b >> 2);
            }
            return rgba;
        }

        BaseImage Load(const files::fs::path& path)
        {
            const auto bytes = ReadFile(path);
            const auto source = ReadPlane(bytes, path);
            const auto base = source.payload.substr(0, source.SourceMipSize(0));
            switch (source.format)
            {
            case Format::rgba: return {source.width, source.height, 4, source.ConvertPixels(base)};
            case Format::luminance: return {source.width, source.height, 1, std::string(base)};
            case Format::r5g6b5: return {source.width, source.height, 4, ExpandR5G6B5(base)};
            case Format::dxt1: return {source.width, source.height, 4, DecodeDdsPillow(bytes).pixels};
            default:
                throw TextureError(files::Utf8(path.filename()) + ": unsupported lightmap pixel format " +
                                   std::to_string(static_cast<unsigned>(source.format)));
            }
        }

        // G16R16: red in the low word, green in the high word
        std::vector<std::array<std::uint16_t, 2>> LoadLuminancePairs(const files::fs::path& path, unsigned width, unsigned height)
        {
            const auto bytes = ReadFile(path);
            const auto source = ReadPlane(bytes, path);
            if (source.format != Format::g16r16 || source.width != width || source.height != height)
                throw TextureError(files::Utf8(path.filename()) + ": expected a " + std::to_string(width) + "x" +
                                   std::to_string(height) + " G16R16 secondaryB lightmap");
            const auto base = source.payload.substr(0, source.SourceMipSize(0));
            std::vector<std::array<std::uint16_t, 2>> pairs(static_cast<std::size_t>(width) * height);
            const auto word = [&](std::size_t at) {
                return static_cast<std::uint16_t>(static_cast<unsigned char>(base[at]) | static_cast<unsigned char>(base[at + 1]) << 8);
            };
            for (std::size_t i = 0; i < pairs.size(); ++i)
                pairs[i] = {word(i * 4), word(i * 4 + 2)};
            return pairs;
        }

        std::vector<unsigned char> SunVisibility(const BaseImage& source, unsigned channel, unsigned width, unsigned height)
        {
            if (!source.width || !source.height || source.width % width || source.height % height)
                throw TextureError("primary lightmap is not an integer multiple of the page size");
            const auto fx = source.width / width;
            const auto fy = source.height / height;
            const auto count = static_cast<std::uint64_t>(fx) * fy;
            std::vector<unsigned char> output(static_cast<std::size_t>(width) * height);
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    std::uint64_t total = 0;
                    for (unsigned j = 0; j < fy; ++j)
                    {
                        const auto row = static_cast<std::size_t>(y * fy + j) * source.width;
                        for (unsigned i = 0; i < fx; ++i)
                            total += source.Get(row + x * fx + i, channel);
                    }
                    output[static_cast<std::size_t>(y) * width + x] = static_cast<unsigned char>((total + count / 2) / count);
                }
            return output;
        }

        // BO1's primary is sun visibility in green (ps pimp_shader_layer_lmap_10119978: sunDiffuse and
        // sunSpecular scaled by its .y). The page keeps that channel only, so the rest must be empty.
        void RequireGreenOnly(const BaseImage& primary, const files::fs::path& path)
        {
            for (std::size_t i = 0; i < static_cast<std::size_t>(primary.width) * primary.height; ++i)
                if (primary.Get(i, 0) || primary.Get(i, 2) || primary.Get(i, 3) != 255)
                    throw TextureError(files::Utf8(path.filename()) + ": primary lightmap texel " + std::to_string(i) +
                                       " has red, blue or alpha data; the T6 page keeps its green sun visibility only");
        }

        double FlatWeight(double dx, double dy)
        {
            return 0.6 * std::exp(-(dx * dx + dy * dy)) + 0.4;
        }

        const std::vector<double>& WorldAtWarFlatWeights()
        {
            static const auto weights = []
            {
                std::vector<double> table(65536);
                for (unsigned a = 0; a < 256; ++a)
                    for (unsigned b = 0; b < 256; ++b)
                        table[a * 256 + b] = FlatWeight(a / 255.0 * 4.07999992 - 2.07999992, b / 255.0 * 4.06451607 - 2.06451607);
                return table;
            }();
            return weights;
        }

        unsigned RoundedByte(double value)
        {
            // Python round(x) uses nearest, with ties to even.
            const auto floor = static_cast<unsigned>(value);
            const double fraction = value - floor;
            return std::min(255u, floor + (fraction > 0.5 || (fraction == 0.5 && (floor & 1))));
        }

        // Three bands of 2w x h texels: T6's encoding left, the source game's samples right.
        class Page
        {
        public:
            Page(unsigned width, unsigned height) : width(width), height(height), pixels(static_cast<std::size_t>(width) * height * 24, '\0') {}

            void Left(unsigned band, unsigned x, unsigned y, const Color& color) { Write(Offset(band, x, y), color); }
            void Right(unsigned band, unsigned x, unsigned y, const Color& color) { Write(Offset(band, x, y) + width * 4, color); }

            // T6's lightmap encoding of flat-normal linear light: colour over its peak, the peak's
            // reciprocal in alpha, no directional term, and sun visibility in the third band.
            void Native(unsigned x, unsigned y, const Linear& linear, unsigned sun)
            {
                const auto peak = std::max(1.0, *std::max_element(linear.begin(), linear.end()));
                Left(0, x, y, {RoundedByte(linear[0] / peak * 255.0), RoundedByte(linear[1] / peak * 255.0),
                               RoundedByte(linear[2] / peak * 255.0), std::max(1u, RoundedByte(255.0 / peak))});
                Left(1, x, y, {0, 0, 0, 255});
                Left(2, x, y, {128, 128, 255, sun});
            }

            IwiImage Finish(unsigned index, bool diagnostic)
            {
                if (diagnostic)
                {
                    constexpr std::array<Color, 5> colors{{
                        {255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}, {255, 255, 255, 255}}};
                    const auto w = width * 2, h = height * 3;
                    for (unsigned y = h - std::min(h, 4u); y < h; ++y)
                        for (unsigned x = w - std::min(w, 4u); x < w; ++x)
                            Write((static_cast<std::size_t>(y) * w + x) * 4, colors[index % colors.size()]);
                }
                return RgbaToIwi(width * 2, height * 3, pixels);
            }

        private:
            std::size_t Offset(unsigned band, unsigned x, unsigned y) const
            {
                return ((static_cast<std::size_t>(band) * height + y) * width * 2 + x) * 4;
            }

            void Write(std::size_t offset, const Color& color)
            {
                for (unsigned c = 0; c < color.size(); ++c)
                    pixels[offset + c] = static_cast<char>(color[c]);
            }

            unsigned width, height;
            std::string pixels;
        };

        // WaW: each layer is gamma-2 RGB; alpha carries the light direction.
        void EncodeWorldAtWar(Page& page, const BaseImage& layers, const std::vector<unsigned char>& sun, unsigned width, unsigned height)
        {
            const auto pixels = static_cast<std::size_t>(width) * height;
            const auto& weights = WorldAtWarFlatWeights();
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    const auto top = static_cast<std::size_t>(y) * width + x, bottom = top + pixels;
                    const auto weight = weights[layers.Get(top, 3) * 256 + layers.Get(bottom, 3)];
                    Linear linear;
                    for (unsigned c = 0; c < 3; ++c)
                    {
                        const double light = (layers.Get(top, c) + layers.Get(bottom, c) * weight) / 255.0;
                        linear[c] = light * light;
                    }
                    page.Native(x, y, linear, sun[top]);
                    page.Right(0, x, y, {layers.Get(top, 0), layers.Get(top, 1), layers.Get(top, 2), layers.Get(top, 3)});
                    page.Right(1, x, y, {layers.Get(bottom, 0), layers.Get(bottom, 1), layers.Get(bottom, 2), layers.Get(bottom, 3)});
                    page.Right(2, x, y, {sun[top], sun[top], sun[top], sun[top]});
                }
        }

        // BO1 (ps pimp_shader_layer_lmap_c78a4407): a layer's luminance is its secondaryB word x 31.875;
        // the R5G6B5 secondary holds its red and blue shares, and green the light direction (x 4 - 2).
        Linear BlackOpsLayer(double luminance, double red, double blue)
        {
            const double r = 4.0 * luminance * red, b = 4.0 * luminance * blue;
            return {r, 2.0 * (luminance - r / 4.0 - b / 4.0), b};
        }

        // The right half keeps every sampled bit: each 16-bit luminance is split into high and low
        // bytes, which filter linearly and recombine exactly in the translated program.
        void EncodeBlackOps(Page& page, const BaseImage& layers, const std::vector<std::array<std::uint16_t, 2>>& luminances,
                            const std::vector<unsigned char>& sun, unsigned width, unsigned height)
        {
            const auto pixels = static_cast<std::size_t>(width) * height;
            constexpr double luminanceScale = 31.875;
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    const auto top = static_cast<std::size_t>(y) * width + x, bottom = top + pixels;
                    const auto [first, second] = luminances[top];
                    const auto a = BlackOpsLayer(first / 65535.0 * luminanceScale, layers.Unit(top, 0), layers.Unit(top, 2));
                    const auto b = BlackOpsLayer(second / 65535.0 * luminanceScale, layers.Unit(bottom, 0), layers.Unit(bottom, 2));
                    const auto weight = FlatWeight(layers.Unit(top, 1) * 4.0 - 2.0, layers.Unit(bottom, 1) * 4.0 - 2.0);
                    page.Native(x, y, {a[0] + b[0] * weight, a[1] + b[1] * weight, a[2] + b[2] * weight}, sun[top]);
                    page.Right(0, x, y, {layers.Get(top, 0), layers.Get(top, 1), layers.Get(top, 2), sun[top]});
                    page.Right(1, x, y, {layers.Get(bottom, 0), layers.Get(bottom, 1), layers.Get(bottom, 2), 255});
                    page.Right(2, x, y, {first / 256u, first % 256u, second / 256u, second % 256u});
                }
        }
    }

    IwiImage BuildLightmap(const LightmapSources& sources, unsigned index, bool diagnostic)
    {
        const auto layers = Load(sources.secondary);
        const auto width = layers.width;
        const auto height = layers.height / 2;
        if (!width || !height || layers.height % 2)
            throw TextureError(files::Utf8(sources.secondary.filename()) +
                               ": expected two equal stacked secondary lightmap layers, got " +
                               std::to_string(width) + "x" + std::to_string(layers.height));
        if (width > 32767 || height > 21845)
            throw TextureError("texture dimensions do not fit an IWI header");
        const auto pixels = static_cast<std::size_t>(width) * height;
        if (pixels > (std::numeric_limits<std::uint32_t>::max() - 64u) / 24u)
            throw TextureError("lightmap payload does not fit an IWI file");

        // WaW's primary is luminance; BO1's carries the same visibility in green.
        const unsigned sunChannel = sources.secondaryB ? 1 : 0;
        std::vector<unsigned char> sun(pixels, 255);
        if (sources.primary)
        {
            const auto primary = Load(*sources.primary);
            if (sources.secondaryB)
                RequireGreenOnly(primary, *sources.primary);
            sun = SunVisibility(primary, sunChannel, width, height);
        }
        Page page(width, height);
        if (sources.secondaryB)
            EncodeBlackOps(page, layers, LoadLuminancePairs(*sources.secondaryB, width, height), sun, width, height);
        else
            EncodeWorldAtWar(page, layers, sun, width, height);
        return page.Finish(index, diagnostic);
    }
}
