#pragma once

#include "core/text.h"

#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace w2b::effects
{
    inline constexpr std::string_view outputPrefix = "waw/";
    inline constexpr std::string_view modelPrefix = "waw_fx_model/";
    enum ElementType { trail = 5, cloud, model, omniLight, spotLight, sound, decal, runner };

    // How a source game's compiled effect encodes what T6 needs. The element flag layouts were measured by pairing
    // each game's compiled elements with their raw .efx sources (BO1 and BO2 mod tools) keyword by bit.
    struct SourceFormat
    {
        std::string_view game;
        std::vector<int> types;      // source element type -> T6 element type
        int trail;                   // the source's trail element type
        unsigned keptFlags;          // element flag bits T6 holds at the same place
        unsigned shiftedFlags;       // bits T6 holds one place higher (it inserted runRelToOffsetEffectNow at bit 8)
        unsigned droppedFlags;       // known source bits with no T6 counterpart
        std::string_view dropped;    // what those bits mean
        bool scaleLights;            // light intensities are in WaW's exposure
        bool carriesT6Fields;        // the element holds T6's added fields (rotation axis, wind, pivot, ...)
    };
    // the format of a dumped effect (its "_game"); throws EffectError for a game the converter cannot read
    const SourceFormat& FormatOf(const util::Json& source);

    class EffectError : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    struct Dependencies
    {
        std::set<std::string> effects;
        std::set<std::string> materials;
        std::set<std::string> models;
        std::set<std::string> sounds;
        std::set<std::string> trailMaterials;
    };

    struct ConvertedEffect
    {
        util::Json asset;
        std::vector<std::string> notes;
    };

    // WaW material -> the converted material an effect draws
    using MaterialNames = std::map<std::string, std::string, std::less<>>;

    Dependencies FindDependencies(const util::Json& source);
    // source: the dumped WaW effect (.w2bfx.json, a JSON format of its own)
    ConvertedEffect ConvertEffect(const util::Json& source, const MaterialNames& materials);
    std::size_t AllocationSize(const util::Json& effect);

    util::Json ConvertElement(const util::Json& source, const SourceFormat& format, const MaterialNames& materials,
                            std::vector<std::string>& notes, const std::string& location);
}
