// Effect conversion: each source game's element layout onto T6's.
#include "effects/effect.h"
#include "materials/fxmaterials.h"

#include <catch2/catch_test_macros.hpp>

using namespace w2b;
using Json = util::Json;

namespace
{
    Json Range()
    {
        return Json::array({0, 0});
    }

    Json Element(int type, unsigned flags)
    {
        Json e;
        for (const char* name : {"spawnOneShot", "spawnRange", "fadeInRange", "fadeOutRange", "spawnDelayMsec", "lifeSpanMsec", "spawnOffsetRadius",
                                 "spawnOffsetHeight", "initialRotation", "gravity", "reflectionFactor", "emitDist", "emitDistVariance"})
            e[name] = Range();
        e["spawnLooping"] = Json::array({0, 0});
        for (const char* name : {"spawnOrigin", "spawnAngles", "angularVelocity"})
            e[name] = Json::array({Range(), Range(), Range()});
        for (const char* name : {"spawnFrustumCullRadius", "windInfluence", "visualCount", "velIntervalCount", "visStateIntervalCount", "sortOrder", "lightingFrac"})
            e[name] = 0;
        e["velSamples"] = Json::array();
        e["collMins"] = e["collMaxs"] = Json::array({0, 0, 0});
        const Json state{{"color", {10, 20, 30, 255}}, {"rotationDelta", 0}, {"rotationTotal", 0}, {"size", {1, 1}}, {"scale", 1}};
        e["visSamples"] = Json::array({{{"base", state}, {"amplitude", state}}});
        e["visuals"] = Json::array();
        for (const char* name : {"effectOnImpact", "effectOnDeath", "effectEmitted"})
            e[name] = "";
        e["trail"] = nullptr;
        e["elemType"] = type;
        e["flags"] = flags;
        e["atlas"] = {{"behavior", 0}, {"index", 0}, {"fps", 0}, {"loopCount", 0}, {"colIndexBits", 0}, {"rowIndexBits", 0}};
        return e;
    }

    Json BlackOpsElement(int type, unsigned flags)
    {
        auto e = Element(type, flags);
        e["atlas"]["entryCountAndIndexRange"] = 513;
        e["rotationAxis"] = 7;
        e["effectAttached"] = "env/fx_attached";
        e["alphaFadeTimeMsec"] = 100;
        e["maxWindStrength"] = 2;
        e["spawnIntervalAtMaxWind"] = 3;
        e["lifespanAtMaxWind"] = 4;
        e["u"] = Json::array({1, 2});
        e["spawnSound"] = "";
        e["billboardPivot"] = Json::array({0.5, 0.25});
        return e;
    }

    const effects::SourceFormat& Format(const char* game)
    {
        return effects::FormatOf(Json{{"_type", "waw2bo2_fx"}, {"_game", game}});
    }
}

TEST_CASE("a BO1 element keeps T6's layout, its moved flag bits shifted and its unmatched ones reported", "[effects]")
{
    std::vector<std::string> notes;
    // spawnRelative (1), useCollision (8), spawnRelativeType1 (14), useGaussianCloud (22), hasGravity (26)
    const unsigned flags = (1u << 1) | (1u << 8) | (1u << 14) | (1u << 22) | (1u << 26);
    const auto out = effects::ConvertElement(BlackOpsElement(effects::cloud, flags), Format("T5"), {}, notes, "fx elem 0");
    CHECK(out["elemType"] == effects::cloud);
    CHECK(out["flags"] == ((1u << 1) | (1u << 9) | (1u << 22) | (1u << 26)));
    REQUIRE(notes.size() == 1);
    CHECK(notes[0].starts_with("UNSUPPORTED_FX_FLAG fx elem 0: T5 element flag bits 0x00004000"));
    CHECK(out["atlas"]["entryCountAndIndexRange"] == 513);
    CHECK(out["rotationAxis"] == 7);
    CHECK(out["effectAttached"] == "waw/env/fx_attached");
    CHECK(out["u"] == Json::array({1, 2}));
    CHECK(out["billboardPivot"] == Json::array({0.5, 0.25}));
    CHECK(out["visSamples"][0]["base"]["color"] == Json::array({30, 20, 10, 255})); // BGRA -> RGBA
}

TEST_CASE("BO1 omni lights keep their intensity; WaW's are rescaled to its exposure", "[effects]")
{
    std::vector<std::string> notes;
    const auto blackOps = effects::ConvertElement(BlackOpsElement(effects::omniLight, 0), Format("T5"), {}, notes, "fx");
    CHECK(blackOps["visSamples"][0]["base"]["color"][3] == 255);
    // WaW numbers its types without T6's rotated sprite and line: its omni light is 7
    auto source = Element(7, 0);
    source["atlas"]["entryCount"] = 0;
    const auto worldAtWar = effects::ConvertElement(source, Format("T4"), {}, notes, "fx");
    CHECK(worldAtWar["elemType"] == effects::omniLight);
    CHECK(worldAtWar["visSamples"][0]["base"]["color"][3] == 8);
}

TEST_CASE("a BO1 spot effect material takes a spot-lit BO2 donor", "[effects]")
{
    materials::WawMaterial source;
    source.techniqueSet = "effect_zfeather_spot";
    const std::vector<materials::EffectDonor> donors{{"effect_zfeather", "a", {}, {"zfeather"}, "opaque"},
                                                     {"effect_zfeather_spotlight", "b", {}, {"zfeather", "spotlight"}, "opaque"}};
    const auto [donor, notes] = materials::ChooseEffectDonor(source, donors);
    REQUIRE(donor);
    CHECK(donor->techset == "effect_zfeather_spotlight");
    CHECK(notes.empty());
}

TEST_CASE("a one/one additive effect takes a donor drawn one/one, not one blending by source alpha", "[effects]")
{
    materials::WawMaterial source;
    source.techniqueSet = "particle_cloud_add";
    materials::WawStateBits additive;
    additive.blendOpRgb = "add";
    additive.srcBlendRgb = "one";
    additive.dstBlendRgb = "one";
    additive.depthTest = "less_equal";
    source.stateBits = {additive};
    // the srcalpha/one donor sorts first by name; its shader leaves the texture's alpha to the blend
    const std::vector<materials::EffectDonor> donors{{"particlecloud_9337w7f6", "a", {}, {"particlecloud"}, "srcalpha/one"},
                                                     {"particlecloud_w7046j83", "b", {}, {"particlecloud"}, "add"}};
    const auto [donor, notes] = materials::ChooseEffectDonor(source, donors);
    REQUIRE(donor);
    CHECK(donor->techset == "particlecloud_w7046j83");
    CHECK(notes.empty());
}