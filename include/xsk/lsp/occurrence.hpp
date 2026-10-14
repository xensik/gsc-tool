// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"

namespace xsk::lsp
{

// A place a name is written, in some file.
struct occurrence
{
    std::string path;
    utils::json range;         // the way the protocol counts it
    bool declaration{ false }; // where the name is declared, not used
};

} // namespace xsk::lsp
