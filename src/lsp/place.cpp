// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/text.hpp"

namespace xsk::lsp
{

auto position(document const& doc, gsc::position const& at) -> utils::json
{
    auto const line = static_cast<usize>(std::max(at.line, 1) - 1);
    auto const text = doc.line(line);
    auto const column = std::min(static_cast<usize>(std::max(at.column, 1) - 1), text.size());

    return utils::json::object{ { "line", line }, { "character", utf16_length(text.substr(0, column)) } };
}

auto range(document const& doc, gsc::location const& loc) -> utils::json
{
    return utils::json::object{ { "start", position(doc, loc.begin) }, { "end", position(doc, loc.end) } };
}

} // namespace xsk::lsp
