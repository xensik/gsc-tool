// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/lexer.hpp"
#include "xsk/lsp/complete.hpp"

namespace xsk::lsp
{

namespace
{

using gsc::token;
using utils::json;

// the kinds of item the protocol has numbers for
enum item : i32
{
    method = 2,
    function = 3,
    keyword = 14,
    constant = 21,
};

// true when 'a' comes before 'b' in the text
auto before(gsc::position const& a, gsc::position const& b) -> bool
{
    return a.line < b.line || (a.line == b.line && a.column < b.column);
}

auto make(std::string_view label, item kind, std::string detail) -> json
{
    return json::object{ { "label", label }, { "kind", static_cast<i32>(kind) }, { "detail", std::move(detail) } };
}

// 'name( a, b )', and the script it is from when that is another one
auto signature(gsc::symbol const& func, std::string_view script) -> std::string
{
    auto out = func.name + "(";

    for (auto i = usize{ 0 }; i < func.params.size(); i++)
        out += (i == 0 ? " " : ", ") + func.params[i];

    out += func.params.empty() ? ")" : " )";

    if (!script.empty())
        out += std::format("  {}", script);

    return out;
}

} // namespace

auto complete(document const& doc, unit& world, gsc::builtins const* natives, usize line, usize column) -> json::array
{
    auto const cursor = gsc::position{ static_cast<i32>(line + 1), static_cast<i32>(column + 1) };
    auto diag = gsc::diagnostics{};
    auto lexer = gsc::lexer{ &world.env, &diag, world.file, world.files.text(world.file), true };
    auto toks = std::vector<token>{};

    // what is written before the cursor, without the word it is in the middle of
    for (auto tok = lexer.lex(); tok.type != token::EOS; tok = lexer.lex())
    {
        if (tok.type == token::NEWLINE)
            continue;

        if (!before(tok.pos.begin, cursor))
            break;

        auto const inside = before(cursor, tok.pos.end);

        // nothing is offered inside a comment or a string
        if (tok.type == token::COMMENT)
        {
            // a line comment runs up to the end of its line, a cursor there is still in it
            auto const open = doc.line(static_cast<usize>(tok.pos.begin.line - 1)).substr(static_cast<usize>(tok.pos.begin.column - 1), 2) == "//";

            if (inside || (open && !before(tok.pos.end, cursor)))
                return {};

            continue;
        }

        if ((tok.type == token::STRING || tok.type == token::ISTRING || tok.type == token::HASHSTR) && inside)
            return {};

        toks.push_back(std::move(tok));
    }

    if (!toks.empty() && toks.back().type == token::NAME && !before(toks.back().pos.end, cursor))
        toks.pop_back();

    auto out = json::array{};

    // behind '::' only the functions of the script named in front of it
    if (!toks.empty() && toks.back().type == token::DOUBLECOLON)
    {
        auto const* path = toks.size() >= 2 ? &toks[toks.size() - 2] : nullptr;

        if (path != nullptr && (path->type == token::PATH || path->type == token::NAME))
        {
            auto const script = gsc::make_token(path->data);

            for (auto const& func : world.scripts.script(script).functions)
                out.push_back(make(func.name, function, signature(func, script)));

            return out;
        }

        for (auto const& func : doc.info.functions)
            out.push_back(make(func.name, function, signature(func, {})));

        return out;
    }

    for (auto const& func : doc.info.functions)
        out.push_back(make(func.name, function, signature(func, {})));

    for (auto const& script : doc.info.includes)
    {
        for (auto const& func : world.scripts.script(script).functions)
            out.push_back(make(func.name, function, signature(func, script)));
    }

    if (natives != nullptr)
    {
        // a builtin the tables only know by its id is nothing anyone would type
        for (auto const& name : natives->functions)
        {
            if (!name.starts_with("_func_"))
                out.push_back(make(name, function, "builtin function"));
        }

        for (auto const& name : natives->methods)
        {
            if (!name.starts_with("_meth_"))
                out.push_back(make(name, method, "builtin method"));
        }
    }

    for (auto const& name : doc.info.macros)
        out.push_back(make(name, constant, "macro"));

    for (auto const name : gsc::keywords_of(world.env.syntax))
        out.push_back(make(name, keyword, "keyword"));

    return out;
}

} // namespace xsk::lsp
