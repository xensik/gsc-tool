// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using gsc::node;

#define EVERY_DIALECT GENERATE(dialect::iw5, dialect::t6)

using names = std::vector<std::string>;

// What the printer makes of valid source is in printer.cpp. These cases are about
// what the parser does with source that is wrong.

TEST_CASE("parser: a clean file reports nothing", "[parser]")
{
    auto const d = EVERY_DIALECT;

    auto const res = parse("main(){ x = 1; }\nfoo( a ){ return a; }\n", d);
    REQUIRE(res.diag.list.empty());
    REQUIRE(res.functions() == names{ "main", "foo" });
}

TEST_CASE("parser: every error in a file is reported", "[parser]")
{
    auto const d = EVERY_DIALECT;

    SECTION("one per broken statement, and the rest of the block is kept")
    {
        auto const res = parse("main()\n{\n    a = ;\n    b = 2;\n    c = );\n    d = 4;\n}\n", d);
        REQUIRE(res.diag.errors == 2);
        REQUIRE(res.diag.list[0].loc.begin.line == 3);
        REQUIRE(res.diag.list[1].loc.begin.line == 5);
        REQUIRE(res.functions() == names{ "main" });

        // 'b = 2' and 'd = 4' are the statements that made it
        auto const& body = res.prog->declarations[0]->as<gsc::decl_function>().body->block->list;
        REQUIRE(body.size() == 2);
    }

    SECTION("across functions")
    {
        auto const res = parse("one(){ a = ; }\ntwo(){ b = 2; }\nthree(){ c = ; }\n", d);
        REQUIRE(res.diag.errors == 2);
        REQUIRE(res.functions() == names{ "one", "two", "three" });
    }

    SECTION("a statement that holds a block is skipped whole")
    {
        auto const res = parse("main()\n{\n    if a\n    {\n        x = 1;\n    }\n    y = 2;\n}\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.prog->declarations[0]->as<gsc::decl_function>().body->block->list.size() == 1);
    }

    SECTION("the lexer, the preprocessor and the parser report into the same run")
    {
        auto const res = parse("#nope\nmain()\n{\n    a = $ 1;\n    b = ;\n}\n", d);
        REQUIRE(res.diag.errors == 3);
        REQUIRE(res.functions() == names{ "main" });
    }
}

TEST_CASE("parser: a missing brace does not take the rest of the file with it", "[parser]")
{
    auto const d = EVERY_DIALECT;

    // 'foo' starts its line and reads 'name( ... ) {': a function, not a statement
    auto const src = "main()\n{\n    if ( a )\n    {\n        x = 1;\n\nfoo()\n{\n    y = 2;\n}\n\nbar()\n{\n}\n";
    auto const res = parse(src, d);

    REQUIRE(res.diag.errors == 1);
    REQUIRE(res.diag.list[0].loc.begin.line == 7);
    REQUIRE(res.functions() == names{ "foo", "bar" });
}

TEST_CASE("parser: a call at the start of a line is still a statement", "[parser]")
{
    auto const d = EVERY_DIALECT;

    // unindented code is legal, only 'name( ... ) {' reads as a declaration
    auto const res = parse("main()\n{\nfoo();\nbar( 1, baz( 2 ) );\n}\n", d);
    REQUIRE(res.diag.list.empty());
    REQUIRE(res.prog->declarations[0]->as<gsc::decl_function>().body->block->list.size() == 2);
}

TEST_CASE("parser: an error between declarations", "[parser]")
{
    auto const d = EVERY_DIALECT;

    SECTION("stray tokens are skipped up to the next declaration")
    {
        auto const res = parse("} ) ;\nmain()\n{\n}\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.functions() == names{ "main" });
    }

    SECTION("a declaration that never gets its body")
    {
        auto const res = parse("broken(\n\nmain()\n{\n}\n", d);
        REQUIRE(res.diag.errors >= 1);
        REQUIRE(res.functions() == names{ "main" });
    }
}

TEST_CASE("parser: it always comes back", "[parser]")
{
    auto const d = EVERY_DIALECT;

    // none of these may hang or crash; the program is never null
    for (auto const* src : { "", "}", "{", ")))", "main(", "main(){", "main(){ {{{{", "main(){ x = ", "/#", "#/", "main(){ /# x = 1;", "main(){ #/ }", "main(){ ; ; ; }", "main(){ foreach }", "main(){ switch ( a ) { case }", "main(){ if ( }", "::", "main(){ a = [[ ; }", "#include", "#include ;", "#using_animtree(", "main(){ a = \"unterminated; }\nfoo(){}" })
    {
        auto const res = parse(src, d);
        REQUIRE(res.prog != nullptr);
    }
}

TEST_CASE("parser: an error out of a macro names both places", "[parser]")
{
    auto const d = EVERY_DIALECT;

    auto const res = parse("#define BAD x = ;\n\nmain()\n{\n    BAD\n    y = 1;\n}\n", d);
    REQUIRE(res.diag.errors == 1);

    // the token that is wrong sits in the macro body, the macro was used on line 5
    REQUIRE(res.diag.list[0].loc.begin.line == 1);
    REQUIRE(res.diag.list[0].expanded_from.file != 0);
    REQUIRE(res.diag.list[0].expanded_from.begin.line == 5);
}

TEST_CASE("parser: an error outside a macro has no expansion site", "[parser]")
{
    auto const res = parse("main(){ x = ; }\n");
    REQUIRE(res.diag.errors == 1);
    REQUIRE(res.diag.list[0].expanded_from.file == 0);
}

TEST_CASE("parser: headers", "[parser]")
{
    auto const d = EVERY_DIALECT;

    SECTION("a header that cannot be opened is one error and the file goes on")
    {
        auto const res = parse("#inline nope;\nmain(){ x = 1; }\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.functions() == names{ "main" });
    }

    SECTION("a header that includes itself")
    {
        auto const res = parse("#inline loop;\nmain(){}\n", d, { { "loop.gsh", "#inline loop;\n" } });
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.functions() == names{ "main" });
    }

    SECTION("an error inside a header is reported in the header")
    {
        auto u = unit{ "#inline defs;\nmain(){}\n", d };
        u.headers["defs.gsh"] = "#define ONE 1\n#nope\n";

        auto const prog = gsc::parser{ &u.env, &u.diag, u.file }.parse();
        REQUIRE(u.diag.errors == 1);
        REQUIRE(u.diag.list[0].loc.file == u.files.load("defs.gsh"));
        REQUIRE(u.diag.list[0].loc.begin.line == 2);
        REQUIRE(prog->declarations.size() == 1);
    }
}

TEST_CASE("parser: constants are deprecated, not wrong", "[parser][feature]")
{
    auto const res = parse("VALUE = 5;\nmain(){ x = VALUE; }\n", dialect::iw5);
    REQUIRE(res.diag.errors == 0);
    REQUIRE(res.diag.list.size() == 1);
    REQUIRE(res.diag.list[0].severity == gsc::diagnostic::level::warning);

    // Modern Warfare 2 has no #define to point to: its constants are plain
    REQUIRE(parse("VALUE = 5;\nmain(){ x = VALUE; }\n", dialect::iw4).diag.list.empty());
}

// --- dialect specific ---

TEST_CASE("parser: Call of Duty is the baseline, what came after needs its flag", "[parser][feature]")
{
    auto const kind_of = [](gsc::program const& prog) { return prog.declarations[0]->as<gsc::decl_function>().body->block->list[0]->kind(); };

    SECTION("the words later games keep are plain names")
    {
        auto const text = "main(){ foreach = 1; in = 2; childthread = 3; thisthread = 4; call = 5; breakpoint = 6; waittillframeend = 7; assertex = 8; }\n";

        REQUIRE(parse(text, dialect::iw1).diag.list.empty());
        REQUIRE(parse(text, dialect::iw5).diag.errors > 0);
    }

    SECTION("assert and prof_begin are calls to builtins, not statements")
    {
        auto const text = "main(){ assert( 1 ); }\n";

        REQUIRE(kind_of(*parse(text, dialect::iw1).prog) == node::stmt_expr);
        REQUIRE(kind_of(*parse(text, dialect::iw5).prog) == node::stmt_assert);
        REQUIRE(kind_of(*parse("main(){ prof_begin( \"x\" ); }\n", dialect::iw1).prog) == node::stmt_expr);
    }

    SECTION("the later statements and expressions are errors")
    {
        auto const text = GENERATE(as<std::string>{},
                                   "main(){ a = b ? 1 : 2; }\n",
                                   "main(){ foreach ( a in b ) wait 1; }\n",
                                   "main(){ waittillframeend; }\n",
                                   "main(){ self childthread main(); }\n",
                                   "main(){ a = [ 1, 2 ]; }\n",
                                   "main(){ [ a, b ] = c; }\n",
                                   "VALUE = 5;\nmain(){}\n");

        CAPTURE(text);
        REQUIRE(parse(text, dialect::iw1).diag.errors > 0);
        REQUIRE(parse(text, dialect::iw5).diag.errors == 0);
    }

    SECTION("casts, which Call of Duty has and later games do not")
    {
        auto const res = parse("main(){ a = (int) b; c = (float)-1 * 2; d = (x) - 1; }\n", dialect::iw1);
        REQUIRE(res.diag.list.empty());

        auto const& body = res.prog->declarations[0]->as<gsc::decl_function>().body->block->list;
        REQUIRE(body[0]->as<gsc::stmt_expr>().value->as<gsc::expr_assign>().rvalue->kind() == node::expr_cast);
        REQUIRE(body[2]->as<gsc::stmt_expr>().value->as<gsc::expr_assign>().rvalue->kind() == node::expr_binary);
        REQUIRE(parse("main(){ a = (int) b; }\n", dialect::iw5).diag.errors > 0);
    }

    SECTION("an argument can be left out")
    {
        auto const res = parse("main(){ self f( , a ); }\n", dialect::iw1);
        REQUIRE(res.diag.list.empty());

        auto const& call = res.prog->declarations[0]->as<gsc::decl_function>().body->block->list[0]->as<gsc::stmt_expr>().value->as<gsc::expr_method>().value->as<gsc::expr_function>();
        REQUIRE(call.args->list[0]->kind() == node::expr_empty);
        REQUIRE(parse("main(){ self f( , a ); }\n", dialect::iw5).diag.errors > 0);
    }

    SECTION("a dev block can be the body of a brace-less branch")
    {
        auto const text = "main(){ if ( a ) b = 1; else /# c = 2; #/\n}\n";

        REQUIRE(parse(text, dialect::iw1).diag.list.empty());
        REQUIRE(parse(text, dialect::iw5).diag.errors > 0);
    }

    SECTION("what Call of Duty has")
    {
        REQUIRE(parse("#using_animtree( \"generic_human\" );\nmain(){ a = []; b = %idle; [[ level.f ]]( a ); self thread [[ level.f ]](); c = ::main; d = &\"STR\"; /# e = 1; #/ e = a.size; f |= 1; self waittillmatch( \"x\", \"end\" ); do { wait 1; } while ( 0 ); }\n", dialect::iw1).diag.list.empty());
    }
}

TEST_CASE("parser: Call of Duty 2 speaks Call of Duty 4's language", "[parser][feature]")
{
    SECTION("its own: #include, waittillframeend, prof_begin as a statement, a /# #/ branch body")
    {
        auto const res = parse("#include maps\\_utility;\nmain(){ waittillframeend; prof_begin( \"x\" ); prof_end( \"x\" ); a = []; if ( a ) /# b = 1; #/ }\n", dialect::iw2);
        REQUIRE(res.diag.list.empty());
    }

    SECTION("what it does not have")
    {
        auto const text = GENERATE(as<std::string>{},
                                   "main(){ do { wait 1; } while( 1 ); }\n",
                                   "main(){ a = (int) b; }\n",
                                   "main(){ self f( , a ); }\n",
                                   "main(){ foreach ( p in level.players ) p f(); }\n");

        CAPTURE(text);
        REQUIRE(parse(text, dialect::iw2).diag.errors > 0);
    }
}

TEST_CASE("parser: Call of Duty 4 drops what Call of Duty had and keeps the baseline otherwise", "[parser][feature]")
{
    SECTION("its own: #include, waittillframeend, prof_begin as a statement, a /# #/ branch body")
    {
        auto const res = parse("#include maps\\_utility;\nmain(){ waittillframeend; prof_begin( \"x\" ); prof_end( \"x\" ); a = []; if ( a ) /# b = 1; #/ }\n", dialect::iw3);
        REQUIRE(res.diag.list.empty());
    }

    SECTION("what it no longer has")
    {
        auto const text = GENERATE(as<std::string>{},
                                   "main(){ do { wait 1; } while( 1 ); }\n",
                                   "main(){ a = (int) b; }\n",
                                   "main(){ self f( , a ); }\n");

        CAPTURE(text);
        REQUIRE(parse(text, dialect::iw3).diag.errors > 0);
        REQUIRE(parse(text, dialect::iw1).diag.errors == 0);
    }
}

TEST_CASE("parser: Modern Warfare 2 adds to Call of Duty 4 what its compiler builds", "[parser][feature]")
{
    SECTION("its own: foreach, childthread, thisthread, file constants")
    {
        auto const res = parse("#include maps\\_utility;\nlimit = 3;\nmain(){ foreach ( p in level.players ) p childthread f(); foreach ( k, v in level.players ) v = thisthread; if ( 1 ) /# b = 1; #/ waittillframeend; c = []; }\nf(){}\n", dialect::iw4);
        REQUIRE(res.diag.errors == 0);
    }

    SECTION("what it does not have")
    {
        auto const text = GENERATE(as<std::string>{},
                                   "main(){ do { wait 1; } while( 1 ); }\n",
                                   "main(){ a = 1 ? 2 : 3; }\n",
                                   "main(){ a = (int) b; }\n",
                                   "main(){ a = [ 1, 2 ]; }\n",
                                   "main(){ self f( , a ); }\n");

        CAPTURE(text);
        REQUIRE(parse(text, dialect::iw4).diag.errors > 0);
    }
}

TEST_CASE("parser: a method's name can be on a later line than its object", "[parser]")
{
    auto const d = EVERY_DIALECT;
    auto const* head = d == dialect::t7 ? "function main()" : "main()";

    REQUIRE(parse(std::format("{}{{ level.player\n    allowstand( false );\n}}\n", head), d).diag.list.empty());
}

TEST_CASE("parser: a keyword of one dialect is a name in the other", "[parser][feature]")
{
    SECTION("the T7 words are plain names before it")
    {
        auto const d = GENERATE(dialect::iw5, dialect::t6);

        REQUIRE(parse("main(){ class = 1; new = class; var = new; function = var; }\n", d).diag.list.empty());
    }

    SECTION("the Infinity Ward words are plain names in Treyarch scripts")
    {
        auto const d = GENERATE(dialect::t6, dialect::t7);
        auto const* head = d == dialect::t7 ? "function main()" : "main()";

        REQUIRE(parse(std::format("{}{{ childthread = 1; thisthread = childthread; call = 2; istrue = call; waitframe = 3; breakpoint = 4; }}\n", head), d).diag.list.empty());
    }

    SECTION("the Treyarch words are plain names in Infinity Ward scripts")
    {
        REQUIRE(parse("main(){ vectorscale = 1; getdvar = 2; waitrealtime = 3; const = 4; autoexec = 5; private = 6; }\n", dialect::iw5).diag.list.empty());
    }

    SECTION("iw5 has no waitframe statement, so it reads as a call")
    {
        auto const res = parse("main(){ waitframe(); }\n", dialect::iw5);
        REQUIRE(res.diag.list.empty());

        auto const& stm = res.prog->declarations[0]->as<gsc::decl_function>().body->block->list[0];
        REQUIRE(stm->kind() == node::stmt_expr);
    }
}

TEST_CASE("parser: what only one dialect accepts", "[parser][feature]")
{
    SECTION("tuples and array literals are Infinity Ward")
    {
        REQUIRE(parse("main(){ [ a, b ] = foo(); c = [ 1, 2 ]; }\n", dialect::iw5).diag.errors == 0);
        REQUIRE(parse("main(){ [ a, b ] = foo(); }\n", dialect::t6).diag.errors == 1);
        REQUIRE(parse("main(){ c = [ 1, 2 ]; }\n", dialect::t6).diag.errors == 1);
    }

    SECTION("top level constants are Infinity Ward")
    {
        REQUIRE(parse("VALUE = 5;\n", dialect::iw5).diag.errors == 0);
        REQUIRE(parse("VALUE = 5;\n", dialect::t6).diag.errors == 1);
    }

    SECTION("default parameter values are Treyarch")
    {
        REQUIRE(parse("main( a, b = 1 ){}\n", dialect::t6).diag.errors == 0);
        REQUIRE(parse("main( a, b = 1 ){}\n", dialect::iw5).diag.errors == 1);
    }

    SECTION("a dev block hanging off an if is Treyarch")
    {
        REQUIRE(parse("main(){ if ( a ) /# x = 1; #/ }\n", dialect::t6).diag.errors == 0);
        REQUIRE(parse("main(){ if ( a ) /# x = 1; #/ }\n", dialect::iw5).diag.errors >= 1);
    }

    SECTION("T7 writes a function reference with '&'")
    {
        REQUIRE(parse("function main(){ a = &foo; b = &util::foo; }\n", dialect::t7).diag.errors == 0);
        REQUIRE(parse("function main(){ a = ::foo; }\n", dialect::t7).diag.errors == 1);
        REQUIRE(parse("main(){ a = ::foo; }\n", dialect::t6).diag.errors == 0);
    }

    SECTION("T7 needs the function keyword")
    {
        REQUIRE(parse("main(){}\n", dialect::t7).diag.errors == 1);
        REQUIRE(parse("function main(){}\n", dialect::t7).diag.errors == 0);
    }
}

TEST_CASE("parser: dev blocks have to be balanced in Infinity Ward scripts", "[parser][feature]")
{
    // the lexer used to check this, one file at a time; the parser sees headers spliced in
    SECTION("balanced, around functions and inside one")
    {
        REQUIRE(parse("/#\nmain(){ x = 1; }\n#/\nfoo(){ /# y = 2; #/ }\n", dialect::iw5).diag.list.empty());
    }

    SECTION("one inside another")
    {
        REQUIRE(parse("/#\nmain(){ /# x = 1; #/ }\n#/\n", dialect::iw5).diag.errors == 1);
        REQUIRE(parse("/#\n/#\n#/\n#/\n", dialect::iw5).diag.errors >= 1);
    }

    SECTION("left open, or closed without being opened")
    {
        REQUIRE(parse("/#\nmain(){}\n", dialect::iw5).diag.errors == 1);
        REQUIRE(parse("main(){}\n#/\n", dialect::iw5).diag.errors == 1);
    }

    SECTION("a block opened by a header counts")
    {
        REQUIRE(parse("#inline dev;\nmain(){ /# x = 1; #/ }\n#/\n", dialect::iw5, { { "dev.gsh", "/#\n" } }).diag.errors == 1);
    }

    // the old Treyarch lexer had the check commented out, and its parser never looked
    SECTION("Treyarch scripts are not checked")
    {
        REQUIRE(parse("/#\nmain(){ /# x = 1; #/ }\n#/\n", dialect::t6).diag.list.empty());
    }
}

} // namespace xsk::test
