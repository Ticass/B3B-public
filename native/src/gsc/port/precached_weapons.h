#pragma once
// Weapons a map's scripts precache, read from the translated scripts' syntax trees.

#include <filesystem>
#include <set>
#include <string>

namespace w2b::gsc::port
{
    // The weapon names the .gsc scripts under `root / folder` precache: string literals passed to
    // precacheitem, or to a script function that hands that parameter on to precacheitem at any depth (BO1
    // _loadout::add_weapon, _zombiemode_weapons::include_zombie_weapon). Lower case. Scripts are named by
    // their path from `root`, as calls qualify them.
    std::set<std::string> PrecachedWeapons(const std::filesystem::path& root, const std::filesystem::path& folder);
} // namespace w2b::gsc::port
