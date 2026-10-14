// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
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

} // namespace xsk::lsp
