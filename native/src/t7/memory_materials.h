#pragma once
// The world's materials and the images they sample, read from a running Black Ops III.

#include "t7/memory_world.h"
#include "t7/xpak.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace w2b::t7
{
    // one image a material samples, under the T6 sampler that takes its role
    struct MaterialImage
    {
        std::string sampler; // colorMap, normalMap
        std::string image;
    };

    struct DumpedMaterial
    {
        std::string name;
        std::string techniqueSet;
        std::vector<MaterialImage> images;
    };

    struct MaterialDump
    {
        std::vector<DumpedMaterial> materials;
        std::string report;
    };

    // reads the materials and writes their colour and normal images to <folder>/images/<image>.dds as
    // DXT1/DXT5 and DXN, the formats T6 loads
    [[nodiscard]] MaterialDump DumpMaterials(const Game& game, const std::set<std::uint64_t>& materials, const XpakArchives& xpaks,
                                             const std::filesystem::path& folder);

    // <material> <sampler> <image>, one line per sampled image
    [[nodiscard]] std::string MaterialImageList(const std::vector<DumpedMaterial>& materials);

    // <material> <BO3 technique set>, one line per material
    [[nodiscard]] std::string MaterialTechniqueList(const std::vector<DumpedMaterial>& materials);
} // namespace w2b::t7
