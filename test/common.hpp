// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/gsc/lang/printer.hpp"
#include "xsk/gsc/meta/library.hpp"

namespace xsk::test
{

// The dialects the front-end cases run on. To the lexer and the preprocessor they
// differ in the syntax flags and in the engine name that comes predefined.
enum class dialect
{
    iw1,
    uo,
    iw2,
    iw3,
    iw4,
    iw5,
    t6,
    t7,
};

// the game's own entry in the dialect table, so a case runs on the flags the game has
inline auto dialect_of(dialect d) -> gsc::dialect const&
{
    switch (d)
    {
        case dialect::iw1: return *gsc::dialect::find("iw1");
        case dialect::uo: return *gsc::dialect::find("uo");
        case dialect::iw2: return *gsc::dialect::find("iw2");
        case dialect::iw3: return *gsc::dialect::find("iw3");
        case dialect::iw4: return *gsc::dialect::find("iw4");
        case dialect::t6: return *gsc::dialect::find("t6");
        case dialect::t7: return *gsc::dialect::find("t7");
        default: return *gsc::dialect::find("iw5");
    }
}

inline auto dialect_syntax(dialect d) -> gsc::syntax
{
    return dialect_of(d).syntax;
}

inline auto dialect_engine(dialect d) -> std::string
{
    return std::string{ dialect_of(d).engine };
}

// One source text, named test.gsc, with everything a front-end stage needs to read
// it. Headers are served from 'headers', a path to text map a case fills in.
struct unit
{
    std::unordered_map<std::string, std::string> headers;
    gsc::sources files;
    gsc::source_env env;
    gsc::diagnostics diag;
    u32 file;

    explicit unit(std::string_view src, dialect d = dialect::iw5) : files{ [this](std::string const& path) { return header(path); } }, env{ .syntax = dialect_syntax(d), .engine = dialect_engine(d), .files = &files }, file{ files.add("test.gsc", std::string{ src }) }
    {
    }

    auto header(std::string const& path) const -> std::optional<std::string>
    {
        auto const itr = headers.find(path);
        return itr != headers.end() ? std::optional{ itr->second } : std::nullopt;
    }

    // env points at files, and the loader at this
    unit(unit const&) = delete;
    auto operator=(unit const&) -> unit& = delete;
};

// What a stage made of a text: the tokens, and what it reported along the way.
struct result
{
    std::vector<gsc::token> toks;
    gsc::diagnostics diag;
};

// Every token the lexer gives, NEWLINEs and the closing EOS included.
inline auto lex(std::string_view src, dialect d = dialect::iw5, bool comments = false) -> result
{
    auto u = unit{ src, d };
    auto lexer = gsc::lexer{ &u.env, &u.diag, u.file, u.files.text(u.file), comments };
    auto out = std::vector<gsc::token>{};

    while (true)
    {
        auto tok = lexer.lex();
        auto const end = tok.type == gsc::token::EOS;
        out.push_back(std::move(tok));

        if (end)
            return { std::move(out), std::move(u.diag) };
    }
}

inline auto lex_all(std::string_view src, dialect d = dialect::iw5) -> std::vector<gsc::token>
{
    return lex(src, d).toks;
}

// The kinds in order and by name, without the NEWLINEs or the trailing EOS.
// Compared as text so a failure reads "expected '+' got 'integer'" instead of
// dumping two vectors of integers.
inline auto lex_names(std::string_view src, dialect d = dialect::iw5, bool comments = false) -> std::string
{
    auto out = std::string{};

    for (auto const& tok : lex(src, d, comments).toks)
    {
        if (tok.type == gsc::token::NEWLINE || tok.type == gsc::token::EOS)
            continue;

        if (!out.empty())
            out.append(" ");

        out.append(gsc::token::name(tok.type));
    }

    return out;
}

inline auto lex_errors(std::string_view src, dialect d = dialect::iw5) -> usize
{
    return lex(src, d).diag.errors;
}

// Every token the preprocessor lets through, without the closing EOS.
inline auto ppr(std::string_view src, dialect d = dialect::iw5) -> result
{
    auto u = unit{ src, d };
    auto ppr = gsc::preprocessor{ &u.env, &u.diag, u.file };
    auto out = std::vector<gsc::token>{};

    while (true)
    {
        auto tok = ppr.process();

        if (tok.type == gsc::token::EOS)
            return { std::move(out), std::move(u.diag) };

        out.push_back(std::move(tok));
    }
}

inline auto ppr_all(std::string_view src, dialect d = dialect::iw5) -> std::vector<gsc::token>
{
    return ppr(src, d).toks;
}

inline auto text_of(std::vector<gsc::token> const& toks) -> std::string
{
    auto out = std::string{};

    for (auto const& tok : toks)
    {
        if (!out.empty())
            out.append(" ");

        out.append(tok.to_string());
    }

    return out;
}

// The expansion as text, one space between tokens. This is the convenient way to
// compare against what a C preprocessor produces.
inline auto ppr_text(std::string_view src, dialect d = dialect::iw5) -> std::string
{
    return text_of(ppr(src, d).toks);
}

inline auto ppr_errors(std::string_view src, dialect d = dialect::iw5) -> usize
{
    return ppr(src, d).diag.errors;
}

// A text run through the parser: the program, never null, and what was reported.
struct parsed
{
    gsc::program::ptr prog;
    gsc::diagnostics diag;

    // "line:column: message" for each report, in order
    auto messages() const -> std::vector<std::string>
    {
        auto out = std::vector<std::string>{};

        for (auto const& entry : diag.list)
            out.push_back(std::format("{}:{}: {}", entry.loc.begin.line, entry.loc.begin.column, entry.message));

        return out;
    }

    // the functions that made it into the program, in order
    auto functions() const -> std::vector<std::string>
    {
        auto out = std::vector<std::string>{};

        for (auto const& dec : prog->declarations)
        {
            if (dec->is<gsc::decl_function>())
                out.push_back(dec->as<gsc::decl_function>().name->value);
        }

        return out;
    }
};

using header_map = std::unordered_map<std::string, std::string>;

inline auto parse(std::string_view src, dialect d = dialect::iw5, header_map headers = {}) -> parsed
{
    auto u = unit{ src, d };
    u.headers = std::move(headers);

    auto prog = gsc::parser{ &u.env, &u.diag, u.file }.parse();

    return { std::move(prog), std::move(u.diag) };
}

// A text run through the parser and the checker. Scripts it includes come from the
// same map as headers, under their file name ("maps/util.gsc").
struct checked
{
    gsc::program::ptr prog;
    gsc::diagnostics diag;
    gsc::analysis info;

    // the messages alone, in order
    auto messages() const -> std::vector<std::string>
    {
        auto out = std::vector<std::string>{};

        for (auto const& entry : diag.list)
            out.push_back(entry.message);

        return out;
    }
};

// A builtin database for iw5 made up for the tests, real builtin names with what a
// source could say of them: counts the engine's code gave (checked), counts only the
// docs gave (not), an optional parameter, and one that takes any number.
namespace fixture
{

using gsc::meta::value_type;

inline constexpr gsc::meta::param getent_params[] = {
    { "value", value_type::string, "", "what the key has to be" },
    { "key", value_type::string, "", "" },
};

inline constexpr gsc::meta::param iprintln_params[] = {
    { "text", value_type::string | value_type::istring, "", "" },
};

inline constexpr gsc::meta::param playsound_params[] = {
    { "alias", value_type::string, "", "" },
};

inline constexpr gsc::meta::param setmodel_params[] = {
    { "model", value_type::string, "", "the model to show" },
    { "", value_type::integer | value_type::floating, "", "" },
};

inline constexpr gsc::meta::builtin builtins[] = {
    { .name = "getent", .method = false, .dev = false, .server = true, .client = false, .on = "", .params = getent_params, .required = 2, .variadic = false, .bounded = true, .checked = true, .returns = value_type::entity | value_type::undefined, .doc = "The entity a key has a value on.", .example = "spawn = getent( \"start\", \"targetname\" );", .sources = "test" },
    { .name = "iprintln", .method = false, .dev = false, .server = true, .client = false, .on = "", .params = iprintln_params, .required = 1, .variadic = true, .bounded = false, .checked = true, .returns = value_type::none, .doc = "", .example = "", .sources = "test" },
    { .name = "playsound", .method = true, .dev = false, .server = true, .client = false, .on = "entity", .params = playsound_params, .required = 1, .variadic = false, .bounded = false, .checked = false, .returns = value_type::unknown, .doc = "", .example = "", .sources = "test" },
    { .name = "setmodel", .method = true, .dev = false, .server = true, .client = false, .on = "entity", .params = setmodel_params, .required = 1, .variadic = false, .bounded = true, .checked = true, .returns = value_type::none, .doc = "Shows a model on the entity.", .example = "", .sources = "test" },
};

inline constexpr auto library = gsc::meta::library{ "iw5", builtins };

} // namespace fixture

// 'natives' is the table of builtins, null for an engine that has none. With 'dev'
// off what sits in a dev block is not checked.
inline auto check(std::string_view src, dialect d = dialect::iw5, header_map files = {}, gsc::builtins const* natives = nullptr, bool dev = true, gsc::meta::library const* library = nullptr) -> checked
{
    auto u = unit{ src, d };
    u.headers = std::move(files);

    auto scripts = gsc::index{ &u.env, ".gsc" };
    auto prog = gsc::parser{ &u.env, &u.diag, u.file }.parse();
    auto info = gsc::checker{ &u.env, &u.diag, &scripts, natives, dev, library }.check(*prog);

    return { std::move(prog), std::move(u.diag), std::move(info) };
}

// Parse a source string and print the AST back out. The two generated header lines
// are dropped so cases can spell out just the code they expect. A text that does not
// parse gives its first error instead, so a case comparing the result fails loudly.
inline auto print_src(std::string_view src, dialect d = dialect::iw5, header_map headers = {}) -> std::string
{
    auto u = unit{ src, d };
    u.headers = std::move(headers);

    auto const prog = gsc::parser{ &u.env, &u.diag, u.file }.parse();

    if (u.diag.errors != 0)
        return std::format("error: {}", u.diag.list.front().message);

    auto const out = gsc::printer{ &u.env }.print(*prog);
    auto const str = std::string{ reinterpret_cast<char const*>(out.data()), out.size() };

    return str.substr(str.find('\n', str.find('\n') + 1) + 1);
}

} // namespace xsk::test
