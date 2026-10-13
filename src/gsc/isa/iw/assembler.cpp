// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/iw/assembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"

namespace xsk::gsc::iw
{

namespace
{

auto number(operand const& op) -> i64
{
    if (auto const* value = std::get_if<i64>(&op); value != nullptr)
        return *value;

    throw error("expected a number operand");
}

auto text(operand const& op) -> std::string const&
{
    if (auto const* value = std::get_if<std::string>(&op); value != nullptr)
        return *value;

    throw error("expected a text operand");
}

// takes the next operand of an instruction off the front
auto next(std::span<operand const>& ops) -> operand const&
{
    if (ops.empty())
        throw error("missing operand");

    auto const& op = ops.front();
    ops = ops.subspan(1);
    return op;
}

} // namespace

assembler::assembler(engine const* eng) : eng_{ eng }, script_{ eng->big_endian }, stack_{ eng->big_endian }
{
}

auto assembler::assemble(assembly& data, devmap* map) -> image
{
    map_ = map;

    script_.clear();
    stack_.clear();
    calls_.clear();
    callees_.clear();

    // the bytecode opens with one byte that belongs to no function
    script_.write<u8>(eng_->opcode_id(opcode::end));

    for (auto& func : data.functions)
        write_function(func);

    // every function has its address now, the calls between them can take theirs
    auto addresses = std::unordered_map<std::string_view, u32>{};

    for (auto const& func : data.functions)
        addresses.try_emplace(func.name, func.index);

    for (auto const& call : calls_)
    {
        auto const itr = addresses.find(callees_[call.target]);

        if (itr == addresses.end())
            throw error(std::format("couldn't resolve local function address of {}", callees_[call.target]));

        patch(call, itr->second);
    }

    return { { script_.data(), script_.data() + script_.pos() }, { stack_.data(), stack_.data() + stack_.pos() } };
}

auto assembler::write_function(function& func) -> void
{
    func_ = &func;
    jumps_.clear();

    func.index = static_cast<u32>(script_.pos());

    // the size comes first in the stack, and is only known at the end
    auto const size_at = stack_.pos();
    stack_.write<u32>(0);

    if (eng_->features & feature::hash)
    {
        stack_.write<u64>(eng_->name_hash(func.name));
    }
    else
    {
        func.id = eng_->token_id(func.name);
        write_token(func.id);

        if (func.id == 0)
            stack_.write_cstr(encrypt(func.name));
    }

    for (auto& inst : func.instructions)
    {
        inst.index = static_cast<u32>(script_.pos());
        script_.write<u8>(eng_->opcode_id(inst.opcode));

        if (map_ != nullptr)
            map_->add(static_cast<u32>(script_.pos()), inst.pos);

        auto const& parts = layouts[static_cast<usize>(inst.opcode)].parts;

        if (parts[0] == enc::unhandled)
            throw error(std::format("unhandled opcode {} at index {:04X}", opcode_name(inst.opcode), inst.index));

        auto ops = func.operands_of(inst);

        for (auto const part : parts)
            write_part(part, inst, ops);

        if (!ops.empty())
            throw error(std::format("too many operands for {}", opcode_name(inst.opcode)));

        inst.size = static_cast<u32>(script_.pos()) - inst.index;
    }

    func.size = static_cast<u32>(script_.pos()) - func.index;

    auto const end = stack_.pos();
    stack_.pos(size_at);
    stack_.write<u32>(func.size);
    stack_.pos(end);

    for (auto const& jump : jumps_)
    {
        if (jump.target >= func.labels.size())
            throw error("couldn't resolve label address");

        // a label past the last instruction stands for the end of the function
        auto const at = func.labels[jump.target];

        patch(jump, at < func.instructions.size() ? func.instructions[at].index : func.index + func.size);
    }
}

auto assembler::write_part(enc part, instruction const& inst, std::span<operand const>& ops) -> void
{
    switch (part)
    {
        case enc::none:
            break;
        case enc::imm_u8:
            script_.write<u8>(static_cast<u8>(number(next(ops))));
            break;
        case enc::imm_u16:
            script_.write<u16>(static_cast<u16>(number(next(ops))));
            break;
        case enc::imm_u32:
        case enc::hash32:
            script_.write<u32>(static_cast<u32>(number(next(ops))));
            break;
        case enc::imm_i32:
            // A literal wider than 32 bits is truncated, not rejected: original source has
            // 'best_err = 9999999999;' and 'SetExpFog( 100000000000, ... )', and the engine's
            // integers are 32 bit.
            script_.write<i32>(static_cast<i32>(number(next(ops))));
            break;
        case enc::imm_i64:
        case enc::hash64:
            script_.write<i64>(number(next(ops)));
            break;
        case enc::imm_f32:
            script_.write<f32>(std::get<f32>(next(ops)));
            break;
        case enc::vec3:
            // Stock big endian bytecode repeats the opcode in the last alignment byte before the payload.
            if (script_.align(eng_->big_endian ? 4 : 1) > 0)
            {
                script_.pos(script_.pos() - 1);
                script_.write<u8>(eng_->opcode_id(inst.opcode));
            }

            script_.write<f32>(std::get<f32>(next(ops)));
            script_.write<f32>(std::get<f32>(next(ops)));
            script_.write<f32>(std::get<f32>(next(ops)));
            break;
        case enc::string:
            if (eng_->features & feature::str4)
                script_.write<u32>(0);
            else
                script_.write<u16>(0);

            write_string(text(next(ops)));
            break;
        case enc::anim:
            if (eng_->features & (feature::str4 | feature::anim8))
                script_.write<u64>(0);
            else
                script_.write<u32>(0);

            write_string(text(next(ops)));
            write_string(text(next(ops)));
            break;
        case enc::animtree:
            script_.write<u8>(0);
            write_string(text(next(ops)));
            break;
        case enc::local:
            if (eng_->features & feature::hash)
                script_.write<u64>(eng_->name_hash(text(next(ops))));
            else
                script_.write<u8>(static_cast<u8>(number(next(ops))));
            break;
        case enc::field:
            write_field(text(next(ops)));
            break;
        case enc::jump16:
            write_jump(fixup::kind::rel16, inst.index + 3, std::get<label>(next(ops)));
            break;
        case enc::jump_back:
            write_jump(fixup::kind::back16, inst.index + 3, std::get<label>(next(ops)));
            break;
        case enc::jump32:
            write_jump(fixup::kind::rel32, inst.index + 5, std::get<label>(next(ops)));
            break;
        case enc::begin_switch:
            write_jump(fixup::kind::rel32, inst.index + 4, std::get<label>(next(ops)));
            break;
        case enc::call_local:
            write_call(fixup::kind::rel24, inst.index + 1, text(next(ops)));
            break;
        case enc::call_far:
        {
            auto const& path = text(next(ops));
            auto const& name = text(next(ops));

            write_call_far(path, name, inst);
            break;
        }
        case enc::func:
            write_builtin(false, false, ops);
            break;
        case enc::func_args:
            write_builtin(false, true, ops);
            break;
        case enc::meth:
            write_builtin(true, false, ops);
            break;
        case enc::meth_args:
            write_builtin(true, true, ops);
            break;
        case enc::params:
            script_.write<u8>(static_cast<u8>(ops.size()));

            while (!ops.empty())
            {
                if (eng_->features & feature::hash)
                    script_.write<u64>(eng_->name_hash(text(next(ops))));
                else
                    script_.write<u8>(static_cast<u8>(number(next(ops))));
            }
            break;
        case enc::switch_table:
            write_switch_table(inst, ops);
            break;
        default:
            throw error(std::format("no way to write part {} of {}", static_cast<int>(part), opcode_name(inst.opcode)));
    }
}

auto assembler::write_field(std::string const& name) -> void
{
    if (eng_->features & feature::hash)
        return script_.write<u64>(eng_->name_hash(name));

    auto const tok4 = static_cast<bool>(eng_->features & feature::tok4);
    auto id = eng_->token_id(name);

    if (id == 0) id = 0xFFFFFFFF;

    if (tok4)
        script_.write<u32>(id);
    else
        script_.write<u16>(static_cast<u16>(id));

    // a word the engine does not know is spelled out in the stack
    if (id > eng_->string_count)
    {
        write_token(0);
        write_string(name);
    }
}

auto assembler::write_call_far(std::string const& path, std::string const& name, instruction const& inst) -> void
{
    auto const* extension = eng_->client ? ".csc" : ".gsc";

    if (eng_->features & feature::farcall)
    {
        // one encoding for both: no script means a function of this one
        if (path.empty())
        {
            write_call(fixup::kind::rel32, inst.index + 1, name);
            stack_.write<u64>(0);
            stack_.write<u64>(0);
        }
        else
        {
            script_.write<u32>(0);
            stack_.write<u64>(eng_->path_hash(path.starts_with("_id_") ? path : path + extension));
            stack_.write<u64>(eng_->name_hash(name));
        }

        return;
    }

    auto const file_id = eng_->token_id(path);
    auto const func_id = eng_->token_id(name);

    write_token(file_id);

    if (file_id == 0)
        write_string((eng_->features & feature::extension) ? path + extension : path);

    write_token(func_id);

    if (func_id == 0)
        write_string(name);

    script_.write<u8>(0);
    script_.write<u16>(0);
}

auto assembler::write_builtin(bool method, bool args, std::span<operand const>& ops) -> void
{
    auto const& name = text(next(ops));

    // the count comes before the id in the bytecode, and after the name here
    if (args)
        script_.write<u8>(static_cast<u8>(number(next(ops))));

    if (eng_->features & feature::hash)
    {
        // not name_hash: an unnamed builtin prints as _func_<hash> or _meth_<hash>
        stack_.write_cstr(std::format("#xS{:x}", method ? eng_->meth_hash(name) : eng_->func_hash(name)));
        script_.write<u16>(0);
    }
    else
    {
        script_.write<u16>(method ? eng_->meth_id(name) : eng_->func_id(name));
    }
}

auto assembler::write_switch_table(instruction const& inst, std::span<operand const>& ops) -> void
{
    if (ops.size() % 2 != 0)
        throw error("malformed switch table");

    auto const count = ops.size() / 2;
    auto const wide = static_cast<bool>(eng_->features & feature::switch8);
    auto index = inst.index + 3u;

    script_.write<u16>(static_cast<u16>(count));

    for (auto i = 0u; i < count; i++)
    {
        auto const& value = next(ops);
        auto const target = std::get<label>(next(ops));
        auto type = u8{ 0 };

        if (std::holds_alternative<i64>(value))
        {
            type = 1;
            script_.write<u32>(wide ? static_cast<u32>(number(value)) : (static_cast<u32>(number(value)) & 0xFFFFFF) + 0x800000);
        }
        else if (std::holds_alternative<std::string>(value))
        {
            // TODO: Sledgehammer's shenanigans (string id == 0)
            type = 2;
            script_.write<u32>(wide ? 0 : i + 1);
            write_string(text(value));
        }
        else
        {
            script_.write<u32>(0);

            if (!wide)
                stack_.write_cstr("\x01");
        }

        if (wide)
        {
            write_jump(fixup::kind::rel16, index + 4, target);
            script_.write<u8>(0xFF);
            script_.write<u8>(type);
            index += 8;
        }
        else
        {
            write_jump(fixup::kind::rel24, index + 4, target);
            index += 7;
        }
    }
}

auto assembler::write_token(u32 id) -> void
{
    if (eng_->features & feature::tok4)
        stack_.write<u32>(id);
    else
        stack_.write<u16>(static_cast<u16>(id));
}

auto assembler::write_string(std::string const& str) -> void
{
    stack_.write_cstr(encrypt(str));
}

// leaves room for the address and notes where it goes
auto assembler::write_jump(fixup::kind type, u32 base, label target) -> void
{
    jumps_.push_back({ script_.pos(), base, target.id, type });

    if (type == fixup::kind::rel32)
        script_.write<u32>(0);
    else if (type == fixup::kind::rel24)
        script_.write_i24(0);
    else
        script_.write<u16>(0);
}

auto assembler::write_call(fixup::kind type, u32 base, std::string const& name) -> void
{
    calls_.push_back({ script_.pos(), base, static_cast<u32>(callees_.size()), type });
    callees_.push_back(name);

    if (type == fixup::kind::rel32)
        script_.write<u32>(0);
    else
        script_.write_i24(0);
}

auto assembler::patch(fixup const& fix, u32 address) -> void
{
    auto const end = script_.pos();
    auto const offs = static_cast<i32>(address) - static_cast<i32>(fix.base);

    script_.pos(fix.pos);

    switch (fix.type)
    {
        case fixup::kind::rel16:
            script_.write<i16>(static_cast<i16>(offs));
            break;
        case fixup::kind::back16:
            script_.write<i16>(static_cast<i16>(-offs));
            break;
        case fixup::kind::rel32:
            script_.write<i32>(offs);
            break;
        case fixup::kind::rel24:
            script_.write_i24((offs << ((eng_->features & feature::offs8) ? 8 : ((eng_->features & feature::offs9) ? 9 : 10))) >> 8);
            break;
    }

    script_.pos(end);
}

// the inverse of what the disassembler does with a string it could not open
auto assembler::encrypt(std::string const& str) const -> std::string
{
    if (!str.starts_with("_encstr_") || str.size() % 2 != 0)
        return str;

    auto data = std::string{};

    data.reserve(str.size() / 2);

    for (auto i = 8u; i < str.size(); i += 2)
        data += static_cast<char>(std::stoul(str.substr(i, 2), nullptr, 16));

    return data;
}

} // namespace xsk::gsc::iw
