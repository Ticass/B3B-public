#include "core/files.h"
#include "world/primary_lights.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

namespace fs = std::filesystem;
using w2b::util::Json;

namespace
{
    struct Fixture
    {
        fs::path root = fs::temp_directory_path() / "w2b_primary_light_tests";

        Fixture() { fs::create_directories(root); }
        ~Fixture() { fs::remove_all(root); }

        Json Stage(const Json& light) const
        {
            w2b::files::WriteText(root / "source.json", Json{{"lights", Json::array({light})}}.dump());
            w2b::world::StagePrimaryLights(root / "source.json", root / "staged.json", true);
            return Json::parse(w2b::files::ReadText(root / "staged.json")).at("lights").at(0);
        }
    };

    Json Spot()
    {
        return {{"type", 2}, {"radius", 400.0}, {"exponent", 0}, {"cosHalfFovInner", 0.9}, {"cosHalfFovOuter", 0.8},
                {"color", Json::array({1.0, 1.0, 1.0})}, {"defName", "white_light"}};
    }
}

TEST_CASE("a spot light is staged with WaW's cone in falloff and aAbB")
{
    const Fixture fixture;
    const auto staged = fixture.Stage(Spot());
    CHECK(staged.at("aAbB") == Json::array({0.9, 0.8, 1e30, 0.0}));
    CHECK(staged.at("falloff") == Json::array({1.0, 400.0, 1.0, 0.0}));
    CHECK(staged.at("roundness") == 0.5);
}

TEST_CASE("a WaW light's gamma colour is staged linear")
{
    const Fixture fixture;
    auto light = Spot();
    light["color"] = Json::array({0.5, 2.0, 3.0});
    CHECK(fixture.Stage(light).at("color") == Json::array({0.25, 4.0, 9.0}));
}

TEST_CASE("a light that carries diffuseColor keeps its linear colour")
{
    const Fixture fixture;
    auto light = Spot();
    light["color"] = Json::array({0.5, 2.0, 3.0});
    light["diffuseColor"] = Json::array({0.5, 2.0, 3.0, 1.0});
    CHECK(fixture.Stage(light).at("color") == Json::array({0.5, 2.0, 3.0}));
}
