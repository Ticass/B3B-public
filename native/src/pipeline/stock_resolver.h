#pragma once

#include "assets/resolver.h"
#include "extract/stockwaw.h"

namespace w2b::pipeline
{
    // The resolver's view of the source game's stock zones; empty without them.
    inline assets::Stock ResolverStock(extract::StockWaw* stock)
    {
        if (!stock)
            return {};
        return {[stock](const assets::Asset& asset) { return stock->RootFor(asset.first, asset.second); },
                [stock] { return stock->SoundNames(); },
                [stock](const std::string_view zone) { return stock->ZoneRank(zone); }};
    }
} // namespace w2b::pipeline
