// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/enc.hpp"
#include "xsk/gsc/ir/opcode.hpp"

namespace xsk::gsc
{

// What follows an opcode in bytecode, piece by piece. An instruction set has one
// row per opcode: reading, writing and printing an instruction all go by it.
struct layout
{
    std::array<enc, 2> parts{ enc::unhandled, enc::none };
};

using layout_table = std::array<layout, opcode_count>;

} // namespace xsk::gsc
