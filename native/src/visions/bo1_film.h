#pragma once
// BO1's (T5) post-process grade of a vision: bloom_apply_ldr's filmic S-curve, then postfx_color's
// three-zone colour film (BlackOps.exe sub_730700). BO1 runs both every frame; r_filmEnable and
// r_sCurveEnable gate neither pass.

#include "core/text.h"

#include <array>
#include <string>
#include <vector>

namespace w2b::visions::bo1
{
    // r_sCurve*: Hable's filmic curve, A..F (sub_72FD20)
    struct SCurve
    {
        double shoulder = 0, linearStrength = 0, linearAngle = 0, toeStrength = 0, toeNumerator = 0, toeDenominator = 0;
    };

    // one film zone: output channel i = saturate(dot(channels[i].xyz, y) + channels[i].w), where
    // y = lerp(x, 1 - lum, bleach)
    struct FilmZone
    {
        std::array<std::array<double, 4>, 3> channels{};
        double bleach = 0;
    };

    struct Grade
    {
        SCurve curve;
        std::array<FilmZone, 3> zones; // dark, mid, light
        // dark -> mid weight saturate(lum * blend[0] + blend[1]); mid -> light weight saturate(lum * blend[2] + blend[3])
        std::array<double, 4> blend{};
    };

    // the grade of a vision's fields (lower-case keys, as the vision parser gives them); a field the
    // vision leaves out or BO1 cannot read stays at the cleared vision slot's 0 (sub_794A10)
    Grade ReadGrade(const util::Json& fields);

    // the graded display colour of a frame colour: the scene as BO1 stores it, sqrt(L * hdrControl0.x)
    // with hdrControl0.x = exposure / 8 (BlackOps.exe sub_6C22D0); the linker gives the converted world
    // the T6 exposure that binds the same hdrControl0.x
    std::array<double, 3> Apply(const Grade& grade, const std::array<double, 3>& scene);

    // the grade as an HLSL function film(float3 x)
    std::vector<std::string> FilmHlsl(const Grade& grade);
} // namespace w2b::visions::bo1
