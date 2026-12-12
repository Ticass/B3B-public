#pragma once
// t7-dump: the map loaded in a running Black Ops III, written in the layout an
// unlinker dump has (waw2bo2/<world>.gfx.bin, <map ents>.ents) plus a report.

#include <filesystem>
#include <string>

namespace w2b::t7
{
    // returns the report text; throws when the game, the map or the layout is not the expected one
    std::string DumpLoadedMap(const std::filesystem::path& folder);
} // namespace w2b::t7
