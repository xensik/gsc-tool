// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/meta/library.hpp"
#include "xsk/lsp/target.hpp"
#include "xsk/lsp/unit.hpp"

namespace xsk::lsp
{

// What the name at a place in a document stands for, nothing when it is not a name
// or nothing declares it. The place is a line from 0 and a byte into it.
//
// A call is looked up the way the checker does it: the engine first, then the
// document, then its includes in the order they are written. A local is the first
// time its name is written in the function around it, the parameters included.
// A builtin the 'library' knows comes with its parameters. Either can be null.
auto resolve(document const& doc, unit& world, gsc::builtins const* natives, gsc::meta::library const* library, usize line, usize column) -> std::optional<target>;

} // namespace xsk::lsp
