// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/opcode.hpp"
#include "xsk/gsc/isa/arc/feature.hpp"

namespace xsk::gsc::arc
{

struct engine
{
public:
    feature features;
    bool big_endian{ false };
    bool client{ false };
    bool fixup{ false }; // read past what broken third party compilers left in t6 scripts
    u64 magic{ 0 };      // the first 8 bytes of a script, bytecode version included

    engine();

    // the names keep pointing into the tables, so it stays where it was made
    engine(engine const&) = delete;
    auto operator=(engine const&) -> engine& = delete;

    // An engine is filled from the tables of one game, see the contexts under
    // xsk/gsc/engine/. The tables have to outlive it, which static ones do.
    auto add_codes(std::span<std::pair<u8, opcode> const> list) -> void;
    auto add_codes(std::span<std::pair<u16, opcode> const> list) -> void;
    auto add_hashes(std::span<std::pair<u32, char const*> const> list) -> void;
    auto add_hash(u32 id, std::string_view name) -> void;

    auto opcode_id(opcode op) const -> u16;
    auto opcode_at(u16 id) const -> opcode; // opcode::invalid for an id that is none

    // a name is its hash, and the table only gives back the ones that are known
    auto hash_id(std::string const& name) const -> u32;
    auto hash_name(u32 id) const -> std::string;

private:
    std::vector<opcode> code_to_op_;
    std::array<i32, opcode_count> op_to_code_{};
    std::unordered_map<u32, std::string_view> hashes_;

    auto add_code(u16 id, opcode op) -> void;
};

} // namespace xsk::gsc::arc
