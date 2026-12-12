#include "world/collision_world.h"

#include <fstream>
#include <stdexcept>

namespace w2b::world
{
    namespace
    {
        class BspWriter
        {
        public:
            explicit BspWriter(const std::filesystem::path& path) : output(path, std::ios::binary)
            {
                if (!output)
                    throw std::runtime_error("could not create BSP interchange file " + path.string());
                output.exceptions(std::ios::failbit | std::ios::badbit);
            }

            template <typename T>
            void One(const T& value)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                output.write(reinterpret_cast<const char*>(&value), sizeof(T));
            }

            template <typename T>
            void Array(const std::vector<T>& values)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                output.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
            }

            template <typename T>
            void Counted(const std::vector<T>& values)
            {
                One(static_cast<std::uint32_t>(values.size()));
                Array(values);
            }

            void String(const std::string& text)
            {
                One(static_cast<std::uint32_t>(text.size()));
                output.write(text.data(), static_cast<std::streamsize>(text.size()));
            }

        private:
            std::ofstream output;
        };

        void WriteBrush(BspWriter& out, const ClipBrush& brush)
        {
            out.One(brush.mins);
            out.One(brush.maxs);
            out.One(brush.contents);
            out.Counted(brush.planes);
            out.Counted(brush.vertices);
        }

        void WriteModel(BspWriter& out, const ClipModel& model)
        {
            out.One(model.mins);
            out.One(model.maxs);
            out.Counted(model.brushes);
        }

        void WriteStaticModel(BspWriter& out, const ClipStaticModel& model)
        {
            out.String(model.name);
            out.One(model.origin);
            out.One(model.inverseScaledAxis);
            out.One(model.absmin);
            out.One(model.absmax);
            out.One(model.contents);
            out.One(static_cast<std::uint32_t>(model.surfaces.size()));
            for (const auto& surface : model.surfaces)
            {
                out.One(surface.contents);
                out.One(surface.surfaceFlags);
                out.One(surface.mins);
                out.One(surface.maxs);
                out.One(surface.bone);
                out.Counted(surface.triangles);
            }
        }

        template <typename T, typename Write>
        void Records(BspWriter& out, const std::vector<T>& records, Write write)
        {
            out.One(static_cast<std::uint32_t>(records.size()));
            for (const auto& record : records)
                write(out, record);
        }
    } // namespace

    void WriteCollisionWorld(const std::filesystem::path& path, const CollisionWorld& world)
    {
        if (world.triangleMaterials.size() * 3 != world.indices.size() || world.edgeWalkable.size() != (world.indices.size() + 31) / 32 * 4)
            throw std::runtime_error("collision world tables do not match its triangle count");
        if (!world.brushReach || world.brushReach->size() != world.brushes.size() || !world.modelRoots || world.modelRoots->size() != world.models.size())
            throw std::runtime_error("collision world lacks brush reach or model roots");
        std::filesystem::create_directories(path.parent_path());
        BspWriter out(path);
        out.One(std::array{'W', '2', 'B', 'S', 'P', '0', '0', '1'});
        out.One(collisionWorldVersion);
        out.String(world.name);
        Records(out, world.materials, [](BspWriter& o, const ClipMaterial& m) {
            o.String(m.name);
            o.One(m.surfaceFlags);
            o.One(m.contentFlags);
        });
        out.Counted(world.vertices);
        out.One(static_cast<std::uint32_t>(world.indices.size() / 3));
        out.Array(world.indices);
        Records(out, world.brushes, WriteBrush);
        Records(out, world.models, WriteModel);
        Records(out, world.staticModels, WriteStaticModel);
        out.Counted(world.triangleMaterials);
        out.Counted(world.edgeWalkable);
        out.Counted(world.terrainNodes);
        out.Counted(world.leafRoots);
        out.Counted(world.partitions);
        out.Counted(*world.brushReach);
        out.Counted(*world.modelRoots);
    }
} // namespace w2b::world
