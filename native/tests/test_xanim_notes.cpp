// Where a raw xanim's notes start (sound/bank.cpp), across raw versions.
#include "sound/bank.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>

namespace
{
    // header: version, frames, bones (none), flags, asset type, frame rate
    std::string Header(const uint16_t version, const uint8_t flags)
    {
        std::string raw;
        const auto u16 = [&](const uint16_t v) { raw.append(reinterpret_cast<const char*>(&v), 2); };
        u16(version);
        u16(10);
        u16(0);
        raw += static_cast<char>(flags);
        raw += '\0';
        u16(30);
        return raw;
    }

    std::string U16(const uint16_t v)
    {
        return std::string(reinterpret_cast<const char*>(&v), 2);
    }
} // namespace

TEST_CASE("notes follow the header when there is no motion")
{
    CHECK(w2b::sound::NotificationOffsetOf(Header(17, 0) + std::string(1, '\0')) == 10);
    CHECK(w2b::sound::NotificationOffsetOf(Header(19, 0) + std::string(1, '\0')) == 10);
}

TEST_CASE("a streamable BO1 raw carries its primed length after the header")
{
    const auto raw = Header(19, 0x8) + std::string(4, '\0') + std::string(1, '\0');
    CHECK(w2b::sound::NotificationOffsetOf(raw) == 14);
}

TEST_CASE("a 3D delta rotation stores three components a frame")
{
    // one constant rotation, then no translation
    const auto delta = U16(1) + std::string(6, '\0') + U16(0);
    CHECK(w2b::sound::NotificationOffsetOf(Header(19, 0x80 | 0x4 | 0x2) + delta + std::string(1, '\0')) == 10 + delta.size());
    // the 2D form stores one
    const auto flat = U16(1) + std::string(2, '\0') + U16(0);
    CHECK(w2b::sound::NotificationOffsetOf(Header(17, 0x2) + flat + std::string(1, '\0')) == 10 + flat.size());
}

TEST_CASE("raw versions outside 17 to 19 are refused")
{
    CHECK_THROWS(w2b::sound::NotificationOffsetOf(Header(20, 0) + std::string(1, '\0')));
}
