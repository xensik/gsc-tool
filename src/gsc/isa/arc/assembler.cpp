// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/zlib.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/assembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"

namespace xsk::gsc::arc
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

assembler::assembler(engine const* eng) : eng_{ eng }, script_{ eng->big_endian }
{
}

auto assembler::assemble(assembly& data, devmap* map) -> std::vector<u8>
{
    map_ = map;

    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const hashed = static_cast<bool>(eng_->features & feature::hashids);
    auto const devstr = static_cast<bool>(eng_->features & feature::devstr);

    script_.clear();
    pool_.clear();
    checksums_.clear();
    strings_.clear();
    devstrings_.clear();
    string_ids_.clear();
    imports_.clear();
    import_ids_.clear();
    anims_.clear();

    // the strings come first, behind the header, in the order each game's compiler leaves them
    script_.pos((eng_->features & feature::header72) ? 72 : 64);

    if (hashed)
    {
        for (auto itr = data.includes.rbegin(); itr != data.includes.rend(); itr++)
            pool_string(*itr);

        for (auto const& func : data.functions)
            pool_function(func);

        pool_string(data.name);
    }
    else
    {
        pool_string(data.name);

        for (auto const& func : data.functions)
        {
            pool_string(func.name);
            pool_function(func);
        }

        for (auto const& entry : data.includes)
            pool_string(entry);
    }

    auto const include_offset = static_cast<u32>(script_.pos());

    for (auto const& entry : data.includes)
        script_.write<u32>(offset_of(entry));

    auto const cseg_offset = static_cast<u32>(script_.pos());

    for (auto& func : data.functions)
    {
        // every function has a word of padding before it
        script_.align(wide ? 8 : 4);
        script_.seek(wide ? 8 : 4);
        write_function(func);
    }

    auto const cseg_size = static_cast<u32>(script_.pos()) - cseg_offset;
    auto const exports_offset = static_cast<u32>(script_.pos());

    for (auto i = usize{ 0 }; i < data.functions.size(); i++)
    {
        auto const& func = data.functions[i];

        script_.write<u32>(checksums_[i]);
        script_.write<u32>(func.index);

        if (hashed)
        {
            script_.write<u32>(eng_->hash_id(func.name));
            script_.write<u32>(eng_->hash_id(func.space));
        }
        else
        {
            script_.write<u16>(static_cast<u16>(offset_of(func.name)));
        }

        script_.write<u8>(func.params);
        script_.write<u8>(func.flags);

        if (hashed)
            script_.seek(2);
    }

    auto const imports_offset = static_cast<u32>(script_.pos());

    for (auto const& entry : imports_)
    {
        if (hashed)
        {
            script_.write<u32>(eng_->hash_id(entry.name));
            script_.write<u32>(eng_->hash_id(entry.space));
        }
        else
        {
            script_.write<u16>(static_cast<u16>(offset_of(entry.name)));
            script_.write<u16>(static_cast<u16>(offset_of(entry.space)));
        }

        script_.write<u16>(static_cast<u16>(entry.refs.size()));
        script_.write<u8>(entry.params);
        script_.write<u8>(entry.flags);

        for (auto const ref : entry.refs)
            script_.write<u32>(ref);
    }

    auto const animtree_offset = static_cast<u32>(script_.pos());

    for (auto const& entry : anims_)
    {
        if (wide)
            script_.write<u32>(offset_of(entry.name));
        else
            script_.write<u16>(static_cast<u16>(offset_of(entry.name)));

        script_.write<u16>(static_cast<u16>(entry.refs.size()));
        script_.write<u16>(static_cast<u16>(entry.anims.size()));

        if (!wide)
            script_.seek(2);

        for (auto const ref : entry.refs)
            script_.write<u32>(ref);

        for (auto const& [name, ref] : entry.anims)
        {
            if (wide)
            {
                script_.write<u64>(offset_of(name));
                script_.write<u64>(ref);
            }
            else
            {
                script_.write<u32>(offset_of(name));
                script_.write<u32>(ref);
            }
        }
    }

    auto const string_offset = static_cast<u32>(script_.pos());
    auto const string_count = write_strings(strings_);
    auto const devstring_offset = static_cast<u32>(script_.pos());
    auto const devstring_count = devstr ? write_strings(devstrings_) : u16{ 0 };

    // nothing is written for the fixups nor the profile, both start where the file ends
    auto const end = script_.pos();

    script_.pos(0);
    script_.write<u64>(eng_->magic);
    script_.write<u32>(0); // source crc
    script_.write<u32>(include_offset);
    script_.write<u32>(animtree_offset);
    script_.write<u32>(cseg_offset);
    script_.write<u32>(string_offset);

    if (devstr)
        script_.write<u32>(devstring_offset);

    script_.write<u32>(exports_offset);
    script_.write<u32>(imports_offset);
    script_.write<u32>(static_cast<u32>(end));
    script_.write<u32>(static_cast<u32>(end));
    script_.write<u32>(cseg_size);

    if (wide)
        script_.write<u32>(offset_of(data.name));
    else
        script_.write<u16>(static_cast<u16>(offset_of(data.name)));

    script_.write<u16>(string_count);
    script_.write<u16>(static_cast<u16>(data.functions.size()));
    script_.write<u16>(static_cast<u16>(imports_.size()));
    script_.write<u16>(0); // fixups
    script_.write<u16>(0); // profile

    if (devstr)
        script_.write<u16>(devstring_count);

    script_.write<u8>(static_cast<u8>(data.includes.size()));
    script_.write<u8>(static_cast<u8>(anims_.size()));
    script_.write<u8>(0); // flags

    return { script_.data(), script_.data() + end };
}

// Every string an instruction keeps in the pool. On a hashed engine the names of
// variables, fields and functions are not among them.
auto assembler::pool_function(function const& func) -> void
{
    auto const hashed = static_cast<bool>(eng_->features & feature::hashids);

    for (auto const& inst : func.instructions)
    {
        for (auto const part : layouts[static_cast<usize>(inst.opcode)].parts)
        {
            auto const named = part == enc::params || part == enc::field || part == enc::import;
            auto const pooled = part == enc::int_or_tree || part == enc::string || part == enc::anim || part == enc::switch_table;

            if (!pooled && (!named || hashed))
                continue;

            for (auto const& op : func.operands_of(inst))
            {
                if (auto const* str = std::get_if<std::string>(&op); str != nullptr)
                    pool_string(*str);
            }
        }
    }
}

auto assembler::pool_string(std::string const& str) -> void
{
    if (pool_.contains(str) || is_devstring(str))
        return;

    pool_.insert({ str, static_cast<u32>(script_.pos()) });
    script_.write_cstr(str);
}

auto assembler::write_function(function& func) -> void
{
    func_ = &func;
    fixups_.clear();

    func.index = static_cast<u32>(script_.pos());

    for (auto& inst : func.instructions)
    {
        inst.index = static_cast<u32>(script_.pos());

        if (eng_->features & feature::code16)
            script_.write<u16>(eng_->opcode_id(inst.opcode));
        else
            script_.write<u8>(static_cast<u8>(eng_->opcode_id(inst.opcode)));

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

        if (eng_->features & feature::code16)
            script_.align(2);

        inst.size = static_cast<u32>(script_.pos()) - inst.index;
    }

    func.size = static_cast<u32>(script_.pos()) - func.index;

    for (auto const& fix : fixups_)
        patch(fix);

    checksums_.push_back(utils::zlib::crc32(script_.data() + func.index, func.size));
}

// every operand sits on a multiple of its own size, counted from the start of the file
auto assembler::write_part(enc part, instruction const& inst, std::span<operand const>& ops) -> void
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const hashed = static_cast<bool>(eng_->features & feature::hashids);

    switch (part)
    {
        case enc::none:
            break;
        case enc::skip:
            script_.write<u8>(0);
            break;
        case enc::imm_u8:
            script_.write<u8>(static_cast<u8>(number(next(ops))));
            break;
        case enc::imm_u16:
            script_.align(2);
            script_.write<u16>(static_cast<u16>(number(next(ops))));
            break;
        case enc::int_or_tree:
            script_.align(4);

            if (ops.size() == 2)
                add_anim(text(next(ops))).refs.push_back(static_cast<u32>(script_.pos()));

            // A literal wider than 32 bits is truncated, not rejected: original source has
            // 'best_err = 9999999999;' and 'SetExpFog( 100000000000, ... )', and the engine's
            // integers are 32 bit.
            script_.write<i32>(static_cast<i32>(number(next(ops))));
            break;
        case enc::imm_f32:
            script_.align(4);
            script_.write<f32>(std::get<f32>(next(ops)));
            break;
        case enc::hash64:
            script_.align(8);
            script_.write<i64>(number(next(ops)));
            break;
        case enc::vec3:
            script_.align(4);
            script_.write<f32>(std::get<f32>(next(ops)));
            script_.write<f32>(std::get<f32>(next(ops)));
            script_.write<f32>(std::get<f32>(next(ops)));
            break;
        case enc::string:
            write_string(text(next(ops)));
            break;
        case enc::anim:
        {
            auto& tree = add_anim(text(next(ops)));
            auto const& name = text(next(ops));

            script_.align(wide ? 8 : 4);
            tree.anims.emplace_back(name, static_cast<u32>(script_.pos()));

            if (wide)
                script_.write<u64>(offset_of(name));
            else
                script_.write<u32>(0);
            break;
        }
        case enc::hashed:
            script_.align(4);
            script_.write<u32>(eng_->hash_id(text(next(ops))));
            break;
        case enc::class_call:
        {
            // the count comes before the name in the bytecode, and after it here
            auto const& name = text(next(ops));

            script_.write<u8>(static_cast<u8>(number(next(ops))));
            script_.align(4);
            script_.write<u32>(eng_->hash_id(name));
            break;
        }
        case enc::params:
            if (hashed)
            {
                script_.write<u8>(static_cast<u8>(ops.size() / 2));

                while (!ops.empty())
                {
                    script_.align(4);
                    script_.write<u32>(eng_->hash_id(text(next(ops))));
                    script_.write<u8>(static_cast<u8>(number(next(ops))));
                }
            }
            else
            {
                script_.write<u8>(static_cast<u8>(ops.size()));

                while (!ops.empty())
                {
                    script_.align(2);
                    add_string(text(next(ops)), string_type::canonical, static_cast<u32>(script_.pos()));
                    script_.write<u16>(0);
                }
            }
            break;
        case enc::field:
            if (hashed)
            {
                script_.align(4);
                script_.write<u32>(eng_->hash_id(text(next(ops))));
            }
            else
            {
                script_.align(2);
                add_string(text(next(ops)), string_type::canonical, static_cast<u32>(script_.pos()));
                script_.write<u16>(0);
            }
            break;
        case enc::import:
        {
            auto const& name = add_import(ops, inst.index);

            if (wide)
            {
                script_.align(8);
                script_.write<u32>(eng_->hash_id(name));
                script_.write<u32>(0);
            }
            else
            {
                script_.align(4);
                script_.write<u32>(0);
            }
            break;
        }
        case enc::jump16:
            script_.align(2);
            write_jump(fixup::kind::rel16, std::get<label>(next(ops)));
            break;
        case enc::begin_switch:
            script_.align(4);
            write_jump(fixup::kind::table, std::get<label>(next(ops)));
            break;
        case enc::switch_table:
            write_switch_table(ops);
            break;
        default:
            throw error(std::format("no way to write part {} of {}", static_cast<int>(part), opcode_name(inst.opcode)));
    }
}

// the operand stays empty, or holds the offset of the text, and a table points at it
auto assembler::write_string(std::string const& str) -> void
{
    if (eng_->features & feature::size64)
    {
        script_.align(4);
        add_string(str, string_type::literal, static_cast<u32>(script_.pos()));
        script_.write<u32>(offset_of(str));
    }
    else
    {
        script_.align(2);
        add_string(str, string_type::literal, static_cast<u32>(script_.pos()));
        script_.write<u16>(0);
    }
}

auto assembler::write_switch_table(std::span<operand const>& ops) -> void
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const count = static_cast<u32>(ops.size() / 2);

    script_.align(4);
    script_.write<u32>(count);

    for (auto i = 0u; i < count; i++)
    {
        auto const& value = next(ops);

        if (auto const* str = std::get_if<std::string>(&value); str != nullptr)
        {
            // a string case holds its place in the table where it has room for one
            add_string(*str, string_type::literal, static_cast<u32>(script_.pos() + (wide ? 0 : 2)));
            script_.write<u32>(wide ? 0 : i + 1);
        }
        else if (auto const* num = std::get_if<i64>(&value); num != nullptr)
        {
            script_.write<u32>(wide ? static_cast<u32>(*num) : (static_cast<u32>(*num) & 0xFFFFFF) + 0x800000);
        }
        else
        {
            script_.write<u32>(0);
        }

        write_jump(fixup::kind::rel32, std::get<label>(next(ops)));
    }
}

// an entry holds 255 references at most, the rest spills into another one
auto assembler::write_strings(std::vector<string_ref> const& strings) -> u16
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto count = u16{ 0 };

    for (auto const& entry : strings)
    {
        auto const name = offset_of(entry.name);

        for (auto i = usize{ 0 }; i < entry.refs.size(); i++)
        {
            if (i % 0xFF == 0)
            {
                count++;

                if (wide)
                    script_.write<u32>(name);
                else
                    script_.write<u16>(static_cast<u16>(name));

                script_.write<u8>(static_cast<u8>(std::min<usize>(0xFF, entry.refs.size() - i)));
                script_.write<u8>(static_cast<u8>(entry.type));

                if (wide)
                    script_.seek(2);
            }

            script_.write<u32>(entry.refs[i]);
        }
    }

    return count;
}

auto assembler::write_jump(fixup::kind type, label target) -> void
{
    fixups_.push_back({ script_.pos(), target, type });
    script_.seek(type == fixup::kind::rel16 ? 2 : 4);
}

// every offset counts from the end of its own field
auto assembler::patch(fixup const& fix) -> void
{
    if (fix.target.id >= func_->labels.size())
        throw error("couldn't resolve label address");

    // a label past the last instruction stands for the end of the function
    auto const at = func_->labels[fix.target.id];
    auto address = static_cast<i64>(at < func_->instructions.size() ? func_->instructions[at].index : func_->index + func_->size);
    auto const end = script_.pos();

    script_.pos(fix.pos);

    if (fix.type == fixup::kind::rel16)
    {
        script_.write<i16>(static_cast<i16>(address - static_cast<i64>(fix.pos) - 2));
    }
    else
    {
        // the table of a switch starts at the first 4 byte boundary after its opcode
        if (fix.type == fixup::kind::table)
            address = (address + ((eng_->features & feature::code16) ? 2 : 1) + 3) & ~i64{ 3 };

        script_.write<i32>(static_cast<i32>(address - static_cast<i64>(fix.pos) - 4));
    }

    script_.pos(end);
}

auto assembler::add_string(std::string const& str, string_type type, u32 ref) -> void
{
    auto const dev = is_devstring(str);
    auto& strings = dev ? devstrings_ : strings_;

    if (dev)
        type = string_type::devblock;

    auto const itr = string_ids_.try_emplace({ str, type }, strings.size()).first;

    if (itr->second == strings.size())
        strings.push_back({ str, type, {} });

    strings[itr->second].refs.push_back(ref);
}

// takes the four operands of an import, and gives back the name of the function
auto assembler::add_import(std::span<operand const>& ops, u32 ref) -> std::string const&
{
    auto const& space = text(next(ops));
    auto const& name = text(next(ops));
    auto const params = static_cast<u8>(number(next(ops)));
    auto const flags = static_cast<u8>(number(next(ops)));
    auto const itr = import_ids_.try_emplace({ space, name, params, flags }, imports_.size()).first;

    if (itr->second == imports_.size())
        imports_.push_back({ space, name, params, flags, {} });

    imports_[itr->second].refs.push_back(ref);

    return name;
}

// ponytail: a linear search, a script uses a handful of trees at most
auto assembler::add_anim(std::string const& tree) -> animtree_ref&
{
    auto const itr = std::ranges::find(anims_, tree, &animtree_ref::name);

    if (itr != anims_.end())
        return *itr;

    anims_.push_back({ tree, {}, {} });
    return anims_.back();
}

auto assembler::offset_of(std::string const& str) const -> u32
{
    if (auto const itr = pool_.find(str); itr != pool_.end())
        return itr->second;

    if (is_devstring(str))
        return 0;

    throw error(std::format("couldn't resolve string address of {}", str));
}

// ponytail: stock builds strip the strings of dev blocks and the disassembler names
// every one of them '__devstr__', so they share entries with no text behind them.
// Upgrade path once the compiler emits real ones: mark them on the instruction and
// pool the text.
auto assembler::is_devstring(std::string const& str) const -> bool
{
    return (eng_->features & feature::devstr) && str == "__devstr__";
}

} // namespace xsk::gsc::arc
