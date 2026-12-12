#include "source_game.h"

#include <array>
#include <stdexcept>
#include <string>
#include <system_error>

namespace w2b::source_game
{
    namespace fs = std::filesystem;

    const SourceGame& WorldAtWar()
    {
        static const SourceGame game{
            "T4", "World at War", "CoDWaW.exe", {"zone/english"}, {"patch", "common", "code_post_gfx"}, "nazi_zombie", "localized_", "sound,loadedsound",
            "fonts/objectiveFont", // weaponinfo in WaW's raw/ui/hud.menu: UI_FONT_OBJECTIVE
            "", // the Mod Tools' AssetViewer decodes WaW's wavelet IWIs
            VisionFilm::WorldAtWar, ProbeMips::MipZeroOnly};
        return game;
    }

    // BO1 splits its zones: zone/Common holds the game's, zone/<language> the
    // en_-prefixed localized copies.
    const SourceGame& BlackOps()
    {
        static const SourceGame game{
            "T5", "Black Ops", "BlackOps.exe", {"zone/Common", "zone/English"}, {"common_zombie_patch", "patch", "common_zombie", "common", "code_post_gfx"}, "zombie_",
            "en_", "soundbank,soundpatch",
            "fonts/extraBigFont", // weaponinfo_zombie in BO1's raw/ui/hud_zombie.menu: UI_FONT_EXTRABIG
            "BlackOps.exe", // its wavelet decoder sub_747BA0 reads the books from .rdata
            VisionFilm::BlackOps, // bloom_apply_ldr and postfx_color (sub_730700)
            ProbeMips::FullChain};
        return game;
    }

    namespace
    {
        const std::array<const SourceGame*, 2>& All()
        {
            static const std::array<const SourceGame*, 2> games{&WorldAtWar(), &BlackOps()};
            return games;
        }
    } // namespace

    const SourceGame* Installed(const fs::path& install)
    {
        std::error_code error;
        for (const auto* game : All())
            if (fs::is_regular_file(install / game->executable, error))
                return game;
        return nullptr;
    }

    const SourceGame& Detect(const fs::path& install)
    {
        if (const auto* game = Installed(install))
            return *game;
        throw std::runtime_error("no World at War or Black Ops install in " + install.string());
    }

    int ZoneRank(const SourceGame& game, const std::string_view zone)
    {
        if (zone.starts_with(game.mapZonePrefix))
            return 0;
        return zone.starts_with(game.localizedPrefix) ? 2 : 1;
    }

    fs::path FindZone(const SourceGame& game, const fs::path& install, const std::string_view zone)
    {
        std::error_code error;
        for (const auto folder : game.zoneFolders)
        {
            auto path = install / folder / (std::string(zone) + ".ff");
            if (fs::is_regular_file(path, error))
                return path;
        }
        return {};
    }
} // namespace w2b::source_game
