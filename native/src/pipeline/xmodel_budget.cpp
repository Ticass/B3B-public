#include "pipeline/xmodel_budget.h"

#include "core/files.h"
#include "pipeline/finish.h"
#include "core/text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

namespace w2b::pipeline
{
    namespace
    {
        // the pool size Plutonium T6 reports when a zm map overflows it: "Exceeded limit of 2800 'xmodel' assets"
        constexpr std::size_t XModelPool = 2800;

        // the stock zones T6 zm loads under every mod map (console_zm.log "Loading fastfile"). Their en_ variants,
        // the dlc*_load_zm zones, ffotd_tu17_zm_147 and plutonium_zm carry no XModels
        constexpr std::string_view StockZones[] = {"code_post_gfx_zm", "common_zm", "patch_zm"};

        constexpr std::string_view RenamedPrefix = "waw_world_model/";

        std::set<std::string> ZoneXModels(const fs::path& unlinker, const fs::path& zone)
        {
            if (!fs::exists(zone))
                throw std::runtime_error("XModel budget: " + files::Utf8(zone) + " missing");
            const auto result = Captured({files::Utf8(unlinker), "--no-color", "--list", files::Utf8(zone)});
            if (result.exitCode)
                throw std::runtime_error("XModel budget: the unlinker could not list " + files::Utf8(zone));
            std::set<std::string> models;
            constexpr std::string_view marker = "xmodel, ";
            std::size_t start = 0;
            while (start < result.out.size())
            {
                auto end = result.out.find('\n', start);
                if (end == std::string::npos)
                    end = result.out.size();
                std::string_view line(result.out.data() + start, end - start);
                if (line.ends_with('\r'))
                    line.remove_suffix(1);
                if (line.starts_with(marker))
                    models.emplace(line.substr(marker.size()));
                start = end + 1;
            }
            return models;
        }

        std::vector<std::string> Lines(const std::string& text)
        {
            std::vector<std::string> lines;
            std::size_t start = 0;
            while (start < text.size())
            {
                auto end = text.find('\n', start);
                if (end == std::string::npos)
                    end = text.size();
                auto line = text.substr(start, end - start);
                if (line.ends_with('\r'))
                    line.pop_back();
                lines.push_back(std::move(line));
                start = end + 1;
            }
            return lines;
        }

        bool IsNameCharacter(char c)
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '/' || c == '-' || c == '.' || c == '@' || c == '$' || c == '~' || c == '&';
        }

        void AddWords(std::string_view text, std::set<std::string, std::less<>>& words)
        {
            std::size_t i = 0;
            while (i < text.size())
            {
                while (i < text.size() && !IsNameCharacter(text[i]))
                    ++i;
                const auto start = i;
                while (i < text.size() && IsNameCharacter(text[i]))
                    ++i;
                if (i > start)
                    words.emplace(text.substr(start, i - start));
            }
        }

        // every name the map's scripts, tables, entities, weapons and effects can hand the engine at runtime. The
        // model identity table names every model by design, so it does not count
        std::set<std::string, std::less<>> RuntimeNames(const fs::path& projectRoot)
        {
            std::set<std::string, std::less<>> words;
            for (const auto suffix : {".gsc", ".csc", ".csv", ".efx"})
                for (const auto& path : files::RGlob(projectRoot, suffix))
                    if (!path.lexically_relative(projectRoot).generic_string().starts_with("maps/mp/waw/_waw2bo2_models"))
                        AddWords(files::ReadText(path), words);
            for (const auto& path : files::RGlob(projectRoot / "content_source" / "weapons", ""))
                AddWords(files::ReadText(path), words);
            if (fs::exists(projectRoot / "BSP" / "entities.json"))
                AddWords(files::ReadText(projectRoot / "BSP" / "entities.json"), words);
            return words;
        }

        float ModelRadius(const fs::path& projectRoot, const std::string& name)
        {
            const auto path = projectRoot / "xmodel" / files::FromUtf8(name + ".json");
            if (!fs::exists(path))
                return 0.0f;
            const auto model = util::Json::parse(files::ReadText(path));
            float radiusSquared = 0.0f;
            if (model.contains("boneInfo"))
                for (const auto& bone : model["boneInfo"])
                    radiusSquared = std::max(radiusSquared, bone.value("radiusSquared", 0.0f));
            return std::sqrt(radiusSquared);
        }

        struct Candidate
        {
            std::string name;
            std::size_t placements = 0;
            float radius = 0.0f;

            // how much of the screen the model's placements can cover
            [[nodiscard]] float Footprint() const
            {
                return static_cast<float>(placements) * radius * radius;
            }
        };
    } // namespace

    std::vector<std::string> FitXModelPool(const XModelBudgetInput& input)
    {
        std::size_t loadedBeside = ZoneXModels(input.unlinker, input.modZone).size();
        for (const auto zone : StockZones)
            loadedBeside += ZoneXModels(input.unlinker, input.bo2 / "zone" / "all" / files::FromUtf8(std::string(zone) + ".ff")).size();
        auto zoneLines = Lines(files::ReadText(input.zoneFile));
        const auto mapModels = static_cast<std::size_t>(std::ranges::count_if(zoneLines, [](const std::string& l) { return l.starts_with("xmodel,"); }));
        if (loadedBeside >= XModelPool)
            throw std::runtime_error(std::format("XModel budget: the zones loaded beside the map already hold {} of T6's {} XModels", loadedBeside, XModelPool));
        const auto budget = XModelPool - loadedBeside;
        if (mapModels <= budget)
            return {};

        const auto placementsPath = input.projectRoot / "BSP" / "models.json";
        auto placements = util::Json::parse(files::ReadText(placementsPath));
        std::map<std::string, Candidate> byName;
        for (const auto& placement : placements["models"])
        {
            auto& candidate = byName[placement["name"].get<std::string>()];
            candidate.name = placement["name"].get<std::string>();
            ++candidate.placements;
        }
        const auto runtime = RuntimeNames(input.projectRoot);
        std::vector<Candidate> candidates;
        for (auto& [name, candidate] : byName)
        {
            const auto shortName = name.starts_with(RenamedPrefix) ? name.substr(RenamedPrefix.size()) : name;
            if (runtime.contains(name) || runtime.contains(shortName))
                continue;
            candidate.radius = ModelRadius(input.projectRoot, name);
            candidates.push_back(candidate);
        }
        const auto excess = mapModels - budget;
        if (candidates.size() < excess)
            throw std::runtime_error(std::format("XModel budget: the map zone holds {} XModels, {} over T6's pool beside {} loaded with it, and only {} are "
                                                 "placed by static models alone",
                                                 mapModels, excess, loadedBeside, candidates.size()));
        std::ranges::sort(candidates, {}, &Candidate::Footprint);
        candidates.resize(excess);

        std::vector<std::string> report{std::format("XMODEL_POOL_TRIMMED {} of the map's {} XModels are not linked: T6's pool holds {}, and the zones loaded "
                                                    "beside the map hold {}. Dropped, smallest footprint (placements x radius^2) first:",
                                                    excess, mapModels, XModelPool, loadedBeside)};
        std::set<std::string> dropped;
        for (const auto& candidate : candidates)
        {
            dropped.insert(candidate.name);
            report.push_back(std::format("  {} x{} radius {:.1f}", candidate.name, candidate.placements, candidate.radius));
        }
        auto& models = placements["models"];
        models.erase(std::remove_if(models.begin(), models.end(), [&](const util::Json& p) { return dropped.contains(p["name"].get<std::string>()); }),
                     models.end());
        files::WriteText(placementsPath, util::JsonDumps(placements, 1) + '\n');
        std::erase_if(zoneLines, [&](const std::string& l) { return l.starts_with("xmodel,") && dropped.contains(l.substr(7)); });
        std::string zoneText;
        for (const auto& line : zoneLines)
            zoneText += line + '\n';
        files::WriteText(input.zoneFile, zoneText);
        return report;
    }
} // namespace w2b::pipeline
