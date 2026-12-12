#include "t7/process_memory.h"

#include "core/files.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

namespace w2b::t7
{
    struct ProcessMemory::Handle
    {
        HANDLE process = nullptr;
        ~Handle()
        {
            if (process)
                CloseHandle(process);
        }
    };

    namespace
    {
        constexpr std::uint64_t userSpaceEnd = 0x7FFFFFFFFFFF;

        bool SameName(std::wstring_view a, std::wstring_view b)
        {
            return a.size() == b.size() && CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        DWORD FindProcess(const std::vector<std::wstring_view>& executables, std::wstring& found)
        {
            const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snapshot == INVALID_HANDLE_VALUE)
                throw std::runtime_error("could not list running processes");
            PROCESSENTRY32W entry{.dwSize = sizeof(PROCESSENTRY32W)};
            DWORD id = 0;
            for (BOOL more = Process32FirstW(snapshot, &entry); more && !id; more = Process32NextW(snapshot, &entry))
            {
                const auto match = std::ranges::find_if(executables, [&](auto name) { return SameName(entry.szExeFile, name); });
                if (match == executables.end())
                    continue;
                id = entry.th32ProcessID;
                found = entry.szExeFile;
            }
            CloseHandle(snapshot);
            return id;
        }

        bool StartsAllocation(const MEMORY_BASIC_INFORMATION& region)
        {
            return region.State == MEM_COMMIT && region.BaseAddress == region.AllocationBase && !(region.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        }
    } // namespace

    ProcessMemory::ProcessMemory(std::shared_ptr<Handle> process, std::string name) : handle(std::move(process)), executable(std::move(name))
    {
    }

    ProcessMemory ProcessMemory::Attach(const std::vector<std::wstring_view>& executables)
    {
        std::wstring name;
        const DWORD id = FindProcess(executables, name);
        if (!id)
            throw std::runtime_error("Black Ops III is not running: start it and load the map first");
        auto process = std::make_shared<Handle>();
        process->process = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, id);
        if (!process->process)
            throw std::runtime_error(std::format("could not open the game process {} (error {})", id, GetLastError()));
        return {std::move(process), files::Utf8(name)};
    }

    std::filesystem::path ProcessMemory::ExecutablePath() const
    {
        std::array<wchar_t, 32768> path{};
        auto size = static_cast<DWORD>(path.size());
        if (!QueryFullProcessImageNameW(handle->process, 0, path.data(), &size))
            throw std::runtime_error(std::format("could not read the path of {} (error {})", executable, GetLastError()));
        return std::filesystem::path(std::wstring(path.data(), size));
    }

    std::vector<std::uint64_t> ProcessMemory::ImageBases() const
    {
        std::vector<std::uint64_t> bases;
        MEMORY_BASIC_INFORMATION region{};
        for (std::uint64_t address = 0; address < userSpaceEnd; address = reinterpret_cast<std::uint64_t>(region.BaseAddress) + region.RegionSize)
        {
            if (!VirtualQueryEx(handle->process, reinterpret_cast<LPCVOID>(address), &region, sizeof(region)))
                break;
            std::array<char, 2> magic{};
            const auto base = reinterpret_cast<std::uint64_t>(region.BaseAddress);
            if (StartsAllocation(region) && TryRead(base, magic.data(), magic.size()) && magic == std::array{'M', 'Z'})
                bases.push_back(base);
        }
        return bases;
    }

    bool ProcessMemory::TryRead(std::uint64_t address, void* destination, std::size_t size) const
    {
        SIZE_T read = 0;
        return ReadProcessMemory(handle->process, reinterpret_cast<LPCVOID>(address), destination, size, &read) && read == size;
    }

    void ProcessMemory::Read(std::uint64_t address, void* destination, std::size_t size) const
    {
        if (!TryRead(address, destination, size))
            throw std::runtime_error(std::format("could not read {} bytes of game memory at 0x{:x}", size, address));
    }

    std::string ProcessMemory::String(std::uint64_t address, std::size_t limit) const
    {
        std::string text;
        if (!address)
            return text;
        constexpr std::uint64_t page = 0x1000;
        char buffer[page];
        for (auto cursor = address; cursor - address < limit;)
        {
            // never read past the page the cursor is in: the next one may not be mapped
            const auto size = static_cast<std::size_t>(page - cursor % page);
            Read(cursor, buffer, size);
            const auto end = std::find(buffer, buffer + size, '\0');
            text.append(buffer, end);
            if (end != buffer + size)
                return text;
            cursor += size;
        }
        throw std::runtime_error(std::format("game string at 0x{:x} is longer than {} bytes", address, limit));
    }
} // namespace w2b::t7
