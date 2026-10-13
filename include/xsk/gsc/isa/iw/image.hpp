// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::iw
{

// An Infinity Ward script as its two streams: the bytecode, and beside it the
// stack, which holds in the order the bytecode asks for them the names and strings
// the bytecode only leaves room for.
struct image
{
    std::vector<u8> script;
    std::vector<u8> stack;
};

} // namespace xsk::gsc::iw
