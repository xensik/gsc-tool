// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/iw/disassembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"

namespace xsk::gsc::iw
{

disassembler::disassembler(engine const* eng) : eng_{ eng }
{
}

auto disassembler::disassemble(std::span<u8 const> script, std::span<u8 const> stack) -> assembly
{
    script_ = utils::reader{ script.data(), script.size(), eng_->big_endian };
    stack_ = utils::reader{ stack.data(), stack.size(), eng_->big_endian };
    out_ = assembly{};
    pending_.clear();

    // the bytecode opens with one byte that belongs to no function
    script_.seek(1);

    while (script_.is_avail() && stack_.is_avail())
        read_function();

    // every function has its name now, the calls between them can take theirs
    auto names = std::unordered_map<u32, std::string const*>{};

    for (auto const& func : out_.functions)
        names.insert({ func.index, &func.name });

    for (auto const& call : pending_)
    {
        auto const itr = names.find(call.address);

        if (itr == names.end())
            throw error(std::format("couldn't resolve function name at index 0x{:X}", call.address));

        out_.functions[call.function].operands[call.operand] = *itr->second;
    }

    return std::move(out_);
}

auto disassembler::read_function() -> void
{
    out_.functions.emplace_back();
    func_ = &out_.functions.back();
    labels_.clear();

    func_->index = static_cast<u32>(script_.pos());
    func_->size = stack_.read<u32>();

    if (eng_->features & feature::hash)
    {
        func_->name = eng_->name_unhash(stack_.read<u64>());
    }
    else
    {
        func_->id = read_token();
        func_->name = func_->id == 0 ? decrypt(stack_.read_cstr()) : eng_->token_name(func_->id);
    }

    auto size = func_->size;

    while (size > 0)
    {
        auto inst = instruction{};

        inst.index = static_cast<u32>(script_.pos());
        inst.opcode = eng_->opcode_at(script_.read<u8>());
        inst.first = static_cast<u32>(func_->operands.size());

        auto const& parts = layouts[static_cast<usize>(inst.opcode)].parts;

        if (parts[0] == enc::unhandled)
            throw error(std::format("unhandled opcode {} at index {:04X}", opcode_name(inst.opcode), inst.index));

        for (auto const part : parts)
            read_part(part, inst);

        inst.count = static_cast<u16>(func_->operands.size() - inst.first);
        inst.size = static_cast<u32>(script_.pos()) - inst.index;

        if (inst.size > size)
            throw error("bad instruction size");

        size -= inst.size;
        func_->instructions.push_back(inst);
    }

    bind_labels();
}

auto disassembler::read_part(enc part, instruction const& inst) -> void
{
    switch (part)
    {
        case enc::none:
            break;
        case enc::imm_u8:
            push(i64{ script_.read<u8>() });
            break;
        case enc::imm_u16:
            push(i64{ script_.read<u16>() });
            break;
        case enc::imm_u32:
        case enc::hash32:
            push(i64{ script_.read<u32>() });
            break;
        case enc::imm_i32:
            push(i64{ script_.read<i32>() });
            break;
        case enc::imm_i64:
        case enc::hash64:
            push(script_.read<i64>());
            break;
        case enc::imm_f32:
            push(script_.read<f32>());
            break;
        case enc::vec3:
            // a big endian vector sits on a four byte boundary
            script_.align(eng_->big_endian ? 4 : 1);
            push(script_.read<f32>());
            push(script_.read<f32>());
            push(script_.read<f32>());
            break;
        case enc::string:
            script_.seek((eng_->features & feature::str4) ? 4 : 2);
            push(read_string());
            break;
        case enc::anim:
            script_.seek((eng_->features & (feature::str4 | feature::anim8)) ? 8 : 4);
            push(read_string());
            push(read_string());
            break;
        case enc::animtree:
            script_.seek(1);
            push(read_string());
            break;
        case enc::local:
            if (eng_->features & feature::hash)
                push(eng_->name_unhash(script_.read<u64>()));
            else
                push(i64{ script_.read<u8>() });
            break;
        case enc::field:
            read_field();
            break;
        case enc::jump16:
            push_label(inst.index + 3 + script_.read<i16>());
            break;
        case enc::jump_back:
            push_label(inst.index + 3 - script_.read<u16>());
            break;
        case enc::jump32:
            push_label(inst.index + 5 + script_.read<i32>());
            break;
        case enc::begin_switch:
            push_label(inst.index + 4 + script_.read<i32>());
            break;
        case enc::call_local:
            push_function(inst.index + 1 + read_offset());
            break;
        case enc::call_far:
            if (eng_->features & feature::farcall)
            {
                // one encoding for both: a zero script means a function of this one
                auto const offs = script_.read<i32>();
                auto const file = stack_.read<u64>();
                auto const name = stack_.read<u64>();

                if (file == 0)
                {
                    push(std::string{});
                    push_function(inst.index + 1 + offs);
                }
                else
                {
                    auto path = eng_->path_unhash(file);

                    if (!path.starts_with("_id_"))
                        path.resize(path.size() - 4);

                    push(std::move(path));
                    push(eng_->name_unhash(name));
                }
            }
            else
            {
                read_call_far();
            }
            break;
        case enc::func:
            read_builtin(false, false);
            break;
        case enc::func_args:
            read_builtin(false, true);
            break;
        case enc::meth:
            read_builtin(true, false);
            break;
        case enc::meth_args:
            read_builtin(true, true);
            break;
        case enc::params:
            for (auto count = script_.read<u8>(); count > 0; count--)
            {
                if (eng_->features & feature::hash)
                    push(eng_->name_unhash(script_.read<u64>()));
                else
                    push(i64{ script_.read<u8>() });
            }
            break;
        case enc::switch_table:
            read_switch_table(inst);
            break;
        default:
            throw error(std::format("no way to read part {} of {}", static_cast<int>(part), opcode_name(inst.opcode)));
    }
}

// A field name is a token id when the engine knows the word, and is spelled out in
// the stack when it does not.
auto disassembler::read_field() -> void
{
    if (eng_->features & feature::hash)
        return push(eng_->name_unhash(script_.read<u64>()));

    auto const tok4 = static_cast<bool>(eng_->features & feature::tok4);

    if (auto const id = tok4 ? script_.read<u32>() : script_.read<u16>(); id <= eng_->string_count)
        return push(eng_->token_name(id));

    auto const temp = read_token();

    push(temp == 0 ? decrypt(stack_.read_cstr()) : std::format("{}", temp));
}

auto disassembler::read_call_far() -> void
{
    auto const file_id = read_token();
    auto file_name = file_id == 0 ? decrypt(stack_.read_cstr()) : eng_->token_name(file_id);
    auto const func_id = read_token();
    auto func_name = func_id == 0 ? decrypt(stack_.read_cstr()) : eng_->token_name(func_id);

    // spelled out, the script comes with its extension
    if ((eng_->features & feature::extension) && file_id == 0)
        file_name.resize(file_name.size() - 4);

    push(std::move(file_name));
    push(std::move(func_name));

    script_.seek(3);
}

auto disassembler::read_builtin(bool method, bool args) -> void
{
    if (eng_->features & feature::hash)
    {
        auto name = stack_.read_cstr();

        if (name.starts_with("#xS"))
        {
            auto const id = std::stoull(name.substr(3), nullptr, 16);
            name = method ? eng_->meth_unhash(id) : eng_->func_unhash(id);
        }

        push(std::move(name));

        if (args)
            push(i64{ script_.read<u8>() });

        script_.seek(2);
        return;
    }

    // the count comes before the id in the bytecode, and after the name here
    auto const count = args ? script_.read<u8>() : u8{ 0 };
    auto const id = script_.read<u16>();

    push(method ? eng_->meth_name(id) : eng_->func_name(id));

    if (args)
        push(i64{ count });
}

auto disassembler::read_switch_table(instruction const& inst) -> void
{
    auto const count = script_.read<u16>();
    auto const wide = static_cast<bool>(eng_->features & feature::switch8);
    auto index = inst.index + 3u;

    for (auto i = 0u; i < count; i++)
    {
        auto const data = script_.read<u32>();
        auto const offs = wide ? script_.read<i16>() : read_offset();

        if (wide)
        {
            script_.seek(1); // skip byte 0xFF

            auto const type = script_.read<u8>();

            if (type == 0)
                push(std::monostate{});
            else if (type == 1)
                push(i64{ data });
            else
                push(stack_.read_cstr());
        }
        else if (data == 0)
        {
            auto str = stack_.read_cstr(); // [0x01 0x00] unencrypted

            // Sledgehammer's shenanigans
            if ((eng_->features & feature::casestr0) && str != "\x01")
                push(decrypt(str));
            else
                push(std::monostate{});
        }
        else if (data < 0x100000)
        {
            push(read_string());
        }
        else
        {
            push(i64{ (data - 0x800000) & 0xFFFFFF });
        }

        push_label(index + 4 + offs);

        index += wide ? 8 : 7;
    }
}

auto disassembler::read_offset() -> i32
{
    return (script_.read_i24() << 8) >> ((eng_->features & feature::offs8) ? 8 : ((eng_->features & feature::offs9) ? 9 : 10));
}

auto disassembler::read_token() -> u32
{
    return (eng_->features & feature::tok4) ? stack_.read<u32>() : u32{ stack_.read<u16>() };
}

auto disassembler::read_string() -> std::string
{
    return decrypt(stack_.read_cstr());
}

auto disassembler::push(operand value) -> void
{
    func_->operands.push_back(std::move(value));
}

// one label per address, however many instructions jump there
auto disassembler::push_label(u32 address) -> void
{
    auto const itr = labels_.try_emplace(address, static_cast<u32>(labels_.size())).first;

    push(label{ itr->second });
}

auto disassembler::push_function(u32 address) -> void
{
    pending_.push_back({ out_.functions.size() - 1, func_->operands.size(), address });
    push(std::string{});
}

// labels are known by address while a function is read, and by instruction after
auto disassembler::bind_labels() -> void
{
    func_->labels.assign(labels_.size(), 0);

    for (auto const& [address, id] : labels_)
    {
        auto const itr = std::ranges::lower_bound(func_->instructions, address, {}, &instruction::index);

        if (itr != func_->instructions.end() && itr->index != address)
            throw error(std::format("label at index {:04X} is inside an instruction", address));

        func_->labels[id] = static_cast<u32>(itr - func_->instructions.begin());
    }
}

auto disassembler::decrypt(std::string const& str) const -> std::string
{
    if (str.empty() || ((static_cast<u8>(str[0]) & 0xC0) != 0x80))
        return str;

    if (auto data = eng_->decrypt_string(str); data != str)
        return data;

    // one that will not open is kept as its bytes, to be written back as they were
    auto data = std::string{ "_encstr_" };

    data.reserve(8 + (str.size() * 2));

    for (auto const c : str)
        data += std::format("{:02X}", static_cast<u8>(c));

    return data;
}

} // namespace xsk::gsc::iw
