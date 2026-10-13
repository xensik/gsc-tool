// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// How one piece of an instruction is written in bytecode, and with it what its
// operands are. The comment gives the operands each takes, in order.
enum class enc : u8
{
    none,
    unhandled,    // an opcode the instruction set has no layout for
    imm_u8,       // number
    imm_u16,      // number
    imm_u32,      // number
    imm_i32,      // number
    imm_i64,      // number
    hash32,       // number, written in hex
    hash64,       // number, written in hex
    imm_f32,      // float
    vec3,         // float, float, float
    string,       // text
    anim,         // text (tree), text (name)
    animtree,     // text
    local,        // number (slot), or text (name) on a hashed engine
    field,        // text
    jump16,       // label
    jump_back,    // label
    jump32,       // label
    begin_switch, // label (the table)
    call_local,   // text (function)
    call_far,     // text (script), text (function)
    func,         // text (builtin)
    func_args,    // text (builtin), number (arguments)
    meth,         // text (builtin)
    meth_args,    // text (builtin), number (arguments)
    params,       // number or text, one per parameter
    switch_table, // per case: number, text or nothing (default), then label
    skip,         // a byte nobody reads, no operand
    int_or_tree,  // number, with text (an animtree) before it when it stands for one
    hashed,       // text, kept as its hash
    class_call,   // text (function), number (arguments)
    import,       // text (namespace), text (function), number (parameters), number (flags)
};

} // namespace xsk::gsc
