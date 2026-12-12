#pragma once
// T6's XModel pool is shared by every zone loaded with the map. A map whose zone does not fit beside the stock
// zones and the mod zone fails to load ("Exceeded limit of 2800 'xmodel' assets"), so the XModels only static
// models place give way, smallest on screen first, each one reported.

#include <filesystem>
#include <string>
#include <vector>

namespace w2b::pipeline
{
    struct XModelBudgetInput
    {
        std::filesystem::path projectRoot; // stage/zone_raw/<project>
        std::filesystem::path zoneFile;    // the map zone's source, stage/zone_source/<project>.zone
        std::filesystem::path unlinker;    // T6 OAT Unlinker, to list the other zones
        std::filesystem::path bo2;         // the BO2 install: its zone/all holds the stock zones
        std::filesystem::path modZone;     // the built mod.ff
    };

    // trims the map zone and its static model placements to the pool; returns the report lines
    std::vector<std::string> FitXModelPool(const XModelBudgetInput& input);
} // namespace w2b::pipeline
