// The source game seam (core/source_game.cpp) and the material names it brings.
#include "assets/resolver.h"
#include "core/asset_paths.h"
#include "core/source_game.h"
#include "extract/cache.h"

#include <catch2/catch_test_macros.hpp>

#include <fstream>

using namespace w2b;
namespace fs = std::filesystem;

namespace
{
    // an install folder holding the given files, empty
    fs::path FakeInstall(const char* name, std::initializer_list<const char*> files)
    {
        const auto root = fs::temp_directory_path() / "w2b_source_game_tests" / name;
        fs::remove_all(root);
        for (const auto* file : files)
        {
            fs::create_directories((root / file).parent_path());
            std::ofstream(root / file);
        }
        return root;
    }
} // namespace

TEST_CASE("the source game is detected from its executable")
{
    CHECK(&source_game::Detect(FakeInstall("waw", {"CoDWaW.exe"})) == &source_game::WorldAtWar());
    CHECK(&source_game::Detect(FakeInstall("bo1", {"BlackOps.exe"})) == &source_game::BlackOps());
    CHECK(source_game::Installed(FakeInstall("none", {"t6zm.exe"})) == nullptr);
    CHECK_THROWS(source_game::Detect(FakeInstall("none", {})));
}

TEST_CASE("a zone is found in the first of the game's zone folders holding it")
{
    const auto install = FakeInstall("bo1_zones", {"BlackOps.exe", "zone/Common/common_zombie.ff", "zone/English/en_zombie_theater.ff"});
    const auto& game = source_game::BlackOps();
    CHECK(source_game::FindZone(game, install, "common_zombie") == install / "zone/Common/common_zombie.ff");
    CHECK(source_game::FindZone(game, install, "en_zombie_theater") == install / "zone/English/en_zombie_theater.ff");
    CHECK(source_game::FindZone(game, install, "patch").empty());
}

TEST_CASE("stock zones rank map zones first and localized zones last")
{
    const auto& game = source_game::BlackOps();
    CHECK(source_game::ZoneRank(game, "zombie_theater") == 0);
    CHECK(source_game::ZoneRank(game, "common_zombie") == 1);
    CHECK(source_game::ZoneRank(game, "en_zombie_theater") == 2);
    CHECK(source_game::ZoneRank(source_game::WorldAtWar(), "nazi_zombie_factory") == 0);
}

TEST_CASE("a map zone is dumped with the game's own sound asset types")
{
    CHECK(extract::MapAssets(source_game::WorldAtWar()).find(",sound,loadedsound,") != std::string::npos);
    CHECK(extract::MapAssets(source_game::BlackOps()).find(",soundbank,soundpatch,") != std::string::npos);
    CHECK(extract::MapAssets(source_game::BlackOps()).find("loadedsound") == std::string::npos);
}

TEST_CASE("a generated blend material is known by its layer ids alone")
{
    // BO1 lists every source material of the blend, ':'-separated
    const std::string blend = "*0n_103(wc/eb_art_trim_wood_plain:wc/decal_grime_drip)";
    CHECK(assets::MaterialId(blend) == "*0n_103");
    CHECK(assets::MaterialId("wc/eb_art_trim_wood_plain") == "wc/eb_art_trim_wood_plain");
    CHECK(assets::MaterialPath(blend) == fs::path("materials/generated/_0n_103.json"));
    CHECK(assets::SourcePath({"material", blend}) == fs::path("materials/generated/_0n_103.json"));
}
