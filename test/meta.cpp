// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/catalog/library.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using gsc::meta::value_type;

TEST_CASE("meta: a generated table is found by engine, and a builtin in it by name", "[meta]")
{
    auto const* lib = gsc::catalog::library_of("iw2");

    REQUIRE(lib != nullptr);
    REQUIRE(gsc::catalog::library_of("nope") == nullptr);

    SECTION("in the order the lookup searches, a function before a method of the same name")
    {
        REQUIRE(std::ranges::is_sorted(lib->builtins, {}, [](auto const& b) { return std::pair{ b.name, b.method }; }));
        REQUIRE(lib->find("spawn", false) != lib->find("spawn", true));
    }

    SECTION("what the engine's code says of it")
    {
        auto const* spawn = lib->find("spawn", false);

        REQUIRE(spawn != nullptr);
        REQUIRE(spawn->params.size() == 5);
        REQUIRE(spawn->required == 2);
        REQUIRE(spawn->checked);
        REQUIRE(spawn->params[1].type == value_type::vector);
        REQUIRE(spawn->returns == value_type::entity);

        auto const* shader = lib->find("setshader", true);

        REQUIRE(shader->on == "hudelem");
        REQUIRE(shader->params[1].name == "width");
        REQUIRE(shader->bounded);
        REQUIRE(lib->find("iprintln", false)->variadic);
        REQUIRE(lib->find("print", false)->dev);
    }

    SECTION("a builtin the server leaves empty reads nothing, and is no error to pass more")
    {
        auto const* stub = lib->find("setplayerteamrank", false);

        REQUIRE(stub != nullptr);
        REQUIRE(stub->params.empty());
        REQUIRE_FALSE(stub->bounded);
    }
}

TEST_CASE("meta: a curated table takes what either build of a game takes", "[meta]")
{
    auto const* lib = gsc::catalog::library_of("iw3");

    REQUIRE(lib != nullptr);

    // single player plays a sound with a notify and a flag, multiplayer with the alias alone
    auto const* playsound = lib->find("playsound", true);

    REQUIRE(playsound->params.size() == 3);
    REQUIRE(playsound->required == 1);
    REQUIRE(playsound->checked);
    REQUIRE(playsound->bounded);

    // and what only one of them has is there too: actors are single player
    REQUIRE(lib->find("allowedstances", true)->on == "ai");
    REQUIRE(lib->find("allowedstances", true)->variadic);
    REQUIRE(lib->find("setvotestring", false) != nullptr);
}

TEST_CASE("meta: a curated builtin keeps what its code reads where an importer saw nothing", "[meta]")
{
    auto const* lib = gsc::catalog::library_of("iw4");

    REQUIRE(lib != nullptr);

    // mw2-decomp writes tan in inline assembly, which hides its getter from an importer; read by hand it takes the angle
    auto const* tan = lib->find("tan", false);

    REQUIRE(tan->params.size() == 1);
    REQUIRE(tan->checked);

    // and getdvar took a default in Modern Warfare 2
    auto const* getdvar = lib->find("getdvar", false);

    REQUIRE(getdvar->params.size() == 2);
    REQUIRE(getdvar->required == 1);
    REQUIRE(getdvar->checked);
}

TEST_CASE("meta: an engine curated from IDA, checked against its own shipped scripts", "[meta]")
{
    auto const* lib = gsc::catalog::library_of("iw6");

    REQUIRE(lib != nullptr);

    // spawn reads four arguments and does not count them; the fifth is read by trigger_radius's own spawn function
    auto const* spawn = lib->find("spawn", false);

    REQUIRE(spawn->params.size() == 5);
    REQUIRE(spawn->required == 2);
    REQUIRE_FALSE(spawn->bounded);

    // randomint errs on anything but one
    REQUIRE(lib->find("randomint", false)->bounded);

    // iprintlnbold builds its message from every argument it is given
    REQUIRE(lib->find("iprintlnbold", false)->variadic);

    // curated by hand, so a builtin that reads nothing is still checked: stoploopsound takes no argument
    REQUIRE(lib->find("stoploopsound", true)->checked);
    REQUIRE(lib->find("stoploopsound", true)->params.empty());
}

} // namespace xsk::test
