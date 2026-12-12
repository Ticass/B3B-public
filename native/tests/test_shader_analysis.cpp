// Shader listing analysis (shaders/runtime_analysis.cpp).
#include "shaders/runtime_analysis.h"

#include <catch2/catch_test_macros.hpp>

using namespace w2b::shaders::runtime;

TEST_CASE("a register's read components follow each op's channels")
{
    // mul reads per written channel, dp3 three components, rcp one
    CHECK(ReadComponents("vs_3_0\nmul r0.xy, c4, v0\n", "c4") == std::set<char>{'x', 'y'});
    CHECK(ReadComponents("vs_3_0\nmul r0.xy, c4.zwxy, v0\n", "c4") == std::set<char>{'z', 'w'});
    CHECK(ReadComponents("vs_3_0\ndp3 r0.x, c4, v0\n", "c4") == std::set<char>{'x', 'y', 'z'});
    CHECK(ReadComponents("vs_3_0\nrcp r0.x, c4.w\n", "c4") == std::set<char>{'w'});
    CHECK(ReadComponents("vs_3_0\nmov r0, c5\n", "c4").empty());
}

TEST_CASE("a register named where reads are not followed counts as fully read")
{
    CHECK(ReadComponents("ps_3_0\ntexkill c4\n", "c4") == std::set<char>{'x', 'y', 'z', 'w'});
}

TEST_CASE("outputs are tainted through the components that carry a source")
{
    const std::string listing = "vs_3_0\n"
                                "mul r0.xy, c4, v0\n"
                                "mov o0.x, r0.y\n"
                                "mov o0.y, r0.z\n";
    CHECK(TaintedOutputs(listing, {"c4"}) == std::set<std::pair<std::string, char>>{{"o0", 'x'}});
}
