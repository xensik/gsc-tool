// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/lsp/target.hpp"

namespace xsk::lsp
{

// What a name tells about itself in the editor, as Markdown: its declaration in a
// block of code, the comment above it or the database's doc, the parameters and the
// return of a builtin the database knows, and last what it is and where.
auto describe(target const& found) -> std::string;

} // namespace xsk::lsp
