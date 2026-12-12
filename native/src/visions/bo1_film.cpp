// BO1's vision grade (see bo1_film.h). Every constant and step is read from BlackOps.exe.
#include "bo1_film.h"

#include "visions.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace w2b::visions::bo1
{
    namespace
    {
        using Mat = std::array<std::array<double, 3>, 3>;
        using Vec = std::array<double, 3>;

        // row-vector matrices, as BO1 multiplies them (sub_4F8A20)
        constexpr Mat RGB_TO_XYZ{{{0.412400007, 0.212599993, 0.0193000007}, {0.357600003, 0.715200007, 0.119199999}, {0.180500001, 0.0722000003, 0.950500011}}}; // 0xB7E280
        constexpr Mat XYZ_TO_CONE{{{0.895099998, -0.750199974, 0.0388999991}, {0.266400009, 1.71350002, -0.0684999973}, {-0.161400005, 0.0366999991, 1.02960002}}}; // 0xB7E2C0
        constexpr Mat CONE_TO_XYZ{{{0.986993015, 0.432305008, -0.00852899998}, {-0.147054002, 0.518360019, 0.0400430001}, {0.159962997, 0.0492909998, 0.968487024}}}; // 0xB7E300
        constexpr Mat XYZ_TO_RGB{{{3.24071002, -0.96925801, 0.055635199}, {-1.53726006, 1.87599003, -0.203996003}, {-0.498571008, 0.041555699, 1.05707002}}}; // 0xB7E340
        // sub_5453E0: hue turns about the grey axis in this basis
        constexpr Mat RGB_TO_HUE{{{0.816496551, 0, 0.534510851}, {-0.408248276, 0.70710665, 1.05551159}, {-0.408248276, -0.707106769, 0.142048225}}};
        constexpr Mat HUE_TO_RGB{{{0.846788526, -0.377956212, -0.377956241}, {-0.372928053, 0.334178686, -1.08003473}, {0.577350199, 0.577350199, 0.577350199}}};
        constexpr double REFERENCE_KELVIN = 6500; // 0xA32AF0
        constexpr double CURVE_WHITE = 8;         // sub_72FD20
        constexpr double FEATHER_EPSILON = 0.000061035156; // sub_72FE40: keeps a zone's ramp from being empty
        // postfx_color (ps pimp_shader_postfx_45a4d549) and sub_567570 weigh luminance 1:2:1
        constexpr Vec FILM_LUMA{0.25, 0.5, 0.25};

        Mat Multiply(const Mat& a, const Mat& b)
        {
            Mat out{};
            for (size_t i = 0; i < 3; i++)
                for (size_t j = 0; j < 3; j++)
                    for (size_t k = 0; k < 3; k++)
                        out[i][j] += a[i][k] * b[k][j];
            return out;
        }

        // sub_5D21D0 and sub_5453E0 round their 3x3 to 1/1024
        Mat Quantize(Mat m)
        {
            for (auto& row : m)
                for (auto& v : row)
                    v = std::floor(v * 1024 + 0.5) / 1024;
            return m;
        }

        // sub_860080: the CIE chromaticity (x, y, z) of a colour temperature
        Vec Chromaticity(const double kelvin)
        {
            const double t = std::clamp(kelvin, 1650., 25000.), t2 = t * t, t3 = t2 * t;
            double x = 0;
            if (t < 4000)
                x = 877.6956 / t - (266123900.0 / t3 + 234358.0 / t2) + 0.17991;
            else if (t < 7000)
                x = 99.11 / t - 4607000000.0 / t3 + 2967800.0 / t2 + 0.244063;
            else
                x = 247.48 / t - 2006400000.0 / t3 + 1901800.0 / t2 + 0.23704;
            const double x2 = x * x, x3 = x2 * x;
            double y = 0;
            if (t >= 4000)
                y = x * 2.87 - x2 * 3.0 - 0.275;
            else if (x > 0.50338 || t <= 2222)
                y = x * 2.18555832 - (x3 * 1.1063814 + x2 * 1.3481102) - 0.20219683;
            else
                y = x * 2.09137015 - (x2 * 1.37418593 + x3 * 0.9549476) - 0.16748867;
            return {x, y, 1 - x - y};
        }

        // sub_5D21D0: white balance from REFERENCE_KELVIN to the zone's temperature in cone space
        Mat ColorTemperature(const double kelvin)
        {
            const auto source = Chromaticity(kelvin), reference = Chromaticity(REFERENCE_KELVIN);
            Mat scale{};
            for (size_t j = 0; j < 3; j++)
            {
                double s = 0, r = 0;
                for (size_t i = 0; i < 3; i++)
                    s += source[i] * XYZ_TO_CONE[i][j], r += reference[i] * XYZ_TO_CONE[i][j];
                scale[j][j] = s / r;
            }
            return Quantize(Multiply(Multiply(RGB_TO_XYZ, Multiply(Multiply(XYZ_TO_CONE, scale), CONE_TO_XYZ)), XYZ_TO_RGB));
        }

        // sub_5453E0: hue in degrees (0xA2992C)
        Mat Hue(const double degrees)
        {
            const double a = degrees * static_cast<float>(std::numbers::pi / 180);
            const Mat turn{{{std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}}};
            return Quantize(Multiply(Multiply(RGB_TO_HUE, turn), HUE_TO_RGB));
        }

        // sub_567570
        Mat Saturation(const double s)
        {
            Mat m{};
            for (size_t i = 0; i < 3; i++)
                for (size_t j = 0; j < 3; j++)
                    m[i][j] = FILM_LUMA[i] * (1 - s) + (i == j ? s : 0);
            return m;
        }

        // the floats BO1's vision parser stores: sub_794880 reads "%f" or "%f %f %f"
        Vec Field3(const util::Json& fields, const char* key)
        {
            const auto it = fields.find(key);
            const auto values = it == fields.end() ? std::vector<double>{} : ScanFloats(it->get<std::string>(), 3);
            return values.empty() ? Vec{} : Vec{values[0], values[1], values[2]};
        }

        double Field(const util::Json& fields, const char* key)
        {
            const auto it = fields.find(key);
            const auto values = it == fields.end() ? std::vector<double>{} : ScanFloats(it->get<std::string>(), 1);
            return values.empty() ? 0 : values[0];
        }

        double Curve(const SCurve& c, const double x)
        {
            return (x * (c.shoulder * x + c.linearAngle * c.linearStrength) + c.toeStrength * c.toeNumerator) /
                       (x * (c.shoulder * x + c.linearStrength) + c.toeStrength * c.toeDenominator) -
                   c.toeNumerator / c.toeDenominator;
        }

        double Saturate(const double v)
        {
            return std::clamp(v, 0., 1.);
        }

        std::string F(const double v)
        {
            return util::FloatRepr(v);
        }

        std::string F4(const std::array<double, 4>& v)
        {
            return "float4(" + F(v[0]) + ", " + F(v[1]) + ", " + F(v[2]) + ", " + F(v[3]) + ")";
        }
    }

    Grade ReadGrade(const util::Json& fields)
    {
        Grade grade;
        grade.curve = {Field(fields, "r_scurveshoulderstrength"), Field(fields, "r_scurvelinearstrength"), Field(fields, "r_scurvelinearangle"),
                       Field(fields, "r_scurvetoestrength"),      Field(fields, "r_scurvetoenumerator"),   Field(fields, "r_scurvetoedenominator")};
        const auto kelvin = Field3(fields, "r_filmcolortemp"), hue = Field3(fields, "r_filmhue"), saturation = Field3(fields, "r_filmsaturation");
        const auto contrast = Field3(fields, "r_filmcontrast"), bleach = Field3(fields, "r_filmbleach");
        const std::array<Vec, 3> tints{Field3(fields, "r_filmdarktint"), Field3(fields, "r_filmmidtint"), Field3(fields, "r_filmlighttint")};
        // sub_72FE40: colour temperature, then hue, then saturation; each output channel scaled by its tint and the
        // contrast, about 0.5
        for (size_t z = 0; z < 3; z++)
        {
            const auto m = Multiply(Multiply(ColorTemperature(kelvin[z]), Hue(hue[z])), Saturation(saturation[z]));
            auto& zone = grade.zones[z];
            zone.bleach = bleach[z];
            for (size_t c = 0; c < 3; c++)
            {
                const double k = tints[z][c] * contrast[z];
                zone.channels[c] = {m[0][c] * k, m[1][c] * k, m[2][c] * k, (1 - contrast[z]) * 0.5};
            }
        }
        const double midStart = Field(fields, "r_filmmidstart");
        const double midEnd = std::max(midStart, Field(fields, "r_filmmidend"));
        double darkEdge = midStart - Field(fields, "r_filmdarkfeather") * midStart;
        double lightEdge = (1 - midEnd) * Field(fields, "r_filmlightfeather") + midEnd;
        if (darkEdge == midStart)
            darkEdge -= FEATHER_EPSILON;
        if (lightEdge == midEnd)
            lightEdge += FEATHER_EPSILON;
        const double dark = 1 / (midStart - darkEdge), light = 1 / (lightEdge - midEnd);
        grade.blend = {dark, -dark * darkEdge, light, -light * midEnd};
        return grade;
    }

    std::array<double, 3> Apply(const Grade& grade, const std::array<double, 3>& scene)
    {
        // bloom_apply_ldr (ps pimp_shader_hdr_f611902e): 8 c^2 of the stored c, the curve normalised to CURVE_WHITE
        const double norm = 1 / Curve(grade.curve, CURVE_WHITE);
        Vec x{};
        for (size_t i = 0; i < 3; i++)
            x[i] = Saturate(Curve(grade.curve, CURVE_WHITE * scene[i] * scene[i]) * norm);
        double lum = 0;
        for (size_t i = 0; i < 3; i++)
            lum += x[i] * FILM_LUMA[i];
        std::array<Vec, 3> zones{};
        for (size_t z = 0; z < 3; z++)
            for (size_t c = 0; c < 3; c++)
            {
                const auto& row = grade.zones[z].channels[c];
                double v = row[3];
                for (size_t i = 0; i < 3; i++)
                    v += row[i] * (x[i] + grade.zones[z].bleach * (1 - lum - x[i]));
                zones[z][c] = Saturate(v);
            }
        const double toMid = Saturate(lum * grade.blend[0] + grade.blend[1]), toLight = Saturate(lum * grade.blend[2] + grade.blend[3]);
        Vec out{};
        for (size_t c = 0; c < 3; c++)
        {
            const double darkMid = zones[0][c] + toMid * (zones[1][c] - zones[0][c]);
            out[c] = darkMid + toLight * (zones[2][c] - darkMid);
        }
        return out;
    }

    std::vector<std::string> FilmHlsl(const Grade& grade)
    {
        const auto& c = grade.curve;
        const double norm = 1 / Curve(c, CURVE_WHITE);
        if (!std::isfinite(norm))
            throw std::runtime_error("BO1 vision S-curve has no finite value at white (r_sCurve* fields)");
        std::vector<std::string> lines{
            "float3 film_zone(float3 x, float lum, float bleach, float4 r, float4 g, float4 b)", "{",
            "    float4 y = float4(lerp(x, 1.0 - lum, bleach), 1.0);", "    return saturate(float3(dot(y, r), dot(y, g), dot(y, b)));", "}", "",
            "float3 film(float3 s)", "{", "    float3 h = " + F(CURVE_WHITE) + " * s * s;",
            "    float3 x = saturate(((h * (" + F(c.shoulder) + " * h + " + F(c.linearAngle * c.linearStrength) + ") + " + F(c.toeStrength * c.toeNumerator) +
                ") / (h * (" + F(c.shoulder) + " * h + " + F(c.linearStrength) + ") + " + F(c.toeStrength * c.toeDenominator) + ") - " +
                F(c.toeNumerator / c.toeDenominator) + ") * " + F(norm) + ");",
            "    float lum = dot(x, float3(" + F(FILM_LUMA[0]) + ", " + F(FILM_LUMA[1]) + ", " + F(FILM_LUMA[2]) + "));"};
        const char* names[] = {"dark", "mid", "light"};
        for (size_t z = 0; z < 3; z++)
        {
            const auto& zone = grade.zones[z];
            lines.push_back("    float3 " + std::string(names[z]) + " = film_zone(x, lum, " + F(zone.bleach) + ", " + F4(zone.channels[0]) + ", " +
                            F4(zone.channels[1]) + ", " + F4(zone.channels[2]) + ");");
        }
        lines.push_back("    float2 t = saturate(lum * float2(" + F(grade.blend[0]) + ", " + F(grade.blend[2]) + ") + float2(" + F(grade.blend[1]) + ", " +
                        F(grade.blend[3]) + "));");
        lines.emplace_back("    return lerp(lerp(dark, mid, t.x), light, t.y);");
        lines.emplace_back("}");
        return lines;
    }
} // namespace w2b::visions::bo1
