#include "effects/effect.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>

namespace w2b::effects
{
    namespace
    {
        using util::Json;

        // WaW: T6 inserts one bit between the run mode and useCollision.
        const SourceFormat WORLD_AT_WAR{"T4", {0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 4, 0xdf0000fe, 0x00001f00, 0, "", true, false};
        // BO1: T6's element types; bits 1-7, 19-26, 28, 30-31 stay, useCollision..blocksSight (8-12) move up one, and
        // spawnRelativeType1/2/4 (14-16) have no T6 counterpart. Omni-light intensities share BO2's range (measured
        // over 944 BO1 and 1574 BO2 samples), so they are not rescaled.
        const SourceFormat BLACK_OPS{"T5", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 5, 0xd7f800fe, 0x00001f00, 0x0001c000,
                                     "efx spawnRelativeType1/2/4", false, true};

        unsigned ConvertFlags(unsigned flags, const SourceFormat& format, std::vector<std::string>& notes, const std::string& location)
        {
            if (const auto dropped = flags & format.droppedFlags)
                notes.push_back(std::format("UNSUPPORTED_FX_FLAG {}: {} element flag bits 0x{:08x} ({}) dropped", location, format.game, dropped,
                                            format.dropped));
            if (const auto unknown = flags & ~(format.keptFlags | format.shiftedFlags | format.droppedFlags))
                notes.push_back(std::format("{}: unknown {} element flag bits 0x{:08x} dropped", location, format.game, unknown));
            return (flags & format.keptFlags) | ((flags & format.shiftedFlags) << 1);
        }

        Json ConvertState(const Json& source, bool light, bool scaleLight)
        {
            auto state = source;
            auto& color = state.at("color");
            std::swap(color.at(0), color.at(2)); // BGRA -> RGBA
            if (const auto alpha = color.at(3).get<int>(); light && scaleLight && alpha)
            {
                // Converted light intensities use WaW's effective exposure.
                const auto scaled = std::nearbyint(alpha / 32.0);
                color[3] = std::max(1, static_cast<int>(scaled));
            }
            return state;
        }

        std::string LookupMaterial(const MaterialNames& materials, const std::string& name)
        {
            const auto found = materials.find(name);
            return found == materials.end() ? name : found->second;
        }

        std::string Prefix(std::string_view prefix, const std::string& name)
        {
            return name.empty() ? name : std::string(prefix) + name;
        }

        Json ConvertVisual(const Json& source, const MaterialNames& materials, int type,
                           std::vector<std::string>& notes, const std::string& location)
        {
            if (const auto entries = source.find("materials"); entries != source.end())
            {
                auto names = Json::array();
                for (const auto& entry : *entries)
                    names.push_back(entry.is_null() || entry == "" ? "" :
                                    LookupMaterial(materials, entry.get<std::string>()));
                return {{"materials", std::move(names)}};
            }
            if (const auto entry = source.find("material"); entry != source.end())
            {
                const auto name = entry->get<std::string>();
                const auto variant = name + "#trail";
                return {{"material", LookupMaterial(materials, type == trail && materials.contains(variant) ? variant : name)}};
            }
            if (const auto effect = source.find("effect"); effect != source.end())
                return {{"effect", effect->is_null() ? "" : Prefix(outputPrefix, effect->get<std::string>())}};
            if (const auto alias = source.value("sound", Json{}); alias.is_string() && alias != "")
            {
                const auto name = alias.get<std::string>();
                notes.push_back("UNSUPPORTED_SOUND " + name + " (" + location +
                                " sound element): WaW sound aliases are not converted yet (silent)");
                return {{"sound", Prefix(outputPrefix, name)}};
            }
            if (const auto modelName = source.value("model", Json{}); modelName.is_string() && modelName != "")
                return {{"model", Prefix(modelPrefix, modelName.get<std::string>())}};
            return source;
        }

        // T6's added element fields, from a source that has them (BO1's FxElemDef layout is T6's)
        void CopyT6Fields(const Json& source, Json& result, std::vector<std::string>& notes, const std::string& location)
        {
            for (const std::string_view name : {"rotationAxis", "alphaFadeTimeMsec", "maxWindStrength", "spawnIntervalAtMaxWind", "lifespanAtMaxWind",
                                                "u", "billboardPivot"})
                result[name] = source.at(name);
            result["effectAttached"] = Prefix(outputPrefix, source.at("effectAttached").get<std::string>());
            const auto sound = source.at("spawnSound").get<std::string>();
            if (!sound.empty())
                notes.push_back("UNSUPPORTED_SOUND " + sound + " (" + location + " spawn sound): source sound aliases are not converted yet (silent)");
            result["spawnSound"] = Prefix(outputPrefix, sound);
        }

        // T6's added element fields for a source without them: what an efx that never sets them compiles to
        void DefaultT6Fields(int type, Json& result)
        {
            result["rotationAxis"] = 0;
            result["effectAttached"] = "";
            for (const std::string_view name : {"alphaFadeTimeMsec", "maxWindStrength", "spawnIntervalAtMaxWind", "lifespanAtMaxWind"})
                result[name] = 0;
            constexpr auto trim = std::bit_cast<std::uint32_t>(1.0f);
            result["u"] = type == cloud ? Json{1024, 0} : Json{trim, trim};
            result["spawnSound"] = "";
            result["billboardPivot"] = {0.0, 0.0};
        }
    }

    const SourceFormat& FormatOf(const util::Json& source)
    {
        if (source.value("_type", std::string()) == "waw2bo2_fx")
            for (const auto* format : {&WORLD_AT_WAR, &BLACK_OPS})
                if (source.value("_game", std::string()) == format->game)
                    return *format;
        const auto name = source.value("name", Json{});
        throw EffectError((name.is_string() ? name.get<std::string>() : "None") + ": not a T4 or T5 waw2bo2_fx dump");
    }

    util::Json ConvertElement(const util::Json& source, const SourceFormat& format, const MaterialNames& materials,
                            std::vector<std::string>& notes, const std::string& location)
    {
        const auto sourceType = source.at("elemType").get<int>();
        if (sourceType < 0 || static_cast<std::size_t>(sourceType) >= format.types.size())
            throw EffectError(std::format("{}: unknown {} element type {}", location, format.game, sourceType));
        const auto type = format.types[static_cast<std::size_t>(sourceType)];
        if (type == spotLight)
            throw EffectError(location + ": spot light elements are not converted yet");

        auto result = Json::object();
        for (const std::string_view name : {"spawnLooping", "spawnOneShot", "spawnRange", "fadeInRange",
                "fadeOutRange", "spawnFrustumCullRadius", "spawnDelayMsec", "lifeSpanMsec", "spawnOrigin",
                "spawnOffsetRadius", "spawnOffsetHeight", "spawnAngles", "angularVelocity", "initialRotation",
                "gravity", "reflectionFactor", "windInfluence", "visualCount", "velIntervalCount",
                "visStateIntervalCount", "velSamples", "collMins", "collMaxs", "emitDist", "emitDistVariance",
                "sortOrder", "lightingFrac"})
            result[name] = source.at(name);
        result["flags"] = ConvertFlags(source.at("flags").get<unsigned>(), format, notes, location);
        result["elemType"] = type;
        const auto& atlas = source.at("atlas");
        auto outputAtlas = Json::object();
        for (const std::string_view name : {"behavior", "index", "fps", "loopCount", "colIndexBits", "rowIndexBits"})
            outputAtlas[name] = atlas.at(name);
        if (format.carriesT6Fields)
            outputAtlas["entryCountAndIndexRange"] = atlas.at("entryCountAndIndexRange");
        else
        {
            const auto entries = atlas.at("entryCount").get<unsigned>();
            outputAtlas["entryCountAndIndexRange"] = entries ? entries | 512 : 0;
        }
        result["atlas"] = std::move(outputAtlas);

        const bool light = type == omniLight;
        auto samples = Json::array();
        for (const auto& sample : source.at("visSamples"))
            samples.push_back({{"base", ConvertState(sample.at("base"), light, format.scaleLights)},
                               {"amplitude", ConvertState(sample.at("amplitude"), light, format.scaleLights)}});
        result["visSamples"] = std::move(samples);
        auto visuals = Json::array();
        for (const auto& visual : source.at("visuals"))
            visuals.push_back(ConvertVisual(visual, materials, type, notes, location));
        result["visuals"] = std::move(visuals);
        for (const std::string_view name : {"effectOnImpact", "effectOnDeath", "effectEmitted"})
        {
            const auto& value = source.at(name);
            result[name] = value.is_null() ? "" : Prefix(outputPrefix, value.get<std::string>());
        }
        result["trail"] = type == trail ? source.at("trail") : Json{};
        if (type == trail && result.at("trail").empty())
            throw EffectError(location + ": trail element without trail data");
        result["spotLight"] = nullptr;
        result["unused"] = {0, 0};
        if (format.carriesT6Fields)
            CopyT6Fields(source, result, notes, location);
        else
            DefaultT6Fields(type, result);
        return result;
    }
}
