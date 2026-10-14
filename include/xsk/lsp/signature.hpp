// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/meta/library.hpp"
#include "xsk/lsp/unit.hpp"

namespace xsk::lsp
{

// The call whose arguments the cursor is in, as the protocol's signature help: how
// the function is declared, where each parameter sits in that, and which one is
// being written. Null outside of a call, and for a function whose parameters
// nothing records: an engine's, until the builtin database has it in 'library'. The
// place is a line from 0 and a byte into it.
auto signature(document const& doc, unit& world, gsc::builtins const* natives, gsc::meta::library const* library, usize line, usize column) -> utils::json;

} // namespace xsk::lsp
