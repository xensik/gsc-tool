// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/lexer.hpp"
#include "xsk/gsc/lang/source.hpp"
#include "xsk/lsp/highlight.hpp"
#include "xsk/lsp/text.hpp"

namespace xsk::lsp
{

namespace
{

using gsc::token;

// indices into token_types
enum type : u32
{
    comment,
    string,
    number,
    keyword,
    function,
    method,
    macro,
    variable,
    parameter,
    property,
    name_space,
};

// bits, in the order of token_modifiers
enum modifier : u32
{
    none = 0,
    declaration = 1,
    library = 2,
};

struct painter
{
    document const& doc;
    gsc::syntax flags;
    gsc::builtins const* natives;
    std::vector<token> toks;
    std::vector<u32> out;
    u32 last_line{ 0 };
    u32 last_start{ 0 };

    // the token before or after one that is not a line break nor a comment, null at either end
    auto near(usize at, int step) const -> token const*
    {
        for (auto i = static_cast<i64>(at) + step; i >= 0 && i < static_cast<i64>(toks.size()); i += step)
        {
            auto const& tok = toks[static_cast<usize>(i)];

            if (tok.type != token::NEWLINE && tok.type != token::COMMENT)
                return &tok;
        }

        return nullptr;
    }

    // one line of a token: the protocol has no token that runs over a line break
    auto emit(u32 line, usize begin, usize end, u32 kind, u32 mods) -> void
    {
        auto const text = doc.line(line);

        begin = std::min(begin, text.size());
        end = std::min(end, text.size());

        if (begin >= end)
            return;

        auto const start = utf16_length(text.substr(0, begin));

        out.push_back(line - last_line);
        out.push_back(line == last_line ? start - last_start : start);
        out.push_back(utf16_length(text.substr(begin, end - begin)));
        out.push_back(kind);
        out.push_back(mods);

        last_line = line;
        last_start = start;
    }

    auto mark(gsc::location const& pos, u32 kind, u32 mods = none) -> void
    {
        auto const first = static_cast<u32>(pos.begin.line - 1);
        auto const last = static_cast<u32>(pos.end.line - 1);

        for (auto line = first; line <= last; line++)
        {
            auto const begin = line == first ? static_cast<usize>(pos.begin.column - 1) : usize{ 0 };
            auto const end = line == last ? static_cast<usize>(pos.end.column - 1) : std::string_view::npos;

            emit(line, begin, end, kind, mods);
        }
    }

    // 'name ( ... ) {' where a function can be declared: the names between the
    // parentheses are its parameters
    auto declares(usize at, u32 depth, std::unordered_set<std::string>& params) const -> bool
    {
        if (depth > ((flags & gsc::syntax::arc) ? 1u : 0u))
            return false;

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
                return false;
        }

        auto const* next = i < toks.size() ? near(i, 1) : nullptr;

        if (next == nullptr || next->type != token::LBRACE)
            return false;

        params.insert(found.begin(), found.end());
        return true;
    }

    auto run() -> void
    {
        auto macros = std::unordered_set<std::string_view>{ doc.info.macros.begin(), doc.info.macros.end() };
        auto params = std::unordered_set<std::string>{};
        auto depth = u32{ 0 };
        auto directive = i32{ 0 }; // the line of the directive being read
        auto defining = false;     // the next name is the one a '#define' gives

        for (auto i = usize{ 0 }; i < toks.size(); i++)
        {
            auto const& tok = toks[i];
            auto const* prev = near(i, -1);
            auto const* next = near(i, 1);
            auto const line = tok.pos.begin.line;

            // what a conditional directive left out reads as a comment
            auto const skipped = std::ranges::any_of(doc.info.inactive, [line](gsc::location const& range) { return line > range.begin.line && line < range.end.line; });

            if (tok.type == token::COMMENT || (skipped && tok.type != token::NEWLINE))
            {
                mark(tok.pos, comment);
                continue;
            }

            switch (tok.type)
            {
                case token::STRING:
                case token::ISTRING:
                case token::HASHSTR:
                    mark(tok.pos, string);
                    break;
                case token::INT:
                case token::FLT:
                    mark(tok.pos, number);
                    break;
                case token::DEVBEGIN:
                case token::DEVEND:
                    mark(tok.pos, macro);
                    break;
                case token::PATH:
                    mark(tok.pos, name_space);
                    break;
                case token::LBRACE:
                    depth++;
                    break;
                case token::RBRACE:
                    depth = depth > 0 ? depth - 1 : 0;

                    if (depth == 0)
                        params.clear();
                    break;
                case token::SHARP:
                    // a directive is the first thing on its line
                    if ((prev == nullptr || prev->pos.begin.line != line) && next != nullptr && next->type == token::NAME && next->pos.begin.line == line)
                    {
                        mark(tok.pos, macro);
                        directive = line;
                    }
                    break;
                case token::NAME:
                {
                    auto const word = gsc::make_token(tok.data);

                    if (directive == line && prev != nullptr && prev->type == token::SHARP)
                    {
                        mark(tok.pos, macro);
                        defining = word == "define";
                        break;
                    }

                    if (std::exchange(defining, false) && directive == line)
                    {
                        mark(tok.pos, macro, declaration);
                        break;
                    }

                    if (prev != nullptr && (prev->type == token::DOT || prev->type == token::ARROW))
                    {
                        mark(tok.pos, (next != nullptr && next->type == token::LPAREN) ? method : property);
                        break;
                    }

                    if (next != nullptr && next->type == token::DOUBLECOLON)
                    {
                        mark(tok.pos, name_space);
                        break;
                    }

                    if (auto const kind = gsc::keyword_of(flags, word); kind != token::NAME)
                    {
                        // the ones that are called like functions read like functions
                        if (kind >= token::ISDEFINED && kind <= token::GETNEXTARRAYKEY)
                            mark(tok.pos, function, library);
                        else
                            mark(tok.pos, keyword);
                        break;
                    }

                    if (macros.contains(tok.data))
                    {
                        mark(tok.pos, macro);
                        break;
                    }

                    if (next != nullptr && next->type == token::LPAREN)
                    {
                        if (declares(i, depth, params))
                            mark(tok.pos, function, declaration);
                        else if (natives != nullptr && natives->is_function(word))
                            mark(tok.pos, function, library);
                        else if (natives != nullptr && natives->is_method(word))
                            mark(tok.pos, method, library);
                        else
                            mark(tok.pos, function);
                        break;
                    }

                    if (prev != nullptr && prev->type == token::DOUBLECOLON)
                        mark(tok.pos, function);
                    else if (params.contains(word))
                        mark(tok.pos, parameter);
                    else
                        mark(tok.pos, variable);
                    break;
                }
                default:
                    break;
            }
        }
    }
};

} // namespace

auto highlight(document const& doc, gsc::syntax flags, gsc::builtins const* natives) -> std::vector<u32>
{
    auto files = gsc::sources{};
    auto const env = gsc::source_env{ .syntax = flags, .engine = {}, .files = &files };
    auto const file = files.add(doc.path, doc.text);
    auto diag = gsc::diagnostics{};
    auto lexer = gsc::lexer{ &env, &diag, file, files.text(file), true };
    auto paint = painter{ doc, flags, natives, {}, {} };

    for (auto tok = lexer.lex(); tok.type != token::EOS; tok = lexer.lex())
        paint.toks.push_back(std::move(tok));

    paint.run();
    return std::move(paint.out);
}

} // namespace xsk::lsp
