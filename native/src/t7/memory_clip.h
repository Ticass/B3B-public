#pragma once
// The loaded map's collision (clipMap_t), read from a running Black Ops III
// into the converter's collision world.

#include "t7/memory_world.h"
#include "world/collision_world.h"

#include <string>

namespace w2b::t7
{
    struct ClipRead
    {
        world::CollisionWorld world;
        // findings for the dump report: each line one UNSUPPORTED_/DERIVED_ entry
        std::string report;
    };

    [[nodiscard]] ClipRead ReadCollisionWorld(const Game& game);
} // namespace w2b::t7
