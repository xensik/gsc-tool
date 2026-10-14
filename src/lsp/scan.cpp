// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/lexer.hpp"
#include "xsk/gsc/lang/source.hpp"
#include "xsk/lsp/scan.hpp"

namespace xsk::lsp
{

using gsc::token;

auto scan(document const& doc, gsc::syntax flags) -> std::vector<token>
{
    auto files = gsc::sources{};
    auto const env = gsc::source_env{ .syntax = flags, .engine = {}, .files = &files };
    auto const file = files.add(doc.path, doc.text);
    auto diag = gsc::diagnostics{};
    auto lexer = gsc::lexer{ &env, &diag, file, files.text(file), true };
    auto out = std::vector<token>{};

    for (auto tok = lexer.lex(); tok.type != token::EOS; tok = lexer.lex())
        out.push_back(std::move(tok));

    return out;
}

auto name_at(std::vector<token> const& toks, usize line, usize column) -> usize
{
    auto const cursor = gsc::position{ static_cast<i32>(line + 1), static_cast<i32>(column + 1) };
    auto const before = [](gsc::position const& a, gsc::position const& b) { return a.line < b.line || (a.line == b.line && a.column < b.column); };

    for (auto i = usize{ 0 }; i < toks.size(); i++)
    {
        auto const& tok = toks[i];

        if (tok.type != token::NAME && tok.type != token::PATH)
            continue;

        if (before(cursor, tok.pos.begin))
            break;

        if (!before(tok.pos.end, cursor))
            return i;
    }

    return toks.size();
}

auto near(std::vector<token> const& toks, usize at, int step) -> token const*
{
    for (auto i = static_cast<i64>(at) + step; i >= 0 && i < static_cast<i64>(toks.size()); i += step)
    {
        auto const& tok = toks[static_cast<usize>(i)];

        if (tok.type != token::NEWLINE && tok.type != token::COMMENT)
            return &tok;
    }

    return nullptr;
}

auto declares(std::vector<token> const& toks, usize at) -> std::optional<std::vector<std::string>>
{
    // 'function name(' is not a declaration of 'function'
    if (auto const* next = near(toks, at, 1); next == nullptr || next->type != token::LPAREN)
        return std::nullopt;

    auto found = std::vector<std::string>{};
    auto level = 0;
    auto i = at + 1;

    for (; i < toks.size(); i++)
    {
        auto const& tok = toks[i];

        if (tok.type == token::LPAREN)
            level++;
        else if (tok.type == token::RPAREN && --level == 0)
            break;
        else if (tok.type == token::NAME && level == 1)
            found.push_back(gsc::make_token(tok.data));
        else if (tok.type == token::LBRACE || tok.type == token::RBRACE || tok.type == token::SEMICOLON)
            return std::nullopt;
    }

    auto const* next = i < toks.size() ? near(toks, i, 1) : nullptr;

    if (next == nullptr || next->type != token::LBRACE)
        return std::nullopt;

    return found;
}

auto enclosing(std::vector<token> const& toks, usize at, gsc::syntax flags) -> usize
{
    auto const nested = (flags & gsc::syntax::arc) ? 1u : 0u;
    auto start = toks.size();
    auto depth = 0u;
    auto outer = 0u;

    for (auto i = usize{ 0 }; i < at && i < toks.size(); i++)
    {
        if (toks[i].type == token::LBRACE)
        {
            depth++;
        }
        else if (toks[i].type == token::RBRACE)
        {
            depth = depth > 0 ? depth - 1 : 0;

            if (depth == outer)
                start = toks.size();
        }
        else if (toks[i].type == token::NAME && depth <= nested && declares(toks, i).has_value())
        {
            start = i;
            outer = depth;
        }
    }

    return start;
}

auto is_variable(std::vector<token> const& toks, usize at, gsc::syntax flags) -> bool
{
    if (toks[at].type != token::NAME || gsc::keyword_of(flags, gsc::make_token(toks[at].data)) != token::NAME)
        return false;

    auto const* prev = near(toks, at, -1);
    auto const* next = near(toks, at, 1);

    if (prev != nullptr && (prev->type == token::DOT || prev->type == token::ARROW || prev->type == token::DOUBLECOLON || prev->type == token::BITAND))
        return false;

    return next == nullptr || (next->type != token::LPAREN && next->type != token::DOUBLECOLON);
}

} // namespace xsk::lsp
