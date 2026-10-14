// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include "xsk/gsc/lang/syntax.hpp"
#include "xsk/lsp/document.hpp"

namespace xsk::lsp
{

// The shape of a document, read off its tokens the way it is written, so it holds
// while the text around the cursor does not parse.

// what it declares, as the protocol's document symbols: its functions, its classes
// with their methods inside, and its macros
auto symbols(document const& doc, gsc::syntax flags) -> utils::json::array;

// what an editor can fold: blocks, comments that run over lines, dev blocks, a run
// of includes, and what a conditional directive left out
auto folds(document const& doc, gsc::syntax flags) -> utils::json::array;

} // namespace xsk::lsp
