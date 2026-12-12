#include "t7/dump.h"

#include "core/parallel.h"
#include "t7/memory_clip.h"
#include "t7/memory_materials.h"
#include "t7/memory_models.h"
#include "t7/memory_world.h"
#include "t7/world_files.h"
#include "t7/xpak.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <set>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        // the executables a BO3 session runs in: the Steam game, or the BOIII client that maps it
        const std::vector<std::wstring_view> gameExecutables{L"BlackOps3.exe", L"boiii.exe"};

        void WriteText(const std::filesystem::path& file, const std::string& text)
        {
            std::filesystem::create_directories(file.parent_path());
            std::ofstream out(file, std::ios::binary);
            if (!out || !out.write(text.data(), static_cast<std::streamsize>(text.size())))
                throw std::runtime_error("could not write " + file.string());
        }

        // the dumped materials' names: the converter draws each with a BO2 stand-in technique instead of
        // taking it for a reference BO3 leaves undefined (pipeline/bridge_stage.cpp AddUnreadMaterialFallbacks)
        std::string UnreadMaterials(const std::vector<DumpedMaterial>& materials)
        {
            std::string text;
            for (const auto& material : materials)
                text += material.name + '\n';
            return text;
        }

        // placements of models that were read; the others are reported with their model
        std::string KeepReadModels(RenderWorld& world, const std::vector<DumpedModel>& models)
        {
            std::set<std::string> read;
            for (const auto& model : models)
                read.insert(model.name);
            const auto removed = std::erase_if(world.staticModels, [&](const StaticModel& placement) { return !read.contains(placement.model); });
            return std::format("{} static model placements written, {} dropped with their unread XModel\n", world.staticModels.size(), removed);
        }

        std::set<std::uint64_t> MaterialAddresses(const RenderWorld& world, const ModelDump& models)
        {
            auto addresses = models.materials;
            for (const auto& surface : world.surfaces)
                addresses.insert(surface.materialAddress);
            return addresses;
        }
    } // namespace

    std::string DumpLoadedMap(const std::filesystem::path& folder)
    {
        const auto game = AttachGame(gameExecutables);
        auto world = ReadRenderWorld(game);
        auto clip = ReadCollisionWorld(game);
        const XpakArchives xpaks(game.memory.ExecutablePath().parent_path() / "zone");
        // the converter's map layout, maps/<map>.d3dbsp (pipeline/driver.cpp WorldName): BO3's
        // maps/zm/ subfolder is dropped, as T6 keeps zombie worlds at maps/mp/ under its own name
        const auto name = "maps/" + world.baseName + ".d3dbsp";
        world.name = clip.world.name = name;
        const auto models = ReadStaticModelMeshes(game, world, xpaks);
        parallel::For(models.models.size(), [&](std::size_t i) { WriteModelFiles(models.models[i], folder); });
        const auto placements = KeepReadModels(world, models.models);
        WriteRenderWorld(folder / "waw2bo2" / (name + ".gfx.bin"), world, static_cast<std::uint32_t>(clip.world.models.size()));
        WriteText(folder / (name + ".ents"), ReadEntityString(game));
        world::WriteCollisionWorld(folder / "waw2bo2" / (name + ".clip.bin"), clip.world);
        const auto materials = DumpMaterials(game, MaterialAddresses(world, models), xpaks, folder);
        WriteText(folder / "waw2bo2" / (name + ".unread_materials.txt"), UnreadMaterials(materials.materials));
        WriteText(folder / "waw2bo2" / (name + ".material_images.txt"), MaterialImageList(materials.materials));
        WriteText(folder / "waw2bo2" / (name + ".material_techsets.txt"), MaterialTechniqueList(materials.materials));

        std::string report = std::format("game {} image 0x{:x}\nworld {} ({})\n{} vertices, {} indices, {} surfaces\n",
                                         game.memory.Executable(), game.image, world.name, world.baseName,
                                         world.positions.size(), world.indices.size(), world.surfaces.size());
        report += "UNVERIFIED binormal sign: written as +1, BO3's tangent sign bits are not read yet\n";
        report += models.report;
        report += placements;
        report += clip.report;
        report += materials.report;
        report += std::format("UNSUPPORTED_BRUSH_MODEL_SURFACES the {} brush models' draw surfaces are written as the world's: GfxBrushModel is not read yet\n",
                              clip.world.models.size() - 1);
        WriteText(folder / "t7_dump_report.txt", report);
        return report;
    }
} // namespace w2b::t7
