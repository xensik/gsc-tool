// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/diagnostic.hpp"
#include "xsk/lsp/document.hpp"

namespace xsk::lsp
{

// The reports a document has not muted. A comment mutes a rule by its code:
//
//     // gsc-ignore: unknown-function, unreachable-code
//
// on a line of its own mutes the line below it, after code it mutes its own line,
// and '// gsc-ignore-file: code' anywhere mutes the whole file. 'all' stands for
// every rule. A report with no code, as a syntax error, cannot be muted.
auto unmuted(document const& doc, std::vector<gsc::diagnostic> reports) -> std::vector<gsc::diagnostic>;

} // namespace xsk::lsp
