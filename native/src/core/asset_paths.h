#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace w2b::assets
{
    // A map compiler's generated blend material "*<layer ids>(<source materials>)"
    // is known by "*<layer ids>" alone: the dumpers name its file after that part.
    std::string_view MaterialId(std::string_view name);
    std::filesystem::path MaterialPath(std::string name);
    std::filesystem::path ImagePath(std::string name, std::string_view extension);
}
