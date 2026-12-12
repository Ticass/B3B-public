#pragma once
// The game a map is converted from. Everything the converter knows about a
// source game's install is here, as data: callers ask, they never branch on
// which game it is.

#include <filesystem>
#include <string_view>
#include <vector>

namespace w2b::source_game
{
    // the post-process grade a vision file drives
    enum class VisionFilm
    {
        WorldAtWar, // contrast, brightness, desaturation and a dark-light tint
        BlackOps,   // a filmic S-curve, then a colour film in dark, mid and light zones
    };

    // which reflection probe mips reach the GPU; the shaders pick the mip by gloss
    enum class ProbeMips
    {
        MipZeroOnly, // WaW: faces upload largest mip first with PreLoad after each lock (sub_70F790, sub_73B8D0)
        FullChain,   // BO1: each face uploads smallest mip first, mip 0 last (sub_736370, MIPCUBEMAP in sub_6B6C70)
    };

    struct SourceGame
    {
        std::string_view engine; // OAT's game tag: the unlinker detects it from the zone header
        std::string_view title;
        std::string_view executable; // the file that identifies an install
        std::vector<std::string_view> zoneFolders; // relative to the install, unlocalized first
        std::vector<std::string_view> baseZones; // zones a zombies session always loads, newest (overriding) first
        std::string_view mapZonePrefix; // the stock zombies map zones
        std::string_view localizedPrefix; // a language's copy of a zone
        std::string_view soundAssetTypes; // OAT's asset types of its sound aliases and loaded sounds, comma-separated
        std::string_view weaponInfoFont; // the font of the stock zombies weaponinfo menu's clip, stock and weapon name texts
        std::string_view waveletBooks; // the install file holding the wavelet image code books; empty when only the Mod Tools have them
        VisionFilm visionFilm;
        ProbeMips probeMips;
    };

    const SourceGame& WorldAtWar();
    const SourceGame& BlackOps();

    // the source game installed in the folder; null when none is
    const SourceGame* Installed(const std::filesystem::path& install);
    // throws std::runtime_error naming the folder when no source game is installed there
    const SourceGame& Detect(const std::filesystem::path& install);

    // Stock zone search order: the game's zombies map zones, then the rest,
    // localized zones last.
    int ZoneRank(const SourceGame& game, std::string_view zone);

    // The zone file in the first of the game's zone folders that holds it;
    // empty when none does.
    std::filesystem::path FindZone(const SourceGame& game, const std::filesystem::path& install, std::string_view zone);
} // namespace w2b::source_game
