#pragma once

#include "core/source_game.h"
#include "core/text.h"

#include <filesystem>
#include <vector>

namespace w2b::world
{
    struct RenderWorld;

    struct ProbeRequest
    {
        std::filesystem::path source, project; // the T4 .reflectionprobes.json dump, the project root
        std::vector<std::filesystem::path> imageRoots;
        bool compensated = true;
        source_game::ProbeMips mips = source_game::ProbeMips::MipZeroOnly;
    };

    // the map's reflection probes for the world's surfaces and models; returns the probe report
    util::Json StageProbes(const ProbeRequest& request, const RenderWorld& world);
}
