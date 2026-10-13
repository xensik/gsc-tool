// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/opcode.hpp"
#include "xsk/gsc/ir/sourcepos.hpp"

namespace xsk::gsc
{

// One instruction of a function. Its operands sit in the function, 'count' of them
// from 'first' on, so an instruction is a few words and owns no memory.
struct instruction
{
    gsc::opcode opcode{ opcode::invalid };
    u16 count{ 0 };
    u32 first{ 0 };
    u32 index{ 0 }; // offset of the opcode in the bytecode
    u32 size{ 0 };  // bytes it takes there, opcode included
    sourcepos pos;
};

} // namespace xsk::gsc
