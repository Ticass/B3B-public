#include "textures/iwi_file.h"

#include "textures/iwi.h"

namespace w2b::textures
{
    namespace
    {
        unsigned Read16(std::string_view data, std::size_t offset)
        {
            return static_cast<unsigned char>(data[offset]) |
                   (static_cast<unsigned>(static_cast<unsigned char>(data[offset + 1])) << 8);
        }

        void Put32(std::string& bytes, std::size_t offset, unsigned value)
        {
            for (unsigned i = 0; i < 4; ++i)
                bytes[offset + i] = static_cast<char>((value >> (8 * i)) & 0xff);
        }
    }

    std::optional<IwiFileHeader> ReadIwiFile(std::string_view blob)
    {
        std::size_t dataOffset = 0;
        if (blob.starts_with("IWi\x06"))
            dataOffset = 28;
        else if (blob.starts_with("IWi\x0d"))
            dataOffset = 48;
        if (!dataOffset || blob.size() < dataOffset)
            return std::nullopt;
        return IwiFileHeader{static_cast<unsigned char>(blob[4]), static_cast<unsigned char>(blob[5]),
                             Read16(blob, 6), Read16(blob, 8), Read16(blob, 10), dataOffset};
    }

    bool IsWaveletIwi(std::string_view blob)
    {
        const auto header = ReadIwiFile(blob);
        return header && header->format >= 6 && header->format <= 10;
    }

    std::string PackDdsHeader(const DdsHeader& header)
    {
        std::string result(128, '\0');
        result.replace(0, 4, "DDS ");
        Put32(result, 4, 124);
        Put32(result, 8, header.flags);
        Put32(result, 12, header.height);
        Put32(result, 16, header.width);
        Put32(result, 20, header.pitch);
        Put32(result, 28, header.mips);
        Put32(result, 76, 32);
        for (std::size_t i = 0; i < header.pixelFormat.size(); ++i)
            Put32(result, 80 + i * 4, header.pixelFormat[i]);
        Put32(result, 108, header.caps);
        Put32(result, 112, header.caps2);
        return result;
    }

    std::string BlockCompressedDds(unsigned format, unsigned width, unsigned height, const std::vector<std::string>& levels)
    {
        unsigned fourcc = 0;
        switch (static_cast<Format>(format))
        {
        case Format::dxt1: fourcc = 0x31545844; break; // "DXT1"
        case Format::dxt5: fourcc = 0x35545844; break; // "DXT5"
        case Format::dxn: fourcc = 0x32495441; break;  // "ATI2", read as DXN by ReadDds
        default: throw TextureError("BlockCompressedDds: DXT1, DXT5 or DXN only");
        }
        if (levels.empty())
            throw TextureError("BlockCompressedDds: no mip levels");
        const auto mips = static_cast<unsigned>(levels.size());
        auto result = PackDdsHeader({0xa1007, width, height, static_cast<unsigned>(levels[0].size()), mips, mips > 1 ? 0x401008u : 0x1000u, 0, {4, fourcc}});
        for (const auto& level : levels)
            result.append(level);
        return result;
    }

    std::string RgbaDds(unsigned width, unsigned height, const std::vector<std::vector<std::uint8_t>>& levels)
    {
        if (levels.empty())
            throw TextureError("RgbaDds: no mip levels");
        const auto mips = static_cast<unsigned>(levels.size());
        // D3DFMT_A8R8G8B8: B, G, R, A in memory
        auto result = PackDdsHeader({0x2100f, width, height, width * 4u, mips, mips > 1 ? 0x401008u : 0x1000u, 0,
                                     {0x41, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000}});
        for (const auto& level : levels)
            for (std::size_t i = 0; i + 3 < level.size(); i += 4)
            {
                const char pixel[4] = {static_cast<char>(level[i + 2]), static_cast<char>(level[i + 1]), static_cast<char>(level[i]), static_cast<char>(level[i + 3])};
                result.append(pixel, 4);
            }
        return result;
    }

    std::optional<std::string> CompressedIwiToDds(std::string_view blob)
    {
        const auto header = ReadIwiFile(blob);
        if (!header || (header->flags & (cubemap | volumeMap)) || header->depth != 1)
            return std::nullopt;
        unsigned fourcc = 0;
        switch (static_cast<Format>(header->format))
        {
        case Format::dxt1: fourcc = 0x31545844; break;
        case Format::dxt3: fourcc = 0x33545844; break;
        case Format::dxt5: fourcc = 0x35545844; break;
        case Format::rgba: break; // D3DFMT_A8R8G8B8: B, G, R, A in memory (Schloss der Toten's 512x512 perk icons)
        default: return std::nullopt;
        }
        const auto count = header->flags & noMipmaps ? 1u : FullMipCount(header->width, header->height);
        std::array<std::string_view, 16> levels{};
        std::size_t end = blob.size();
        unsigned mips = 0;
        for (; mips < count; ++mips)
        {
            const auto size = MipSize(static_cast<Format>(header->format), header->width, header->height, 1, mips);
            if (size > end - header->dataOffset)
                break;
            end -= size;
            levels[mips] = blob.substr(end, size);
        }
        if (!mips)
            return std::nullopt;
        auto result = fourcc ? PackDdsHeader({0xa1007, header->width, header->height, static_cast<unsigned>(levels[0].size()),
                                             mips, mips > 1 ? 0x401008u : 0x1000u, 0, {4, fourcc}})
                             : PackDdsHeader({0x2100f, header->width, header->height, header->width * 4u,
                                             mips, mips > 1 ? 0x401008u : 0x1000u, 0,
                                             {0x41, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000}});
        result.reserve(128 + blob.size() - end);
        for (unsigned i = 0; i < mips; ++i)
            result.append(levels[i]);
        return result;
    }
}
