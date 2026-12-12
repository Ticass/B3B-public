#include "core/asset_paths.h"

#include "core/files.h"

#include <algorithm>

namespace w2b::assets
{
    std::string_view MaterialId(const std::string_view name)
    {
        return name.starts_with('*') ? name.substr(0, name.find('(')) : name;
    }

    std::filesystem::path MaterialPath(std::string name)
    {
        const bool generated = name.starts_with('*');
        if (generated)
        {
            name = MaterialId(name);
            std::ranges::replace(name, '*', '_');
        }
        return std::filesystem::path(generated ? "materials/generated" : "materials") / files::FromUtf8(name + ".json");
    }

    std::filesystem::path ImagePath(std::string name, std::string_view extension)
    {
        std::ranges::replace(name, '*', '_');
        name += extension;
        return std::filesystem::path("images") / files::FromUtf8(name);
    }
}
