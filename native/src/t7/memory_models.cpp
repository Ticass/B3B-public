#include "t7/memory_models.h"

#include "core/encoding.h"
#include "core/files.h"
#include "core/parallel.h"
#include "core/text.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        // the single LOD a model keeps draws at every distance: BO3 stores screen-size thresholds
        // (XModel +0x64, one per LOD), whose conversion to T6 distances is not read yet
        constexpr float everyDistance = 1.0e6f;

        float HalfToFloat(std::uint16_t half)
        {
            const std::uint32_t sign = (half & 0x8000u) << 16, exponent = (half >> 10) & 0x1f, mantissa = half & 0x3ff;
            if (exponent == 0)
                return std::bit_cast<float>(sign) + (sign ? -1.0f : 1.0f) * std::ldexp(static_cast<float>(mantissa), -24);
            if (exponent == 31)
                return std::bit_cast<float>(sign | 0x7f800000u | mantissa << 13);
            return std::bit_cast<float>(sign | (exponent + 112) << 23 | mantissa << 13);
        }

        // 10:10:10:2 unsigned, each component *2-1
        std::array<float, 3> UnpackNormal(std::uint32_t packed)
        {
            const auto component = [&](int shift) { return static_cast<float>((packed >> shift) & 0x3ff) / 1023.0f * 2.0f - 1.0f; };
            return {component(0), component(10), component(20)};
        }

        template <typename T>
        T Get(std::span<const std::uint8_t> bytes, std::size_t offset)
        {
            if (offset + sizeof(T) > bytes.size())
                throw std::runtime_error("mesh data ends early");
            T value{};
            std::memcpy(&value, bytes.data() + offset, sizeof(T));
            return value;
        }

        struct MeshBuffers
        {
            std::uint32_t vertexCount, indexCount, positionOffset, vertexOffset;
        };

        MeshBuffers ReadBuffers(const ProcessMemory& game, std::uint64_t mesh)
        {
            namespace b = layout::xsurface_buffers;
            const auto buffers = game.One<std::uint64_t>(mesh + layout::xmodel_mesh::buffers);
            return {game.One<std::uint32_t>(buffers + b::vertexCount), game.One<std::uint32_t>(buffers + b::indexCount),
                    game.One<std::uint32_t>(buffers + b::positionOffset), game.One<std::uint32_t>(buffers + b::vertexOffset)};
        }

        ModelVertex ReadVertex(std::span<const std::uint8_t> data, const MeshBuffers& buffers, std::size_t vertex)
        {
            const auto position = buffers.positionOffset + vertex * 12;
            const auto record = buffers.vertexOffset + vertex * layout::xsurface_buffers::vertexBytes;
            return {{Get<float>(data, position), Get<float>(data, position + 4), Get<float>(data, position + 8)},
                    UnpackNormal(Get<std::uint32_t>(data, record + 8)),
                    {HalfToFloat(Get<std::uint16_t>(data, record + 4)), HalfToFloat(Get<std::uint16_t>(data, record + 6))}};
        }

        ModelSurface ReadSurface(const ProcessMemory& game, std::uint64_t surface, std::span<const std::uint8_t> data, const MeshBuffers& buffers)
        {
            namespace s = layout::xsurface;
            const auto vertexCount = game.One<std::uint16_t>(surface + s::vertexCount);
            const auto triangleCount = game.One<std::uint16_t>(surface + s::triangleCount);
            const auto baseVertex = game.One<std::uint32_t>(surface + s::baseVertex);
            const auto baseIndex = game.One<std::uint32_t>(surface + s::baseIndex);
            if (baseVertex + vertexCount > buffers.vertexCount || baseIndex + triangleCount * 3u > buffers.indexCount)
                throw std::runtime_error("surface reaches past its mesh's buffers");
            ModelSurface out;
            out.vertices.reserve(vertexCount);
            for (std::uint32_t v = 0; v < vertexCount; ++v)
                out.vertices.push_back(ReadVertex(data, buffers, baseVertex + v));
            out.indices.reserve(triangleCount * 3u);
            for (std::uint32_t i = 0; i < triangleCount * 3u; ++i)
            {
                const auto index = Get<std::uint16_t>(data, (baseIndex + i) * 2u);
                if (index >= vertexCount)
                    throw std::runtime_error(std::format("index {} past the surface's {} vertices", index, vertexCount));
                out.indices.push_back(index);
            }
            return out;
        }

        // the streamed part, or for a mesh with none the resident copy its buffers point at
        std::vector<std::uint8_t> MeshData(const ProcessMemory& game, std::uint64_t mesh, const XpakArchives& xpaks)
        {
            namespace m = layout::xmodel_mesh;
            namespace b = layout::xsurface_buffers;
            const StreamedPart part{game.One<std::uint64_t>(mesh + m::streamedPart), game.One<std::uint64_t>(mesh + m::streamedPart + 8),
                                    game.One<std::uint64_t>(mesh + m::streamedPart + 16)};
            if (part.key)
                return xpaks.Read(part);
            const auto buffers = game.One<std::uint64_t>(mesh + m::buffers);
            return game.Array<std::uint8_t>(game.One<std::uint64_t>(buffers + b::data), game.One<std::uint32_t>(buffers + b::dataBytes));
        }

        std::vector<ModelSurface> ReadMesh(const ProcessMemory& game, std::uint64_t mesh, const XpakArchives& xpaks)
        {
            namespace m = layout::xmodel_mesh;
            const auto buffers = ReadBuffers(game, mesh);
            const auto data = MeshData(game, mesh, xpaks);
            const auto count = game.One<std::uint8_t>(mesh + m::surfaceCount);
            const auto surfaces = game.One<std::uint64_t>(mesh + m::surfaces);
            std::vector<ModelSurface> out;
            for (std::uint32_t i = 0; i < count; ++i)
                out.push_back(ReadSurface(game, surfaces + i * layout::xsurface::stride, data, buffers));
            return out;
        }

        std::uint32_t TriangleCount(const ProcessMemory& game, std::uint64_t mesh)
        {
            const auto count = game.One<std::uint8_t>(mesh + layout::xmodel_mesh::surfaceCount);
            const auto surfaces = game.One<std::uint64_t>(mesh + layout::xmodel_mesh::surfaces);
            std::uint32_t triangles = 0;
            for (std::uint32_t i = 0; i < count; ++i)
                triangles += game.One<std::uint16_t>(surfaces + i * layout::xsurface::stride + layout::xsurface::triangleCount);
            return triangles;
        }

        // the LOD with the most triangles: BO3 does not keep its LOD array in detail order
        std::uint32_t DetailedLod(const ProcessMemory& game, std::uint64_t model)
        {
            namespace x = layout::xmodel;
            const auto lods = game.One<std::uint32_t>(model + x::lodCount);
            std::optional<std::uint32_t> best;
            std::uint32_t most = 0;
            for (std::uint32_t lod = 0; lod < lods; ++lod)
            {
                const auto mesh = game.One<std::uint64_t>(model + x::lodMeshes + lod * 8);
                if (!mesh)
                    continue;
                const auto triangles = TriangleCount(game, mesh);
                if (!best || triangles > most)
                    best = lod, most = triangles;
            }
            if (!best)
                throw std::runtime_error("no LOD mesh");
            return *best;
        }

        struct ModelMaterials
        {
            std::vector<std::uint64_t> addresses;
            std::vector<std::string> names;
        };

        // the materials of one LOD's surfaces, in surface order
        ModelMaterials ReadModelMaterials(const ProcessMemory& game, std::uint64_t model, std::uint32_t lod)
        {
            const auto table = game.One<std::uint64_t>(model + layout::xmodel::materials) + lod * layout::xmodel::materialSetStride;
            const auto count = game.One<std::uint64_t>(table);
            const auto list = game.One<std::uint64_t>(table + 8);
            ModelMaterials out;
            for (std::uint64_t i = 0; i < count; ++i)
            {
                const auto material = game.One<std::uint64_t>(list + i * 8);
                out.addresses.push_back(material);
                out.names.push_back(game.String(game.One<std::uint64_t>(material + layout::material::name)));
            }
            return out;
        }

        // BO3 streams models in and out of the XModel pool while the map runs, so a slot the world read
        // may since hold another model
        DumpedModel ReadModel(const ProcessMemory& game, const std::string& name, std::uint64_t model, const XpakArchives& xpaks, ModelMaterials& materials)
        {
            const auto resident = game.String(game.One<std::uint64_t>(model + layout::xmodel::name));
            if (resident != name)
                throw std::runtime_error("streamed out: its pool slot now holds " + resident);
            const auto lod = DetailedLod(game, model);
            DumpedModel out{name, ReadMesh(game, game.One<std::uint64_t>(model + layout::xmodel::lodMeshes + lod * 8), xpaks)};
            materials = ReadModelMaterials(game, model, lod);
            if (out.surfaces.size() > materials.names.size())
                throw std::runtime_error(std::format("{} surfaces, {} materials", out.surfaces.size(), materials.names.size()));
            for (std::size_t i = 0; i < out.surfaces.size(); ++i)
                out.surfaces[i].material = materials.names[i];
            return out;
        }

        // glTF is Y-up: OAT's T6 export rotates tag_origin -90 degrees about X and stores (x, z, -y)
        std::array<float, 3> ToGltf(const std::array<float, 3>& v)
        {
            return {v[0], v[2], -v[1]};
        }

        template <typename T>
        void Append(std::string& blob, const T& value)
        {
            blob.append(reinterpret_cast<const char*>(&value), sizeof(T));
        }

        void Align(std::string& blob)
        {
            blob.resize((blob.size() + 3) & ~std::size_t(3), '\0');
        }

        struct Bounds
        {
            std::array<float, 3> mins{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
            std::array<float, 3> maxs{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};

            void Add(const std::array<float, 3>& p)
            {
                for (int i = 0; i < 3; ++i)
                    mins[i] = std::min(mins[i], p[i]), maxs[i] = std::max(maxs[i], p[i]);
            }
        };

        util::Json Vector(const std::array<float, 3>& v)
        {
            return util::Json::array({v[0], v[1], v[2]});
        }

        // one primitive per surface; every vertex bound to tag_origin
        util::Json Gltf(const DumpedModel& model, Bounds& gameBounds)
        {
            using util::Json;
            std::string blob;
            auto accessors = Json::array(), views = Json::array(), primitives = Json::array(), materials = Json::array();
            const auto view = [&](std::size_t offset, std::size_t length, std::optional<int> target, std::optional<int> stride) {
                Json v{{"buffer", 0}, {"byteLength", length}, {"byteOffset", offset}};
                if (stride)
                    v["byteStride"] = *stride;
                if (target)
                    v["target"] = *target;
                views.push_back(std::move(v));
                return views.size() - 1;
            };
            // the inverse bind matrix of tag_origin: the +90 degree X rotation undoing its node's
            const std::array<float, 16> inverseBind{1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1};
            for (const auto value : inverseBind)
                Append(blob, value);
            accessors.push_back({{"bufferView", view(0, blob.size(), std::nullopt, std::nullopt)}, {"componentType", 5126}, {"count", 1}, {"type", "MAT4"}});
            for (const auto& surface : model.surfaces)
            {
                Bounds bounds;
                const auto vertexStart = blob.size();
                for (const auto& vertex : surface.vertices)
                {
                    gameBounds.Add(vertex.position);
                    const auto p = ToGltf(vertex.position), n = ToGltf(vertex.normal);
                    bounds.Add(p);
                    for (const auto value : p)
                        Append(blob, value);
                    for (const auto value : n)
                        Append(blob, value);
                    Append(blob, vertex.uv[0]);
                    Append(blob, vertex.uv[1]);
                }
                const auto count = surface.vertices.size();
                const auto interleaved = view(vertexStart, blob.size() - vertexStart, 34962, 32);
                const auto position = accessors.size();
                accessors.push_back({{"bufferView", interleaved}, {"byteOffset", 0}, {"componentType", 5126}, {"count", count}, {"type", "VEC3"},
                                     {"min", Vector(bounds.mins)}, {"max", Vector(bounds.maxs)}});
                accessors.push_back({{"bufferView", interleaved}, {"byteOffset", 12}, {"componentType", 5126}, {"count", count}, {"type", "VEC3"}});
                accessors.push_back({{"bufferView", interleaved}, {"byteOffset", 24}, {"componentType", 5126}, {"count", count}, {"type", "VEC2"}});
                const auto jointStart = blob.size();
                blob.append(count * 4, '\0');
                accessors.push_back({{"bufferView", view(jointStart, count * 4, 34962, std::nullopt)}, {"componentType", 5121}, {"count", count}, {"type", "VEC4"}});
                const auto weightStart = blob.size();
                for (std::size_t v = 0; v < count; ++v)
                    for (const auto weight : {1.0f, 0.0f, 0.0f, 0.0f})
                        Append(blob, weight);
                accessors.push_back({{"bufferView", view(weightStart, count * 16, 34962, std::nullopt)}, {"componentType", 5126}, {"count", count}, {"type", "VEC4"}});
                const auto indexStart = blob.size();
                for (const auto index : surface.indices)
                    Append(blob, index);
                accessors.push_back({{"bufferView", view(indexStart, blob.size() - indexStart, 34963, std::nullopt)}, {"componentType", 5123},
                                     {"count", surface.indices.size()}, {"type", "SCALAR"}});
                Align(blob);
                materials.push_back({{"name", surface.material}});
                primitives.push_back({{"attributes", {{"POSITION", position}, {"NORMAL", position + 1}, {"TEXCOORD_0", position + 2},
                                                       {"JOINTS_0", position + 3}, {"WEIGHTS_0", position + 4}}},
                                      {"indices", position + 5}, {"material", materials.size() - 1}, {"mode", 4}});
            }
            return {{"accessors", std::move(accessors)},
                    {"asset", {{"generator", "waw2bo2n t7-dump"}, {"version", "2.0"}}},
                    {"bufferViews", std::move(views)},
                    {"buffers", Json::array({{{"byteLength", blob.size()}, {"uri", "data:application/octet-stream;base64," + encoding::Base64Encode(blob)}}})},
                    {"materials", std::move(materials)},
                    {"meshes", Json::array({{{"primitives", std::move(primitives)}}})},
                    {"nodes", Json::array({{{"name", "tag_origin"}, {"rotation", {-0.70710678f, 0.0f, 0.0f, 0.70710678f}}, {"translation", {0.0f, 0.0f, 0.0f}}},
                                           {{"mesh", 0}, {"name", "surf0"}, {"skin", 0}},
                                           {{"children", {1, 0}}, {"name", model.name + "_lod0_skel"}}})},
                    {"scene", 0},
                    {"scenes", Json::array({{{"nodes", {2}}}})},
                    {"skins", Json::array({{{"inverseBindMatrices", 0}, {"joints", {0}}, {"skeleton", 0}}})}};
        }

        util::Json XModelJson(const DumpedModel& model, const Bounds& bounds)
        {
            std::array<float, 3> offset{}, half{};
            for (int i = 0; i < 3; ++i)
                offset[i] = (bounds.mins[i] + bounds.maxs[i]) / 2, half[i] = (bounds.maxs[i] - bounds.mins[i]) / 2;
            return {{"$schema", "http://openassettools.dev/schema/xmodel.v1.json"},
                    {"_game", "t6"},
                    {"_type", "xmodel"},
                    {"_version", 2},
                    {"boneInfo", util::Json::array({{{"bone", "tag_origin"}, {"hitloc", "none"}, {"maxs", Vector(bounds.maxs)}, {"mins", Vector(bounds.mins)},
                                                     {"offset", Vector(offset)}, {"radiusSquared", half[0] * half[0] + half[1] * half[1] + half[2] * half[2]}}})},
                    {"lods", util::Json::array({{{"distance", everyDistance}, {"file", "model_export/" + model.name + "_lod0.gltf"}}})},
                    {"type", "rigid"}};
        }
    } // namespace

    ModelDump ReadStaticModelMeshes(const Game& loaded, const RenderWorld& world, const XpakArchives& xpaks)
    {
        const auto& game = loaded.memory;
        std::map<std::string, std::uint64_t> placed;
        for (const auto& model : world.staticModels)
            placed.emplace(model.model, model.modelAddress);
        const std::vector<std::pair<std::string, std::uint64_t>> models(placed.begin(), placed.end());
        ModelDump dump;
        std::vector<std::optional<DumpedModel>> read(models.size());
        std::mutex lock;
        std::vector<std::string> failures;
        parallel::For(models.size(), [&](std::size_t i)
        {
            try
            {
                ModelMaterials materials;
                read[i] = ReadModel(game, models[i].first, models[i].second, xpaks, materials);
                const std::scoped_lock guard(lock);
                dump.materials.insert(materials.addresses.begin(), materials.addresses.end());
            }
            catch (const std::exception& error)
            {
                const std::scoped_lock guard(lock);
                failures.push_back(std::format("{} (XModel 0x{:x}): {}", models[i].first, models[i].second, error.what()));
            }
        });
        for (auto& model : read)
            if (model)
                dump.models.push_back(std::move(*model));
        std::ranges::sort(failures);
        dump.report = std::format("{} of {} placed XModels read: highest-detail LOD from the xpaks\n", dump.models.size(), models.size());
        dump.report += "APPROXIMATED_MODEL_LODS each model keeps its highest-detail LOD at every distance: BO3's screen-size LOD thresholds are not converted\n";
        dump.report += "UNSUPPORTED_MODEL_VERTEX_DATA vertex colours, tangents and skin weights of BO3 model meshes are not written: every model is rigid on tag_origin\n";
        for (const auto& failure : failures)
            dump.report += "UNSUPPORTED_XMODEL " + failure + "\n";
        return dump;
    }

    void WriteModelFiles(const DumpedModel& model, const std::filesystem::path& folder)
    {
        Bounds bounds;
        const auto gltf = Gltf(model, bounds);
        const auto exportFile = folder / "model_export" / files::FromUtf8(model.name + "_lod0.gltf");
        const auto modelFile = folder / "xmodel" / files::FromUtf8(model.name + ".json");
        std::filesystem::create_directories(exportFile.parent_path());
        std::filesystem::create_directories(modelFile.parent_path());
        files::WriteText(exportFile, util::JsonDumps(gltf, 1) + '\n');
        files::WriteText(modelFile, util::JsonDumps(XModelJson(model, bounds), 4) + '\n');
    }
} // namespace w2b::t7
