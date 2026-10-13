// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/lsp/unit.hpp"

namespace xsk::lsp
{

// What can be written at a place in a document, as the items of a completion list.
// The place is a line from 0 and a byte into it. Behind 'path::' that is the
// functions of that script; anywhere else the functions of the document and of the
// scripts it includes, the builtins, the macros and the keywords. Nothing inside a
// comment or a string. 'natives' can be null.
auto complete(document const& doc, unit& world, gsc::builtins const* natives, usize line, usize column) -> utils::json::array;

} // namespace xsk::lsp
