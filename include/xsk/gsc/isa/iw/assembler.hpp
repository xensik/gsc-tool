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
#include "xsk/gsc/isa/iw/engine.hpp"
#include "xsk/gsc/isa/iw/image.hpp"

namespace xsk::gsc::iw
{

// Writes instructions as the two streams of an Infinity Ward script, each piece by
// the layout of its opcode. Where an instruction sits is decided here: it fills in
// the offset and size of every instruction and function it is given.
struct assembler
{
private:
    // a field that waits for an address: a jump for the end of its function, a
    // call for the end of the script
    struct fixup
    {
        enum class kind : u8
        {
            rel16,  // target - base, 16 bits
            back16, // base - target, 16 bits
            rel32,
            rel24, // shifted the engine's way
        };

        usize pos;
        u32 base;
        u32 target; // a label id, or an index into calls_
        kind type;
    };

    engine const* eng_;
    utils::writer script_;
    utils::writer stack_;
    function* func_{ nullptr };
    devmap* map_{ nullptr };
    std::vector<fixup> jumps_;
    std::vector<fixup> calls_;
    std::vector<std::string> callees_;

public:
    explicit assembler(engine const* eng);
    // 'map', when there is one, is told where every instruction came from
    auto assemble(assembly& data, devmap* map = nullptr) -> image;

private:
    auto write_function(function& func) -> void;
    auto write_part(enc part, instruction const& inst, std::span<operand const>& ops) -> void;
    auto write_field(std::string const& name) -> void;
    auto write_call_far(std::string const& path, std::string const& name, instruction const& inst) -> void;
    auto write_builtin(bool method, bool args, std::span<operand const>& ops) -> void;
    auto write_switch_table(instruction const& inst, std::span<operand const>& ops) -> void;
    auto write_token(u32 id) -> void;
    auto write_string(std::string const& str) -> void;
    auto write_jump(fixup::kind type, u32 base, label target) -> void;
    auto write_call(fixup::kind type, u32 base, std::string const& name) -> void;
    auto patch(fixup const& fix, u32 address) -> void;
    auto encrypt(std::string const& str) const -> std::string;
};

} // namespace xsk::gsc::iw
