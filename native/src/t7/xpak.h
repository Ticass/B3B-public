#pragma once
// Black Ops III's streamed data: the zone/*.xpak archives ("KAPI") the game streams image mips from.

#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace w2b::t7
{
    struct StreamedPart
    {
        std::uint64_t key = 0;
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
    };

    class XpakArchives
    {
    public:
        // indexes the hash tables of every .xpak in the folder
        explicit XpakArchives(const std::filesystem::path& zoneFolder);

        // the part's decompressed bytes; throws when no archive holds its key
        [[nodiscard]] std::vector<std::uint8_t> Read(const StreamedPart& part) const;

    private:
        std::vector<std::filesystem::path> files_;
        std::unordered_map<std::uint64_t, std::size_t> archiveOfKey_;
    };
} // namespace w2b::t7
