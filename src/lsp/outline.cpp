// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/lsp/outline.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/scan.hpp"

namespace xsk::lsp
{

namespace
{

using gsc::token;
using utils::json;

// the kinds of symbol the protocol has numbers for
enum kind : i32
{
    class_ = 5,
    method = 6,
    function = 12,
    constant = 14,
};

// the brace that closes the one at 'open', the last token before 'to' when none does
auto closing(std::vector<token> const& toks, usize open, usize to) -> usize
{
    auto depth = 0;

    for (auto i = open; i < to; i++)
    {
        if (toks[i].type == token::LBRACE)
            depth++;
        else if (toks[i].type == token::RBRACE && --depth == 0)
            return i;
    }

    return to - 1;
}

// the first '{' from a token on, before anything that would end a declaration
auto opening(std::vector<token> const& toks, usize from, usize to) -> usize
{
    for (auto i = from; i < to; i++)
    {
        if (toks[i].type == token::LBRACE)
            return i;

        if (toks[i].type == token::SEMICOLON || toks[i].type == token::RBRACE)
            break;
    }

    return to;
}

auto index_of(std::vector<token> const& toks, token const* tok) -> usize
{
    return tok != nullptr ? static_cast<usize>(tok - toks.data()) : toks.size();
}

auto make(document const& doc, std::string name, kind type, std::string detail, gsc::location const& whole, gsc::location const& title) -> json
{
    return json::object{ { "name", std::move(name) }, { "kind", static_cast<i32>(type) }, { "detail", std::move(detail) }, { "range", range(doc, whole) }, { "selectionRange", range(doc, title) } };
}

// the declarations between two tokens, which sit at the outermost depth there
auto collect(document const& doc, std::vector<token> const& toks, usize from, usize to, gsc::syntax flags, bool members) -> json::array
{
    auto out = json::array{};

    for (auto i = from; i < to; i++)
    {
        auto const& tok = toks[i];

        // a block nothing here declares is not looked into
        if (tok.type == token::LBRACE)
        {
            i = closing(toks, i, to);
            continue;
        }

        if (tok.type != token::NAME)
            continue;

        auto const word = gsc::make_token(tok.data);
        auto const* prev = near(toks, i, -1);
        auto const* next = near(toks, i, 1);
        auto const line_start = gsc::position{ tok.pos.begin.line, 1 };

        if (gsc::keyword_of(flags, word) == token::CLASS && next != nullptr && next->type == token::NAME)
        {
            auto const open = opening(toks, index_of(toks, next), to);

            if (open == to)
                continue;

            auto const close = closing(toks, open, to);
            auto item = make(doc, next->data, class_, {}, { tok.pos.file, line_start, toks[close].pos.end }, next->pos);

            std::get<json::object>(item.value).emplace_back("children", collect(doc, toks, open + 1, close, flags, true));
            out.push_back(std::move(item));
            i = close;
            continue;
        }

        if (auto const params = declares(toks, i); params.has_value())
        {
            auto detail = std::string{ "(" };

            for (auto j = usize{ 0 }; j < params->size(); j++)
                detail += (j == 0 ? " " : ", ") + (*params)[j];

            detail += params->empty() ? ")" : " )";

            auto const open = opening(toks, i, to);
            auto const close = closing(toks, open, to);

            out.push_back(make(doc, tok.data, members ? method : function, std::move(detail), { tok.pos.file, line_start, toks[close].pos.end }, tok.pos));
            i = close;
            continue;
        }

        // '#define NAME', the first thing on its line
        if (word == "define" && prev != nullptr && prev->type == token::SHARP && prev->pos.begin.line == tok.pos.begin.line && next != nullptr && next->type == token::NAME && next->pos.begin.line == tok.pos.begin.line)
        {
            auto const text = doc.line(static_cast<usize>(tok.pos.begin.line - 1));
            auto const end = gsc::position{ tok.pos.begin.line, static_cast<i32>(text.size()) + 1 };

            out.push_back(make(doc, next->data, constant, {}, { tok.pos.file, line_start, end }, next->pos));
        }
    }

    return out;
}

} // namespace

auto symbols(document const& doc, gsc::syntax flags) -> json::array
{
    auto const toks = scan(doc, flags);

    return collect(doc, toks, 0, toks.size(), flags, false);
}

auto folds(document const& doc, gsc::syntax flags) -> json::array
{
    auto const toks = scan(doc, flags);
    auto out = json::array{};

    // lines from 1, the way the tokens count them
    auto const fold = [&out](i32 first, i32 last, std::string_view kind) {
        if (last <= first)
            return;

        auto item = json::object{ { "startLine", first - 1 }, { "endLine", last - 1 } };

        if (!kind.empty())
            item.emplace_back("kind", kind);

        out.push_back(std::move(item));
    };

    auto blocks = std::vector<usize>{};
    auto devs = std::vector<usize>{};
    auto comments = std::pair{ 0, 0 }; // a run of lines that are a '//' comment
    auto includes = std::pair{ 0, 0 }; // and of lines that are an include

    // a run grows by the next line, or ends and starts again
    auto const extend = [&fold](std::pair<i32, i32>& run, i32 line, std::string_view kind) {
        if (run.second != 0 && line == run.second + 1)
        {
            run.second = line;
            return;
        }

        fold(run.first, run.second, kind);
        run = { line, line };
    };

    for (auto i = usize{ 0 }; i < toks.size(); i++)
    {
        auto const& tok = toks[i];
        auto const line = tok.pos.begin.line;
        auto const* prev = near(toks, i, -1);
        auto const* next = near(toks, i, 1);
        auto const first = prev == nullptr || prev->pos.end.line < line;

        switch (tok.type)
        {
            case token::LBRACE:
                blocks.push_back(i);
                break;
            case token::RBRACE:
            {
                if (blocks.empty())
                    break;

                auto const& open = toks[blocks.back()];
                auto const* head = near(toks, blocks.back(), -1);

                blocks.pop_back();

                // a block folds into the line that opens it, and up to the line that
                // closes it unless that line goes on: '} else {'
                auto const start = (head != nullptr && head->pos.end.line < open.pos.begin.line) ? head->pos.end.line : open.pos.begin.line;
                auto const end = (next != nullptr && next->pos.begin.line == line) ? line - 1 : line;

                fold(start, end, {});
                break;
            }
            case token::DEVBEGIN:
                devs.push_back(i);
                break;
            case token::DEVEND:
                if (!devs.empty())
                {
                    fold(toks[devs.back()].pos.begin.line, line, "region");
                    devs.pop_back();
                }
                break;
            case token::COMMENT:
                if (tok.pos.end.line > line)
                    fold(line, tok.pos.end.line, "comment");
                else if (first && doc.line(static_cast<usize>(line - 1)).substr(static_cast<usize>(tok.pos.begin.column - 1), 2) == "//")
                    extend(comments, line, "comment");
                break;
            case token::SHARP:
                if (first && next != nullptr && next->type == token::NAME && (gsc::make_token(next->data) == "include" || gsc::make_token(next->data) == "using"))
                    extend(includes, line, "imports");
                break;
            default:
                break;
        }
    }

    fold(comments.first, comments.second, "comment");
    fold(includes.first, includes.second, "imports");

    // from the directive that left it out to the line before the one that ends it
    for (auto const& skipped : doc.info.inactive)
        fold(skipped.begin.line, skipped.end.line - 1, "region");

    return out;
}

} // namespace xsk::lsp
