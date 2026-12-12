#pragma once
// Port of wawassets.StockWawAssets: the stock zones of the source game's
// install, their asset index and dumps of the zones that define assets a map
// only references.

#include "core/source_game.h"
#include "core/text.h"

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace w2b::extract
{
    namespace fs = std::filesystem;

    class StockWaw
    {
    public:
        StockWaw(fs::path wawRoot, fs::path unlinker, fs::path work);

        void Load();
        const util::Json& Index() const
        {
            return index;
        }
        // the zone's file in the game's zone folders; empty when none holds it
        fs::path ZoneFile(std::string_view zone) const;
        // whether the file sits in one of the game's zone folders
        bool IsStockZoneFile(const fs::path& file) const;
        // the zone's place in the game's search order (source_game::ZoneRank)
        int ZoneRank(std::string_view zone) const;
        // orders zones by search order, then name
        bool ZoneBefore(std::string_view left, std::string_view right) const;
        // zones defining (kind, name), case-insensitive, in search order
        std::vector<std::string> ZonesDefining(const std::string& kind, const std::string& name) const;
        // every sound alias name the stock zones define
        std::set<std::string> SoundNames() const;
        fs::path Dump(const std::string& zone, const std::optional<std::string>& kind = std::nullopt);
        // (zone, dump root) of the preferred zone defining the asset
        std::optional<std::pair<std::string, fs::path>> RootFor(const std::string& kind, const std::string& name);

        fs::path wawRoot, unlinker, work;
        const source_game::SourceGame& game;

    private:
        util::Json index = util::Json::object(); // zone -> type -> names
        std::map<std::string, fs::path> prepared;
        std::map<std::string, util::Json> preparedSources;
        mutable std::map<std::pair<std::string, std::string>, std::vector<std::string>> lookup;
    };
} // namespace w2b::extract
