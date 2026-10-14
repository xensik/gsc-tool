// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/syntax.hpp"
#include "xsk/lsp/document.hpp"
#include "xsk/lsp/occurrence.hpp"

namespace xsk::lsp
{

// Where the names that live inside one document are written. A function's calls
// cross scripts and are the workspace's to find.

// the local or parameter at a place, across the function around it; the first time
// it is written is its declaration
auto local_uses(document const& doc, gsc::syntax flags, usize line, usize column) -> std::vector<occurrence>;

// a macro, its '#define' in the document included
auto macro_uses(document const& doc, gsc::syntax flags, std::string const& name) -> std::vector<occurrence>;

} // namespace xsk::lsp
