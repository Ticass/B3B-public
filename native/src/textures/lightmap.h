#pragma once

#include "textures/iwi.h"

#include <filesystem>
#include <optional>

namespace w2b::textures
{
    // One source lightmap page as the map's zone ships it.
    struct LightmapSources
    {
        std::filesystem::path secondary;                  // two stacked layers
        std::optional<std::filesystem::path> primary;     // sun visibility
        std::optional<std::filesystem::path> secondaryB;  // BO1 only: the layers' G16R16 luminances
    };

    // The page as T6 binds it: three bands, the T6 encoding on the left half and the source game's
    // samples on the right half, which translated source programs read (shaders/runtime_contracts.cpp).
    IwiImage BuildLightmap(const LightmapSources& sources, unsigned index, bool diagnostic);
}
