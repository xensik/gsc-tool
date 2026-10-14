// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/engine/iw5_pc_context.hpp"
#include "xsk/gsc/engine/t7_context.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

namespace
{

// what a program for one game does with its includes: here there are none
auto nothing(std::string const&) -> std::optional<std::string>
{
    return std::nullopt;
}

} // namespace

// A program for one game names that game's context and nothing else. These cases
// go through it the way such a program would, without the catalog the tool uses.

TEST_CASE("context: a game's context takes a script from source to bytecode and back", "[context]")
{
    auto ctx = iw5_pc::context{};

    ctx.init(false, nothing);

    auto script = ctx.compile("maps/demo.gsc", "main()\n{\n    x = getent( \"a\", \"targetname\" );\n    x setmodel( \"m\" );\n}\n");
    auto const image = ctx.assemble(script);
    auto const source = ctx.print(*ctx.decompile(ctx.disassemble(image.script, image.stack)));

    REQUIRE(source.find("var_0 = getent( \"a\", \"targetname\" );") != std::string::npos);
    REQUIRE(source.find("var_0 setmodel( \"m\" );") != std::string::npos);

    SECTION("and as assembly text, both ways")
    {
        auto again = ctx.parse_assembly(ctx.print(script));

        REQUIRE(ctx.assemble(again).script == image.script);
    }
}

TEST_CASE("context: a builtin the program adds is one scripts can call", "[context]")
{
    auto ctx = iw5_pc::context{};

    ctx.init(false, nothing);

    REQUIRE_THROWS_AS(ctx.compile("maps/demo.gsc", "main()\n{\n    mine( 1 );\n    self yours();\n}\n"), gsc::error);

    ctx.add_function("mine", 0x400);
    ctx.add_method("yours", 0x8400);

    auto script = ctx.compile("maps/demo.gsc", "main()\n{\n    mine( 1 );\n    self yours();\n}\n");
    auto const image = ctx.assemble(script);
    auto const source = ctx.print(*ctx.decompile(ctx.disassemble(image.script, image.stack)));

    REQUIRE(source.find("mine( 1 );") != std::string::npos);
    REQUIRE(source.find("self yours();") != std::string::npos);

    SECTION("a name or an id the engine has already is refused")
    {
        REQUIRE_THROWS_AS(ctx.add_function("getent", 0x401), gsc::error);
        REQUIRE_THROWS_AS(ctx.add_function("other", 0x400), gsc::error);
        REQUIRE_THROWS_AS(ctx.add_method("setmodel", 0x8401), gsc::error);
    }
}

TEST_CASE("context: what is wrong with a script is reported with its place", "[context]")
{
    auto ctx = iw5_pc::context{};

    ctx.init(false, nothing);

    try
    {
        ctx.compile("maps/bad.gsc", "main()\n{\n    x = ;\n    y = ;\n}\n");
        FAIL("it compiled");
    }
    catch (gsc::error const& e)
    {
        REQUIRE(std::string_view{ e.what() } == "maps/bad.gsc:3:9: unexpected token ';'");
    }

    // every report is kept, not only the one thrown
    REQUIRE(ctx.diagnostics().errors == 2);
    REQUIRE(ctx.describe(ctx.diagnostics().list[1].loc) == "maps/bad.gsc:4:9");
}

TEST_CASE("context: includes come from where the program says", "[context]")
{
    auto ctx = iw5_pc::context{};

    ctx.init(false, [](std::string const& path) -> std::optional<std::string> {
        if (path == "maps/util.gsc")
            return "helper()\n{\n}\n";

        return std::nullopt;
    });

    REQUIRE_NOTHROW(ctx.compile("maps/demo.gsc", "#include maps\\util;\n\nmain()\n{\n    helper();\n}\n"));
    REQUIRE_THROWS_AS(ctx.compile("maps/demo.gsc", "#include maps\\other;\n\nmain()\n{\n}\n"), gsc::error);
}

TEST_CASE("context: a Treyarch game's context names the script after its path", "[context]")
{
    auto ctx = t7::context{};

    ctx.init(false, nothing);

    auto script = ctx.compile("scripts/shared/demo.gsc", "function main()\n{\n    a = 1;\n}\n");

    // without '#namespace' the functions belong to one named after the file
    REQUIRE(script.name == "scripts/shared/demo.gsc");
    REQUIRE(script.functions.at(0).space == "demo");

    auto const back = ctx.disassemble(ctx.assemble(script));

    REQUIRE(back.name == "scripts/shared/demo.gsc");
    REQUIRE(ctx.print(*ctx.decompile(back)).find("function main()") != std::string::npos);
}

} // namespace xsk::test
