#include "t7/memory_materials.h"

#include "core/parallel.h"
#include "textures/bc_decode.h"
#include "textures/block_compress.h"
#include "textures/iwi_file.h"
#include "t7/xpak.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        struct ImageSource
        {
            std::uint64_t address;
            std::string name;
            layout::TextureSemantic semantic;
        };

        // T6's sampler for each image role the converted material keeps
        std::optional<std::string> SamplerFor(layout::TextureSemantic semantic)
        {
            switch (semantic)
            {
            case layout::TextureSemantic::color: return "colorMap";
            case layout::TextureSemantic::normal: return "normalMap";
            default: return std::nullopt;
            }
        }

        std::string ImageName(const ProcessMemory& game, std::uint64_t image)
        {
            return game.String(game.One<std::uint64_t>(image + layout::image::name));
        }

        // built-in images ($white_diffuse, $gray_32_one_channel) stay the converted material's own
        bool IsBuiltIn(const std::string& image)
        {
            return image.empty() || image.front() == '$';
        }

        DumpedMaterial ReadMaterial(const ProcessMemory& game, std::uint64_t material, std::map<std::string, ImageSource>& images)
        {
            namespace m = layout::material;
            namespace t = layout::material_texture;
            DumpedMaterial dumped{game.String(game.One<std::uint64_t>(material + m::name)),
                                  game.String(game.One<std::uint64_t>(game.One<std::uint64_t>(material + m::techniqueSet)))};
            const auto count = game.One<std::uint8_t>(material + m::textureCount);
            const auto table = game.One<std::uint64_t>(material + m::textures);
            for (std::uint8_t i = 0; i < count; ++i)
            {
                const auto entry = table + i * t::stride;
                const auto semantic = static_cast<layout::TextureSemantic>(game.One<std::uint8_t>(entry + t::semantic));
                const auto sampler = SamplerFor(semantic);
                const auto image = game.One<std::uint64_t>(entry + t::image);
                if (!sampler || !image)
                    continue;
                auto name = ImageName(game, image);
                if (IsBuiltIn(name))
                    continue;
                images.try_emplace(name, ImageSource{image, name, semantic});
                dumped.images.push_back({*sampler, std::move(name)});
            }
            return dumped;
        }

        struct ImageLevels
        {
            unsigned width, height;
            std::vector<std::vector<std::uint8_t>> rgba; // each mip level, largest first
        };

        struct PixelSource
        {
            unsigned width, height;
            std::vector<std::uint8_t> bytes; // mip levels, largest first
        };

        // the largest streamed part: the game's resident copy is decommitted once on the GPU
        std::optional<PixelSource> StreamedPixels(const ProcessMemory& game, std::uint64_t image, const XpakArchives& xpaks)
        {
            namespace p = layout::streamed_part;
            std::optional<PixelSource> largest;
            StreamedPart best;
            for (std::uint64_t i = 0; i < layout::image::streamedPartCount; ++i)
            {
                const auto part = image + layout::image::streamedParts + i * p::stride;
                const StreamedPart streamed{game.One<std::uint64_t>(part + p::key), game.One<std::uint64_t>(part + p::offset), game.One<std::uint64_t>(part + p::size)};
                const unsigned width = game.One<std::uint16_t>(part + p::width), height = game.One<std::uint16_t>(part + p::height);
                if (!streamed.key || !streamed.size || (largest && width <= largest->width))
                    continue;
                largest = PixelSource{width, height, {}};
                best = streamed;
            }
            if (largest)
                largest->bytes = xpaks.Read(best);
            return largest;
        }

        PixelSource ResidentPixels(const ProcessMemory& game, std::uint64_t image)
        {
            namespace i = layout::image;
            const auto pixels = game.One<std::uint64_t>(image + i::pixels);
            if (!pixels)
                throw std::runtime_error("no streamed parts and no resident pixels");
            return {game.One<std::uint16_t>(image + i::width), game.One<std::uint16_t>(image + i::height),
                    game.Array<std::uint8_t>(pixels, game.One<std::uint32_t>(image + i::pixelBytes))};
        }

        // the next mip level: each pixel the average of the 2x2 above it
        std::vector<std::uint8_t> HalveLevel(const std::vector<std::uint8_t>& rgba, unsigned width, unsigned height)
        {
            const auto w = std::max(1u, width / 2), h = std::max(1u, height / 2);
            std::vector<std::uint8_t> half(std::size_t(w) * h * 4);
            for (unsigned y = 0; y < h; ++y)
                for (unsigned x = 0; x < w; ++x)
                    for (unsigned c = 0; c < 4; ++c)
                    {
                        unsigned sum = 0;
                        for (unsigned dy = 0; dy < 2; ++dy)
                            for (unsigned dx = 0; dx < 2; ++dx)
                                sum += rgba[(std::size_t(std::min(y * 2 + dy, height - 1)) * width + std::min(x * 2 + dx, width - 1)) * 4 + c];
                        half[(std::size_t(y) * w + x) * 4 + c] = static_cast<std::uint8_t>((sum + 2) / 4);
                    }
            return half;
        }

        // every level the source holds, then the rest of the chain down to 1x1 filtered from the last
        ImageLevels DecodeImage(const ProcessMemory& game, const ImageSource& source, const XpakArchives& xpaks)
        {
            const auto format = game.One<std::uint32_t>(source.address + layout::image::format);
            auto pixels = StreamedPixels(game, source.address, xpaks);
            if (!pixels)
                pixels = ResidentPixels(game, source.address);
            if (!pixels->width || !pixels->height)
                throw std::runtime_error("no size");
            ImageLevels levels{pixels->width, pixels->height, {}};
            std::size_t offset = 0;
            bool filtering = false;
            for (unsigned level = 0;; ++level)
            {
                const auto w = std::max(1u, pixels->width >> level), h = std::max(1u, pixels->height >> level);
                const auto size = textures::DxgiLevelSize(format, w, h);
                if (!size)
                    throw std::runtime_error(std::format("DXGI format {} is not decoded", format));
                filtering = filtering || offset + *size > pixels->bytes.size();
                if (!filtering)
                {
                    levels.rgba.push_back(textures::DecodeDxgiLevel(format, w, h, std::span(pixels->bytes).subspan(offset, *size)));
                    offset += *size;
                }
                else if (level == 0)
                    throw std::runtime_error(std::format("{} bytes hold no {}x{} level of DXGI format {}", pixels->bytes.size(), w, h, format));
                else
                    levels.rgba.push_back(HalveLevel(levels.rgba.back(), std::max(1u, pixels->width >> (level - 1)), std::max(1u, pixels->height >> (level - 1))));
                if (w == 1 && h == 1)
                    return levels;
            }
        }

        bool HasAlpha(const std::vector<std::uint8_t>& rgba)
        {
            for (std::size_t i = 3; i < rgba.size(); i += 4)
                if (rgba[i] != 255)
                    return true;
            return false;
        }

        // T6 colour maps are DXT1, or DXT5 with alpha; normal maps DXN (stock BO2 *_n IWIs are format 14)
        std::string EncodeDds(const ImageLevels& levels, layout::TextureSemantic semantic)
        {
            // D3D creates a block-compressed texture only whole 4x4 blocks wide and high (E_INVALIDARG at load
            // for zm_zod's 128x1 refraction ramps): those stay uncompressed
            if (levels.width % 4 || levels.height % 4)
                return textures::RgbaDds(levels.width, levels.height, levels.rgba);
            const auto format = semantic == layout::TextureSemantic::normal ? textures::Format::dxn
                                : HasAlpha(levels.rgba.front())         ? textures::Format::dxt5
                                                                        : textures::Format::dxt1;
            std::vector<std::string> blocks;
            for (std::size_t level = 0; level < levels.rgba.size(); ++level)
                blocks.push_back(textures::EncodeBlocks(levels.rgba[level], std::max(1u, levels.width >> level), std::max(1u, levels.height >> level), format));
            return textures::BlockCompressedDds(static_cast<unsigned>(format), levels.width, levels.height, blocks);
        }

        void WriteFile(const std::filesystem::path& file, const std::string& bytes)
        {
            std::filesystem::create_directories(file.parent_path());
            std::ofstream out(file, std::ios::binary);
            if (!out || !out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
                throw std::runtime_error("could not write " + file.string());
        }
    } // namespace

    MaterialDump DumpMaterials(const Game& loaded, const std::set<std::uint64_t>& addresses, const XpakArchives& xpaks, const std::filesystem::path& folder)
    {
        const auto& game = loaded.memory;
        MaterialDump dump;
        std::map<std::string, ImageSource> images;
        for (const auto address : addresses)
            dump.materials.push_back(ReadMaterial(game, address, images));
        std::ranges::sort(dump.materials, {}, &DumpedMaterial::name);

        const std::vector<ImageSource> sources = [&] {
            std::vector<ImageSource> list;
            for (const auto& [_, source] : images)
                list.push_back(source);
            return list;
        }();
        std::mutex lock;
        std::vector<std::string> failures;
        parallel::For(sources.size(), [&](std::size_t index)
        {
            const auto& source = sources[index];
            try
            {
                WriteFile(folder / "images" / (source.name + ".dds"), EncodeDds(DecodeImage(game, source, xpaks), source.semantic));
            }
            catch (const std::exception& error)
            {
                const std::scoped_lock guard(lock);
                failures.push_back(std::format("{} (GfxImage 0x{:x}): {}", source.name, source.address, error.what()));
            }
        });
        std::ranges::sort(failures);
        dump.report = std::format("{} materials (world and model), {} colour/normal images written as DDS (DXT1/DXT5, DXN)\n", dump.materials.size(), sources.size() - failures.size());
        dump.report += "APPROXIMATED BO3 images: BC7/BC4 re-encoded to DXT by the converter's block encoder; sRGB data kept as stored\n";
        dump.report += "UNSUPPORTED_MATERIAL_TEXTURES BO3 gloss, reveal, thickness and other maps are not converted: materials keep colour and normal maps\n";
        for (const auto& failure : failures)
            dump.report += "UNSUPPORTED_IMAGE " + failure + "\n";
        return dump;
    }

    std::string MaterialImageList(const std::vector<DumpedMaterial>& materials)
    {
        std::string text;
        for (const auto& material : materials)
            for (const auto& image : material.images)
                text += material.name + ' ' + image.sampler + ' ' + image.image + '\n';
        return text;
    }

    std::string MaterialTechniqueList(const std::vector<DumpedMaterial>& materials)
    {
        std::string text;
        for (const auto& material : materials)
            text += material.name + ' ' + material.techniqueSet + '\n';
        return text;
    }
} // namespace w2b::t7
