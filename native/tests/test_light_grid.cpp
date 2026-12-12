// BO1 compressed light-grid colours read into WaW's gamma-2 bytes (world/light_grid.cpp).
#include "world/light_grid.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>

namespace
{
    std::array<std::uint8_t, w2b::world::gridPaletteSize> Decode(const std::array<std::uint8_t, 3> sample)
    {
        std::array<std::uint8_t, w2b::world::gridPaletteSize> source{}, out{};
        for (std::size_t at = 0; at < source.size(); at += 3)
            std::copy(sample.begin(), sample.end(), source.begin() + static_cast<std::ptrdiff_t>(at));
        w2b::world::BlackOpsGridToWorldAtWar(source, out);
        return out;
    }
} // namespace

TEST_CASE("a BO1 grid sample decodes luminance and chroma as sub_70D690 does")
{
    // Kino's first sample: luminance 433 (0.3564 linear), red chroma 15, blue 16;
    // red 0.3394 -> 255 * sqrt(0.3394 * 8/255) = 26.3, green and blue 0.3621 -> 27.2
    const auto out = Decode({208, 19, 27});
    CHECK(out[0] == 26);
    CHECK(out[1] == 27);
    CHECK(out[2] == 27);
    CHECK(out[165] == 26);
}

TEST_CASE("BO1 grid samples past the model-lighting range clamp at white")
{
    const auto out = Decode({0xff, 0xff, 0xff});
    CHECK(out[0] == 255);
    CHECK(out[2] == 255);
}
