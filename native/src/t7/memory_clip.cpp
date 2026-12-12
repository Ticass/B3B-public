#include "t7/memory_clip.h"

#include "world/terrain_ownership.h"

#include <cstring>
#include <format>
#include <map>
#include <set>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        namespace c = layout::clip_map;
        using world::ClipPoint;

        // an array the clip map points into, read whole: records are then found by pointer
        template <typename T>
        struct PointedArray
        {
            std::uint64_t base = 0;
            std::vector<T> records;

            std::size_t Index(std::uint64_t pointer, std::size_t stride, const char* what) const
            {
                if (pointer < base || (pointer - base) % stride || (pointer - base) / stride >= records.size() * sizeof(T) / stride)
                    throw std::runtime_error(std::format("clipMap {} pointer 0x{:x} is outside its array", what, pointer));
                return static_cast<std::size_t>((pointer - base) / stride);
            }
        };

        template <typename T>
        PointedArray<T> ReadPointed(const ProcessMemory& memory, std::uint64_t clip, std::uint64_t countField, std::uint64_t pointerField, std::size_t elementsPerRecord = 1)
        {
            const auto count = memory.One<std::uint32_t>(clip + countField);
            const auto base = memory.One<std::uint64_t>(clip + pointerField);
            return {base, memory.Array<T>(base, count * elementsPerRecord)};
        }

        // planes are 20-byte records; read as bytes and decoded by index
        struct Planes
        {
            static constexpr std::size_t stride = 20;
            PointedArray<std::uint8_t> bytes;

            world::BrushPlane At(std::uint64_t pointer, std::uint32_t material) const
            {
                const auto index = bytes.Index(pointer, stride, "plane");
                layout::Plane plane;
                std::memcpy(&plane, bytes.records.data() + index * stride, sizeof(plane));
                return {{plane.normal[0], plane.normal[1], plane.normal[2]}, plane.distance, material};
            }
        };

        // Brush sides carry their flags inline, as in T5: each side points at a material
        // entry with exactly its flags, a source one when one matches, else an unnamed
        // entry appended after the source table (B2B's T5 dumper, BrushSideMaterials).
        class SideMaterials
        {
        public:
            explicit SideMaterials(std::vector<world::ClipMaterial>& table) : materials(table)
            {
                for (std::uint32_t i = 0; i < materials.size(); ++i)
                    index.try_emplace({materials[i].surfaceFlags, materials[i].contentFlags}, i);
            }

            std::uint32_t Index(std::int32_t surfaceFlags, std::int32_t contentFlags)
            {
                const auto key = std::pair{static_cast<std::uint32_t>(surfaceFlags), static_cast<std::uint32_t>(contentFlags)};
                const auto [entry, added] = index.try_emplace(key, static_cast<std::uint32_t>(materials.size()));
                if (added)
                    materials.push_back({"", key.first, key.second});
                return entry->second;
            }

        private:
            std::vector<world::ClipMaterial>& materials;
            std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> index;
        };

        struct Source
        {
            const ProcessMemory& memory;
            std::uint64_t clip;
            std::vector<layout::Brush> brushes;
            std::vector<layout::Leaf> leafs;
            std::vector<layout::Model> models;
            std::vector<layout::LeafBrushNode> nodes;
            // each leaf node's brush indices, read from its own pointer: core_frontend's nodes
            // reach past the count at clip_map::leafBrushCount, so it is not the array's length
            std::vector<std::vector<std::uint16_t>> nodeBrushes;
            std::vector<layout::AabbTree> trees;
            std::vector<layout::Partition> partitions;
        };

        Source ReadSource(const ProcessMemory& memory, std::uint64_t clip)
        {
            Source source{memory, clip};
            source.brushes = memory.Array<layout::Brush>(memory.One<std::uint64_t>(clip + c::brushes), memory.One<std::uint16_t>(clip + c::brushCount));
            source.leafs = memory.Array<layout::Leaf>(memory.One<std::uint64_t>(clip + c::leafs), memory.One<std::uint32_t>(clip + c::leafCount));
            source.models = memory.Array<layout::Model>(memory.One<std::uint64_t>(clip + c::models), memory.One<std::uint32_t>(clip + c::modelCount));
            source.nodes = memory.Array<layout::LeafBrushNode>(memory.One<std::uint64_t>(clip + c::leafBrushNodes), memory.One<std::uint32_t>(clip + c::leafBrushNodeCount));
            for (const auto& node : source.nodes)
                source.nodeBrushes.push_back(node.leafBrushCount > 0 ? memory.Array<std::uint16_t>(node.data.brushes, node.leafBrushCount) : std::vector<std::uint16_t>{});
            source.trees = memory.Array<layout::AabbTree>(memory.One<std::uint64_t>(clip + c::aabbTrees), memory.One<std::uint32_t>(clip + c::aabbTreeCount));
            source.partitions = memory.Array<layout::Partition>(memory.One<std::uint64_t>(clip + c::partitions), memory.One<std::uint32_t>(clip + c::partitionCount));
            return source;
        }

        std::vector<world::ClipMaterial> ReadMaterials(const ProcessMemory& memory, std::uint64_t clip)
        {
            std::vector<world::ClipMaterial> materials;
            for (const auto& material : memory.Array<layout::ClipMaterial>(memory.One<std::uint64_t>(clip + c::materials), memory.One<std::uint32_t>(clip + c::materialCount)))
                materials.push_back({memory.String(material.name), static_cast<std::uint32_t>(material.surfaceFlags), static_cast<std::uint32_t>(material.contentFlags)});
            return materials;
        }

        std::vector<world::ClipBrush> ReadBrushes(const Source& source, SideMaterials& materials)
        {
            const Planes planes{ReadPointed<std::uint8_t>(source.memory, source.clip, c::planeCount, c::planes, Planes::stride)};
            const auto sides = ReadPointed<layout::BrushSide>(source.memory, source.clip, c::sideCount, c::sides);
            const auto vertices = ReadPointed<ClipPoint>(source.memory, source.clip, c::brushVertexCount, c::brushVertices);
            std::vector<world::ClipBrush> brushes;
            brushes.reserve(source.brushes.size());
            for (const auto& brush : source.brushes)
            {
                world::ClipBrush out{{brush.mins[0], brush.mins[1], brush.mins[2]}, {brush.maxs[0], brush.maxs[1], brush.maxs[2]}, static_cast<std::uint32_t>(brush.contents)};
                const auto axial = [&](int side, int axis) { return materials.Index(brush.axialSurfaceFlags[side][axis], brush.axialContentFlags[side][axis]); };
                out.planes = {{{-1, 0, 0}, -brush.mins[0], axial(0, 0)}, {{1, 0, 0}, brush.maxs[0], axial(1, 0)},
                              {{0, -1, 0}, -brush.mins[1], axial(0, 1)}, {{0, 1, 0}, brush.maxs[1], axial(1, 1)},
                              {{0, 0, -1}, -brush.mins[2], axial(0, 2)}, {{0, 0, 1}, brush.maxs[2], axial(1, 2)}};
                const auto firstSide = brush.sideCount ? sides.Index(brush.sides, sizeof(layout::BrushSide), "brush side") : 0;
                for (std::uint32_t s = 0; s < brush.sideCount; ++s)
                {
                    const auto& side = sides.records.at(firstSide + s);
                    out.planes.push_back(planes.At(side.plane, materials.Index(side.surfaceFlags, side.contentFlags)));
                }
                const auto firstVertex = brush.vertexCount ? vertices.Index(brush.vertices, sizeof(ClipPoint), "brush vertex") : 0;
                out.vertices.assign(vertices.records.begin() + static_cast<std::ptrdiff_t>(firstVertex),
                                    vertices.records.begin() + static_cast<std::ptrdiff_t>(firstVertex + brush.vertexCount));
                brushes.push_back(std::move(out));
            }
            return brushes;
        }

        // Brushes reachable from a leaf's brush tree; a negative leafBrushCount marks a split whose
        // crossing brushes are in the following shared subtree (same tree shape as T4/T5).
        template <typename Visit>
        void WalkLeafBrushes(const Source& source, const layout::Leaf& leaf, Visit&& visit)
        {
            std::vector<std::pair<std::uint32_t, std::int32_t>> pending;
            std::set<std::pair<std::uint32_t, std::int32_t>> visited;
            if (leaf.brushContents && leaf.leafBrushNode >= 0)
                pending.emplace_back(static_cast<std::uint32_t>(leaf.leafBrushNode), leaf.brushContents);
            while (!pending.empty())
            {
                const auto [index, inherited] = pending.back();
                pending.pop_back();
                if (index >= source.nodes.size() || !visited.emplace(index, inherited).second)
                    continue;
                const auto& node = source.nodes[index];
                const auto mask = inherited & node.contents;
                if (node.leafBrushCount > 0)
                {
                    for (const auto brush : source.nodeBrushes[index])
                        visit(brush, mask);
                    continue;
                }
                if (node.leafBrushCount < 0)
                    pending.emplace_back(index + 1, mask);
                for (const auto offset : node.data.children.childOffset)
                    if (offset)
                        pending.emplace_back(index + offset, mask);
            }
        }

        std::vector<world::ClipModel> ReadModels(const Source& source)
        {
            std::vector<world::ClipModel> models;
            for (std::size_t m = 0; m < source.models.size(); ++m)
            {
                const auto& model = source.models[m];
                world::ClipModel out{{model.mins[0], model.mins[1], model.mins[2]}, {model.maxs[0], model.maxs[1], model.maxs[2]}};
                std::set<std::uint16_t> seen;
                const auto own = [&](std::uint16_t brush, std::int32_t) {
                    if (seen.insert(brush).second)
                        out.brushes.push_back(brush);
                };
                // cmodel 0 is the world and owns what its BSP leafs reference; the others are entities' brush models
                if (m == 0)
                    for (const auto& leaf : source.leafs)
                        WalkLeafBrushes(source, leaf, own);
                else
                    WalkLeafBrushes(source, model.leaf, own);
                models.push_back(std::move(out));
            }
            return models;
        }

        std::vector<std::uint32_t> BrushReach(const Source& source)
        {
            std::vector<std::uint32_t> reach(source.brushes.size());
            const auto mark = [&](std::uint16_t brush, std::int32_t mask) {
                if (brush < reach.size())
                    reach[brush] |= static_cast<std::uint32_t>(mask & source.brushes[brush].contents);
            };
            for (const auto& leaf : source.leafs)
                WalkLeafBrushes(source, leaf, mark);
            for (std::size_t m = 1; m < source.models.size(); ++m)
                WalkLeafBrushes(source, source.models[m].leaf, mark);
            return reach;
        }

        // Clip material of every collision triangle, from the leaf aabb nodes (childCount 0 -> partition -> triangles)
        std::vector<std::uint16_t> TriangleMaterials(const Source& source, std::size_t triangleCount)
        {
            std::vector<std::uint16_t> materials(triangleCount, 0xffff);
            for (const auto& tree : source.trees)
            {
                if (tree.childCount || tree.firstChildOrPartition < 0 || static_cast<std::size_t>(tree.firstChildOrPartition) >= source.partitions.size())
                    continue;
                const auto& partition = source.partitions[tree.firstChildOrPartition];
                for (int t = 0; t < partition.triangleCount; ++t)
                {
                    const auto triangle = static_cast<std::size_t>(partition.firstTriangle) + t;
                    if (triangle < materials.size())
                        materials[triangle] = tree.materialIndex;
                }
            }
            return materials;
        }

        // OR of the clip material contents under a terrain root's nodes
        std::uint32_t TreeContents(const Source& source, const std::vector<world::ClipMaterial>& materials, std::uint32_t first, std::uint32_t count)
        {
            std::uint32_t contents = 0;
            std::vector<std::uint32_t> pending;
            for (std::uint32_t i = 0; i < count; ++i)
                pending.push_back(first + i);
            for (std::size_t visits = 0; !pending.empty() && visits <= source.trees.size(); ++visits)
            {
                const auto index = pending.back();
                pending.pop_back();
                if (index >= source.trees.size())
                    continue;
                const auto& tree = source.trees[index];
                if (tree.materialIndex < materials.size())
                    contents |= materials[tree.materialIndex].contentFlags;
                for (std::uint32_t child = 0; child < tree.childCount; ++child)
                    pending.push_back(static_cast<std::uint32_t>(tree.firstChildOrPartition) + child);
            }
            return contents;
        }

        class TerrainRoots
        {
        public:
            TerrainRoots(const Source& source, const std::vector<world::ClipMaterial>& materials) : source(source), materials(materials) {}

            world::TerrainRoot Root(const layout::Leaf& leaf)
            {
                world::TerrainRoot root{leaf.firstCollAabbIndex, leaf.collAabbCount, leaf.terrainContents};
                if (root.count && !root.contents)
                {
                    root.contents = static_cast<std::int32_t>(TreeContents(source, materials, root.firstNode, root.count));
                    ++derived;
                }
                return root;
            }

            int derived = 0;

        private:
            const Source& source;
            const std::vector<world::ClipMaterial>& materials;
        };

        void ReadTerrain(const Source& source, world::CollisionWorld& world, std::string& report)
        {
            for (const auto& tree : source.trees)
                world.terrainNodes.push_back({tree.materialIndex, tree.childCount, tree.firstChildOrPartition});
            for (const auto& partition : source.partitions)
                world.partitions.push_back({static_cast<std::uint32_t>(partition.firstTriangle), partition.triangleCount});
            TerrainRoots roots(source, world.materials);
            for (const auto& leaf : source.leafs)
                world.leafRoots.push_back(roots.Root(leaf));
            world.modelRoots.emplace();
            for (const auto& model : source.models)
                world.modelRoots->push_back(roots.Root(model.leaf));
            if (const auto dropped = world::DropSharedTerrainRoots(world))
                report += std::format("UNSUPPORTED_SHARED_SUBMODEL_TERRAIN {} submodels share terrain triangles with an earlier one, which keeps them\n", dropped);
            if (roots.derived)
                report += std::format("DERIVED_TERRAIN_CONTENTS {} terrain roots have no contents in cLeaf_s (+0x0C reads 0): "
                                      "taken as the OR of their aabb tree materials' content flags\n", roots.derived);
        }

        std::vector<std::uint8_t> WalkableEdges(const ProcessMemory& memory, std::uint64_t clip, std::size_t triangleCount)
        {
            const auto size = (3 * triangleCount + 31) / 32 * 4;
            const auto pointer = memory.One<std::uint64_t>(clip + c::walkableEdges);
            return pointer ? memory.Array<std::uint8_t>(pointer, size) : std::vector<std::uint8_t>(size, 0xff);
        }
    } // namespace

    ClipRead ReadCollisionWorld(const Game& game)
    {
        const auto& memory = game.memory;
        const auto clip = PoolAsset(game, layout::AssetType::ClipMap);
        ClipRead read;
        auto& world = read.world;
        world.name = memory.String(memory.One<std::uint64_t>(clip + c::name));
        world.materials = ReadMaterials(memory, clip);
        world.vertices = memory.Array<ClipPoint>(memory.One<std::uint64_t>(clip + c::vertices), memory.One<std::uint32_t>(clip + c::vertexCount));
        const std::size_t triangleCount = memory.One<std::uint32_t>(clip + c::triangleCount);
        world.indices = memory.Array<std::uint32_t>(memory.One<std::uint64_t>(clip + c::triangles), triangleCount * 3);

        const auto source = ReadSource(memory, clip);
        const auto sourceMaterials = world.materials.size();
        SideMaterials sideMaterials(world.materials);
        world.brushes = ReadBrushes(source, sideMaterials);
        world.models = ReadModels(source);
        world.brushReach = BrushReach(source);
        world.triangleMaterials = TriangleMaterials(source, triangleCount);
        world.edgeWalkable = WalkableEdges(memory, clip, triangleCount);
        world.brushOwnershipComplete = true;
        ReadTerrain(source, world, read.report);
        read.report += std::format("clip {}: {} materials (+{} for brush side flags), {} vertices, {} triangles, {} brushes, {} submodels, {} leafs\n", world.name,
                                   sourceMaterials, world.materials.size() - sourceMaterials, world.vertices.size(), triangleCount, world.brushes.size(),
                                   world.models.size(), source.leafs.size());
        const auto staticModels = memory.One<std::uint32_t>(clip + c::staticModelCount);
        read.report += std::format("UNSUPPORTED_STATIC_MODEL_COLLISION {} clip static models are not written: BO3 XModel collision is not read yet\n", staticModels);
        return read;
    }
} // namespace w2b::t7
