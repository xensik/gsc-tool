// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/resolve.hpp"
#include "xsk/lsp/scan.hpp"
#include "xsk/lsp/signature.hpp"

namespace xsk::lsp
{

using gsc::token;
using utils::json;

auto signature(document const& doc, unit& world, gsc::builtins const* natives, gsc::meta::library const* library, usize line, usize column) -> json
{
    auto const toks = scan(doc, world.env.syntax);
    auto const cursor = gsc::position{ static_cast<i32>(line + 1), static_cast<i32>(column + 1) };
    auto last = usize{ 0 };

    // what starts before the cursor
    while (last < toks.size() && (toks[last].pos.begin.line < cursor.line || (toks[last].pos.begin.line == cursor.line && toks[last].pos.begin.column < cursor.column)))
        last++;

    // back to the parenthesis no one closed, counting the commas on the way at its depth
    auto depth = 0;
    auto commas = usize{ 0 };
    auto open = toks.size();

    for (auto i = last; i-- > 0 && open == toks.size();)
    {
        switch (toks[i].type)
        {
            case token::RPAREN:
            case token::RBRACKET:
                depth++;
                break;
            case token::LBRACKET:
                // inside an index of an argument: the commas so far were the index's
                if (depth-- == 0)
                {
                    depth = 0;
                    commas = 0;
                }
                break;
            case token::LPAREN:
                if (depth == 0)
                    open = i;
                else
                    depth--;
                break;
            case token::COMMA:
                if (depth == 0)
                    commas++;
                break;
            case token::SEMICOLON:
            case token::LBRACE:
            case token::RBRACE:
                return nullptr;
            default:
                break;
        }
    }

    auto const* name = open < toks.size() ? near(toks, open, -1) : nullptr;

    if (name == nullptr || name->type != token::NAME)
        return nullptr;

    auto const found = resolve(doc, world, natives, library, static_cast<usize>(name->pos.begin.line - 1), static_cast<usize>(name->pos.begin.column - 1));

    if (!found.has_value() || (found->type != target::kind::function && found->info == nullptr))
        return nullptr;

    // a parameter by where it is in the label, which a name alone would not say:
    // in 'a( a )' the first 'a' is not the parameter
    auto params = json::array{};
    auto from = found->detail.find('(');

    for (auto const& param : found->params)
    {
        auto const at = found->detail.find(param, from);

        auto item = json::object{ { "label", json::array{ at, at + param.size() } } };

        // what the database knows of the parameter: its type, and what it is for
        if (found->info != nullptr)
        {
            auto const& known = found->info->params[params.size()];
            auto const type = gsc::meta::to_string(known.type);
            auto const kind = known.kind.empty() ? type : std::format("{} ({})", type, known.kind);
            auto const text = kind.empty() ? std::string{ known.doc } : known.doc.empty() ? kind
                                                                                          : std::format("{}: {}", kind, known.doc);

            if (!text.empty())
                item.emplace_back("documentation", text);
        }

        params.push_back(std::move(item));
        from = at + param.size();
    }

    auto sig = json::object{ { "label", found->detail }, { "parameters", std::move(params) } };

    if (!found->about.empty())
        sig.emplace_back("documentation", json::object{ { "kind", "markdown" }, { "value", found->about } });

    auto const active = found->params.empty() ? usize{ 0 } : std::min(commas, found->params.size() - 1);

    return json::object{ { "signatures", json::array{ std::move(sig) } }, { "activeSignature", 0 }, { "activeParameter", active } };
}

} // namespace xsk::lsp
