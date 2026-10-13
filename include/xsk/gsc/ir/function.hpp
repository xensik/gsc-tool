// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/instruction.hpp"
#include "xsk/gsc/ir/operand.hpp"

namespace xsk::gsc
{

// A function as a list of instructions. The fields past the name are the union of
// what the two file formats keep per function; each uses its own.
struct function
{
    std::string name;
    std::string space; // namespace, Treyarch
    u32 id{ 0 };       // name as a token id, 0 when it is spelled out, Infinity Ward
    u32 index{ 0 };    // offset of the first instruction in the bytecode
    u32 size{ 0 };     // bytes of bytecode
    u8 params{ 0 };    // Treyarch
    u8 flags{ 0 };     // export flags, Treyarch
    std::vector<instruction> instructions;
    std::vector<operand> operands;
    std::vector<u32> labels; // by label id, the index of the instruction it stands before

    auto operands_of(instruction const& inst) const -> std::span<operand const>
    {
        return std::span{ operands }.subspan(inst.first, inst.count);
    }
};

} // namespace xsk::gsc
