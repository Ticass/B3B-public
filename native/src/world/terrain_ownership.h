#pragma once

#include "world/collision_world.h"

#include <cstdint>
#include <vector>

namespace w2b::world
{
    // Model 0 is the world. Moving models claim triangles through their
    // authored terrain trees, independently of the models' bounding boxes.
    std::vector<std::uint32_t> TerrainOwners(const CollisionWorld& world);

    // BO3 submodels can share terrain subtrees, which TerrainOwners rejects: the
    // first model keeps a shared triangle, and every later model whose root reaches
    // one loses its root. Returns how many roots were dropped.
    std::size_t DropSharedTerrainRoots(CollisionWorld& world);
}
