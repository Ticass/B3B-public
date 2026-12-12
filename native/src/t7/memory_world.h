#pragma once
// The loaded map's world assets, read from a running Black Ops III.

#include "t7/process_memory.h"
#include "t7/world_layout.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace w2b::t7
{
    struct Surface
    {
        std::uint32_t firstVertex;
        std::uint16_t vertexCount;
        std::uint16_t triangleCount;
        std::uint32_t baseIndex;
        std::string material;
        std::uint64_t materialAddress = 0; // the Material in the game's memory
    };

    struct StaticModel
    {
        std::string model;
        std::array<float, 3> origin;
        std::array<float, 9> axis;
        float scale;
        std::uint64_t modelAddress = 0; // the XModel in the game's memory
    };

    struct RenderWorld
    {
        std::string name;
        std::string baseName;
        std::vector<std::array<float, 3>> positions;
        std::vector<layout::VertexData> vertexData;
        std::vector<std::uint16_t> indices;
        std::vector<Surface> surfaces;
        std::vector<StaticModel> staticModels;
    };

    // the running game and the image its asset pools are in
    struct Game
    {
        ProcessMemory memory;
        std::uint64_t image;
    };

    // throws unless one of the process's images holds the asset pool table this layout knows
    [[nodiscard]] Game AttachGame(const std::vector<std::wstring_view>& executables);

    // the first asset of the type's pool: the loaded one for the world types, which hold one each
    [[nodiscard]] std::uint64_t PoolAsset(const Game& game, layout::AssetType type);

    // throws when no map is loaded or the buffers disagree with the surfaces
    [[nodiscard]] RenderWorld ReadRenderWorld(const Game& game);

    [[nodiscard]] std::string ReadEntityString(const Game& game);
} // namespace w2b::t7
