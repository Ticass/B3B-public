#include "t7/world_files.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        // version 4 adds the brush model surface ranges (world/render_world.cpp ReadBrushModels)
        constexpr std::uint32_t renderWorldVersion = 4;
        // the source-world normal scale byte for 1/127: (63 + 192) / 32385 (world/vertices.cpp UnitVector)
        constexpr std::uint32_t unitNormalScale = 63;

        class Output
        {
        public:
            explicit Output(const std::filesystem::path& file) : stream(file, std::ios::binary)
            {
                if (!stream)
                    throw std::runtime_error("could not create " + file.string());
                stream.exceptions(std::ios::failbit | std::ios::badbit);
            }

            template <typename T>
            void One(const T& value)
            {
                stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
            }

            template <typename T>
            void Array(const std::vector<T>& values)
            {
                stream.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
            }

            void String(const std::string& text)
            {
                One(static_cast<std::uint32_t>(text.size()));
                stream.write(text.data(), static_cast<std::streamsize>(text.size()));
            }

        private:
            std::ofstream stream;
        };

        // the colour the source-world vertex stores as B, G, R, A bytes (world/vertices.cpp Decode)
        std::uint32_t PackColor(const std::uint8_t (&rgba)[4])
        {
            return rgba[2] | rgba[1] << 8 | rgba[0] << 16 | static_cast<std::uint32_t>(rgba[3]) << 24;
        }

        std::array<std::uint32_t, 11> PackVertex(const std::array<float, 3>& position, const layout::VertexData& data)
        {
            const auto bits = [](float value) { return std::bit_cast<std::uint32_t>(value); };
            return {bits(position[0]), bits(position[1]), bits(position[2]), PackColor(data.color), bits(data.uv[0]), bits(data.uv[1]), 0, 0,
                    PackWorldNormal(UnpackNormal(data.normal)), PackWorldNormal(UnpackNormal(data.tangent)), bits(1.0f)};
        }

        std::pair<std::array<float, 3>, std::array<float, 3>> Bounds(const RenderWorld& world, const Surface& surface)
        {
            constexpr auto big = std::numeric_limits<float>::max();
            std::array mins{big, big, big};
            std::array maxs{-big, -big, -big};
            for (std::uint32_t v = surface.firstVertex; v < surface.firstVertex + surface.vertexCount; ++v)
            {
                for (int axis = 0; axis < 3; ++axis)
                {
                    mins[axis] = std::min(mins[axis], world.positions[v][axis]);
                    maxs[axis] = std::max(maxs[axis], world.positions[v][axis]);
                }
            }
            return {mins, maxs};
        }

        // world/render_world.cpp ReadModel, version 3 and later. BO3's static model flags, cull distance and
        // primary light are not read yet: no flags, no cull distance, the sun (primary light 1)
        void WriteStaticModel(Output& out, const StaticModel& model)
        {
            out.String(model.model);
            out.One(model.origin);
            out.One(model.axis);
            out.One(model.scale);
            out.One(std::uint32_t{0});
            out.One(0.0f);
            out.One(std::uint32_t{1});
        }

        void WriteSurface(Output& out, const RenderWorld& world, const Surface& surface)
        {
            out.One(surface.firstVertex);
            out.One(surface.vertexCount);
            out.One(surface.triangleCount);
            out.One(surface.baseIndex);
            out.String(surface.material);
            // lightmap, reflection probe, primary light, flags: BO3's lighting is not ported yet
            out.One(std::array<std::uint8_t, 4>{});
            const auto [mins, maxs] = Bounds(world, surface);
            out.One(mins);
            out.One(maxs);
        }
    } // namespace

    std::array<float, 3> UnpackNormal(std::uint32_t packed)
    {
        const auto component = [packed](unsigned shift) { return (static_cast<float>((packed >> shift) & 0x3ff) - 512.0f) / 511.0f; };
        return {component(0), component(10), component(20)};
    }

    std::uint32_t PackWorldNormal(const std::array<float, 3>& normal)
    {
        const auto byte = [](float value) { return static_cast<std::uint32_t>(std::clamp(std::lround(value * 127.0f + 127.0f), 0l, 255l)); };
        return byte(normal[0]) | byte(normal[1]) << 8 | byte(normal[2]) << 16 | unitNormalScale << 24;
    }

    void WriteRenderWorld(const std::filesystem::path& file, const RenderWorld& world, std::uint32_t brushModels)
    {
        std::filesystem::create_directories(file.parent_path());
        Output out(file);
        out.Array(std::vector<char>{'W', '2', 'B', 'S', 'P', '0', '0', '1'});
        out.One(std::array<std::uint32_t, 5>{renderWorldVersion, static_cast<std::uint32_t>(world.positions.size()), static_cast<std::uint32_t>(world.indices.size()),
                                             static_cast<std::uint32_t>(world.surfaces.size()), static_cast<std::uint32_t>(world.staticModels.size())});
        out.String(world.name);
        out.String(world.baseName);
        out.String({});
        for (std::size_t v = 0; v < world.positions.size(); ++v)
            out.One(PackVertex(world.positions[v], world.vertexData[v]));
        out.Array(world.indices);
        for (const auto& surface : world.surfaces)
            WriteSurface(out, world, surface);
        for (const auto& model : world.staticModels)
            WriteStaticModel(out, model);
        // every surface is the world's (cmodel 0): GfxBrushModel ranges are not read yet (UNSUPPORTED_BRUSH_MODEL_SURFACES)
        out.One(brushModels);
        out.One(std::array<std::uint32_t, 2>{0, static_cast<std::uint32_t>(world.surfaces.size())});
        for (std::uint32_t model = 1; model < brushModels; ++model)
            out.One(std::array<std::uint32_t, 2>{});
    }
} // namespace w2b::t7
