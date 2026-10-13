// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using gsc::spacing;
using gsc::token;

// Generic cases run once per dialect: the lexer is the same code for all of them and
// what a dialect adds is tested on its own further down.
#define EVERY_DIALECT GENERATE(dialect::iw5, dialect::t6, dialect::t7)

TEST_CASE("lexer: end of input", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("empty input")
    {
        auto const toks = lex_all("", d);
        REQUIRE(toks.size() == 2);
        REQUIRE(toks[0].type == token::NEWLINE);
        REQUIRE(toks[1].type == token::EOS);
    }

    SECTION("a missing trailing newline is synthesized")
    {
        auto const toks = lex_all("a", d);
        REQUIRE(toks.size() == 3);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[1].type == token::NEWLINE);
        REQUIRE(toks[2].type == token::EOS);
    }

    SECTION("a present trailing newline is not duplicated")
    {
        auto const toks = lex_all("a\n", d);
        REQUIRE(toks.size() == 3);
        REQUIRE(toks[1].type == token::NEWLINE);
        REQUIRE(toks[2].type == token::EOS);
    }

    SECTION("a byte order mark is not part of the text")
    {
        auto const toks = lex_all("\xEF\xBB\xBF"
                                  "a",
                                  d);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[0].pos.begin.column == 1);
    }
}

TEST_CASE("lexer: operators and punctuation", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(lex_names("+ - * / %", d) == "+ - * / %");
    REQUIRE(lex_names("++ -- += -= *= /= %=", d) == "++ -- += -= *= /= %=");
    REQUIRE(lex_names("| & ^ << >>", d) == "| & ^ << >>");
    REQUIRE(lex_names("|= &= ^= <<= >>=", d) == "|= &= ^= <<= >>=");
    REQUIRE(lex_names("< > <= >= != ==", d) == "< > <= >= != ==");
    REQUIRE(lex_names("|| && ! ~ ?", d) == "|| && ! ~ ?");
    REQUIRE(lex_names("( ) [ ] { }", d) == "( ) [ ] { }");
    REQUIRE(lex_names(", ; : :: . .. ...", d) == ", ; : :: . .. ...");
    REQUIRE(lex_names("=", d) == "=");
    REQUIRE(lex_names("#", d) == "#");

    SECTION("maximal munch, no spaces")
    {
        REQUIRE(lex_names("a+=b", d) == "identifier += identifier");
        REQUIRE(lex_names("a<<=b", d) == "identifier <<= identifier");
        REQUIRE(lex_names("a>>b", d) == "identifier >> identifier");
    }
}

TEST_CASE("lexer: identifiers", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("keywords come out as identifiers")
    {
        // turning NAME into IF/WHILE/... is the parser's job, not the lexer's
        REQUIRE(lex_names("if while for return", d) == "identifier identifier identifier identifier");
    }

    SECTION("underscore and digits")
    {
        auto const toks = lex_all("_a1 b_2", d);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[0].data == "_a1");
        REQUIRE(toks[1].data == "b_2");
    }

    SECTION("the lexer does not lowercase, the parser does")
    {
        auto const toks = lex_all("FooBar", d);
        REQUIRE(toks[0].data == "FooBar");
    }
}

TEST_CASE("lexer: backslash paths", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("normalized to forward slash and run through make_token")
    {
        auto const toks = lex_all("maps\\mp\\Gametypes", d);
        REQUIRE(toks[0].type == token::PATH);
        REQUIRE(toks[0].data == "maps/mp/gametypes");
    }

    SECTION("a double backslash is reported and read as one")
    {
        auto const res = lex("a\\\\b", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].type == token::PATH);
        REQUIRE(res.toks[0].data == "a/b");
    }

    SECTION("a trailing backslash is reported and dropped")
    {
        auto const res = lex("a\\ ", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].type == token::PATH);
        REQUIRE(res.toks[0].data == "a");
    }
}

TEST_CASE("lexer: numbers", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("non-decimal bases are converted to decimal")
    {
        auto const toks = lex_all("0x1F 0b101 0o17", d);
        REQUIRE(toks[0].type == token::INT);
        REQUIRE(toks[0].data == "31");
        REQUIRE(toks[1].data == "5");
        REQUIRE(toks[2].data == "15");
    }

    SECTION("single quote as digit separator")
    {
        auto const toks = lex_all("1'000'000", d);
        REQUIRE(toks[0].type == token::INT);
        REQUIRE(toks[0].data == "1000000");
    }

    SECTION("floats")
    {
        auto const toks = lex_all("1.5 1.5f .5 1. 1e3 1E-3", d);
        for (auto i = 0u; i < 6; i++)
            REQUIRE(toks[i].type == token::FLT);

        REQUIRE(toks[0].data == "1.5");
        REQUIRE(toks[2].data == ".5");
        // an exponent always yields FLT, even when the value is integral
        REQUIRE(toks[4].data == "1e3");
    }

    SECTION("exponents")
    {
        for (auto const* src : { "1e5", "1E-3", "1e5f", "1.10272e-005", ".5e2" })
        {
            auto const res = lex(src, d);
            REQUIRE(res.diag.errors == 0);
            REQUIRE(res.toks[0].type == token::FLT);
            REQUIRE(res.toks[0].data == src);
        }

        // an exponent with no digits used to be accepted and produce a float
        // whose data could not be parsed back
        for (auto const* src : { "1e", "1e+", "1e-", "1e+f", "1E" })
            REQUIRE(lex_errors(src, d) == 1);
    }

    SECTION("an invalid literal is one error and one token")
    {
        for (auto const* src : { "0x", "0b", "0o", "1.2.3", "1''0", "0x1'" })
        {
            auto const res = lex(src, d);
            REQUIRE(res.diag.errors == 1);
            // the literal, the synthesized newline and the end: its tail is not lexed again
            REQUIRE(res.toks.size() == 3);
            REQUIRE(res.toks[0].type == token::INT);
        }
    }
}

TEST_CASE("lexer: strings", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("quotes and escapes")
    {
        auto const toks = lex_all("\"a\\tb\\nc\\\"d\\\\e\"", d);
        REQUIRE(toks[0].type == token::STRING);
        REQUIRE(toks[0].data == "a\tb\nc\"d\\e");
    }

    SECTION("an unknown escape keeps the character as-is")
    {
        auto const toks = lex_all("\"a\\qb\"", d);
        REQUIRE(toks[0].data == "aqb");
    }

    SECTION("localized string with &")
    {
        auto const toks = lex_all("&\"MENU_OK\"", d);
        REQUIRE(toks[0].type == token::ISTRING);
        REQUIRE(toks[0].data == "MENU_OK");
    }

    SECTION("unterminated at the end of input")
    {
        auto const res = lex("\"abc", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].type == token::STRING);
        REQUIRE(res.toks[0].data == "abc");
    }

    SECTION("unterminated at the end of a line, the next line is lexed normally")
    {
        auto const res = lex("\"abc\ndef", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].type == token::STRING);
        REQUIRE(res.toks[0].data == "abc");
        REQUIRE(res.toks[1].type == token::NEWLINE);
        REQUIRE(res.toks[2].type == token::NAME);
        REQUIRE(res.toks[2].data == "def");
    }

    SECTION("a literal longer than the buffer is reported once and cut")
    {
        auto const res = lex("\"" + std::string(0x2000, 'x') + "\"", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].type == token::STRING);
        REQUIRE(res.toks[0].data.size() == 0xFFF);
    }
}

TEST_CASE("lexer: comments", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("line comment")
    {
        REQUIRE(lex_names("a // b c\nd", d) == "identifier identifier");
    }

    SECTION("block comment, multiline included")
    {
        REQUIRE(lex_names("a /* b\nc */ d", d) == "identifier identifier");
        REQUIRE(lex_names("a/**/b", d) == "identifier identifier");
    }

    SECTION("doc comment /@ @/")
    {
        REQUIRE(lex_names("a /@ doc @/ b", d) == "identifier identifier");
    }

    SECTION("unterminated, reported where the comment starts")
    {
        for (auto const* src : { "a /* b", "a /@ b" })
        {
            auto const res = lex(src, d);
            REQUIRE(res.diag.errors == 1);
            REQUIRE(res.diag.list[0].loc.begin.column == 3);
            REQUIRE(res.toks[0].type == token::NAME);
        }
    }

    SECTION("a stray closer is reported and skipped")
    {
        auto const res = lex("a */ b", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].data == "a");
        REQUIRE(res.toks[1].data == "b");
    }
}

TEST_CASE("lexer: comment tokens", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    // off by default, which is what the preprocessor uses; a highlighter asks for them
    SECTION("each form comes out as one COMMENT")
    {
        REQUIRE(lex_names("a // b\n/* c */ d /@ e @/", d, true) == "identifier comment comment identifier comment");
    }

    SECTION("the location spans the whole comment, lines included")
    {
        auto const toks = lex("a /* b\n  c */ d", d, true).toks;
        REQUIRE(toks[1].type == token::COMMENT);
        REQUIRE(toks[1].pos.begin.line == 1);
        REQUIRE(toks[1].pos.begin.column == 3);
        REQUIRE(toks[1].pos.end.line == 2);
        REQUIRE(toks[1].pos.end.column == 7);
    }

    SECTION("a line comment stops before its newline")
    {
        auto const toks = lex("// b\nc", d, true).toks;
        REQUIRE(toks[0].type == token::COMMENT);
        REQUIRE(toks[0].pos.end.column == 5);
        REQUIRE(toks[1].type == token::NEWLINE);
    }
}

TEST_CASE("lexer: spacing between tokens", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    // the preprocessor relies on this: '#' only opens a directive at the start of a
    // line, and '#' glued to a parameter is stringize
    SECTION("first of line, glued, and after a space")
    {
        auto const toks = lex_all("a+b c", d);
        REQUIRE(toks[0].space == spacing::null);
        REQUIRE(toks[1].space == spacing::none);
        REQUIRE(toks[2].space == spacing::none);
        REQUIRE(toks[3].space == spacing::back);
    }

    SECTION("new line with indentation, whatever its width")
    {
        // the preprocessor checks null/empty to decide whether a '#' opens a
        // directive, so indentation must not degrade 'empty' into 'back'
        for (auto const* src : { "a\n b", "a\n  b", "a\n\t b", "a\n    b" })
        {
            auto const toks = lex_all(src, d);
            auto const it = std::ranges::find_if(toks, [](auto const& t) { return t.type == token::NAME && t.data == "b"; });
            REQUIRE(it != toks.end());
            REQUIRE(it->space == spacing::empty);
        }
    }
}

TEST_CASE("lexer: location", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("line and column")
    {
        auto const toks = lex_all("ab cd\n  ef", d);
        REQUIRE(toks[0].pos.begin.line == 1);
        REQUIRE(toks[0].pos.begin.column == 1);
        REQUIRE(toks[0].pos.end.column == 3);
        REQUIRE(toks[1].pos.begin.line == 1);
        REQUIRE(toks[1].pos.begin.column == 4);

        auto const it = std::ranges::find_if(toks, [](auto const& t) { return t.type == token::NAME && t.data == "ef"; });
        REQUIRE(it != toks.end());
        REQUIRE(it->pos.begin.line == 2);
        REQUIRE(it->pos.begin.column == 3);
    }

    SECTION("a block comment counts the lines it spans")
    {
        auto const toks = lex_all("/*\n\n*/ a", d);
        REQUIRE(toks[0].pos.begin.line == 3);
    }

    // the newline inside the comment used to count as a column of the next line
    SECTION("and leaves the column right on its last line")
    {
        auto const toks = lex_all("/*\n*/ a", d);
        REQUIRE(toks[0].pos.begin.line == 2);
        REQUIRE(toks[0].pos.begin.column == 4);
    }

    SECTION("the file id reaches the token")
    {
        auto const toks = lex_all("a", d);
        REQUIRE(toks[0].pos.file == 1);
    }
}

TEST_CASE("lexer: line continuation", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    SECTION("a backslash before the newline joins both sides into one token")
    {
        auto const toks = lex_all("a\\\nb", d);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[0].data == "ab");
    }

    SECTION("with a space after the newline they stay two tokens")
    {
        REQUIRE(lex_names("a\\\n b", d) == "identifier identifier");
    }

    SECTION("the newline may be a crlf pair")
    {
        auto const toks = lex_all("a\\\r\nb", d);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[0].data == "ab");
    }

    // The crlf branch used to fall through into the lf one, which consumed the blank
    // line's ending too and joined 'a' to 'b' across it.
    SECTION("a crlf continuation does not swallow the line after it")
    {
        auto const toks = lex_all("a\\\r\n\r\nb", d);
        REQUIRE(toks[0].type == token::NAME);
        REQUIRE(toks[0].data == "a");
    }

    SECTION("a stray backslash is reported and skipped")
    {
        auto const res = lex("a \\ b", d);
        REQUIRE(res.diag.errors == 1);
        REQUIRE(res.toks[0].data == "a");
        REQUIRE(res.toks[1].data == "b");
    }

    SECTION("a continuation with no line after it is an error")
    {
        REQUIRE(lex_errors("a\\\n", d) == 1);
        REQUIRE(lex_errors("a\\\r\n", d) == 1);
    }
}

TEST_CASE("lexer: unknown character", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    REQUIRE(lex_errors("@", d) == 1);
    REQUIRE(lex_errors("$", d) == 1);

    SECTION("it is skipped and the tokens around it survive")
    {
        auto const res = lex("a $ b @ c", d);
        REQUIRE(res.diag.errors == 2);
        REQUIRE(lex_names("a $ b @ c", d) == "identifier identifier identifier");
    }

    SECTION("the report points at the character")
    {
        auto const res = lex("ab\n  $", d);
        REQUIRE(res.diag.list[0].loc.begin.line == 2);
        REQUIRE(res.diag.list[0].loc.begin.column == 3);
        REQUIRE(res.diag.list[0].loc.file == 1);
    }
}

TEST_CASE("lexer: dev blocks", "[lexer]")
{
    auto const d = EVERY_DIALECT;

    // The lexer tokenises '/#' and '#/' and what is inside them is lexed as ordinary
    // code; dropping the block in a prod build is the compiler's job. Skipping the
    // text here instead used to end a block at a '#/' written inside a comment.
    SECTION("they are tokens")
    {
        auto const toks = lex_all("/# a #/", d);
        REQUIRE(toks[0].type == token::DEVBEGIN);
        REQUIRE(toks[1].type == token::NAME);
        REQUIRE(toks[2].type == token::DEVEND);
    }

    SECTION("a '#/' inside a comment does not end the block")
    {
        REQUIRE(lex_names("/# a // ends with #/ here\n b #/", d) == "/# identifier identifier #/");
    }

    // a header spliced into a block has a lexer of its own, so only the parser can tell
    SECTION("whether they are balanced is not the lexer's call")
    {
        REQUIRE(lex_errors("/# /# #/", d) == 0);
        REQUIRE(lex_errors("/# a", d) == 0);
        REQUIRE(lex_errors("a #/", d) == 0);
    }
}

// --- dialect specific ---

TEST_CASE("lexer: operators gated by syntax::t7", "[lexer][feature]")
{
    SECTION("t7 recognizes ===, !== and ->")
    {
        auto const toks = lex_all("a === b !== c -> d", dialect::t7);
        REQUIRE(toks[1].type == token::SEQ);
        REQUIRE(toks[3].type == token::SNE);
        REQUIRE(toks[5].type == token::ARROW);
    }

    SECTION("the others split them into the ordinary operators")
    {
        auto const d = GENERATE(dialect::iw5, dialect::t6);

        REQUIRE(lex_names("a === b", d) == "identifier == = identifier");
        REQUIRE(lex_names("a !== b", d) == "identifier != = identifier");
        REQUIRE(lex_names("a -> b", d) == "identifier - > identifier");
    }
}

} // namespace xsk::test
