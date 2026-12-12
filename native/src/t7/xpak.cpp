#include "t7/xpak.h"

#include <lz4.h>

#include <array>
#include <span>
#include <cstring>
#include <format>
#include <fstream>
#include <stdexcept>

namespace w2b::t7
{
    namespace
    {
        // the archive header, measured on base.xpak and zm_initial.xpak: hashSize is hashCount 24-byte
        // entries, and the header's size field equals the file's
        namespace header
        {
            inline constexpr std::size_t bytes = 0x80;
            inline constexpr std::size_t hashCount = 0x30;
            inline constexpr std::size_t hashOffset = 0x38;
            inline constexpr std::size_t hashSize = 0x40;
            inline constexpr std::size_t hashEntry = 24; // key, offset, size
        }

        // a part is a run of blocks: a 0x80-byte header (u32 command count, u32, u32 commands[30]) then
        // the commands' data, the next header at the following 0x80 boundary. Command = size | flag << 24
        namespace block
        {
            inline constexpr std::size_t headerBytes = 0x80;
            inline constexpr std::size_t commands = 0x08;
            inline constexpr std::size_t maxCommands = 30;
            inline constexpr std::uint32_t sizeMask = 0xFFFFFF;
            inline constexpr std::uint32_t raw = 0x00;
            inline constexpr std::uint32_t lz4 = 0x03;
            // filler: every byte 0xCD (zm_initial.xpak, i_mlt_p7_zm_zod_grapple_hint_c's 1024x1024 part)
            inline constexpr std::uint32_t padding = 0xCF;
            // the largest chunk a command decompresses to: LZ4_decompress_safe stops at the data's own end
            inline constexpr int chunkCapacity = 1 << 22;
        }

        template <typename T>
        T Get(const std::uint8_t* bytes)
        {
            T value{};
            std::memcpy(&value, bytes, sizeof(T));
            return value;
        }

        std::vector<std::uint8_t> ReadBytes(std::ifstream& file, const std::filesystem::path& path, std::uint64_t offset, std::size_t size)
        {
            std::vector<std::uint8_t> bytes(size);
            file.seekg(static_cast<std::streamoff>(offset));
            if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
                throw std::runtime_error(std::format("{}: could not read {} bytes at 0x{:x}", path.string(), size, offset));
            return bytes;
        }

        void DecodeCommand(std::uint32_t flag, std::span<const std::uint8_t> data, std::vector<std::uint8_t>& out)
        {
            if (flag == block::padding)
                return;
            if (flag == block::raw)
            {
                out.insert(out.end(), data.begin(), data.end());
                return;
            }
            if (flag != block::lz4)
                throw std::runtime_error(std::format("xpak block command flag 0x{:x} is not read", flag));
            const auto start = out.size();
            out.resize(start + block::chunkCapacity);
            const int written = LZ4_decompress_safe(reinterpret_cast<const char*>(data.data()), reinterpret_cast<char*>(out.data() + start),
                                                    static_cast<int>(data.size()), block::chunkCapacity);
            if (written < 0)
                throw std::runtime_error("xpak LZ4 chunk does not decompress");
            out.resize(start + static_cast<std::size_t>(written));
        }
    } // namespace

    XpakArchives::XpakArchives(const std::filesystem::path& zoneFolder)
    {
        for (const auto& entry : std::filesystem::directory_iterator(zoneFolder))
        {
            if (entry.path().extension() != ".xpak")
                continue;
            std::ifstream file(entry.path(), std::ios::binary);
            const auto head = ReadBytes(file, entry.path(), 0, header::bytes);
            if (std::memcmp(head.data(), "KAPI", 4) != 0)
                throw std::runtime_error(entry.path().string() + " is not a KAPI xpak");
            const auto count = Get<std::uint64_t>(head.data() + header::hashCount);
            if (Get<std::uint64_t>(head.data() + header::hashSize) != count * header::hashEntry)
                throw std::runtime_error(entry.path().string() + ": hash table size is not 24 bytes an entry");
            const auto table = ReadBytes(file, entry.path(), Get<std::uint64_t>(head.data() + header::hashOffset), count * header::hashEntry);
            const auto archive = files_.size();
            files_.push_back(entry.path());
            for (std::size_t i = 0; i < count; ++i)
                archiveOfKey_.try_emplace(Get<std::uint64_t>(table.data() + i * header::hashEntry), archive);
        }
    }

    std::vector<std::uint8_t> XpakArchives::Read(const StreamedPart& part) const
    {
        const auto archive = archiveOfKey_.find(part.key);
        if (archive == archiveOfKey_.end())
            throw std::runtime_error(std::format("no xpak holds streamed part 0x{:016x}", part.key));
        const auto& path = files_[archive->second];
        std::ifstream file(path, std::ios::binary);
        const auto data = ReadBytes(file, path, part.offset, part.size);
        std::vector<std::uint8_t> out;
        std::size_t position = 0;
        while (position + block::headerBytes <= data.size())
        {
            const auto* head = data.data() + position;
            const auto count = Get<std::uint32_t>(head);
            if (count == 0 || count > block::maxCommands)
                break;
            position += block::headerBytes;
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto command = Get<std::uint32_t>(head + block::commands + i * 4);
                const auto size = command & block::sizeMask;
                if (position + size > data.size())
                    throw std::runtime_error(std::format("{}: streamed part 0x{:016x} block runs past its {} bytes", path.string(), part.key, part.size));
                DecodeCommand(command >> 24, std::span(data).subspan(position, size), out);
                position += size;
            }
            position = (position + block::headerBytes - 1) & ~(block::headerBytes - 1);
        }
        return out;
    }
} // namespace w2b::t7
