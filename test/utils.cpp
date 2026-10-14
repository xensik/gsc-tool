// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/reader.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/utils/writer.hpp"
#include "xsk/utils/zlib.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace xsk::utils;

TEST_CASE("reader: default construction", "[utils][reader]")
{
    reader r;
    REQUIRE(r.pos() == 0);
    REQUIRE_FALSE(r.is_avail());
}

TEST_CASE("reader: read integers", "[utils][reader]")
{
    // little-endian: 0x04030201
    std::vector<u8> data = { 0x01, 0x02, 0x03, 0x04 };
    reader r(data);

    SECTION("read u8")
    {
        REQUIRE(r.read<u8>() == 0x01);
        REQUIRE(r.pos() == 1);
    }

    SECTION("read u16")
    {
        REQUIRE(r.read<u16>() == 0x0201);
        REQUIRE(r.pos() == 2);
    }

    SECTION("read u32")
    {
        REQUIRE(r.read<u32>() == 0x04030201);
        REQUIRE(r.pos() == 4);
    }
}

TEST_CASE("reader: byte swap (big-endian)", "[utils][reader]")
{
    std::vector<u8> data = { 0x01, 0x02, 0x03, 0x04 };
    reader r(data, true);

    SECTION("u16 swap")
    {
        REQUIRE(r.read<u16>() == 0x0102);
    }

    SECTION("u32 swap")
    {
        REQUIRE(r.read<u32>() == 0x01020304);
    }
}

TEST_CASE("reader: seek and position", "[utils][reader]")
{
    std::vector<u8> data = { 0xAA, 0xBB, 0xCC, 0xDD };
    reader r(data);

    r.seek(2);
    REQUIRE(r.pos() == 2);
    REQUIRE(r.read<u8>() == 0xCC);

    r.seek_neg(2);
    REQUIRE(r.pos() == 1);
    REQUIRE(r.read<u8>() == 0xBB);
}

TEST_CASE("reader: read c-string", "[utils][reader]")
{
    std::vector<u8> data = { 'h', 'e', 'l', 'l', 'o', '\0', 0xFF };
    reader r(data);

    auto str = r.read_cstr();
    REQUIRE(str == "hello");
    REQUIRE(r.pos() == 6);
}

TEST_CASE("reader: alignment", "[utils][reader]")
{
    std::vector<u8> data(16, 0);
    reader r(data);

    r.seek(3);
    auto padded = r.align(4);
    REQUIRE(r.pos() == 4);
    REQUIRE(padded == 1);
}

TEST_CASE("writer: default construction", "[utils][writer]")
{
    writer w;
    REQUIRE(w.pos() == 0);
}

TEST_CASE("writer: write and verify via reader", "[utils][writer]")
{
    writer w;
    w.write<u32>(0xDEADBEEF);
    w.write<u16>(0xCAFE);
    w.write<u8>(0x42);

    auto data = w.data();
    auto size = w.pos();

    reader r({ data, size });
    REQUIRE(r.read<u32>() == 0xDEADBEEF);
    REQUIRE(r.read<u16>() == 0xCAFE);
    REQUIRE(r.read<u8>() == 0x42);
}

TEST_CASE("writer: byte swap (big-endian)", "[utils][writer]")
{
    writer w(true);
    w.write<u32>(0x01020304);

    reader r({ w.data(), w.pos() });
    REQUIRE(r.read<u8>() == 0x01);
    REQUIRE(r.read<u8>() == 0x02);
    REQUIRE(r.read<u8>() == 0x03);
    REQUIRE(r.read<u8>() == 0x04);
}

TEST_CASE("writer: c-string", "[utils][writer]")
{
    writer w;
    w.write_cstr("test");

    reader r({ w.data(), w.pos() });
    REQUIRE(r.read_cstr() == "test");
}

TEST_CASE("writer: alignment", "[utils][writer]")
{
    writer w;
    w.write<u8>(0xFF);
    w.write<u8>(0xFF);
    w.write<u8>(0xFF);
    auto padded = w.align(4);
    REQUIRE(w.pos() == 4);
    REQUIRE(padded == 1);
}

TEST_CASE("zlib: compress and decompress round-trip", "[utils][zlib]")
{
    std::vector<u8> original(1024);
    for (usize i = 0; i < original.size(); i++)
        original[i] = static_cast<u8>(i & 0xFF);

    auto compressed = zlib::compress(original);
    REQUIRE_FALSE(compressed.empty());
    REQUIRE(compressed.size() < original.size());

    auto decompressed = zlib::decompress(compressed, static_cast<u32>(original.size()));
    REQUIRE(decompressed == original);
}

TEST_CASE("zlib: empty data", "[utils][zlib]")
{
    std::vector<u8> empty;
    auto compressed = zlib::compress(empty);
    auto decompressed = zlib::decompress(compressed, 0);
    REQUIRE(decompressed.empty());
}

// Text assembly: a bare operand is taken as it is, an awkward one is printed as a
// literal and decoded when read back. to_operand and parse_operands have to agree.

TEST_CASE("string: assembly operands round trip", "[utils][string]")
{
    auto const words = std::vector<std::string>{ "OP_GetFloat", "0.5", "-1024", "maps/mp/_utility", "maps\\mp\\_utility", "_id_A1B2" };

    for (auto const& word : words)
    {
        REQUIRE(utils::string::to_operand(word) == word);
    }

    auto const awkward = std::vector<std::string>{ "", "abort forfeit", "say \"hi\"", "tab\there", "line\nbreak", "back\\slash end\\" };
    auto line = std::string{ "  OP_Test" };

    for (auto const& entry : words)
        line += " " + utils::string::to_operand(entry);

    for (auto const& entry : awkward)
        line += "  " + utils::string::to_operand(entry);

    auto const data = utils::string::parse_operands(line);

    REQUIRE(data.size() == 1 + words.size() + awkward.size());
    REQUIRE(data[0].text == "OP_Test");

    for (auto i = 0u; i < words.size(); i++)
    {
        REQUIRE(data[1 + i].text == words[i]);
        REQUIRE_FALSE(data[1 + i].quoted);
    }

    for (auto i = 0u; i < awkward.size(); i++)
    {
        REQUIRE(data[1 + words.size() + i].text == awkward[i]);
        REQUIRE(data[1 + words.size() + i].quoted);
    }

    REQUIRE(utils::string::parse_operands("").empty());
    REQUIRE_THROWS_AS(utils::string::parse_operands("OP_GetString \"open"), utils::string::error);
}

TEST_CASE("writer: the buffer grows to what is written or moved over", "[utils][writer]")
{
    writer w;

    // far past anything a fixed buffer would have held
    w.pos(0x200000);
    w.write<u8>(0x7F);

    REQUIRE(w.pos() == 0x200001);
    REQUIRE(w.size() == 0x200001);
    REQUIRE(w.data()[0x200000] == 0x7F);

    SECTION("what is moved over without being written reads as zero")
    {
        w.seek(3);
        w.write<u8>(1);

        REQUIRE(w.data()[0x200001] == 0);
        REQUIRE(w.data()[0x200003] == 0);
        REQUIRE(w.data()[0x200004] == 1);
    }

    SECTION("and so does what was written before a clear")
    {
        w.clear();
        w.seek(4);

        REQUIRE(w.size() == 4);
        REQUIRE(w.data()[0] == 0);
    }
}

TEST_CASE("writer and reader: every number both ways, in both byte orders", "[utils][writer][reader]")
{
    auto const big = GENERATE(false, true);

    writer w(big);
    w.write<i8>(-2);
    w.write<i16>(-3);
    w.write<u32>(0xDEADBEEF);
    w.write<i64>(-0x123456789ABC);
    w.write<u64>(0xFEDCBA9876543210);
    w.write<f32>(-1.5f);
    w.write<f64>(0.25);

    reader r({ w.data(), w.pos() }, big);

    REQUIRE(r.read<i8>() == -2);
    REQUIRE(r.read<i16>() == -3);
    REQUIRE(r.read<u32>() == 0xDEADBEEF);
    REQUIRE(r.read<i64>() == -0x123456789ABC);
    REQUIRE(r.read<u64>() == 0xFEDCBA9876543210);
    REQUIRE(r.read<f32>() == -1.5f);
    REQUIRE(r.read<f64>() == 0.25);
    REQUIRE_FALSE(r.is_avail());

    SECTION("the order is the data's, not the host's")
    {
        writer one(big);
        one.write<u16>(0x0102);

        REQUIRE(one.data()[0] == (big ? 0x01 : 0x02));
    }
}

TEST_CASE("reader: nothing is read past the end", "[utils][reader]")
{
    auto const data = std::vector<u8>{ 'a', 'b', 0, 'c', 'd' };
    reader r(data);

    REQUIRE(r.read_cstr() == "ab");

    SECTION("a string with no end is refused, not read past the buffer")
    {
        REQUIRE_THROWS_AS(r.read_cstr(), reader::error);
    }

    SECTION("a number that does not fit is refused")
    {
        REQUIRE_THROWS_AS(r.read<u32>(), reader::error);
        REQUIRE(r.read<u16>() == 0x6463);
    }

    SECTION("moving past the end is allowed, reading there is not")
    {
        r.seek(10);
        REQUIRE_FALSE(r.is_avail());
        REQUIRE_THROWS_AS(r.read<u8>(), reader::error);
        REQUIRE_THROWS_AS(r.read_cstr(), reader::error);
    }
}

TEST_CASE("writer and reader: a 24 bit value is three bytes", "[utils][writer][reader]")
{
    auto const swap = GENERATE(false, true);

    // An offset is patched in after the code around it is written. Writing it as a
    // 32 bit store used to zero the opcode that followed.
    SECTION("writing leaves the byte after it alone")
    {
        writer w(swap);
        w.write<u32>(0xAAAAAAAA);
        w.write<u8>(0xBB);

        w.pos(1);
        w.write_i24(0x123456);

        REQUIRE(w.pos() == 4);
        REQUIRE(w.data()[4] == 0xBB);
        REQUIRE(w.data()[0] == 0xAA);

        reader r({ w.data(), 5 }, swap);
        r.seek(1);
        REQUIRE(r.read_i24() == 0x123456);
        REQUIRE(r.read<u8>() == 0xBB);
    }

    SECTION("a value that ends the buffer can be written and read")
    {
        writer w(swap);
        w.write_i24(0x0A0B0C);

        reader r({ w.data(), 3 }, swap);
        REQUIRE(r.read_i24() == 0x0A0B0C);
        REQUIRE_FALSE(r.is_avail());
    }
}

} // namespace xsk::test
