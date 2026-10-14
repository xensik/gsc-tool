// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using gsc::token;

#define EVERY_DIALECT GENERATE(dialect::iw5, dialect::t6, dialect::t7)

// The expansions compared here are contrasted against `clang -E -P -std=c2x`.

TEST_CASE("ppr: object-like define", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#define X 1\nX\n", d) == "1");
    REQUIRE(ppr_text("#define X 1 + 2\nX\n", d) == "1 + 2");
    REQUIRE(ppr_text("#define X\nX\n", d).empty());
    REQUIRE(ppr_text("#define X 1\nX X\n", d) == "1 1");

    SECTION("only the exact identifier expands")
    {
        REQUIRE(ppr_text("#define X 1\nXY\n", d) == "XY");
    }

    SECTION("a macro can use another one, via rescan")
    {
        REQUIRE(ppr_text("#define A 1\n#define B A\nB\n", d) == "1");
    }
}

TEST_CASE("ppr: function-like define", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#define F(x) x\nF(1)\n", d) == "1");
    REQUIRE(ppr_text("#define ADD(a, b) a + b\nADD(1, 2)\n", d) == "1 + 2");
    REQUIRE(ppr_text("#define F() 9\nF()\n", d) == "9");

    SECTION("nested parentheses do not split arguments")
    {
        REQUIRE(ppr_text("#define F(a, b) a - b\nF(g(1, 2), 3)\n", d) == "g ( 1 , 2 ) - 3");
    }

    SECTION("a repeated parameter is substituted at every use")
    {
        REQUIRE(ppr_text("#define TWICE(x) x x\nTWICE(7)\n", d) == "7 7");
    }

    SECTION("with no parenthesis behind it, the name stays as-is")
    {
        REQUIRE(ppr_text("#define F(x) x\nF\n", d) == "F");
    }

    SECTION("a wrong argument count drops the invocation and nothing else")
    {
        auto const few = ppr("#define F(a, b) a\nF(1) x\n", d);
        REQUIRE(few.diag.errors == 1);
        REQUIRE(text_of(few.toks) == "x");

        auto const many = ppr("#define F(a) a\nF(1, 2) x\n", d);
        REQUIRE(many.diag.errors == 1);
        REQUIRE(text_of(many.toks) == "x");
    }

    SECTION("an invocation left open is reported where it starts")
    {
        auto const res = ppr("#define F(a) a\n\nF(1\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.diag.list[0].loc.begin.line == 3);
    }

    SECTION("invalid parameter list")
    {
        REQUIRE(ppr_errors("#define F(a, a) a\n", d) == 1);
        REQUIRE(ppr_errors("#define F(a,) a\n", d) == 1);
        REQUIRE(ppr_errors("#define F(1) a\n", d) == 1);
    }

    SECTION("a definition that was rejected defines nothing")
    {
        REQUIRE(ppr_text("#define F(a, a) a\nF(1)\n", d) == "F ( 1 )");
    }
}

TEST_CASE("ppr: pre-expanded arguments", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    // C11 6.10.3.1: the argument is expanded before substitution, except with # or ##
    SECTION("the double stringize sees the value, the single one sees the name")
    {
        auto const src = "#define V 42\n#define STR(x) #x\n#define XSTR(x) STR(x)\nSTR(V) XSTR(V)\n";
        REQUIRE(ppr_text(src, d) == "V 42");
    }

    SECTION("a macro passed as an argument to another variadic one expands")
    {
        auto const src = "#define V 9\n#define P(...) q(__VA_ARGS__)\n#define X(...) P(__VA_ARGS__)\nX(V, V)\n";
        REQUIRE(ppr_text(src, d) == "q ( 9 , 9 )");
    }
}

TEST_CASE("ppr: blue paint", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    // C11 6.10.3.4p2: an unreplaced name stops being a candidate for good
    SECTION("direct self-reference")
    {
        REQUIRE(ppr_text("#define A A\nA\n", d) == "A");
        REQUIRE(ppr_text("#define G (G)\nG\n", d) == "( G )");
    }

    SECTION("self-reference passed as an argument")
    {
        REQUIRE(ppr_text("#define G (G)\n#define F(x) x\nF(G)\n", d) == "( G )");
    }

    SECTION("mutual recursion")
    {
        REQUIRE(ppr_text("#define A B\n#define B A\nA\n", d) == "A");
        REQUIRE(ppr_text("#define A B\n#define B A\n#define F(x) x\nF(A)\n", d) == "A");
    }
}

TEST_CASE("ppr: stringize", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#define S(x) #x\nS(a)\n", d) == "a");
    REQUIRE(ppr_text("#define S(x) #x\nS(a b)\n", d) == "a b");
    REQUIRE(ppr_text("#define S(x) #x\nS(1 + 2)\n", d) == "1 + 2");

    SECTION("the result is a string")
    {
        auto const toks = ppr_all("#define S(x) #x\nS(a)\n", d);
        REQUIRE(toks.size() == 1);
        REQUIRE(toks[0].type == token::STRING);
    }

    SECTION("string arguments keep their quotes, escaped")
    {
        // the token's data carries the quotes; escaping them again is the
        // printer's job when it writes the literal back out
        REQUIRE(ppr_text("#define S(x) #x\nS(\"hi\")\n", d) == "\"hi\"");
        REQUIRE(ppr_text("#define S(x) #x\nS(a \"q\" b)\n", d) == "a \"q\" b");
    }

    SECTION("'#' must be followed by a parameter")
    {
        REQUIRE(ppr_errors("#define S(x) #y\n", d) == 1);
    }
}

TEST_CASE("ppr: paste", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#define CAT(a, b) a##b\nCAT(foo, bar)\n", d) == "foobar");

    SECTION("## operands are not pre-expanded, but the result is rescanned")
    {
        auto const src = "#define P pre\n#define CAT(a, b) a##b\n#define XCAT(a, b) CAT(a, b)\nCAT(P, X) XCAT(P, X)\n";
        REQUIRE(ppr_text(src, d) == "PX preX");
    }

    SECTION("operands need not be identifiers, the result is lexed again")
    {
        REQUIRE(ppr_text("#define C(a, b) a##b\nC(1, 2)\n", d) == "12");
        REQUIRE(ppr_text("#define C(a, b) a##b\nC(foo, 3)\n", d) == "foo3");
        REQUIRE(ppr_text("#define C(a, b) a##b\nC(1, 5e2)\n", d) == "15e2");
    }

    SECTION("an empty left operand leaves the right one alone")
    {
        REQUIRE(ppr_text("#define C(a, b) a##b\nC(, y)\n", d) == "y");
        REQUIRE(ppr_text("#define C(a, b) a##b\nC(x, )\n", d) == "x");
    }

    SECTION("a paste that does not form one token is one error")
    {
        REQUIRE(ppr_errors("#define C(a, b) a##b\nC(1, +)\n", d) == 1);
        REQUIRE(ppr_errors("#define C(a, b) a##b\nC(x, ;)\n", d) == 1);

        // '1.' and '.' paste into '1..', which the lexer rejects as a number. Lexing
        // the pasted text is a trial, so that report stays out of the result.
        REQUIRE(ppr_errors("#define C(a, b) a##b\nC(1., .)\n", d) == 1);
    }

    SECTION("it can neither open nor close the expansion")
    {
        REQUIRE(ppr_errors("#define C(a) ##a\n", d) == 1);
        REQUIRE(ppr_errors("#define C(a) a##\n", d) == 1);
    }
}

TEST_CASE("ppr: variadic macros", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    SECTION("__VA_ARGS__ keeps the commas")
    {
        REQUIRE(ppr_text("#define F(a, ...) g(a, __VA_ARGS__)\nF(1, 2, 3)\n", d) == "g ( 1 , 2 , 3 )");
        REQUIRE(ppr_text("#define F(...) g(__VA_ARGS__)\nF(1, 2)\n", d) == "g ( 1 , 2 )");
    }

    SECTION("with no variadic arguments it comes out empty")
    {
        REQUIRE(ppr_text("#define F(...) g(__VA_ARGS__)\nF()\n", d) == "g ( )");
        REQUIRE(ppr_text("#define F(a, ...) g(a __VA_ARGS__)\nF(1)\n", d) == "g ( 1 )");
    }

    SECTION("__VA_OPT__ depends on whether there are variadic arguments")
    {
        auto const src = "#define L(f, ...) p(f __VA_OPT__(,) __VA_ARGS__)\nL(1) L(1, 2)\n";
        REQUIRE(ppr_text(src, d) == "p ( 1 ) p ( 1 , 2 )");
    }

    SECTION("__VA_OPT__ accepts content with parentheses and parameters")
    {
        auto const src = "#define W(a, ...) h(a __VA_OPT__(+ f(__VA_ARGS__) + a))\nW(1) W(1, 2)\n";
        REQUIRE(ppr_text(src, d) == "h ( 1 ) h ( 1 + f ( 2 ) + 1 )");
    }

    SECTION("#__VA_ARGS__ stringizes the whole set")
    {
        REQUIRE(ppr_text("#define S(...) #__VA_ARGS__\nS(a, b)\n", d) == "a, b");
    }

    SECTION("they are only valid inside a variadic macro")
    {
        REQUIRE(ppr_errors("#define F(x) __VA_ARGS__\n", d) == 1);
        REQUIRE(ppr_errors("#define F(x) __VA_OPT__(1)\n", d) == 1);
    }

    SECTION("the ellipsis must come last, and __VA_OPT__ needs parentheses")
    {
        REQUIRE(ppr_errors("#define F(..., a) a\n", d) == 1);
        REQUIRE(ppr_errors("#define F(...) __VA_OPT__ x\n", d) == 1);
        REQUIRE(ppr_errors("#define F(...) __VA_OPT__(__VA_OPT__(1))\n", d) == 1);
    }
}

TEST_CASE("ppr: undef and redefinition", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#define X 1\n#undef X\nX\n", d) == "X");
    REQUIRE(ppr_text("#undef NOPE\nok\n", d) == "ok");

    SECTION("redefining without undef first is an error, the first one stays")
    {
        auto const res = ppr("#define X 1\n#define X 2\nX\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(text_of(res.toks) == "1");
    }

    SECTION("after #undef it can be defined again")
    {
        REQUIRE(ppr_text("#define X 1\n#undef X\n#define X 2\nX\n", d) == "2");
    }

    SECTION("predefined macros cannot be undefined")
    {
        REQUIRE(ppr_errors("#undef __FILE__\n", d) == 1);
    }
}

TEST_CASE("ppr: conditionals", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(ppr_text("#if 1\na\n#endif\n", d) == "a");
    REQUIRE(ppr_text("#if 0\na\n#endif\n", d).empty());
    REQUIRE(ppr_text("#if 0\na\n#else\nb\n#endif\n", d) == "b");
    REQUIRE(ppr_text("#if 0\na\n#elif 1\nb\n#else\nc\n#endif\n", d) == "b");
    REQUIRE(ppr_text("#if 0\na\n#elif 0\nb\n#else\nc\n#endif\n", d) == "c");

    SECTION("only the first true branch is taken")
    {
        REQUIRE(ppr_text("#if 1\na\n#elif 1\nb\n#endif\n", d) == "a");
    }

    SECTION("nested")
    {
        REQUIRE(ppr_text("#if 1\n#if 0\na\n#else\nb\n#endif\n#endif\n", d) == "b");
        REQUIRE(ppr_text("#if 0\n#if 1\na\n#endif\n#endif\n", d).empty());
    }

    SECTION("ifdef, ifndef and their elif forms")
    {
        REQUIRE(ppr_text("#define X 1\n#ifdef X\na\n#endif\n", d) == "a");
        REQUIRE(ppr_text("#ifdef X\na\n#endif\n", d).empty());
        REQUIRE(ppr_text("#ifndef X\na\n#endif\n", d) == "a");
        REQUIRE(ppr_text("#define X 1\n#ifndef X\na\n#else\nb\n#endif\n", d) == "b");
        REQUIRE(ppr_text("#ifdef X\na\n#elifdef Y\nb\n#else\nc\n#endif\n", d) == "c");
        REQUIRE(ppr_text("#ifdef X\na\n#elifndef Y\nb\n#endif\n", d) == "b");
        REQUIRE(ppr_text("#define X 1\n#ifdef X\na\n#elifndef Y\nb\n#endif\n", d) == "a");
        REQUIRE(ppr_text("#define Y 1\n#ifdef X\na\n#elifdef Y\nb\n#else\nc\n#endif\n", d) == "b");
    }

    SECTION("a missing #endif is reported and what was read stands")
    {
        auto const res = ppr("#if 1\na\n", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(text_of(res.toks) == "a");
    }

    SECTION("a closer with nothing to close")
    {
        for (auto const* src : { "#endif\nok\n", "#else\nok\n", "#elif 1\nok\n", "#elifdef X\nok\n" })
        {
            auto const res = ppr(src, d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(text_of(res.toks) == "ok");
        }
    }

    // each of these used to leave the stack one short, and the #endif failed too
    SECTION("a branch after #else is one error and stays skipped")
    {
        for (auto const* src : { "#if 0\n#else\na\n#else\nb\n#endif\nok\n", "#if 0\n#else\na\n#elif 1\nb\n#endif\nok\n", "#if 0\n#else\na\n#elifdef X\nb\n#endif\nok\n" })
        {
            auto const res = ppr(src, d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(text_of(res.toks) == "a ok");
        }
    }

    SECTION("a directive with a bad line keeps its place on the stack")
    {
        // one error each, and the #endif still matches
        for (auto const* src : { "#ifdef\na\n#endif\nok\n", "#ifdef 1\na\n#endif\nok\n", "#if 1\na\n#endif junk\nok\n", "#if 1\na\n#else junk\nb\n#endif\nok\n" })
        {
            auto const res = ppr(src, d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(text_of(res.toks) == "a ok");
        }
    }
}

TEST_CASE("ppr: #if expressions", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    auto yes = [d](std::string_view expr) {
        return ppr_text(std::format("#if {}\ny\n#endif\n", expr), d) == "y";
    };

    SECTION("arithmetic and precedence")
    {
        REQUIRE(yes("1 + 2 * 3 == 7"));
        REQUIRE(yes("(1 + 2) * 3 == 9"));
        REQUIRE(yes("7 / 2 == 3"));
        REQUIRE(yes("7 % 2 == 1"));
        REQUIRE(yes("-1 + 2 == 1"));
        REQUIRE(yes("!0"));
        REQUIRE(yes("~0 == -1"));
    }

    SECTION("comparison, logical and bitwise")
    {
        REQUIRE(yes("2 > 1 && 1 < 2"));
        REQUIRE(yes("0 || 1"));
        REQUIRE(yes("(6 & 3) == 2"));
        REQUIRE(yes("(6 | 1) == 7"));
        REQUIRE(yes("(6 ^ 3) == 5"));
        REQUIRE(yes("(1 << 3) == 8"));
        REQUIRE(yes("(8 >> 3) == 1"));
    }

    SECTION("arithmetic is done in 64 bits")
    {
        // C11 6.10.1p4 asks for intmax_t; these all overflow a 32 bit evaluator
        REQUIRE(yes("2147483647 + 1 == 2147483648"));
        REQUIRE(yes("4294967296 / 2 == 2147483648"));
        REQUIRE(yes("(1 << 40) == 1099511627776"));
        REQUIRE(yes("-9223372036854775807 - 1 < 0"));
    }

    SECTION("ternary")
    {
        REQUIRE(yes("1 ? 1 : 0"));
        REQUIRE(yes("0 ? 0 : 1"));
    }

    SECTION("true, false and defined")
    {
        REQUIRE(yes("true"));
        REQUIRE(yes("!false"));
        REQUIRE(ppr_text("#define X 1\n#if defined X\ny\n#endif\n", d) == "y");
        REQUIRE(ppr_text("#define X 1\n#if defined(X)\ny\n#endif\n", d) == "y");
        REQUIRE(ppr_text("#if defined(X)\ny\n#endif\n", d).empty());
        REQUIRE(ppr_text("#if !defined(X)\ny\n#endif\n", d) == "y");
    }

    SECTION("an undefined identifier evaluates to false")
    {
        REQUIRE(ppr_text("#if NOPE\ny\n#endif\n", d).empty());
        REQUIRE(ppr_text("#if !NOPE\ny\n#endif\n", d) == "y");
    }

    SECTION("macros expand inside the expression")
    {
        REQUIRE(ppr_text("#define N 3\n#if N == 3\ny\n#endif\n", d) == "y");
        REQUIRE(ppr_text("#define N 3\n#define M N + 1\n#if M == 4\ny\n#endif\n", d) == "y");
    }

    // The branch is skipped and the directive keeps its place, so the #endif matches
    // and the error is the only one.
    SECTION("an expression that cannot be evaluated is one error and reads as false")
    {
        for (auto const* expr : { "1 / 0", "1 % 0", "(1", "1 1", "", "99999999999999999999999 == 1", "1 +", "defined" })
        {
            auto const res = ppr(std::format("#if {}\ny\n#else\nn\n#endif\nok\n", expr), d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(text_of(res.toks) == "n ok");
        }
    }

    SECTION("what is skipped is not evaluated")
    {
        REQUIRE(ppr_text("#if 0\n#if 1 / 0\n#endif\n#endif\nok\n", d) == "ok");
    }
}

TEST_CASE("ppr: predefined macros", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    SECTION("__FILE__ is a string with the name of the file")
    {
        auto const toks = ppr_all("__FILE__\n", d);
        REQUIRE(toks.size() == 1);
        REQUIRE(toks[0].type == token::STRING);
        REQUIRE(toks[0].data == "test.gsc");
    }

    SECTION("__LINE__ follows the line where it is used")
    {
        REQUIRE(ppr_text("\n\n__LINE__\n", d) == "3");
    }

    SECTION("__DATE__ and __TIME__ are defined")
    {
        REQUIRE(ppr_text("#ifdef __DATE__\ny\n#endif\n", d) == "y");
        REQUIRE(ppr_text("#ifdef __TIME__\ny\n#endif\n", d) == "y");
    }
}

TEST_CASE("ppr: unsupported and unknown directives", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    SECTION("each is one error and costs its own line only")
    {
        for (auto const* src : { "#nope\nok\n", "#pragma once\nok\n", "#warning hey\nok\n", "#error boom\nok\n", "#line 5\nok\n", "#42\nok\n" })
        {
            auto const res = ppr(src, d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(text_of(res.toks) == "ok");
        }
    }

    SECTION("inside a discarded branch they are not looked at")
    {
        REQUIRE(ppr_text("#if 0\n#error boom\n#endif\nok\n", d) == "ok");
        REQUIRE(ppr_text("#if 0\n#nope\n#endif\nok\n", d) == "ok");
    }

    SECTION("a stray hash is not a directive")
    {
        REQUIRE(ppr_text("a # b\n", d) == "a # b");
    }

    SECTION("an empty directive is nothing")
    {
        REQUIRE(ppr_text("#\nok\n", d) == "ok");
    }
}

TEST_CASE("ppr: directives handed to the parser", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    SECTION("#include, #inline and #using_animtree become one token, the line follows")
    {
        auto const inc = ppr_all("#include maps\\mp\\_utility;\n", d);
        REQUIRE(inc[0].type == token::INCLUDE);
        REQUIRE(inc[1].type == token::PATH);
        REQUIRE(inc[2].type == token::SEMICOLON);

        REQUIRE(ppr_all("#inline maps\\mp\\_utility;\n", d)[0].type == token::INLINE);
        REQUIRE(ppr_all("#using_animtree(\"generic\");\n", d)[0].type == token::USINGTREE);
    }

    SECTION("the token covers the '#' and the name")
    {
        auto const inc = ppr_all("  #include a;\n", d);
        REQUIRE(inc[0].pos.begin.column == 3);
        REQUIRE(inc[0].pos.end.column == 11);
    }

    SECTION("#animtree is one token only when glued")
    {
        REQUIRE(ppr_all("a = #animtree;\n", d)[2].type == token::ANIMTREE);

        auto const split = ppr_all("a = # animtree;\n", d);
        REQUIRE(split[2].type == token::HASH);
        REQUIRE(split[3].type == token::NAME);
    }
}

TEST_CASE("ppr: what it records for an editor", "[ppr]")
{
    auto const d = EVERY_DIALECT;

    SECTION("the ranges conditionals left out")
    {
        auto u = unit{ "a\n#if 0\nb\n#else\nc\n#endif\n#ifdef NOPE\nd\n#endif\n", d };
        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };

        while (ppr.process().type != token::EOS)
        {
        }

        auto const& off = ppr.inactive();
        REQUIRE(off.size() == 2);
        REQUIRE(off[0].begin.line == 2);
        REQUIRE(off[0].end.line == 4);
        REQUIRE(off[1].begin.line == 7);
        REQUIRE(off[1].end.line == 9);
    }

    SECTION("a range left open ends with the file")
    {
        auto u = unit{ "#if 0\nb\n", d };
        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };

        while (ppr.process().type != token::EOS)
        {
        }

        REQUIRE(ppr.inactive().size() == 1);
        REQUIRE(ppr.inactive()[0].end.line == 3);
    }

    SECTION("the macros and where each was defined")
    {
        auto u = unit{ "\n#define ONE 1\n#define ADD(a, b) a + b\n", d };
        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };

        while (ppr.process().type != token::EOS)
        {
        }

        auto const& macros = ppr.macros();
        REQUIRE(macros.at("ONE").pos.begin.line == 2);
        REQUIRE(macros.at("ONE").pos.file == u.file);
        REQUIRE(macros.at("ADD").pos.begin.line == 3);
        REQUIRE(macros.at("ADD").args.size() == 2);
        REQUIRE(macros.at("__LINE__").pos.file == 0);
    }

    SECTION("where the macro being expanded was used")
    {
        auto u = unit{ "#define X 1 +\n\n  X 2\n", d };
        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };

        // the tokens of the body sit on line 1, the use is on line 3
        auto const one = ppr.process();
        REQUIRE(one.data == "1");
        REQUIRE(one.pos.begin.line == 1);
        REQUIRE(ppr.expansion() != nullptr);
        REQUIRE(ppr.expansion()->begin.line == 3);
        REQUIRE(ppr.expansion()->begin.column == 3);

        REQUIRE(ppr.process().type == token::PLUS);
        REQUIRE(ppr.expansion() != nullptr);

        REQUIRE(ppr.process().data == "2");
        REQUIRE(ppr.expansion() == nullptr);
    }
}

TEST_CASE("ppr: headers", "[ppr]")
{
    auto const d = EVERY_DIALECT;
    auto const at = gsc::location{};

    SECTION("a header is read in place and its tokens carry its file id")
    {
        auto u = unit{ "K\n", d };
        u.headers["defs.gsh"] = "#define K 7\nh\n";

        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };
        REQUIRE(ppr.push_header(at, "defs"));
        REQUIRE(ppr.in_header());

        auto const h = ppr.process();
        REQUIRE(h.data == "h");
        REQUIRE(h.pos.file == u.files.load("defs.gsh"));
        REQUIRE(h.pos.file != u.file);

        // back in the file, the macro body still points into the header
        auto const k = ppr.process();
        REQUIRE(k.data == "7");
        REQUIRE(k.pos.file == u.files.load("defs.gsh"));
        REQUIRE_FALSE(ppr.in_header());
        REQUIRE(u.diag.errors == 0);
    }

    SECTION("a header that cannot be opened")
    {
        auto u = unit{ "a\n", d };
        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };

        REQUIRE_FALSE(ppr.push_header(at, "nope"));
        REQUIRE(u.diag.errors == 1);
        REQUIRE(ppr.process().data == "a");
    }

    SECTION("a header already being read")
    {
        auto u = unit{ "a\n", d };
        u.headers["defs.gsh"] = "h\n";

        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };
        REQUIRE(ppr.push_header(at, "defs"));
        REQUIRE_FALSE(ppr.push_header(at, "defs"));
        REQUIRE(u.diag.errors == 1);
    }

    SECTION("a conditional left open in a header does not leak into the file")
    {
        auto u = unit{ "a\n", d };
        u.headers["defs.gsh"] = "#if 0\nh\n";

        auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };
        REQUIRE(ppr.push_header(at, "defs"));
        REQUIRE(ppr.process().data == "a");
        REQUIRE(u.diag.errors == 1);
        REQUIRE(u.diag.list[0].loc.file == u.files.load("defs.gsh"));
    }
}

// --- dialect specific ---

TEST_CASE("ppr: the engine name is predefined", "[ppr][feature]")
{
    // it is uppercase; lowercasing identifiers is the parser's job, so case matters here
    REQUIRE(ppr_text("#ifdef IW5\ny\n#endif\n", dialect::iw5) == "y");
    REQUIRE(ppr_text("#ifdef iw5\ny\n#endif\n", dialect::iw5).empty());
    REQUIRE(ppr_text("#ifdef T6\ny\n#endif\n", dialect::iw5).empty());

    REQUIRE(ppr_text("#ifdef T6\ny\n#endif\n", dialect::t6) == "y");
    REQUIRE(ppr_text("#ifdef IW5\ny\n#endif\n", dialect::t6).empty());
    REQUIRE(ppr_text("#ifdef T7\ny\n#endif\n", dialect::t7) == "y");
}

TEST_CASE("ppr: directives gated by syntax::t7", "[ppr][feature]")
{
    // #using, #insert, #precache and #namespace only exist from t7 onwards
    SECTION("t7 recognizes them")
    {
        REQUIRE(ppr_all("#using scripts\\shared\\foo;\n", dialect::t7)[0].type == token::USING);
        REQUIRE(ppr_all("#insert scripts\\shared\\foo;\n", dialect::t7)[0].type == token::INSERT);
        REQUIRE(ppr_all("#precache(\"x\", \"y\");\n", dialect::t7)[0].type == token::PRECACHE);
        REQUIRE(ppr_all("#namespace foo;\n", dialect::t7)[0].type == token::NAMESPACE);
    }

    // a script that went through a preprocessor once carries several on one line
    SECTION("#precache also counts away from the start of a line")
    {
        auto const toks = ppr_all("#precache(\"a\"); #precache(\"b\");\n", dialect::t7);
        REQUIRE(std::ranges::count_if(toks, [](auto const& t) { return t.type == token::PRECACHE; }) == 2);
    }

    SECTION("the others reject them as unknown directives")
    {
        auto const d = GENERATE(dialect::iw5, dialect::t6);

        REQUIRE(ppr_errors("#using foo;\n", d) == 1);
        REQUIRE(ppr_errors("#insert foo;\n", d) == 1);
        REQUIRE(ppr_errors("#precache(\"x\", \"y\");\n", d) == 1);
        REQUIRE(ppr_errors("#namespace foo;\n", d) == 1);
    }
}

TEST_CASE("ppr: #include and #inline gated by their flags", "[ppr][feature]")
{
    REQUIRE(ppr_errors("#include foo;\n", dialect::iw1) == 1);
    REQUIRE(ppr_errors("#inline foo;\n", dialect::iw1) == 1);
    REQUIRE(ppr_all("#include foo;\n", dialect::iw5)[0].type == token::INCLUDE);
    REQUIRE(ppr_all("#using_animtree( \"generic\" );\n", dialect::iw1)[0].type == token::USINGTREE);
}

TEST_CASE("ppr: hashed strings gated by syntax::hashstr", "[ppr][feature]")
{
    SECTION("the Treyarch dialects read #\"name\" as one token")
    {
        auto const d = GENERATE(dialect::t6, dialect::t7);

        auto const toks = ppr_all("a = #\"abc\";\n", d);
        REQUIRE(toks[2].type == token::HASHSTR);
        REQUIRE(toks[2].data == "abc");
    }

    SECTION("with a space in between it stays two tokens")
    {
        auto const toks = ppr_all("a = # \"abc\";\n", dialect::t6);
        REQUIRE(toks[2].type == token::HASH);
        REQUIRE(toks[3].type == token::STRING);
    }

    SECTION("iw5 has no such literal")
    {
        auto const toks = ppr_all("a = #\"abc\";\n", dialect::iw5);
        REQUIRE(toks[2].type == token::HASH);
        REQUIRE(toks[3].type == token::STRING);
    }
}

} // namespace xsk::test
