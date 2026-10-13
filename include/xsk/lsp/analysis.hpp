// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/diagnostic.hpp"
#include "xsk/gsc/lang/symbol.hpp"

namespace xsk::lsp
{

// What reading a document left behind. The syntax tree is not kept: every edit
// reads the document again, and what the editor asks about in between is here.
struct analysis
{
    std::vector<gsc::diagnostic> reports; // placed in the document, see 'unit'
    std::vector<gsc::symbol> functions;   // the ones the document declares
    std::vector<std::string> includes;    // the scripts it includes, by path
    std::vector<std::string> macros;      // the macros defined by the time it ends
    std::vector<gsc::location> inactive;  // what its conditional directives left out
};

} // namespace xsk::lsp
