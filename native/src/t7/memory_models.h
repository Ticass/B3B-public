#pragma once
// The XModels the world's static models place, read from a running Black Ops III: each model's
// highest-detail LOD, its meshes streamed from the xpaks, written in the OAT xmodel/glTF layout
// the bridge reads for source models.

#include "t7/memory_world.h"
#include "t7/xpak.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace w2b::t7
{
    struct ModelVertex
    {
        std::array<float, 3> position, normal;
        std::array<float, 2> uv;
    };

    struct ModelSurface
    {
        std::string material;
        std::vector<ModelVertex> vertices;
        std::vector<std::uint16_t> indices; // local to the surface
    };

    struct DumpedModel
    {
        std::string name;
        std::vector<ModelSurface> surfaces;
    };

    struct ModelDump
    {
        std::vector<DumpedModel> models;
        std::set<std::uint64_t> materials; // the Materials the models' surfaces draw with
        std::string report;
    };

    // every distinct XModel the world's static models place
    [[nodiscard]] ModelDump ReadStaticModelMeshes(const Game& game, const RenderWorld& world, const XpakArchives& xpaks);

    // <folder>/xmodel/<name>.json and <folder>/model_export/<name>_lod0.gltf
    void WriteModelFiles(const DumpedModel& model, const std::filesystem::path& folder);
} // namespace w2b::t7
