#pragma once
// Read-only access to a running Black Ops III process. The converter reads a
// loaded map's world assets from the game's asset pools: T7 fastfiles are one
// serial stream, so reading the world from disk needs a loader for every asset
// type stored before it.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace w2b::t7
{
    class ProcessMemory
    {
    public:
        // the first running process whose executable is one of the names; throws when none runs
        static ProcessMemory Attach(const std::vector<std::wstring_view>& executables);

        [[nodiscard]] const std::string& Executable() const { return executable; }
        // the full path of the game's executable: its zone/ folder holds the xpaks streamed images come from
        [[nodiscard]] std::filesystem::path ExecutablePath() const;

        // every mapped PE image: the BOIII client maps the game's own image beside its executable
        [[nodiscard]] std::vector<std::uint64_t> ImageBases() const;

        void Read(std::uint64_t address, void* destination, std::size_t size) const;
        [[nodiscard]] bool TryRead(std::uint64_t address, void* destination, std::size_t size) const;

        template <typename T>
        [[nodiscard]] T One(std::uint64_t address) const
        {
            T value{};
            Read(address, &value, sizeof(T));
            return value;
        }

        template <typename T>
        [[nodiscard]] std::vector<T> Array(std::uint64_t address, std::size_t count) const
        {
            std::vector<T> values(count);
            if (count)
                Read(address, values.data(), count * sizeof(T));
            return values;
        }

        // a NUL-terminated string; empty for a null pointer
        [[nodiscard]] std::string String(std::uint64_t address, std::size_t limit = 1 << 24) const;

    private:
        struct Handle;
        ProcessMemory(std::shared_ptr<Handle> process, std::string name);

        std::shared_ptr<Handle> handle;
        std::string executable;
    };
} // namespace w2b::t7
