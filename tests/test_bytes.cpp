/*
 * Copyright (C) 2026 Dylan Chau
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "doctest/doctest.h"

#include "utils/bytes.h"

#include <array>
#include <cstring>

TEST_CASE("Bytes::padding computes alignment padding")
{
    CHECK(Bytes::padding<uint8_t>(0) == 0);
    CHECK(Bytes::padding<uint8_t>(7) == 0);
    CHECK(Bytes::padding<uint16_t>(0) == 0);
    CHECK(Bytes::padding<uint16_t>(1) == 1);
    CHECK(Bytes::padding<uint16_t>(3) == 1);
    CHECK(Bytes::padding<uint32_t>(0) == 0);
    CHECK(Bytes::padding<uint32_t>(1) == 3);
    CHECK(Bytes::padding<uint32_t>(5) == 3);
    CHECK(Bytes::padding<uint32_t>(4) == 0);
    CHECK(Bytes::padding<uint64_t>(9) == 7);
}

TEST_CASE("Bytes append/toStruct round-trips a POD")
{
    struct Sample
    {
        uint32_t value;
        uint16_t small;
        int8_t flag;
    };

    Bytes bytes;
    const Sample sample = { 0xDEADBEEF, 0x1234, -7 };
    bytes.append(sample);
    REQUIRE(bytes.size() == sizeof(Sample));

    const Sample *read = bytes.toStruct<Sample>();
    CHECK(read->value == 0xDEADBEEF);
    CHECK(read->small == 0x1234);
    CHECK(read->flag == -7);
}

TEST_CASE("Bytes append/toStruct round-trips with offset")
{
    Bytes bytes;
    bytes.pad(3);

    const uint32_t value = 0xCAFEBABE;
    bytes.append(value);
    REQUIRE(bytes.size() == 7);

    CHECK(*bytes.toStruct<uint32_t>(3) == 0xCAFEBABE);
    CHECK(bytes[0] == 0x00); // pad bytes remain zero
    CHECK(bytes[1] == 0x00);
    CHECK(bytes[2] == 0x00);
}

TEST_CASE("Bytes concatenates via append(Bytes)")
{
    Bytes first = { 0x01, 0x02, 0x03 };
    Bytes second = { 0x04, 0x05 };

    first.append(second);
    REQUIRE(first.size() == 5);
    CHECK(first[0] == 0x01);
    CHECK(first[4] == 0x05);

    const Bytes third = { 0x09 };
    CHECK(first == Bytes(first.raw(), first.raw() + first.size()));
    CHECK(first != third);
}

TEST_CASE("Bytes iterator range append")
{
    const uint8_t source[] = { 0xAA, 0xBB, 0xCC, 0xDD };

    Bytes bytes;
    const Bytes range(source, source + 3);
    bytes.append(range.begin(), range.end());
    REQUIRE(bytes.size() == 3);
    CHECK(bytes[2] == 0xCC);
}

TEST_CASE("Bytes pad and clear")
{
    Bytes bytes = { 0x01 };
    bytes.pad(3);
    REQUIRE(bytes.size() == 4);
    CHECK(bytes[1] == 0x00);
    CHECK(bytes[3] == 0x00);

    bytes.clear();
    CHECK(bytes.size() == 0);
}

TEST_CASE("Bytes copy fills a std::array")
{
    const uint8_t source[] = { 1, 2, 3, 4 };

    Bytes bytes(source, source + sizeof(source));
    std::array<uint8_t, 4> destination = {};
    bytes.copy(destination);
    CHECK(destination[0] == 1);
    CHECK(destination[3] == 4);
}

TEST_CASE("Bytes sub-range constructor skips both ends")
{
    const uint8_t source[] = { 0, 1, 2, 3, 4, 5, 6, 7 };

    Bytes bytes(source, source + sizeof(source));
    Bytes middle(bytes, 2, 3); // skip 2 from front, 3 from back
    REQUIRE(middle.size() == 3);
    CHECK(middle[0] == 2);
    CHECK(middle[2] == 4);
}

TEST_CASE("Bytes operator[] is writable")
{
    Bytes bytes(4);
    bytes[2] = 0xFF;
    CHECK(bytes[2] == 0xFF);
    CHECK(bytes[0] == 0x00);
}

TEST_CASE("FixedBytes exposes a prefix as Bytes")
{
    FixedBytes<8> fixed;
    std::memcpy(fixed.raw(), "ABCDEFGH", 8);

    Bytes prefix = fixed.toBytes(4);
    REQUIRE(prefix.size() == 4);
    CHECK(prefix == Bytes({ 'A', 'B', 'C', 'D' }));
    CHECK(fixed.size() == 8);
}
