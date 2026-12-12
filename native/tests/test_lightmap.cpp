// BO1 lightmap pages: R5G6B5 layers, G16R16 luminances and DXT1 sun visibility (textures/lightmap.cpp).
#include "textures/lightmap.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
    namespace fs = std::filesystem;

    void Put32(std::string& bytes, std::size_t at, std::uint32_t value)
    {
        for (unsigned i = 0; i < 4; ++i)
            bytes[at + i] = static_cast<char>(value >> (i * 8) & 255);
    }

    // an uncompressed DDS with the given RGB masks, or a FourCC one when masks are empty
    std::string Dds(unsigned width, unsigned height, unsigned bits, std::array<std::uint32_t, 3> masks, std::string_view fourCc,
                    std::string_view payload)
    {
        std::string bytes(128, '\0');
        bytes.replace(0, 4, "DDS ");
        Put32(bytes, 4, 124);
        Put32(bytes, 12, height);
        Put32(bytes, 16, width);
        Put32(bytes, 28, 1);
        Put32(bytes, 76, 32);
        Put32(bytes, 80, fourCc.empty() ? 0x40 : 0x4);
        if (!fourCc.empty())
            bytes.replace(84, 4, fourCc);
        Put32(bytes, 88, bits);
        for (unsigned c = 0; c < 3; ++c)
            Put32(bytes, 92 + c * 4, masks[c]);
        Put32(bytes, 108, 0x1000);
        return bytes + std::string(payload);
    }

    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / "w2b_lightmap_tests";

        Fixture() { fs::create_directories(root); }
        ~Fixture() { fs::remove_all(root); }

        fs::path Write(const std::string& name, const std::string& bytes) const
        {
            const auto path = root / name;
            std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            return path;
        }

        // a 1x1 page: top layer red with green 32, bottom layer blue with green 32
        w2b::textures::LightmapSources Sources(std::uint16_t primaryColor) const
        {
            const std::string layers{"\x00\xfc\x1f\x04", 4}; // 0xfc00, 0x041f
            const std::string luminances{"\x34\x12\xcd\xab", 4};
            std::string block(8, '\0');
            block[0] = block[2] = static_cast<char>(primaryColor & 255);
            block[1] = block[3] = static_cast<char>(primaryColor >> 8);
            return {Write("secondary.dds", Dds(1, 2, 16, {0xf800, 0x07e0, 0x001f}, {}, layers)),
                    Write("primary.dds", Dds(4, 4, 0, {}, "DXT1", block)),
                    Write("secondaryb.dds", Dds(1, 1, 32, {0x0000ffff, 0xffff0000, 0}, {}, luminances))};
        }
    };

    std::array<unsigned, 4> Texel(const w2b::textures::IwiImage& page, unsigned x, unsigned y)
    {
        const auto& h = page.header;
        const auto at = page.bytes.size() - std::size_t(h.width) * h.height * 4 + (std::size_t(y) * h.width + x) * 4;
        std::array<unsigned, 4> color{};
        for (unsigned c = 0; c < 4; ++c)
            color[c] = static_cast<unsigned char>(page.bytes[at + c]);
        return color;
    }
} // namespace

TEST_CASE("a BO1 lightmap page keeps every sampled bit on its source half")
{
    const Fixture fixture;
    const auto page = w2b::textures::BuildLightmap(fixture.Sources(0x07e0), 0, false);
    REQUIRE(page.header.width == 2);
    REQUIRE(page.header.height == 3);
    CHECK(Texel(page, 1, 0) == std::array<unsigned, 4>{255, 130, 0, 255});
    CHECK(Texel(page, 1, 1) == std::array<unsigned, 4>{0, 130, 255, 255});
    CHECK(Texel(page, 1, 2) == std::array<unsigned, 4>{0x12, 0x34, 0xab, 0xcd});
}

TEST_CASE("a BO1 lightmap page encodes its flat-normal light for T6 donors")
{
    const Fixture fixture;
    const auto page = w2b::textures::BuildLightmap(fixture.Sources(0x07e0), 0, false);
    const auto light = Texel(page, 0, 0);
    // red from the top layer only, blue from the bottom one, no green: both layers are pure chroma
    CHECK(light[0] > 0);
    CHECK(light[1] == 0);
    CHECK(light[2] > 0);
    CHECK(Texel(page, 0, 2) == std::array<unsigned, 4>{128, 128, 255, 255});
}

TEST_CASE("a BO1 primary lightmap with data outside green is refused")
{
    const Fixture fixture;
    CHECK_THROWS(w2b::textures::BuildLightmap(fixture.Sources(0xffe0), 0, false));
}
