#pragma once
// Writes a BO3 world read from memory in the converter's world interchange
// files, the ones the T4/T5 unlinker dumpers write (see world/render_world.cpp).

#include "t7/memory_world.h"

#include <filesystem>
#include <string>

namespace w2b::t7
{
    // <folder>/waw2bo2/<world name>.gfx.bin; static models are listed in the report, not written
    // brushModels: the clip map's cmodel count, which the render world's brush model table must match
    void WriteRenderWorld(const std::filesystem::path& file, const RenderWorld& world, std::uint32_t brushModels);

    // T7 10:10:10 normal (bits 0-29, each component biased by 512 over 511)
    [[nodiscard]] std::array<float, 3> UnpackNormal(std::uint32_t packed);

    // the source-world vertex normal encoding ReadVertices decodes: bytes biased by 127, scale byte 63 = 1/127
    [[nodiscard]] std::uint32_t PackWorldNormal(const std::array<float, 3>& normal);
} // namespace w2b::t7
