// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/disassembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"

namespace xsk::gsc::arc
{

disassembler::disassembler(engine const* eng) : eng_{ eng }
{
}

auto disassembler::disassemble(std::span<u8 const> data) -> assembly
{
    script_ = utils::reader{ data.data(), data.size(), eng_->big_endian };
    out_ = assembly{};
    strings_.clear();
    imports_.clear();
    string_refs_.clear();
    import_refs_.clear();
    anim_refs_.clear();

    for (auto const& entry : read_tables())
        read_function(entry);

    return std::move(out_);
}

// The header and every table it points at, the code aside. What comes back is the
// list of functions, each with the bytes of code it takes.
auto disassembler::read_tables() -> std::vector<export_ref>
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const hashed = static_cast<bool>(eng_->features & feature::hashids);
    auto const devstr = static_cast<bool>(eng_->features & feature::devstr);

    if (script_.read<u64>() != eng_->magic)
        throw error("invalid script file or unsupported game version");

    script_.seek(4); // source crc

    auto const include_offset = script_.read<u32>();
    auto const animtree_offset = script_.read<u32>();
    auto const cseg_offset = script_.read<u32>();
    auto const string_offset = script_.read<u32>();
    auto const devstring_offset = devstr ? script_.read<u32>() : u32{ 0 };
    auto const exports_offset = script_.read<u32>();
    auto const imports_offset = script_.read<u32>();

    script_.seek(8); // fixup and profile offsets

    auto const cseg_size = script_.read<u32>();
    auto const name = wide ? script_.read<u32>() : u32{ script_.read<u16>() };
    auto const string_count = script_.read<u16>();
    auto const exports_count = script_.read<u16>();
    auto const imports_count = script_.read<u16>();

    script_.seek(4); // fixup and profile counts

    auto const devstring_count = devstr ? script_.read<u16>() : u16{ 0 };
    auto const include_count = script_.read<u8>();
    auto const animtree_count = script_.read<u8>();

    // the strings, back to back from the end of the header to the first table
    auto pool = std::unordered_map<u32, std::string>{};

    // a broken third party compiler points empty strings into the header
    if (eng_->fixup)
        pool.insert({ 0x3E, "" });

    script_.pos((eng_->features & feature::header72) ? 72 : 64);

    while (script_.pos() < include_offset)
    {
        auto const pos = static_cast<u32>(script_.pos());
        pool.insert({ pos, script_.read_cstr() });
    }

    auto const text = [&pool](u32 offset) -> std::string const& {
        auto const itr = pool.find(offset);

        if (itr == pool.end())
            throw error(std::format("no string at offset {:04X}", offset));

        return itr->second;
    };

    if (auto const itr = pool.find(name); itr != pool.end())
        out_.name = itr->second;

    script_.pos(include_offset);

    for (auto i = 0u; i < include_count; i++)
        out_.includes.push_back(text(script_.read<u32>()));

    script_.pos(animtree_offset);

    for (auto i = 0u; i < animtree_count; i++)
    {
        auto const& tree = text(wide ? script_.read<u32>() : u32{ script_.read<u16>() });
        auto const ref_count = script_.read<u16>();
        auto const anim_count = script_.read<u16>();

        if (!wide)
            script_.seek(2);

        for (auto j = 0u; j < ref_count; j++)
            anim_refs_.try_emplace(script_.read<u32>(), anim_ref{ tree, {}, false });

        for (auto j = 0u; j < anim_count; j++)
        {
            auto const& anim = text(wide ? static_cast<u32>(script_.read<u64>()) : script_.read<u32>());
            auto const ref = wide ? static_cast<u32>(script_.read<u64>()) : script_.read<u32>();

            anim_refs_.try_emplace(ref, anim_ref{ tree, anim, true });
        }
    }

    script_.pos(string_offset);

    for (auto i = 0u; i < string_count; i++)
    {
        strings_.push_back(text(wide ? script_.read<u32>() : u32{ script_.read<u16>() }));

        auto const count = script_.read<u8>();

        script_.seek(wide ? 3 : 1); // the type, which the opcode tells as well

        for (auto j = 0u; j < count; j++)
            string_refs_.try_emplace(script_.read<u32>(), static_cast<u32>(strings_.size() - 1));
    }

    if (devstr)
    {
        // stock builds strip these, all that is left of one is where it was
        strings_.emplace_back("__devstr__");
        script_.pos(devstring_offset);

        for (auto i = 0u; i < devstring_count; i++)
        {
            script_.seek(4);

            auto const count = script_.read<u8>();

            script_.seek(3);

            for (auto j = 0u; j < count; j++)
                string_refs_.try_emplace(script_.read<u32>(), static_cast<u32>(strings_.size() - 1));
        }
    }

    script_.pos(imports_offset);

    for (auto i = 0u; i < imports_count; i++)
    {
        auto entry = import_ref{};

        if (hashed)
        {
            entry.name = eng_->hash_name(script_.read<u32>());
            entry.space = eng_->hash_name(script_.read<u32>());
        }
        else
        {
            entry.name = text(script_.read<u16>());
            entry.space = text(script_.read<u16>());
        }

        auto const count = script_.read<u16>();

        entry.params = script_.read<u8>();
        entry.flags = script_.read<u8>();
        imports_.push_back(std::move(entry));

        for (auto j = 0u; j < count; j++)
            import_refs_.try_emplace(script_.read<u32>(), static_cast<u32>(imports_.size() - 1));
    }

    auto exports = std::vector<export_ref>{};

    script_.pos(exports_offset);

    for (auto i = 0u; i < exports_count; i++)
    {
        auto entry = export_ref{};

        script_.seek(4); // checksum
        entry.offset = script_.read<u32>();

        if (hashed)
        {
            entry.name = eng_->hash_name(script_.read<u32>());
            entry.space = eng_->hash_name(script_.read<u32>());
        }
        else
        {
            entry.name = text(script_.read<u16>());
        }

        entry.params = script_.read<u8>();
        entry.flags = script_.read<u8>();

        if (hashed)
            script_.seek(2);

        exports.push_back(std::move(entry));
    }

    // fix old compiler bug
    read_sizes(exports, (eng_->fixup && cseg_size == 0) ? exports_offset : cseg_offset + cseg_size);

    return exports;
}

// A function runs up to the next one, less the padding in between. Nothing says how
// much of it there is, so the end is looked for from the back.
auto disassembler::read_sizes(std::vector<export_ref>& exports, u32 code_end) -> void
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const two = static_cast<bool>(eng_->features & feature::code16);
    auto const pad = wide ? 8u : 4u;

    for (auto i = usize{ 0 }; i < exports.size(); i++)
    {
        auto& entry = exports[i];

        if (i + 1 == exports.size())
        {
            entry.size = code_end - entry.offset;
            break;
        }

        entry.size = exports[i + 1].offset - entry.offset;

        auto const end = entry.offset + entry.size - pad;

        script_.pos(end);

        if (wide && script_.read<u64>() == 0)
        {
            entry.size -= pad;
            script_.pos(end - (two ? 2 : 1));
            script_.align(two ? 2 : 1);

            for (auto j = 0; j < (two ? 4 : 8); j++)
            {
                auto const op = eng_->opcode_at(two ? script_.read<u16>() : u16{ script_.read<u8>() });

                if (op == opcode::end || op == opcode::ret)
                    break;

                script_.seek_neg(two ? 4 : 2);
            }

            entry.size -= static_cast<u32>(end - script_.pos());
        }
        else if (script_.read<u32>() == 0)
        {
            entry.size -= pad;

            for (auto j = 1u; j < 4; j++)
            {
                script_.pos(end - j);

                if (script_.read<u8>() <= 0x01)
                    break;

                entry.size--;
            }
        }
    }
}

auto disassembler::read_function(export_ref const& entry) -> void
{
    out_.functions.emplace_back();
    func_ = &out_.functions.back();
    labels_.clear();
    targets_.clear();

    func_->index = entry.offset;
    func_->size = entry.size;
    func_->params = entry.params;
    func_->flags = entry.flags;
    func_->name = entry.name;
    func_->space = entry.space;

    script_.pos(entry.offset);

    auto size = entry.size;

    while (size > 0)
    {
        auto inst = instruction{};

        inst.index = static_cast<u32>(script_.pos());
        inst.opcode = read_opcode(size);
        inst.first = static_cast<u32>(func_->operands.size());

        // what is left of the function is padding
        if (inst.opcode == opcode::count)
            break;

        auto const& parts = layouts[static_cast<usize>(inst.opcode)].parts;

        if (parts[0] == enc::unhandled)
            throw error(std::format("unhandled opcode {} at index {:04X}", opcode_name(inst.opcode), inst.index));

        // ponytail: on a 64 bit engine these two take operands nobody has seen, as no
        // shipped script uses them. Give them a layout when one turns up.
        if ((eng_->features & feature::size64) && (inst.opcode == opcode::safe_set_variable_field_cached || inst.opcode == opcode::prof_begin))
            throw error(std::format("unhandled opcode {} at index {:04X}", opcode_name(inst.opcode), inst.index));

        for (auto const part : parts)
            read_part(part, inst);

        if (eng_->features & feature::code16)
            script_.align(2);

        inst.count = static_cast<u16>(func_->operands.size() - inst.first);
        inst.size = static_cast<u32>(script_.pos()) - inst.index;

        if (inst.size > size)
            throw error("bad instruction size");

        size -= inst.size;
        func_->instructions.push_back(inst);
    }

    drop_padding();
    bind_labels();
}

// opcode::count where the code of the function ends before its bytes do
auto disassembler::read_opcode(u32 size) -> opcode
{
    auto const index = static_cast<u32>(script_.pos());

    if (eng_->features & feature::code16)
    {
        auto const id = script_.read<u16>();

        if (size < 8 && (id >= 0x4000 || eng_->opcode_at(id) == opcode::invalid))
            return opcode::count;

        if ((id & 0x4000) != 0)
            throw error(std::format("invalid opcode index 0x{:X} at pos '{:04X}'!", id, index));

        return eng_->opcode_at(id);
    }

    auto const id = script_.read<u8>();
    auto const op = eng_->opcode_at(id);

    if (op != opcode::invalid)
        return op;

    if (size < ((eng_->features & feature::size64) ? 8u : 4u))
        return opcode::count;

    throw error(std::format("invalid opcode index 0x{:X} at pos '{:04X}'!", id, index));
}

// every operand sits on a multiple of its own size, counted from the start of the file
auto disassembler::read_part(enc part, instruction const& inst) -> void
{
    auto const wide = static_cast<bool>(eng_->features & feature::size64);
    auto const hashed = static_cast<bool>(eng_->features & feature::hashids);

    switch (part)
    {
        case enc::none:
            break;
        case enc::skip:
            script_.seek(1);
            break;
        case enc::imm_u8:
            push(i64{ script_.read<u8>() });
            break;
        case enc::imm_u16:
            script_.align(2);
            push(i64{ script_.read<u16>() });
            break;
        case enc::int_or_tree:
            script_.align(4);

            // the engine writes the tree over the number when it loads the script
            if (auto const itr = anim_refs_.find(static_cast<u32>(script_.pos())); itr != anim_refs_.end())
                push(itr->second.tree);

            push(i64{ script_.read<i32>() });
            break;
        case enc::imm_f32:
            script_.align(4);
            push(script_.read<f32>());
            break;
        case enc::hash64:
            script_.align(8);
            push(script_.read<i64>());
            break;
        case enc::vec3:
            script_.align(4);
            push(script_.read<f32>());
            push(script_.read<f32>());
            push(script_.read<f32>());
            break;
        case enc::string:
            read_string(inst, wide ? 4 : 2);
            break;
        case enc::anim:
        {
            script_.align(wide ? 8 : 4);

            auto const itr = anim_refs_.find(static_cast<u32>(script_.pos()));

            if (itr == anim_refs_.end() || !itr->second.leaf)
                throw error(std::format("animation reference not found at index {:04X}", inst.index));

            push(itr->second.tree);
            push(itr->second.name);
            script_.seek(wide ? 8 : 4);
            break;
        }
        case enc::hashed:
            script_.align(4);
            push(eng_->hash_name(script_.read<u32>()));
            break;
        case enc::class_call:
        {
            // the count comes before the name in the bytecode, and after it here
            auto const count = script_.read<u8>();

            script_.align(4);
            push(eng_->hash_name(script_.read<u32>()));
            push(i64{ count });
            break;
        }
        case enc::params:
            for (auto count = script_.read<u8>(); count > 0; count--)
            {
                if (hashed)
                {
                    script_.align(4);
                    push(eng_->hash_name(script_.read<u32>()));
                    push(i64{ script_.read<u8>() });
                }
                else
                {
                    read_string(inst, 2);
                }
            }
            break;
        case enc::field:
            if (hashed)
            {
                script_.align(4);
                push(eng_->hash_name(script_.read<u32>()));
            }
            else
            {
                read_string(inst, 2);
            }
            break;
        case enc::import:
        {
            script_.align(wide ? 8 : 4);

            auto const itr = import_refs_.find(inst.index);

            if (itr == import_refs_.end())
                throw error(std::format("import reference not found at index {:04X}", inst.index));

            auto const& entry = imports_[itr->second];

            push(entry.space);
            push(entry.name);
            push(i64{ entry.params });
            push(i64{ entry.flags });
            script_.seek(wide ? 8 : 4);
            break;
        }
        case enc::jump16:
        {
            script_.align(2);

            // two byte opcodes sit on even offsets, and the offset is rounded up to one
            auto const offs = script_.read<i16>();

            push_label(static_cast<u32>(((eng_->features & feature::code16) ? ((offs + 1) & ~1) : offs) + static_cast<i32>(script_.pos())));
            break;
        }
        case enc::begin_switch:
            script_.align(4);
            push_label(static_cast<u32>(script_.read<i32>() + static_cast<i32>(script_.pos())));
            break;
        case enc::switch_table:
            read_switch_table(inst);
            break;
        default:
            throw error(std::format("no way to read part {} of {}", static_cast<int>(part), opcode_name(inst.opcode)));
    }
}

// the text is in the table that points at this operand, the operand itself is empty
auto disassembler::read_string(instruction const& inst, usize width) -> void
{
    script_.align(width);

    auto const itr = string_refs_.find(static_cast<u32>(script_.pos()));

    if (itr == string_refs_.end())
        throw error(std::format("string reference not found at index {:04X}", inst.index));

    push(strings_[itr->second]);
    script_.seek(width);
}

auto disassembler::read_switch_table(instruction const& inst) -> void
{
    script_.align(4);

    // The switch points at the table, which is inside this instruction. A label
    // stands before an instruction, so that one is moved to this one.
    if (auto const itr = labels_.find(static_cast<u32>(script_.pos())); itr != labels_.end())
    {
        auto const id = itr->second;

        labels_.erase(itr);
        labels_.try_emplace(inst.index, id);
        targets_[id] = inst.index;
    }

    auto const count = script_.read<u32>();

    for (auto i = 0u; i < count; i++)
    {
        auto const value = script_.read<u32>();

        if (eng_->features & feature::size64)
        {
            // a string leaves nothing here, and neither does the default, which comes last
            if (auto const str = string_refs_.find(static_cast<u32>(script_.pos() - 4)); str != string_refs_.end())
                push(strings_[str->second]);
            else if (value != 0 || i != count - 1)
                push(i64{ value });
            else
                push(std::monostate{});
        }
        else if (value == 0)
        {
            push(std::monostate{});
        }
        else if (value < 0x40000)
        {
            auto const str = string_refs_.find(static_cast<u32>(script_.pos() - 2));

            if (str == string_refs_.end())
                throw error(std::format("string reference not found at index {:04X}", inst.index));

            push(strings_[str->second]);
        }
        else
        {
            push(i64{ (value - 0x800000) & 0xFFFFFF });
        }

        push_label(static_cast<u32>(script_.read<i32>() + static_cast<i32>(script_.pos())));
    }
}

// What follows the last instruction that leaves the function is padding that happened
// to read as code, unless something jumps there.
auto disassembler::drop_padding() -> void
{
    auto& list = func_->instructions;
    auto last = usize{ 0 };

    for (auto i = usize{ 1 }; i <= 4 && i < list.size(); i++)
    {
        auto const& inst = list[list.size() - i];

        if (inst.opcode == opcode::end || inst.opcode == opcode::ret)
            last = i;

        if (labels_.contains(inst.index))
            break;
    }

    if (last > 1)
    {
        list.resize(list.size() - (last - 1));
        func_->operands.resize(list.back().first + list.back().count);
    }
}

auto disassembler::push(operand value) -> void
{
    func_->operands.push_back(std::move(value));
}

// one label per address, however many instructions jump there
auto disassembler::push_label(u32 address) -> void
{
    auto const itr = labels_.try_emplace(address, static_cast<u32>(targets_.size())).first;

    if (itr->second == targets_.size())
        targets_.push_back(address);

    push(label{ itr->second });
}

// labels are known by address while a function is read, and by instruction after
auto disassembler::bind_labels() -> void
{
    func_->labels.assign(targets_.size(), 0);

    for (auto id = usize{ 0 }; id < targets_.size(); id++)
    {
        auto const address = targets_[id];
        auto const itr = std::ranges::lower_bound(func_->instructions, address, {}, &instruction::index);

        if (itr != func_->instructions.end() && itr->index != address)
            throw error(std::format("label at index {:04X} is inside an instruction", address));

        func_->labels[id] = static_cast<u32>(itr - func_->instructions.begin());
    }
}

} // namespace xsk::gsc::arc
