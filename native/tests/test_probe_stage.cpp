// Reflection probe cubes staged as the source game's GPU holds them (world/probe_stage.cpp).
#include "core/files.h"
#include "world/probe_stage.h"
#include "world/render_world.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

using namespace w2b;
namespace fs = std::filesystem;

namespace
{
    constexpr std::uint32_t cubeSize = 8;
    constexpr std::size_t headerSize = 64;
    // a DXT1 face's 4x4, 2x2 and 1x1 mips, one 8-byte block each, for all six faces
    constexpr std::size_t smallMipBytes = 6 * 3 * 8;

    void Put(std::string& out, const std::uint32_t value)
    {
        out.append(reinterpret_cast<const char*>(&value), sizeof(value));
    }

    // an 8x8 DXT1 cube with its full mip chain, every block the same non-zero bytes
    void WriteCube(const fs::path& path)
    {
        std::string dds = "DDS ";
        const std::array<std::uint32_t, 31> header{124, 0x000A1007, cubeSize, cubeSize, 32, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                                    32, 4, 0x31545844, 0, 0, 0, 0, 0, 0x401008, 0xFE00, 0, 0, 0};
        for (const auto value : header)
            Put(dds, value);
        dds.append(6 * (32 + 8 + 8 + 8), '\x55');
        files::WriteBytes(path, dds);
    }

    std::string StageCube(const fs::path& root, const source_game::ProbeMips mips)
    {
        fs::remove_all(root);
        fs::create_directories(root / "dds");
        fs::create_directories(root / "project" / "images");
        fs::create_directories(root / "project" / "BSP");
        WriteCube(root / "dds" / "_reflection_probe1.dds");
        files::WriteText(root / "probes.json", R"({"probes": [{"origin": [0, 0, 0], "image": ""},
            {"origin": [0, 0, 64], "image": "*reflection_probe1"}], "cells": []})");
        const world::ProbeRequest request{root / "probes.json", root / "project", {root / "dds"}, true, mips};
        const auto report = world::StageProbes(request, world::RenderWorld{});
        REQUIRE(report.at("errors").empty());
        std::string bytes;
        REQUIRE(files::ReadBytes(root / "project" / "images" / "reflection_probe1.iwi", bytes));
        REQUIRE(bytes.size() > headerSize + smallMipBytes);
        return bytes.substr(headerSize, smallMipBytes);
    }

    bool AllZero(const std::string& bytes)
    {
        return std::ranges::all_of(bytes, [](const char byte) { return byte == 0; });
    }
} // namespace

TEST_CASE("a probe cube keeps its smaller mips only where the source game uploads them")
{
    const auto root = fs::temp_directory_path() / "w2b_probe_stage_tests";
    CHECK(AllZero(StageCube(root, source_game::ProbeMips::MipZeroOnly)));
    CHECK_FALSE(AllZero(StageCube(root, source_game::ProbeMips::FullChain)));
    CHECK(source_game::WorldAtWar().probeMips == source_game::ProbeMips::MipZeroOnly);
    CHECK(source_game::BlackOps().probeMips == source_game::ProbeMips::FullChain);
    fs::remove_all(root);
}
