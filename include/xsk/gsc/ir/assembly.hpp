// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/function.hpp"

namespace xsk::gsc
{

// A script as functions of instructions: what the compiler produces and the
// decompiler reads, with no trace of the file it came from or goes to.
struct assembly
{
    std::string name;                  // Treyarch scripts carry their own path
    std::vector<std::string> includes; // Treyarch
    std::vector<function> functions;
};

} // namespace xsk::gsc
