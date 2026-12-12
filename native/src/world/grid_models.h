#pragma once

#include "world/light_grid.h"
#include "world/world_trace.h"

#include <optional>

namespace w2b::world
{
    struct ModelGridSamples
    {
        std::vector<std::uint8_t> palette;
        util::Json summary;
    };

    // T4's lookup leaves out the corners it cannot trace to (GfxLightGridEntry.needsTrace); T6's blends every corner.
    // A point hidden from the space around it (inside a wall, most often black) takes what T4's lookup gives there.
    // Returns the palettes of the changed points, in the index order that starts at `firstColor`.
    std::vector<std::uint8_t> FillHiddenPoints(LightGrid& grid, const WorldTracer& tracer, std::size_t firstColor, util::Json& summary);

    // A primary light as seen from the grid: the sun by the direction toward it, any other light by its origin.
    struct LightSource
    {
        Vec3 origin;
        std::optional<Vec3> towardSun;
    };

    std::vector<LightSource> ReadLightSources(const util::Json& lights);

    // T6 scales an entry's primary light by GfxLightGridEntry.visibility / 255 and blends it over the eight corners
    // around a model (t6zm sub_757600, the sun when the dominant light is 1 and a corner's primary is 1 or 255).
    // T4's and T5's GfxLightGridEntry carry no such value (T5: colorsIndex, primaryLightIndex, needsTrace). Each entry
    // gets the share of points around it that see its light, so the light fades in across cells instead of switching
    // fully on wherever a corner names it.
    void TracePrimaryVisibility(LightGrid& grid, const WorldTracer& tracer, std::span<const LightSource> lights);

    ModelGridSamples SampleModelLighting(const LightGrid& grid, util::Json& placements, const WorldTracer& tracer,
                                        const util::Json& lights, bool compensated);
}
