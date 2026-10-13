// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

// The printer is checked through the parser: source in, canonical source out.
// The dialects print the same syntax the same way, so the generic cases run on an
// Infinity Ward and a Treyarch one, and what only one has sits at the bottom.

TEST_CASE("printer: declarations", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("includes come first, one declaration per blank line")
    {
        auto const out = print_src("#include maps\\mp\\_utility;\nmain(){ x = 1; }\nfoo(a, b){ return a; }\n", d);

        REQUIRE(out == R"(#include maps\mp\_utility;

main()
{
    x = 1;
}

foo( a, b )
{
    return a;
}
)");
    }

    SECTION("using_animtree")
    {
        auto const out = print_src("#using_animtree(\"generic_human\");\nmain(){ x = 1; }\n", d);

        REQUIRE(out == R"(
#using_animtree("generic_human");

main()
{
    x = 1;
}
)");
    }
}

TEST_CASE("printer: statements", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("if / else if / else, single statements unbraced")
    {
        auto const out = print_src("main(){ if (a) x = 1; else if (b) x = 2; else x = 3; }", d);

        REQUIRE(out == R"(
main()
{
    if ( a )
        x = 1;
    else if ( b )
        x = 2;
    else
        x = 3;
}
)");
    }

    SECTION("loops")
    {
        auto const out = print_src("main(){ for (i = 0; i < 10; i++) { foo(); } while (1) { wait 0.05; } do { x--; } while (x > 0); foreach (k, v in arr) { v = k; } }", d);

        REQUIRE(out == R"(
main()
{
    for ( i = 0; i < 10; i++ )
    {
        foo();
    }

    while ( 1 )
    {
        wait 0.05;
    }

    do
    {
        x--;
    }
    while ( x > 0 );

    foreach ( k, v in arr )
    {
        v = k;
    }
}
)");
    }

    SECTION("switch")
    {
        auto const out = print_src("main(){ switch (a) { case 1: case 2: break; default: return; } }", d);

        REQUIRE(out == R"(
main()
{
    switch ( a )
    {
        case 1:
        case 2:
            break;
        default:
            return;
    }
}
)");
    }

    SECTION("thread control")
    {
        auto const out = print_src("main(){ self endon(\"death\"); self notify(\"x\", 1); self waittill(\"x\", a, b); waittillframeend; }", d);

        REQUIRE(out == R"(
main()
{
    self endon( "death" );
    self notify( "x", 1 );
    self waittill( "x", a, b );
    waittillframeend;
}
)");
    }
}

TEST_CASE("printer: for loop clauses", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("the init and iteration slots take calls and waits, not just assignments")
    {
        auto const out = print_src("main(){ for (;; wait 0.05) x = 1; for (; a; foo()) y = 2; for (; b; self bar()) z = 3; for (;;) w = 4; for (i = 0; i < 3;) v = 5; for (i = 0;;) u = 6; }", d);

        REQUIRE(out == R"(
main()
{
    for (;; wait 0.05 )
        x = 1;

    for (; a; foo() )
        y = 2;

    for (; b; self bar() )
        z = 3;

    for (;;)
        w = 4;

    for ( i = 0; i < 3;)
        v = 5;

    for ( i = 0;;)
        u = 6;
}
)");
    }
}

TEST_CASE("printer: expressions", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    SECTION("parentheses are kept only where they were written")
    {
        auto const out = print_src("main(){ f = (a + b) * c; g = a + b * c; h = (a && b) || (c == d); }", d);

        REQUIRE(out == R"(
main()
{
    f = ( a + b ) * c;
    g = a + b * c;
    h = ( a && b ) || ( c == d );
}
)");
    }

    SECTION("parentheses around the base of a postfix chain are grouping only")
    {
        // '( X ).f', '( X )[ i ]' and '( X ) m()' build the chain on X itself, so they
        // print — and compile — exactly like the unparenthesised form.
        auto const out = print_src("main(){ a = (foo()).size; b = (self getangles())[1]; c = (self make_ent()) spawn_tag(); d = (1, 2, 3)[0]; }", d);

        REQUIRE(out == R"(
main()
{
    a = foo().size;
    b = self getangles()[1];
    c = self make_ent() spawn_tag();
    d = ( 1, 2, 3 )[0];
}
)");
    }

    SECTION("an operator base keeps its parentheses")
    {
        // The other half of the rule above: a postfix base binds tighter than any
        // operator, so dropping these parens would reparse as 'b + ( c.size )'.
        auto const out = print_src("main(){ a = (b + c).size; d = (e + f)[1]; g = (h ? i : j).size; k = (-l)[0]; }", d);

        REQUIRE(out == R"(
main()
{
    a = ( b + c ).size;
    d = ( e + f )[1];
    g = ( h ? i : j ).size;
    k = ( -l )[0];
}
)");
    }

    SECTION("calls, pointers and references")
    {
        auto const out = print_src("main(){ n = [[ p ]](1, 2); self thread [[ p ]](); p = ::main; a = &\"loc\"; }", d);

        REQUIRE(out == R"(
main()
{
    n = [[ p ]]( 1, 2 );
    self thread [[ p ]]();
    p = ::main;
    a = &"loc";
}
)");
    }

    SECTION("unary, subscript, field and vector")
    {
        auto const out = print_src("main(){ z = !a; y = -b; w = ~c; b = a[1][2].c; v = (1, 2, 3); e = []; }", d);

        REQUIRE(out == R"(
main()
{
    z = !a;
    y = -b;
    w = ~c;
    b = a[1][2].c;
    v = ( 1, 2, 3 );
    e = [];
}
)");
    }

    SECTION("ternary")
    {
        auto const out = print_src("main(){ x = a ? b : c; }", d);

        REQUIRE(out == R"(
main()
{
    x = a ? b : c;
}
)");
    }
}

TEST_CASE("printer: output reparses to itself", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    auto const src = "main(){ if (a > 3) { for (i = 0; i < 10; i++) self thread foo(i, 1.5); } else switch (a) { case 1: break; } }";
    auto const once = print_src(src, d);

    REQUIRE(print_src(once, d) == once);
}

TEST_CASE("printer: dev blocks", "[printer][feature]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    // '/#' and '#/' print flush left, the way the decompiler emits them.
    auto const out = print_src("main(){ x = 1; /# println(\"dev\"); #/ x = 2; }", d);

    REQUIRE(out == R"(
main()
{
    x = 1;
/#
    println( "dev" );
#/
    x = 2;
}
)");
}

TEST_CASE("printer: chained #inline headers", "[printer]")
{
    auto const d = GENERATE(dialect::iw5, dialect::t6);

    // #288: the token after '#inline x;' must come from the header, not the outer file.
    auto const out = print_src("#inline h1;\n\nmain()\n{\n    printf(HELLO);\n}\n", d, { { "h1.gsh", "#inline h2;\nfoo(){ x = 1; }\n" }, { "h2.gsh", "#define HELLO \"hello\"\n" } });
    REQUIRE(out == R"(
foo()
{
    x = 1;
}

main()
{
    printf( "hello" );
}
)");
}

TEST_CASE("printer: Infinity Ward technical statements are contextual keywords", "[printer][feature]")
{
    // 'assert' and friends are keywords only when they are being called. maps/_spawner.gsc
    // has both spellings in the same file, so they have to coexist.
    auto const out = print_src("main(){ assert = false; assert(1 == 1); if (assert) assert = true; prof_end = assert; }", dialect::iw5);

    REQUIRE(out == R"(
main()
{
    assert = false;
    assert( 1 == 1 );

    if ( assert )
        assert = true;

    prof_end = assert;
}
)");
}

TEST_CASE("printer: Infinity Ward only syntax", "[printer][feature]")
{
    SECTION("far call and animation")
    {
        auto const out = print_src("main(){ self.x = self maps\\mp\\_utility::func(1); m = %idle; }", dialect::iw5);

        REQUIRE(out == R"(
main()
{
    self.x = self maps\mp\_utility::func( 1 );
    m = %idle;
}
)");
    }
}

TEST_CASE("printer: Treyarch only syntax", "[printer][feature]")
{
    SECTION("t7 headers, modifiers and operators")
    {
        auto const out = print_src("#using scripts\\shared\\util_shared;\n#namespace mytest;\n#precache(\"model\", \"foo\");\nfunction private init(a, b) { x = a === b; y = a !== b; self.z = level thread [[ p ]]->func(1); n = a[#\"hash\"]; }", dialect::t7);

        REQUIRE(out == R"(#using scripts\shared\util_shared;

#namespace mytest;

#precache( "model", "foo" );

function private init( a, b )
{
    x = a === b;
    y = a !== b;
    self.z = level thread [[ p ]]->func( 1 );
    n = a[#"hash"];
}
)");
    }
}

} // namespace xsk::test
