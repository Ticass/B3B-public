#include "t7/memory_world.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <cstring>
#include <format>
#include <map>
#include <span>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        constexpr std::uint64_t positionStride = 12;
        constexpr std::uint64_t vertexDataStride = sizeof(layout::VertexData);

        struct WorldHeader
        {
            std::uint64_t address;
            std::uint32_t surfaceCount;
            std::uint32_t vertexCount;
            std::uint64_t indexCount;
        };

        WorldHeader ReadHeader(const ProcessMemory& game, std::uint64_t world)
        {
            namespace g = layout::gfx_world;
            WorldHeader header{world, game.One<std::uint32_t>(world + g::surfaceCount), game.One<std::uint32_t>(world + g::vertexCount),
                               game.One<std::uint64_t>(world + g::indexCount)};
            const auto positionBytes = game.One<std::uint32_t>(world + g::positionBytes);
            const auto dataBytes = game.One<std::uint64_t>(world + g::vertexDataBytes);
            if (positionBytes != header.vertexCount * positionStride)
                throw std::runtime_error(std::format("GfxWorld layout mismatch: position buffer is {} bytes for {} vertices", positionBytes, header.vertexCount));
            if (dataBytes != header.vertexCount * vertexDataStride)
                throw std::runtime_error(std::format("GfxWorld layout mismatch: vertex data buffer is {} bytes for {} vertices", dataBytes, header.vertexCount));
            return header;
        }

        class MaterialNames
        {
        public:
            explicit MaterialNames(const ProcessMemory& memory) : game(memory) {}

            const std::string& Name(std::uint64_t material)
            {
                const auto known = names.find(material);
                if (known != names.end())
                    return known->second;
                return names.emplace(material, game.String(game.One<std::uint64_t>(material))).first->second;
            }

        private:
            const ProcessMemory& game;
            std::map<std::uint64_t, std::string> names;
        };

        Surface ReadSurface(std::span<const std::uint8_t> record, MaterialNames& materials)
        {
            namespace s = layout::surface;
            const auto field = [record]<typename T>(std::uint64_t offset, T) {
                T value;
                std::memcpy(&value, record.data() + offset, sizeof(T));
                return value;
            };
            const auto positionOffset = field(s::positionOffset, std::uint32_t{});
            const auto dataOffset = field(s::vertexDataOffset, std::uint32_t{});
            if (positionOffset % positionStride || dataOffset % vertexDataStride || positionOffset / positionStride != dataOffset / vertexDataStride)
                throw std::runtime_error(std::format("GfxSurface layout mismatch: stream offsets {} and {} name different vertices", positionOffset, dataOffset));
            return {static_cast<std::uint32_t>(positionOffset / positionStride), 0, field(s::triangleCount, std::uint16_t{}), field(s::baseIndex, std::uint32_t{}),
                    materials.Name(field(s::material, std::uint64_t{})), field(s::material, std::uint64_t{})};
        }

        // Surfaces sharing a vertex range start at the same vertex; the range ends where the next one starts.
        // GfxSurface's own count (+0x28) is 0 on most surfaces of core_frontend and zm_zod, so it is not used.
        void SetVertexCounts(std::vector<Surface>& surfaces, std::size_t vertexCount)
        {
            std::vector<std::uint32_t> starts;
            for (const auto& surface : surfaces)
                starts.push_back(surface.firstVertex);
            std::ranges::sort(starts);
            starts.push_back(static_cast<std::uint32_t>(vertexCount));
            for (auto& surface : surfaces)
            {
                const auto end = *std::ranges::upper_bound(starts, surface.firstVertex);
                if (end - surface.firstVertex > 0xffff)
                    throw std::runtime_error(std::format("GfxSurface '{}' spans {} vertices, past 16-bit indices", surface.material, end - surface.firstVertex));
                surface.vertexCount = static_cast<std::uint16_t>(end - surface.firstVertex);
            }
        }

        void CheckSurface(const Surface& surface, const RenderWorld& world)
        {
            const auto indexCount = static_cast<std::size_t>(surface.triangleCount) * 3;
            if (surface.firstVertex + static_cast<std::size_t>(surface.vertexCount) > world.positions.size() || surface.baseIndex + indexCount > world.indices.size())
                throw std::runtime_error(std::format("GfxSurface '{}' reaches outside the world buffers", surface.material));
            const auto local = std::span(world.indices).subspan(surface.baseIndex, indexCount);
            if (std::ranges::any_of(local, [&](auto index) { return index >= surface.vertexCount; }))
                throw std::runtime_error(std::format("GfxSurface '{}' has an index past its own vertices", surface.material));
        }

        std::vector<Surface> ReadSurfaces(const ProcessMemory& game, const WorldHeader& header, const RenderWorld& world)
        {
            namespace s = layout::surface;
            const auto records = game.Array<std::uint8_t>(game.One<std::uint64_t>(header.address + layout::gfx_world::surfaces), header.surfaceCount * s::stride);
            MaterialNames materials(game);
            std::vector<Surface> surfaces;
            surfaces.reserve(header.surfaceCount);
            for (std::uint32_t i = 0; i < header.surfaceCount; ++i)
                surfaces.push_back(ReadSurface(std::span(records).subspan(i * s::stride, s::stride), materials));
            SetVertexCounts(surfaces, world.positions.size());
            for (const auto& surface : surfaces)
                CheckSurface(surface, world);
            return surfaces;
        }

        StaticModel ReadStaticModel(const ProcessMemory& game, std::uint64_t record)
        {
            namespace m = layout::static_model;
            const auto model = game.One<std::uint64_t>(record + m::model);
            return {game.String(game.One<std::uint64_t>(model)), game.One<std::array<float, 3>>(record + m::origin),
                    game.One<std::array<float, 9>>(record + m::axis), game.One<float>(record + m::scale), model};
        }

        std::vector<StaticModel> ReadStaticModels(const ProcessMemory& game, std::uint64_t world)
        {
            namespace g = layout::gfx_world;
            const auto count = game.One<std::uint32_t>(world + g::staticModelCount);
            const auto first = game.One<std::uint64_t>(world + g::staticModels);
            std::vector<StaticModel> models;
            models.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i)
                models.push_back(ReadStaticModel(game, first + i * layout::static_model::stride));
            return models;
        }
    } // namespace

    namespace
    {
        std::uint64_t PoolAsset(const ProcessMemory& memory, std::uint64_t image, layout::AssetType type)
        {
            std::uint64_t first = 0;
            const auto entry = image + layout::assetPools + static_cast<std::uint64_t>(type) * layout::poolStride;
            return memory.TryRead(entry, &first, sizeof(first)) ? first : 0;
        }

        // the image's pool table holds BO3's default XModel first: then this image is the game and its layout the one known here
        bool HoldsKnownPools(const ProcessMemory& memory, std::uint64_t image)
        {
            const auto model = PoolAsset(memory, image, layout::AssetType::XModel);
            std::uint64_t name = 0;
            if (!model || !memory.TryRead(model, &name, sizeof(name)) || !name)
                return false;
            std::array<char, 5> text{};
            return memory.TryRead(name, text.data(), text.size()) && std::string_view(text.data()) == layout::defaultXModel;
        }
    } // namespace

    Game AttachGame(const std::vector<std::wstring_view>& executables)
    {
        auto memory = ProcessMemory::Attach(executables);
        const auto images = memory.ImageBases();
        const auto game = std::ranges::find_if(images, [&](auto image) { return HoldsKnownPools(memory, image); });
        if (game == images.end())
            throw std::runtime_error(std::format("{} maps no image with the BO3 asset pool table at +0x{:x} (first XModel '{}'): not the build this layout was read from",
                                                 memory.Executable(), layout::assetPools, layout::defaultXModel));
        return {std::move(memory), *game};
    }

    std::uint64_t PoolAsset(const Game& game, layout::AssetType type)
    {
        return PoolAsset(game.memory, game.image, type);
    }

    RenderWorld ReadRenderWorld(const Game& loaded)
    {
        namespace g = layout::gfx_world;
        const auto& game = loaded.memory;
        const auto address = PoolAsset(loaded, layout::AssetType::GfxWorld);
        RenderWorld world{game.String(game.One<std::uint64_t>(address + g::name)), game.String(game.One<std::uint64_t>(address + g::baseName))};
        if (world.name.empty())
            throw std::runtime_error("no map is loaded: load the map in Black Ops III first");
        const auto header = ReadHeader(game, address);
        world.positions = game.Array<std::array<float, 3>>(game.One<std::uint64_t>(address + g::positions), header.vertexCount);
        world.vertexData = game.Array<layout::VertexData>(game.One<std::uint64_t>(address + g::vertexData), header.vertexCount);
        world.indices = game.Array<std::uint16_t>(game.One<std::uint64_t>(address + g::indices), header.indexCount);
        world.surfaces = ReadSurfaces(game, header, world);
        world.staticModels = ReadStaticModels(game, address);
        return world;
    }

    std::string ReadEntityString(const Game& game)
    {
        const auto address = PoolAsset(game, layout::AssetType::MapEnts);
        return game.memory.String(game.memory.One<std::uint64_t>(address + layout::map_ents::entityString), 1 << 28);
    }
} // namespace w2b::t7
