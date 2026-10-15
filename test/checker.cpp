// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
#include "xsk/gsc/engine/iw5_pc.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using gsc::binding;
using messages = std::vector<std::string>;

namespace
{

// the real iw5 table: 'print' and 'getent' are functions, 'setmodel' is a method
auto iw5() -> gsc::builtins const*
{
    // ponytail: deliberate leak. A static with a destructor would trip
    // -Wexit-time-destructors, which debug builds warn about.
    static auto const* table = new gsc::builtins{ gsc::iw5_pc::builtins() };
    return table;
}

// the one function call or reference of a kind in a program, by the name it uses
auto binding_of(checked const& res, std::string_view name) -> binding const*
{
    for (auto const& [node, info] : res.info.bindings)
    {
        if (node->kind() == gsc::node::expr_function && static_cast<gsc::expr_function const*>(node)->name->value == name)
            return &info;

        if (node->kind() == gsc::node::expr_reference && static_cast<gsc::expr_reference const*>(node)->name->value == name)
            return &info;
    }

    return nullptr;
}

} // namespace

TEST_CASE("index: the functions of a script", "[index]")
{
    auto u = unit{ "" };
    u.headers["maps/util.gsc"] = "first( a, b ){}\n\nsecond(){ x = 1; }\n";

    auto scripts = gsc::index{ &u.env, ".gsc" };

    SECTION("by path, with their parameters and where they are")
    {
        auto const& script = scripts.script("maps/util");
        REQUIRE(script.found);
        REQUIRE(script.errors == 0);
        REQUIRE(script.functions.size() == 2);
        REQUIRE(script.functions[0].name == "first");
        REQUIRE(script.functions[0].params == std::vector<std::string>{ "a", "b" });
        REQUIRE(script.functions[1].loc.begin.line == 3);
        REQUIRE(script.find("second") != nullptr);
        REQUIRE(script.find("third") == nullptr);
    }

    SECTION("a script that does not exist")
    {
        REQUIRE_FALSE(scripts.script("maps/nope").found);
    }

    SECTION("a script is read once")
    {
        auto const* first = &scripts.script("maps/util");
        u.headers["maps/util.gsc"] = "changed(){}\n";
        REQUIRE(&scripts.script("maps/util") == first);
        REQUIRE(first->functions.size() == 2);
    }

    SECTION("one with errors still lists what could be read")
    {
        u.headers["maps/bad.gsc"] = "good(){}\nbroken(){ x = ; }\nalso_good(){}\n";

        auto const& script = scripts.script("maps/bad");
        REQUIRE(script.found);
        REQUIRE(script.errors == 1);
        REQUIRE(script.functions.size() == 3);
    }

    SECTION("the extension is the instance's")
    {
        u.headers["maps/fx.csc"] = "client(){}\n";

        auto client = gsc::index{ &u.env, ".csc" };
        REQUIRE(client.script("maps/fx").found);
        REQUIRE_FALSE(scripts.script("maps/fx").found);
    }

    SECTION("a script with no source can come from elsewhere")
    {
        auto compiled = gsc::index{ &u.env, ".gsc", [](std::string const& path) -> std::optional<std::vector<gsc::symbol>> {
                                       if (path != "maps/stock")
                                           return std::nullopt;

                                       return std::vector<gsc::symbol>{ { .name = "init", .params = {}, .loc = {} } };
                                   } };

        REQUIRE(compiled.script("maps/stock").find("init") != nullptr);
        REQUIRE_FALSE(compiled.script("maps/nope").found);
    }
}

TEST_CASE("checker: what a name refers to", "[checker]")
{
    auto const files = header_map{ { "maps/util.gsc", "helper(){}\n" } };

    SECTION("the engine, this script, an include or a script named on the spot")
    {
        auto const res = check("#include maps\\util;\nmain(){ print( 1 ); self setmodel( 2 ); local(); helper(); maps\\other::far(); }\nlocal(){}\n", dialect::iw5, files, iw5());
        REQUIRE(res.messages() == messages{});

        REQUIRE(binding_of(res, "print")->type == binding::kind::builtin_function);
        REQUIRE(binding_of(res, "setmodel")->type == binding::kind::builtin_method);
        REQUIRE(binding_of(res, "local")->type == binding::kind::local);
        REQUIRE(binding_of(res, "helper")->type == binding::kind::far);
        REQUIRE(binding_of(res, "helper")->path == "maps/util");
        REQUIRE(binding_of(res, "far")->path == "maps/other");
    }

    SECTION("a function reference resolves the same way")
    {
        auto const res = check("#include maps\\util;\nmain(){ a = ::local; b = ::helper; c = ::print; d = maps\\other::far; }\nlocal(){}\n", dialect::iw5, files, iw5());
        REQUIRE(res.messages() == messages{});
        REQUIRE(binding_of(res, "local")->type == binding::kind::local);
        REQUIRE(binding_of(res, "helper")->path == "maps/util");
        REQUIRE(binding_of(res, "print")->type == binding::kind::builtin_function);
    }

    SECTION("a call can come before the declaration")
    {
        REQUIRE(check("main(){ later(); }\nlater(){}\n", dialect::iw5, {}, iw5()).messages() == messages{});
    }

    SECTION("a name nothing declares")
    {
        auto const res = check("main()\n{\n    nope( 1 );\n    a = ::missing;\n}\n", dialect::iw5, {}, iw5());
        REQUIRE(res.messages() == messages{ "unknown function 'nope'", "unknown function 'missing'" });
        REQUIRE(res.diag.list[0].loc.begin.line == 3);
    }

    SECTION("the first include that has it wins")
    {
        auto const res = check("#include maps\\a;\n#include maps\\b;\nmain(){ shared(); }\n", dialect::iw5, { { "maps/a.gsc", "shared(){}\n" }, { "maps/b.gsc", "shared(){}\n" } }, iw5());
        REQUIRE(binding_of(res, "shared")->path == "maps/a");
    }

    SECTION("with no table of builtins an unknown name is left alone")
    {
        auto const res = check("main(){ could_be_a_builtin(); }\n", dialect::iw5);
        REQUIRE(res.messages() == messages{});
        REQUIRE(res.info.bindings.empty());
    }

    SECTION("a Treyarch script is linked when the game loads it")
    {
        auto const d = GENERATE(dialect::t6, dialect::t7);
        auto const* head = d == dialect::t7 ? "function main()" : "main()";

        REQUIRE(check(std::format("{}{{ anything(); }}\n", head), d).messages() == messages{});
    }
}

TEST_CASE("checker: declarations", "[checker]")
{
    SECTION("a function named like a builtin")
    {
        REQUIRE(check("print(){}\nsetmodel(){}\n", dialect::iw5, {}, iw5()).messages() == messages{ "function name 'print' already defined as builtin", "function name 'setmodel' already defined as builtin" });
    }

    SECTION("a function declared twice")
    {
        auto const res = check("main(){}\n\nmain(){}\n", dialect::iw5);
        REQUIRE(res.messages() == messages{ "function name 'main' already defined as local function" });
        REQUIRE(res.diag.list[0].loc.begin.line == 3);
    }

    SECTION("a Treyarch name is taken per namespace")
    {
        REQUIRE(check("#namespace a;\nfunction init(){}\n#namespace b;\nfunction init(){}\n", dialect::t7).messages() == messages{});
        REQUIRE(check("#namespace a;\nfunction init(){}\nfunction init(){}\n", dialect::t7).messages() == messages{ "function name 'init' already defined as local function" });
    }

    SECTION("an include written twice")
    {
        auto const files = header_map{ { "maps/util.gsc", "helper(){}\n" } };

        REQUIRE(check("#include maps\\util;\n#include maps\\util;\n", dialect::iw5, files).messages() == messages{ "duplicated include file maps/util" });
        REQUIRE(check("#include maps\\util;\n#include maps\\util;\n", dialect::t6).messages() == messages{ "duplicated include file maps/util" });

        // original t7 source repeats a '#using' now and then
        REQUIRE(check("#using scripts\\util;\n#using scripts\\util;\n", dialect::t7).messages() == messages{});
    }

    SECTION("an include that is not there, or does not parse")
    {
        REQUIRE(check("#include maps\\nope;\n", dialect::iw5).messages() == messages{ "couldn't open include file 'maps/nope'" });
        REQUIRE(check("#include maps\\bad;\n", dialect::iw5, { { "maps/bad.gsc", "broken(){ x = ; }\n" } }).messages() == messages{ "include file 'maps/bad' has errors" });
    }

    SECTION("a Treyarch include is not opened")
    {
        REQUIRE(check("#include maps\\nope;\n", dialect::t6).messages() == messages{});
    }

    SECTION("constants")
    {
        // the first report of each is the deprecation warning
        REQUIRE(check("A = 1;\nA = 2;\n", dialect::iw5).diag.errors == 1);
        REQUIRE(check("A = 1;\nmain(){ A = 2; }\n", dialect::iw5).messages().back() == "variable name already defined as constant 'a'");
        REQUIRE(check("A = 1;\nmain(){ A++; }\n", dialect::iw5).diag.errors == 1);

        // known from where it is declared down
        REQUIRE(check("main(){ A = 2; }\nA = 1;\n", dialect::iw5).diag.errors == 0);
    }

    SECTION("a Treyarch constant belongs to its function")
    {
        REQUIRE(check("function a(){ const x = 1; }\nfunction b(){ const x = 2; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function a(){ const x = 1; const x = 2; }\n", dialect::t7).messages() == messages{ "duplicated constant 'x'" });
        REQUIRE(check("function a(){ const x = 1; x = 2; }\n", dialect::t7).messages() == messages{ "variable name already defined as constant 'x'" });
    }
}

TEST_CASE("checker: where a statement may appear", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("break and continue")
    {
        REQUIRE(check("main( a, b ){ while ( a ) { if ( b ) break; continue; } for (;;) { if ( b ) break; } }\n", d).messages() == messages{});
        REQUIRE(check("main( a ){ switch ( a ) { case 1: break; } }\n", d).messages() == messages{});
        REQUIRE(check("main(){ break; }\n", d).messages() == messages{ "illegal break statement" });
        REQUIRE(check("main(){ continue; }\n", d).messages() == messages{ "illegal continue statement" });
        REQUIRE(check("main( a ){ switch ( a ) { case 1: continue; } }\n", d).messages() == messages{ "illegal continue statement" });
        REQUIRE(check("main( a, b ){ while ( a ) { switch ( b ) { case 1: continue; } } }\n", d).messages() == messages{});
    }

    SECTION("a loop does not reach into the next function")
    {
        REQUIRE(check("one( a ){ while ( a ) { x = 1; } }\ntwo(){ break; }\n", d).messages() == messages{ "illegal break statement" });
    }

    SECTION("case and default outside a switch")
    {
        REQUIRE(check("main(){ case 1: x = 1; }\n", d).messages() == messages{ "illegal case statement" });
        REQUIRE(check("main(){ default: x = 1; }\n", d).messages() == messages{ "illegal default statement" });
    }

    SECTION("a case label is an integer or a string")
    {
        REQUIRE(check("main( a ){ switch ( a ) { case 1: case \"two\": break; default: break; } }\n", d).messages() == messages{});
    }
}

TEST_CASE("checker: t7 takes a break anywhere", "[checker][feature]")
{
    // stock t7 accepts a break outside of a loop and jumps to the end of the function
    REQUIRE(check("function main(){ break; }\n", dialect::t7).messages() == messages{});
    REQUIRE(check("function main(){ continue; }\n", dialect::t7).messages() == messages{ "illegal continue statement" });
}

TEST_CASE("checker: a loop that never runs", "[checker][feature]")
{
    SECTION("Infinity Ward refuses a literal false as the test")
    {
        REQUIRE(check("main(){ while ( false ) x = 1; }\n", dialect::iw5).messages() == messages{ "condition can't be always false" });
        REQUIRE(check("main(){ while ( 0 ) x = 1; }\n", dialect::iw5).messages() == messages{ "condition can't be always false" });
        REQUIRE(check("main(){ do x = 1; while ( 0 ); }\n", dialect::iw5).messages() == messages{ "condition can't be always false" });
        REQUIRE(check("main(){ for ( ; false; ) x = 1; }\n", dialect::iw5).messages() == messages{ "condition can't be always false" });
    }

    SECTION("a literal true, or a number wider than an int, is fine")
    {
        REQUIRE(check("main(){ while ( true ) x = 1; while ( 1 ) x = 1; while ( 4294967295 ) x = 1; for (;;) x = 1; }\n", dialect::iw5).messages() == messages{});
    }

    SECTION("t6 only minds it in a for, t7 not at all")
    {
        REQUIRE(check("main(){ while ( false ) x = 1; }\n", dialect::t6).messages() == messages{});
        REQUIRE(check("main(){ for ( ; false; ) x = 1; }\n", dialect::t6).messages() == messages{ "condition can't be always false" });
        REQUIRE(check("function main(){ for ( ; false; ) x = 1; }\n", dialect::t7).messages() == messages{});
    }
}

TEST_CASE("checker: what can be assigned to", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("a local, a field, an element, however deep")
    {
        REQUIRE(check("main( h ){ a = 1; self.b = 2; c[0] = 3; level.d[1].e[2] = 4; game[\"f\"] = 5; h++; self.i--; }\n", d).messages() == messages{});
    }

    SECTION("an element of something that is not a variable")
    {
        REQUIRE(check("main(){ self[0] = 1; }\n", d).messages() == messages{ "invalid array lvalue" });
    }

    SECTION("a field of something that is not an object")
    {
        // the parser only hangs a field off what can hold one, so an operator in
        // parentheses is the one way to get here
        REQUIRE(check("main(){ x = ( a + b ).c; }\n", d).messages() == messages{ "not an object" });
        REQUIRE(check("main(){ ( a + b ).c = 1; }\n", d).messages() == messages{ "not an object" });
        REQUIRE(check("main(){ x = foo().c; foo().d = 1; }\nfoo(){}\n", d).messages() == messages{});
    }
}

TEST_CASE("checker: what the parser already refuses never gets this far", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    // one report each, and it is the parser's
    for (auto const* src : { "main(){ level[0] = 1; }\n", "main(){ game.a = 1; }\n", "main(){ g()[0] = 6; }\n", "main(){ 1 = 2; }\n" })
        REQUIRE(check(src, d).diag.errors == 1);
}

TEST_CASE("checker: what a method or an event needs on its left", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    REQUIRE(check("main( b, d, f ){ self foo(); level.a foo(); b[0] foo(); c() foo(); d foo(); self notify( \"x\" ); level waittill( \"y\", e ); f endon( \"z\" ); }\nfoo(){}\nc(){}\n", d).messages() == messages{});
    REQUIRE(check("main(){ game foo(); }\nfoo(){}\n", d).messages() == messages{ "not an object" });
    REQUIRE(check("main(){ \"str\" notify( \"x\" ); }\n", d).messages() == messages{ "not an object" });
    REQUIRE(check("main(){ 1 endon( \"x\" ); }\n", d).messages() == messages{ "not an object" });
}

TEST_CASE("checker: world and classes are objects in Treyarch scripts only", "[checker][feature]")
{
    REQUIRE(check("function main(){ world.a = 1; x = classes.b; }\n", dialect::t7).messages() == messages{});
}

TEST_CASE("checker: a Call of Duty function's locals are one frame", "[checker][feature]")
{
    SECTION("a local assigned on one path is read as it is, undefined on the others")
    {
        auto const text = "main( x ){ if ( x ) a = 1; b = a; }\n";

        REQUIRE(check(text, dialect::iw1).messages() == messages{});
        REQUIRE(check(text, dialect::iw5).messages() == messages{ "local variable 'a' not found" });
    }

    SECTION("one never assigned reads undefined: a warning, not an error")
    {
        auto const res = check("main(){ b = a; }\n", dialect::iw1);

        REQUIRE(res.diag.errors == 0);
        REQUIRE(res.messages() == messages{ "local variable 'a' is never assigned, it reads undefined" });
        REQUIRE(check("main(){ b = a; }\n", dialect::iw5).diag.errors == 1);
    }
}

TEST_CASE("checker: a Call of Duty script's functions come before the engine's", "[checker][feature]")
{
    SECTION("a function can take a builtin's name, and a call finds it first")
    {
        auto const text = "print(){}\nmain(){ print(); thread print(); }\n";

        REQUIRE(check(text, dialect::iw1, {}, iw5()).messages() == messages{});
        REQUIRE(check(text, dialect::iw2, {}, iw5()).messages() == messages{});
        REQUIRE(check(text, dialect::iw3, {}, iw5()).messages() == messages{});
        REQUIRE(check(text, dialect::iw4, {}, iw5()).diag.errors > 0);
        REQUIRE(check(text, dialect::iw5, {}, iw5()).diag.errors > 0);
    }

    SECTION("a call inside a method pointer call is not called on the object")
    {
        REQUIRE(check("main(){ self [[ level.f[ print( 1 ) ] ]](); }\n", dialect::iw1, {}, iw5()).messages() == messages{});
    }

    SECTION("a plain call names a function, a call on an object a method")
    {
        REQUIRE(check("main(){ self setmodel( 1 ); }\n", dialect::iw1, {}, iw5()).messages() == messages{});
        REQUIRE(check("main(){ setmodel( 1 ); }\n", dialect::iw1, {}, iw5()).messages() == messages{ "unknown function 'setmodel'" });
        REQUIRE(check("main(){ setmodel( 1 ); }\n", dialect::iw5, {}, iw5()).messages() == messages{});
    }
}

TEST_CASE("checker: an argument left out is not counted", "[checker][feature]")
{
    REQUIRE(check("main(){ self setmodel( , \"a\" ); }\n", dialect::uo, {}, iw5(), true, &fixture::library).messages() == messages{});
}

TEST_CASE("checker: a builtin cannot be threaded", "[checker][feature]")
{
    REQUIRE(check("main(){ thread print( 1 ); }\n", dialect::iw5, {}, iw5()).messages() == messages{ "builtin calls can't be threaded" });
    REQUIRE(check("main(){ self thread setmodel( 1 ); }\n", dialect::iw5, {}, iw5()).messages() == messages{ "builtin calls can't be threaded" });
    REQUIRE(check("main(){ self childthread setmodel( 1 ); }\n", dialect::iw5, {}, iw5()).messages() == messages{ "builtin calls can't be threaded" });
    REQUIRE(check("main(){ thread local(); self thread local(); }\nlocal(){}\n", dialect::iw5, {}, iw5()).messages() == messages{});
}

TEST_CASE("checker: what waittill stores into", "[checker][feature]")
{
    REQUIRE(check("main(){ self waittill( \"x\", a, b ); }\n", dialect::iw5).messages() == messages{});
    REQUIRE(check("main(){ self waittill( \"x\", a, undefined ); }\n", dialect::t6).messages() == messages{});
    REQUIRE(check("main(){ self waittill( \"x\", a.b ); }\n", dialect::t6).messages() == messages{ "illegal waittill param, must be a local variable or undefined" });
}

TEST_CASE("checker: animations need a tree", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("declared above the use")
    {
        REQUIRE(check("#using_animtree(\"generic\");\nmain(){ a = %run; b = #animtree; }\n", d).messages() == messages{});
        REQUIRE(check("main(){ a = %run; }\n", d).messages() == messages{ "trying to use animation without specified using animtree" });
        REQUIRE(check("main(){ a = #animtree; }\n", d).messages() == messages{ "trying to use animtree without specified using animtree" });
        REQUIRE(check("main(){ a = %run; }\n#using_animtree(\"generic\");\n", d).diag.errors == 1);
    }

    SECTION("and not inside a dev block")
    {
        REQUIRE(check("/#\n#using_animtree(\"generic\");\n#/\n", d).messages() == messages{ "cannot put #using_animtree inside developer comment" });
    }
}

TEST_CASE("checker: a Treyarch animation can name its tree", "[checker][feature]")
{
    REQUIRE(check("main(){ a = %generic::run; }\n", dialect::t6).messages() == messages{});
}

TEST_CASE("checker: dev blocks follow the build", "[checker][feature]")
{
    SECTION("a production build drops them, so they are not checked")
    {
        REQUIRE(check("main(){ /# nope(); break; #/ }\n", dialect::iw5, {}, iw5(), false).messages() == messages{});
        REQUIRE(check("main(){ /# nope(); #/ }\n", dialect::iw5, {}, iw5(), true).messages() == messages{ "unknown function 'nope'" });
    }

    SECTION("and a function declared in one does not exist")
    {
        auto const* src = "/#\ndebug(){}\n#/\nmain(){ debug(); }\n";

        REQUIRE(check(src, dialect::iw5, {}, iw5(), true).messages() == messages{});
        REQUIRE(check(src, dialect::iw5, {}, iw5(), false).messages() == messages{ "unknown function 'debug'" });
    }

    SECTION("a Treyarch dev block is always compiled, so always checked")
    {
        REQUIRE(check("main(){ /# continue; #/ }\n", dialect::t6, {}, nullptr, false).messages() == messages{ "illegal continue statement" });
    }
}

// Each of these was run through the old compiler too, and gets the same verdict and
// the same message from it.
TEST_CASE("checker: Infinity Ward locals live in the block that first assigns them", "[checker][locals]")
{
    struct sample
    {
        char const* src;
        char const* message;
    };

    auto const unknown = [](char const* name) { return std::format("local variable '{}' not found", name); };
    auto const no_slot = [](char const* name) { return std::format("local variable '{}' not initialized", name); };

    SECTION("what leaves a block and what does not")
    {
        // after a lone 'if' the local is gone
        REQUIRE(check("main( a ){ if ( a ) { x = 1; } y = x; }\n").messages() == messages{ unknown("x") });
        REQUIRE(check("main( a ){ if ( a ) x = 1; if ( isdefined( x ) ) return; }\n").messages() == messages{ unknown("x") });
        REQUIRE(check("main( a ){ if ( a ) { x = 1; return; } y = x; }\n").messages() == messages{ unknown("x") });

        // after 'if' and 'else' it stays when every branch that falls through has it
        REQUIRE(check("main( a ){ if ( a ) x = 1; else x = 2; y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ if ( a ) x = 1; else z = 2; y = x; }\n").messages() == messages{ unknown("x") });
        REQUIRE(check("main( a ){ if ( a ) { x = 1; } else { return; } y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ if ( a == 1 ) x = 1; else if ( a == 2 ) x = 2; else x = 3; y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ if ( a == 1 ) x = 1; else if ( a == 2 ) x = 2; y = x; }\n").messages() == messages{ unknown("x") });
        REQUIRE(check("main( a ){ if ( a ) { if ( a ) x = 1; else x = 2; } else { x = 3; } y = x; }\n").messages() == messages{});
    }

    SECTION("a loop makes the slots of its body before it starts, so they outlive it")
    {
        REQUIRE(check("main( a ){ while ( a ) { x = 1; } y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ do { x = 1; } while ( a ); y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ for ( i = 0; i < a; i++ ) { x = 1; } y = x; z = i; }\n").messages() == messages{});
        REQUIRE(check("main( arr ){ foreach ( v in arr ) { x = v; } y = x; }\n").messages() == messages{});
        REQUIRE(check("main( arr ){ foreach ( k, v in arr ) { } y = k; z = v; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ while ( 1 ) { x = 1; if ( a ) break; z = 2; } y = x; w = z; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ while ( a ) { if ( a ) { x = 1; continue; } z = 2; } y = x; w = z; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ while ( true ) { if ( a ) { x = 1; break; } wait 1; } y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ for ( ;; j++ ) { j = 0; if ( a ) break; } }\n").messages() == messages{});

        // but inside the loop a lone 'if' still keeps its own
        REQUIRE(check("main( a ){ while ( a ) { if ( a ) { x = 1; } y = x; } }\n").messages() == messages{ unknown("x") });
    }

    SECTION("a switch passes its locals up only when it has a default")
    {
        REQUIRE(check("main( a ){ switch ( a ) { case 1: x = 1; break; default: x = 2; break; } y = x; }\n").messages() == messages{});
        REQUIRE(check("main( a ){ switch ( a ) { case 1: x = 1; break; case 2: x = 2; break; } y = x; }\n").messages() == messages{ unknown("x") });
        REQUIRE(check("main( a ){ switch ( a ) { case 1: x = 1; break; default: break; } y = x; }\n").messages() == messages{ unknown("x") });
    }

    SECTION("a name nothing assigns in sight")
    {
        for (auto const& [src, name] : std::initializer_list<sample>{
                 { "main(){ x = y; }\n", "y" },
                 { "main(){ b = a[0]; }\n", "a" },
                 { "main(){ b = a.c; }\n", "a" },
                 { "main(){ a foo(); }\nfoo(){}\n", "a" },
                 { "main(){ a endon( \"x\" ); }\n", "a" },
                 { "main(){ thread foo( x ); }\nfoo( a ){}\n", "x" },
                 { "main( a ){ x = a ? y : 1; }\n", "y" },
                 { "main(){ if ( isdefined( x ) ) return; }\n", "x" },
             })
        {
            REQUIRE(check(src).messages() == messages{ unknown(name) });
        }
    }

    SECTION("a local read before the statement that gives it a slot")
    {
        REQUIRE(check("main(){ y = x; x = 1; }\n").messages() == messages{ no_slot("x") });
        REQUIRE(check("main(){ x = x + 1; }\n").messages() == messages{ no_slot("x") });
        REQUIRE(check("main(){ a += 1; }\n").messages() == messages{ no_slot("a") });
        REQUIRE(check("main(){ a++; }\n").messages() == messages{ no_slot("a") });
        REQUIRE(check("main(){ a[0] = undefined; }\n").messages() == messages{ no_slot("a") });
    }

    SECTION("what gives a local its slot")
    {
        REQUIRE(check("main( a, b ){ c = a + b; }\n").messages() == messages{});
        REQUIRE(check("main(){ self waittill( \"x\", a ); b = a; }\n").messages() == messages{});
        REQUIRE(check("main(){ a[0] = 1; b = a[0]; }\n").messages() == messages{});
        REQUIRE(check("main(){ a = undefined; b = a; }\n").messages() == messages{});
        REQUIRE(check("main(){ [ a, b ] = foo(); c = a + b; }\nfoo(){}\n").messages() == messages{});
        REQUIRE(check("main( a ){ if ( a ) { x = 1; y = x; } if ( a ) { x = 2; y = x; } }\n").messages() == messages{});
    }

    SECTION("a constant is not a local")
    {
        REQUIRE(check("VALUE = 5;\nmain(){ x = VALUE; }\n").diag.errors == 0);
    }

    SECTION("a dev block a production build drops declares nothing")
    {
        REQUIRE(check("main(){ /# x = 1; #/ y = x; }\n", dialect::iw5, {}, nullptr, false).messages() == messages{ unknown("x") });
        REQUIRE(check("main(){ /# x = 1; #/ y = x; }\n", dialect::iw5, {}, nullptr, true).messages() == messages{});
    }

    SECTION("a function with another problem is left for the next run")
    {
        REQUIRE(check("main(){ break; x = y; }\n").messages() == messages{ "illegal break statement", "unreachable code" });
    }
}

TEST_CASE("checker: a builtin is called with the arguments the engine takes", "[checker]")
{
    auto const run = [](std::string_view body) {
        return check(std::format("main(){{ {} }}\n", body), dialect::iw5, {}, iw5(), true, &fixture::library).messages();
    };

    SECTION("too few or too many, said with a code to mute it by")
    {
        REQUIRE(run("e = getent( \"a\" );") == messages{ "'getent' takes 2 arguments, 1 given" });
        REQUIRE(run("self setmodel();") == messages{ "'setmodel' takes at least 1 argument, 0 given" });
        REQUIRE(run("self setmodel( \"a\", 1, 2 );") == messages{ "'setmodel' takes at most 2 arguments, 3 given" });
        REQUIRE(check("main(){ getent(); }\n", dialect::iw5, {}, iw5(), true, &fixture::library).diag.list[0].code == "builtin-arg-count");
    }

    SECTION("too few stops the script, too many only bothers an engine that checks, and only as a warning")
    {
        auto const res = check("main(){ getent(); self setmodel( \"a\", 1, 2 ); }\n", dialect::iw5, {}, iw5(), true, &fixture::library);

        REQUIRE(res.diag.list[0].severity == gsc::diagnostic::level::error);
        REQUIRE(res.diag.list[1].severity == gsc::diagnostic::level::warning);

        // playsound reads one argument and does not check how many it got: the rest are ignored
        REQUIRE(run("self playsound( \"a\", \"b\", 1 );").empty());
    }

    SECTION("what is right, takes any number, or has no counts to trust says nothing")
    {
        REQUIRE(run("e = getent( \"a\", \"b\" ); self setmodel( \"a\" ); self setmodel( \"a\", 1 );").empty());
        REQUIRE(run("iprintln( \"a\", 1, 2, 3 );").empty());
        REQUIRE(run("self playsound();").empty());
    }

    SECTION("the arguments of a method call are checked as calls of their own")
    {
        REQUIRE(run("self setmodel( getent( \"a\" ) );") == messages{ "'getent' takes 2 arguments, 1 given" });
    }
}

TEST_CASE("checker: what follows a return, a break or a continue never runs", "[checker]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("said once a block, at the first statement that never runs, with a code to mute it by")
    {
        auto const res = check("main( a ){ x = 1; return; x = 2; x = 3; }\n", d);

        REQUIRE(res.messages() == messages{ "unreachable code" });
        REQUIRE(res.diag.list[0].severity == gsc::diagnostic::level::warning);
        REQUIRE(res.diag.list[0].code == "unreachable-code");
        REQUIRE(res.diag.list[0].loc.begin.column == 27);
    }

    SECTION("in a loop and in a nested block too")
    {
        REQUIRE(check("main( a ){ while ( a ) { continue; wait 1; } }\n", d).messages() == messages{ "unreachable code" });
        REQUIRE(check("main( a ){ if ( a ) { return; a = 2; } a = 3; }\n", d).messages() == messages{ "unreachable code" });
    }

    SECTION("a statement indented like the brace-less body above it")
    {
        auto const said = messages{ "misleading indentation: only the statement above belongs to the loop or branch" };

        REQUIRE(check("main( a )\n{\n    if ( a )\n        a = 1;\n        a = 2;\n}\n", d).messages() == said);
        REQUIRE(check("main( a )\n{\n    while ( a )\n        a = 1;\n        a = 2;\n}\n", d).messages() == said);
        REQUIRE(check("main( a )\n{\n    if ( a )\n        a = 1;\n    else if ( a )\n        a = 2;\n        a = 3;\n}\n", d).messages() == said);
        REQUIRE(check("main( a )\n{\n    if ( a )\n        a = 1;\n    a = 2;\n}\n", d).messages() == messages{});
        REQUIRE(check("main( a )\n{\n    if ( a ) a = 1;\n    a = 2;\n}\n", d).messages() == messages{});
        REQUIRE(check("main( a )\n{\n    if ( a )\n        a = 1;\n\n        a = 2;\n}\n", d).messages() == messages{});
        REQUIRE(check("main( a )\n{\n\tif ( a )\n\t\ta = 1;\n\t    a = 2;\n}\n", d).messages() == messages{});
        REQUIRE(check("main( a )\n{\n    if ( a )\n    {\n        a = 1;\n    }\n        a = 2;\n}\n", d).messages() == messages{});
    }

    SECTION("a case label is a way in")
    {
        REQUIRE(check("main( a ){ switch ( a ) { case 1: break; case 2: break; default: break; } }\n", d).messages() == messages{});
    }
}

// The errors here are the old compiler's too, case for case. The warning is new.
TEST_CASE("checker: Treyarch locals live in one frame", "[checker][locals]")
{
    auto const unknown = [](char const* name) { return std::format("local variable '{}' not found", name); };
    auto const early = [](char const* name) { return std::format("local variable '{}' is read before it is assigned", name); };

    SECTION("a name is a local when anything in the function assigns it")
    {
        REQUIRE(check("function main( a ){ if ( a ) { x = 1; } y = x; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( a ){ switch ( a ) { case 1: x = 1; break; } y = x; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main(){ /# x = 1; #/ y = x; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main(){ self waittill( \"x\", a ); b = a; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( arr ){ foreach ( k, v in arr ) { x = v; } y = x; z = k; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main(){ a[0] = 1; b = a[0]; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( a, b = 2, &c ){ d = a + b + c; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( a, ... ){ d = vararg; }\n", dialect::t7).messages() == messages{});
    }

    SECTION("a name nothing assigns is an error")
    {
        REQUIRE(check("function main(){ x = y; }\n", dialect::t7).messages() == messages{ unknown("y") });
        REQUIRE(check("function main(){ b = s.a; }\n", dialect::t7).messages() == messages{ unknown("s") });
        REQUIRE(check("function main(){ a foo(); }\nfunction foo(){}\n", dialect::t7).messages() == messages{ unknown("a") });
        REQUIRE(check("function main(){ foo( nope ); }\nfunction foo( a ){}\n", dialect::t7).messages() == messages{ unknown("nope") });
        REQUIRE(check("function main( a ){ x = a ? y : 1; }\n", dialect::t7).messages() == messages{ unknown("y") });
        REQUIRE(check("main(){ x = y; }\n", dialect::t6).messages() == messages{ unknown("y") });
    }

    SECTION("names that are not locals")
    {
        REQUIRE(check("function main(){ const k = 5; x = k; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main(){ x = __function__; }\n", dialect::t7).messages() == messages{});

        // stock t7 makes a local out of 'name.field = value' even when nothing assigns 'name'
        REQUIRE(check("function main(){ s.a = 1; }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("main(){ s.a = 1; }\n", dialect::t6).messages() == messages{ unknown("s") });
    }

    SECTION("a read before any assignment could reach it is a warning")
    {
        for (auto const& [src, name] : std::initializer_list<std::pair<char const*, char const*>>{
                 { "function main(){ y = x; x = 1; }\n", "x" },
                 { "function main(){ x = x + 1; }\n", "x" },
                 { "function main(){ count++; }\n", "count" },
                 { "function main(){ total += 1; }\n", "total" },
             })
        {
            auto const res = check(src, dialect::t7);
            REQUIRE(res.diag.errors == 0);
            REQUIRE(res.messages() == messages{ early(name) });
            REQUIRE(res.diag.list[0].severity == gsc::diagnostic::level::warning);
        }
    }

    SECTION("said once per local")
    {
        REQUIRE(check("function main(){ a = x; b = x; c = x; x = 1; }\n", dialect::t7).messages() == messages{ early("x") });
    }

    SECTION("what is not worth a warning")
    {
        // asking whether it holds anything is the point of the question
        REQUIRE(check("function main(){ if ( !isdefined( x ) ) x = 1; y = x; }\n", dialect::t7).messages() == messages{});

        // a loop carries a value from one pass to the next
        REQUIRE(check("function main( a ){ while ( a ) { if ( isdefined( last ) ) y = last; last = a; } }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( a ){ while ( a ) { y = last; last = a; } }\n", dialect::t7).messages() == messages{});
        REQUIRE(check("function main( a ){ for ( i = 0; i < a; i++ ) { x = i; } y = x; }\n", dialect::t7).messages() == messages{});

        // assigned in one branch and read after it: maybe, and legal
        REQUIRE(check("function main( a ){ if ( a ) x = 1; y = x; }\n", dialect::t7).messages() == messages{});
    }

    SECTION("a method of a class is not checked, its names can be members")
    {
        REQUIRE(check("class foo { var m; function bar(){ x = m; y = inherited; } }\n", dialect::t7).messages() == messages{});
    }
}

TEST_CASE("checker: every problem in a file is reported", "[checker]")
{
    auto const res = check("main()\n{\n    break;\n    nope();\n    game.a = 1;\n}\n\nmain(){}\n", dialect::iw5, {}, iw5());
    REQUIRE(res.diag.errors == 4);
}

TEST_CASE("builtins: the table of a game", "[checker]")
{
    SECTION("functions and methods are told apart")
    {
        REQUIRE(iw5()->is_function("print"));
        REQUIRE_FALSE(iw5()->is_method("print"));
        REQUIRE(iw5()->is_method("setmodel"));
        REQUIRE_FALSE(iw5()->is_function("setmodel"));
        REQUIRE_FALSE(iw5()->is_function("nope"));
    }

    SECTION("a name that stands for an id is always one")
    {
        REQUIRE(iw5()->is_function("_func_1A2B"));
        REQUIRE(iw5()->is_method("_meth_1A2B"));
    }

    SECTION("the consoles have tables of their own, the Treyarch engines none")
    {
        REQUIRE(gsc::catalog::builtins_of("iw5", "ps3").has_value());
        REQUIRE(gsc::catalog::builtins_of("h1", "pc64").has_value());
        REQUIRE_FALSE(gsc::catalog::builtins_of("t6", "pc32").has_value());
    }

    SECTION("iw9 keeps its builtins by hash, a name is one when its hash is")
    {
        auto const iw9 = gsc::catalog::builtins_of("iw9", "pc64");

        REQUIRE(iw9.has_value());
        REQUIRE(iw9->is_function("abs"));
        REQUIRE(iw9->is_function("ABS"));
        REQUIRE(iw9->is_function("_func_0047FD8FCDF90B0E"));
        REQUIRE_FALSE(iw9->is_function("not_a_builtin"));
        REQUIRE_FALSE(iw9->is_method("abs"));
    }
}

} // namespace xsk::test
