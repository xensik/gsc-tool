// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/scan.hpp"
#include "xsk/lsp/uses.hpp"

namespace xsk::lsp
{

using gsc::token;

auto local_uses(document const& doc, gsc::syntax flags, usize line, usize column) -> std::vector<occurrence>
{
    auto const toks = scan(doc, flags);
    auto const at = name_at(toks, line, column);
    auto out = std::vector<occurrence>{};

    if (at == toks.size() || !is_variable(toks, at, flags))
        return out;

    auto const start = enclosing(toks, at, flags);

    if (start == toks.size())
        return out;

    auto const word = gsc::make_token(toks[at].data);
    auto depth = 0;
    auto opened = false;

    // from the name of the function to the brace that closes its body
    for (auto i = start + 1; i < toks.size(); i++)
    {
        if (toks[i].type == token::LBRACE)
        {
            depth++;
            opened = true;
        }
        else if (toks[i].type == token::RBRACE && --depth == 0 && opened)
        {
            break;
        }
        else if (is_variable(toks, i, flags) && gsc::make_token(toks[i].data) == word)
        {
            out.push_back(occurrence{ .path = doc.path, .range = range(doc, toks[i].pos), .declaration = out.empty() });
        }
    }

    return out;
}

auto macro_uses(document const& doc, gsc::syntax flags, std::string const& name) -> std::vector<occurrence>
{
    auto const toks = scan(doc, flags);
    auto out = std::vector<occurrence>{};

    for (auto i = usize{ 0 }; i < toks.size(); i++)
    {
        if (toks[i].type != token::NAME || toks[i].data != name)
            continue;

        auto const* prev = near(toks, i, -1);

        if (prev != nullptr && (prev->type == token::DOT || prev->type == token::ARROW))
            continue;

        auto const defines = prev != nullptr && prev->type == token::NAME && prev->data == "define";

        out.push_back(occurrence{ .path = doc.path, .range = range(doc, toks[i].pos), .declaration = defines });
    }

    return out;
}

} // namespace xsk::lsp
