// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using utils::json;

TEST_CASE("json: a text is read into a value", "[utils][json]")
{
    auto const data = json::parse(R"( { "id": 7, "method": "open", "ok": true, "none": null, "at": [1, -2, 3.5], "in": { "x": "y" } } )");

    REQUIRE(data["id"].num() == 7);
    REQUIRE(data["method"].str() == "open");
    REQUIRE(data["ok"].flag());
    REQUIRE(data["none"].is_null());
    REQUIRE(data["at"].items().size() == 3);
    REQUIRE(data["at"][1].num() == -2);
    REQUIRE(std::get<f64>(data["at"][2].value) == 3.5);
    REQUIRE(data["in"]["x"].str() == "y");

    SECTION("what is not there reads as null, however deep")
    {
        REQUIRE(data["nope"].is_null());
        REQUIRE(data["nope"]["deeper"][3].is_null());
        REQUIRE(data["at"][9].is_null());
        REQUIRE(data["id"]["x"].is_null());
        REQUIRE(data["nope"].str("fallback") == "fallback");
        REQUIRE(data["nope"].num(4) == 4);
        REQUIRE(data["nope"].items().empty());
    }
}

TEST_CASE("json: escapes in a string", "[utils][json]")
{
    SECTION("the short ones, and a character by its code")
    {
        REQUIRE(json::parse(R"("a\"b\\c\/d\n\t")").str() == "a\"b\\c/d\n\t");
        REQUIRE(json::parse(R"("\u0041\u00e9\u20ac")").str() == "A\xC3\xA9\xE2\x82\xAC");
    }

    SECTION("a character outside the basic plane comes as two halves")
    {
        REQUIRE(json::parse(R"("\ud83d\ude00")").str() == "\xF0\x9F\x98\x80");
    }

    SECTION("text that is UTF-8 already passes through, both ways")
    {
        auto const text = std::string{ "caf\xC3\xA9 \xF0\x9F\x98\x80" };

        REQUIRE(json::parse("\"" + text + "\"").str() == text);
        REQUIRE(json{ text }.dump() == "\"" + text + "\"");
    }
}

TEST_CASE("json: a value is written back as text", "[utils][json]")
{
    auto const data = json{ json::object{
        { "jsonrpc", "2.0" },
        { "id", 3 },
        { "result", json::array{ 1, true, nullptr, "x\ny" } },
        { "half", 0.5 },
    } };

    REQUIRE(data.dump() == R"({"jsonrpc":"2.0","id":3,"result":[1,true,null,"x\ny"],"half":0.5})");
    REQUIRE(json::parse(data.dump()).dump() == data.dump());

    SECTION("a byte that is no part of a character goes out as the replacement character")
    {
        REQUIRE(json{ std::string{ "a\xC3z" } }.dump() == R"("a\ufffdz")");
        REQUIRE(json{ std::string{ "\xA9" } }.dump() == R"("\ufffd")");
        REQUIRE(json{ std::string{ "\xE2\x82" } }.dump() == R"("\ufffd\ufffd")");
        REQUIRE(json{ std::string{ "\xE2\x82\xAC" } }.dump() == "\"\xE2\x82\xAC\"");
    }

    SECTION("a control character is escaped by its code")
    {
        REQUIRE(json{ std::string{ "a\x01" } }.dump() == R"("a\u0001")");
    }
}

TEST_CASE("json: what is not JSON is refused", "[utils][json]")
{
    for (auto const* text : { "", "{", "[1,", "{\"a\" 1}", "\"open", "tru", "1 2", "{\"a\":}", "\"\\x\"", "\"\\u12\"", "nan", "-" })
    {
        INFO(text);
        REQUIRE_THROWS_AS(json::parse(text), json::error);
    }

    // a text nested deeper than any message would be is not read to the bottom
    REQUIRE_THROWS_AS(json::parse(std::string(1000, '[')), json::error);
}

} // namespace xsk::test
