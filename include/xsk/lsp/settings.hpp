// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::lsp
{

// what the editor tells the server about the scripts it is looking at
struct settings
{
    std::string game{ "iw5" };      // the name the tool takes with -g
    std::string system{ "pc" };     // and with -s
    std::string workdir;            // where includes and headers are looked up, the workspace when empty
    std::vector<std::string> dumps; // the game's own scripts, looked up after the workdir
};

} // namespace xsk::lsp
