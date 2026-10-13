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

    // Nothing for a game that is not a Treyarch one. 'system' is "pc32", "pc64",
    // "ps3", "xb2" or "wiiu". 'version' is the bytecode version byte of a script
    // to read, and 0 stands for the one the game writes.
    static auto load(std::string_view game, std::string_view system, bool client, u8 version = 0) -> std::unique_ptr<engine>;

    auto opcode_id(opcode op) const -> u16;
    auto opcode_at(u16 id) const -> opcode; // opcode::invalid for an id that is none

    // a name is its hash, and the table only gives back the ones that are known
    auto hash_id(std::string const& name) const -> u32;
    auto hash_name(u32 id) const -> std::string;

private:
    std::vector<opcode> code_to_op_;
    std::array<i32, opcode_count> op_to_code_{};
    std::unordered_map<u32, std::string_view> hashes_;

    engine();

    auto add(auto const& codes, auto const& hashes) -> void;
};

} // namespace xsk::gsc::arc
