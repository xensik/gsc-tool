// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/reader.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/enc.hpp"
#include "xsk/gsc/isa/iw/engine.hpp"

namespace xsk::gsc::iw
{

// Reads the two streams of an Infinity Ward script into instructions. What follows
// each opcode is read by its layout, one piece at a time.
// ponytail: the stack stream is read here directly, in step with the bytecode. When
// a second file format carries these opcodes (jup), where a piece gets its names
// from becomes a question for the container, asked through one small interface.
struct disassembler
{
private:
    // a call to a function of the same script, known by address until every
    // function has been read and has a name
    struct pending
    {
        usize function;
        usize operand;
        u32 address;
    };

    engine const* eng_;
    utils::reader script_;
    utils::reader stack_;
    assembly out_;
    function* func_{ nullptr };
    std::unordered_map<u32, u32> labels_;
    std::vector<pending> pending_;

public:
    explicit disassembler(engine const* eng);
    auto disassemble(std::span<u8 const> script, std::span<u8 const> stack) -> assembly;

private:
    auto read_function() -> void;
    auto read_part(enc part, instruction const& inst) -> void;
    auto read_field() -> void;
    auto read_call_far() -> void;
    auto read_builtin(bool method, bool args) -> void;
    auto read_switch_table(instruction const& inst) -> void;
    auto read_offset() -> i32;
    auto read_token() -> u32;
    auto read_string() -> std::string;
    auto push(operand value) -> void;
    auto push_label(u32 address) -> void;
    auto push_function(u32 address) -> void;
    auto bind_labels() -> void;
    auto decrypt(std::string const& str) const -> std::string;
};

} // namespace xsk::gsc::iw
