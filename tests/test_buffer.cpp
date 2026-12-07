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

#include "utils/buffer.h"

#include <array>

TEST_CASE("Buffer get on empty buffer returns false")
{
    Buffer<int> buffer;
    int value = -1;

    CHECK_FALSE(buffer.get(value));
    CHECK(value == -1);
}

TEST_CASE("Buffer put/get delivers the queued value once")
{
    Buffer<int> buffer;
    buffer.put(42);

    int value = 0;
    CHECK(buffer.get(value));
    CHECK(value == 42);

    // The value is consumed: a second get must report "nothing queued"
    CHECK_FALSE(buffer.get(value));
}

TEST_CASE("Buffer keeps only the newest queued value")
{
    Buffer<int> buffer;
    buffer.put(1);
    buffer.put(2);
    buffer.put(3);

    int value = 0;
    CHECK(buffer.get(value));
    CHECK(value == 3);
    CHECK_FALSE(buffer.get(value));
}

TEST_CASE("Buffer works with non-trivial types")
{
    Buffer<std::array<uint8_t, 4>> buffer;

    const std::array<uint8_t, 4> first = { 1, 2, 3, 4 };
    const std::array<uint8_t, 4> second = { 9, 8, 7, 6 };

    buffer.put(first);
    buffer.put(second);

    std::array<uint8_t, 4> value = {};
    CHECK(buffer.get(value));
    CHECK(value == second);
}
