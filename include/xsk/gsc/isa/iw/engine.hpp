// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/crypt.hpp"
#include "xsk/gsc/ir/opcode.hpp"
#include "xsk/gsc/isa/iw/feature.hpp"

namespace xsk::gsc::iw
{

// The bytecode half of an Infinity Ward engine: how it numbers its opcodes, its
// builtins and its strings, and the switches that say how operands are laid out.
// One is built per run, from the engine's tables.
struct engine
{
public:
    feature features;
    bool big_endian{ false };
    bool client{ false };
    u32 string_count{ 0 }; // token ids up to this one are the engine's own strings

    engine();

    // the names keep pointing into the engine, so it stays where it was made
    engine(engine const&) = delete;
    auto operator=(engine const&) -> engine& = delete;

    // An engine is filled from the tables of one game and system, see the contexts
    // under xsk/gsc/engine/. The tables have to outlive it, which static ones do.
    auto add_codes(std::span<std::pair<u8, opcode> const> list) -> void;
    auto add_funcs(std::span<std::pair<u16, char const*> const> list) -> void;
    auto add_meths(std::span<std::pair<u16, char const*> const> list) -> void;
    auto add_tokens(std::span<std::pair<u32, char const*> const> list) -> void;
    auto add_func_hashes(std::span<std::pair<u64, char const*> const> list) -> void;
    auto add_meth_hashes(std::span<std::pair<u64, char const*> const> list) -> void;
    auto add_path_hashes(std::span<std::pair<u64, char const*> const> list) -> void;
    auto add_name_hashes(std::span<std::pair<u64, char const*> const> list) -> void;
    auto set_crypt(std::span<std::pair<crypt, i32> const> list, std::span<u8 const> rots) -> void;

    // A builtin a program running the engine adds of its own: a name the engine's
    // tables do not have, under an id they do not use. Throws when either is taken.
    auto add_func(std::string const& name, u16 id) -> void;
    auto add_meth(std::string const& name, u16 id) -> void;

    auto opcode_id(opcode op) const -> u8;
    auto has_opcode(opcode op) const -> bool; // an engine is told from the next by what it can run
    auto opcode_at(u8 id) const -> opcode;
    auto func_id(std::string const& name) const -> u16;
    auto func_name(u16 id) const -> std::string;
    auto meth_id(std::string const& name) const -> u16;
    auto meth_name(u16 id) const -> std::string;
    auto token_id(std::string const& name) const -> u32;
    auto token_name(u32 id) const -> std::string;

    // the hashed engines: a name is its hash, and the tables only give back the
    // ones that are known
    auto func_hash(std::string const& name) const -> u64;
    auto func_unhash(u64 id) const -> std::string;
    auto meth_hash(std::string const& name) const -> u64;
    auto meth_unhash(u64 id) const -> std::string;
    auto path_hash(std::string const& name) const -> u64;
    auto path_unhash(u64 id) const -> std::string;
    auto name_hash(std::string const& name) const -> u64;
    auto name_unhash(u64 id) const -> std::string;

    // iw8 strings come obfuscated; one that cannot be read comes back as it is
    auto decrypt_string(std::string const& str) const -> std::string;

private:
    std::array<opcode, 256> code_to_op_{};
    std::array<i16, opcode_count> op_to_code_{};
    std::unordered_map<u16, std::string_view> func_map_;
    std::unordered_map<std::string_view, u16> func_map_rev_;
    std::unordered_map<u16, std::string_view> meth_map_;
    std::unordered_map<std::string_view, u16> meth_map_rev_;
    std::unordered_map<u32, std::string_view> token_map_;
    std::unordered_map<std::string_view, u32> token_map_rev_;
    std::unordered_map<u64, std::string_view> func_hashes_;
    std::unordered_map<u64, std::string_view> meth_hashes_;
    std::unordered_map<u64, std::string_view> path_hashes_;
    std::unordered_map<u64, std::string_view> name_hashes_;
    std::span<std::pair<crypt, i32> const> crypt_list_;
    std::span<u8 const> crypt_rots_;
    std::deque<std::string> added_; // the names of the builtins added at run time

    static auto add(auto& map, auto& rev, auto const& list) -> void;
    static auto add(auto& map, auto const& list) -> void;
};

} // namespace xsk::gsc::iw
