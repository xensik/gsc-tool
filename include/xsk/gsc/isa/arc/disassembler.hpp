// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/reader.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/enc.hpp"
#include "xsk/gsc/isa/arc/engine.hpp"

namespace xsk::gsc::arc
{

// Reads a whole Treyarch script. The bytecode cannot be told apart from the file
// around it: operands are aligned to their offset in the file, and the names they
// stand for are kept in tables that point back at them by that offset.
struct disassembler
{
private:
    struct export_ref
    {
        u32 offset;
        u32 size;
        std::string name;
        std::string space;
        u8 params;
        u8 flags;
    };

    struct import_ref
    {
        std::string space;
        std::string name;
        u8 params;
        u8 flags;
    };

    struct anim_ref
    {
        std::string tree;
        std::string name;
        bool leaf; // an animation of the tree, not the tree itself
    };

    engine const* eng_;
    utils::reader script_;
    assembly out_;
    function* func_{ nullptr };
    std::vector<std::string> strings_;
    std::vector<import_ref> imports_;
    std::unordered_map<u32, u32> string_refs_; // by offset of the operand, an index into strings_
    std::unordered_map<u32, u32> import_refs_; // by offset of the instruction, an index into imports_
    std::unordered_map<u32, anim_ref> anim_refs_;
    std::unordered_map<u32, u32> labels_; // by address, the label id
    std::vector<u32> targets_;            // by label id, the address

public:
    explicit disassembler(engine const* eng);

    auto disassemble(std::span<u8 const> data) -> assembly;

private:
    auto read_tables() -> std::vector<export_ref>;
    auto read_sizes(std::vector<export_ref>& exports, u32 code_end) -> void;
    auto read_function(export_ref const& entry) -> void;
    auto read_opcode(u32 size) -> opcode;
    auto read_part(enc part, instruction const& inst) -> void;
    auto read_string(instruction const& inst, usize width) -> void;
    auto read_switch_table(instruction const& inst) -> void;
    auto drop_padding() -> void;
    auto push(operand value) -> void;
    auto push_label(u32 address) -> void;
    auto bind_labels() -> void;
};

} // namespace xsk::gsc::arc
