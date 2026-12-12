// BO1's vision grade: the S-curve and the three-zone film (visions/bo1_film.h)
#include "shaders/d3d.h"
#include "visions/bo1_film.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{
    using w2b::util::Json;
    using namespace w2b::visions;

    // a film that leaves colours as they are: BO1's reference white, no hue turn, full saturation
    Json NeutralFilm()
    {
        return Json{{"r_filmcolortemp", "6500 6500 6500"}, {"r_filmhue", "0 0 0"},          {"r_filmsaturation", "1 1 1"},
                    {"r_filmdarktint", "1 1 1"},           {"r_filmmidtint", "1 1 1"},       {"r_filmlighttint", "1 1 1"},
                    {"r_filmcontrast", "1 1 1"},           {"r_filmbleach", "0 0 0"},        {"r_filmmidstart", "0.2"},
                    {"r_filmmidend", "0.5"},               {"r_filmdarkfeather", "0.5"},     {"r_filmlightfeather", "0.5"},
                    {"r_scurveshoulderstrength", "0.15"},  {"r_scurvelinearstrength", "0.5"}, {"r_scurvelinearangle", "0.1"},
                    {"r_scurvetoestrength", "0.2"},        {"r_scurvetoenumerator", "0.02"}, {"r_scurvetoedenominator", "0.3"}};
    }
}

TEST_CASE("a BO1 S-curve maps the stored white to white and darkens the shadows", "[visions]")
{
    const auto grade = bo1::ReadGrade(NeutralFilm());
    const auto white = bo1::Apply(grade, {1, 1, 1});
    for (const double c : white)
        CHECK(c == Catch::Approx(1).margin(0.01));
    // the stored 0.1 is 8 * 0.1^2 linear: the toe puts it under 0.1
    CHECK(bo1::Apply(grade, {0.1, 0.1, 0.1})[1] < 0.1);
}

TEST_CASE("a BO1 film without saturation draws grey", "[visions]")
{
    auto fields = NeutralFilm();
    fields["r_filmsaturation"] = "0 0 0";
    const auto out = bo1::Apply(bo1::ReadGrade(fields), {0.9, 0.3, 0.1});
    CHECK(out[0] == Catch::Approx(out[1]).margin(0.01));
    CHECK(out[1] == Catch::Approx(out[2]).margin(0.01));
}

TEST_CASE("a BO1 film field BO1 cannot read stays at the cleared slot's zero", "[visions]")
{
    auto fields = NeutralFilm();
    // sub_794880 wants three floats for a vec3: one is malformed, so the contrast is 0 and the film is flat grey
    fields["r_filmcontrast"] = "1.25";
    const auto out = bo1::Apply(bo1::ReadGrade(fields), {0.9, 0.3, 0.1});
    for (const double c : out)
        CHECK(c == Catch::Approx(0.5));
}

TEST_CASE("a BO1 colour temperature under the reference white warms the frame", "[visions]")
{
    auto fields = NeutralFilm();
    fields["r_filmcolortemp"] = "4000 4000 4000";
    const auto out = bo1::Apply(bo1::ReadGrade(fields), {0.6, 0.6, 0.6});
    CHECK(out[0] > out[2]);
}

TEST_CASE("a BO1 grade compiles as the overlay's film function", "[visions]")
{
    auto lines = bo1::FilmHlsl(bo1::ReadGrade(NeutralFilm()));
    std::string source;
    for (const auto& line : lines)
        source += line + "\n";
    source += "float4 main(float4 pos : SV_Position) : SV_Target0 { return float4(film(pos.xyz / 1000.0), 1.0); }\n";
    CHECK_FALSE(w2b::shaders::CompileHlsl(source, "ps_5_0").empty());
}
