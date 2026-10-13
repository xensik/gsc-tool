// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/writer.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/ir/enc.hpp"
#include "xsk/gsc/isa/arc/engine.hpp"

namespace xsk::gsc::arc
{

// Writes a whole Treyarch script: the strings, the code, and the tables that say
// which operand stands for which name.
struct assembler
{
private:
    // how a string is used, which is how the engine turns it into a value
    enum class string_type : u8
    {
        literal = 0,
        canonical = 1,
        devblock = 2,
    };

    struct string_ref
    {
        std::string name;
        string_type type;
        std::vector<u32> refs;
    };

    struct import_ref
    {
        std::string space;
        std::string name;
        u8 params;
        u8 flags;
        std::vector<u32> refs;
    };

    struct animtree_ref
    {
        std::string name;
        std::vector<u32> refs;
        std::vector<std::pair<std::string, u32>> anims;
    };

    // a field that waits for the address of a label, known once its function is written
    struct fixup
    {
        enum class kind : u8
        {
            rel16,
            rel32,
            table, // rel32 to the table of the switch that ends at the label
        };

        usize pos;
        label target;
        kind type;
    };

    engine const* eng_;
    utils::writer script_;
    function* func_{ nullptr };
    devmap* map_{ nullptr };
    std::unordered_map<std::string, u32> pool_;
    std::vector<u32> checksums_;
    std::vector<string_ref> strings_;
    std::vector<string_ref> devstrings_;
    std::map<std::pair<std::string, string_type>, usize> string_ids_;
    std::vector<import_ref> imports_;
    std::map<std::tuple<std::string, std::string, u8, u8>, usize> import_ids_;
    std::vector<animtree_ref> anims_;
    std::vector<fixup> fixups_;

public:
    explicit assembler(engine const* eng);

    // lays the code out, which fills in where every function and instruction sits
    // 'map', when there is one, is told where every instruction came from
    auto assemble(assembly& data, devmap* map = nullptr) -> std::vector<u8>;

private:
    auto pool_function(function const& func) -> void;
    auto pool_string(std::string const& str) -> void;
    auto write_function(function& func) -> void;
    auto write_part(enc part, instruction const& inst, std::span<operand const>& ops) -> void;
    auto write_string(std::string const& str) -> void;
    auto write_switch_table(std::span<operand const>& ops) -> void;
    auto write_strings(std::vector<string_ref> const& strings) -> u16;
    auto write_jump(fixup::kind type, label target) -> void;
    auto patch(fixup const& fix) -> void;
    auto add_string(std::string const& str, string_type type, u32 ref) -> void;
    auto add_import(std::span<operand const>& ops, u32 ref) -> std::string const&;
    auto add_anim(std::string const& tree) -> animtree_ref&;
    auto offset_of(std::string const& str) const -> u32;
    auto is_devstring(std::string const& str) const -> bool;
};

} // namespace xsk::gsc::arc
