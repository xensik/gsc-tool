// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/text.hpp"

namespace xsk::gsc
{

namespace
{

using token = utils::string::operand;

// a label is named after the offset it stands for, the end of the function included
auto label_name(function const& func, label target) -> std::string
{
    auto const at = target.id < func.labels.size() ? func.labels[target.id] : u32{ 0 };

    return std::format("loc_{:X}", at < func.instructions.size() ? func.instructions[at].index : func.index + func.size);
}

// a name is written bare unless that would read back as something else
auto spell(operand const& op) -> std::string
{
    if (auto const* value = std::get_if<i64>(&op); value != nullptr)
        return std::format("{}", *value);

    if (auto const* value = std::get_if<f32>(&op); value != nullptr)
        return utils::string::float_string(*value);

    if (auto const* value = std::get_if<std::string>(&op); value != nullptr)
        return utils::string::to_operand(*value);

    return {};
}

// 'name', 'name parameters flags' or 'namespace name parameters flags': a function
// says no more about itself than it has to
auto head_of(function const& func) -> std::string
{
    auto out = utils::string::to_operand(func.name);

    if (!func.space.empty())
        out = std::format("{} {}", utils::string::to_operand(func.space), out);

    if (!func.space.empty() || func.params != 0 || func.flags != 0)
        out += std::format(" {} {}", func.params, func.flags);

    return out;
}

struct printer
{
    std::string out;
    function const* func;
    std::span<operand const> ops;

    auto next() -> operand const&
    {
        if (ops.empty())
            throw error("missing operand");

        auto const& op = ops.front();
        ops = ops.subspan(1);
        return op;
    }

    auto part(enc kind) -> void
    {
        switch (kind)
        {
            case enc::none:
            case enc::unhandled:
            case enc::skip:
                break;
            case enc::int_or_tree:
                // quoted, a tree is told from a number by that alone
                if (ops.size() == 2)
                    out += std::format(" {}", utils::string::to_literal(std::get<std::string>(next())));

                out += std::format(" {}", spell(next()));
                break;
            case enc::import:
                for (auto i = 0; i < 4; i++)
                    out += std::format(" {}", spell(next()));
                break;
            case enc::hash32:
                out += std::format(" {:08X}", static_cast<u32>(std::get<i64>(next())));
                break;
            case enc::hash64:
                out += std::format(" {:016X}", static_cast<u64>(std::get<i64>(next())));
                break;
            case enc::vec3:
                // a whole number keeps no '.0' here, as the old format had it
                for (auto i = 0; i < 3; i++)
                    out += std::format(" {}", utils::string::float_string(std::get<f32>(next()), true));
                break;
            case enc::string:
            case enc::animtree:
                // always quoted: a string is text whatever it looks like
                out += std::format(" {}", utils::string::to_literal(std::get<std::string>(next())));
                break;
            case enc::anim:
                out += std::format(" {}", utils::string::to_literal(std::get<std::string>(next())));
                out += std::format(" {}", utils::string::to_literal(std::get<std::string>(next())));
                break;
            case enc::jump16:
            case enc::jump_back:
            case enc::jump32:
            case enc::begin_switch:
                out += std::format(" {}", label_name(*func, std::get<label>(next())));
                break;
            case enc::call_far:
            case enc::func_args:
            case enc::meth_args:
            case enc::class_call:
                out += std::format(" {}", spell(next()));
                out += std::format(" {}", spell(next()));
                break;
            case enc::params:
                while (!ops.empty())
                    out += std::format(" {}", spell(next()));
                break;
            case enc::switch_table:
                out += std::format(" {}", ops.size() / 2);

                while (ops.size() >= 2)
                {
                    auto const& value = next();
                    auto const target = label_name(*func, std::get<label>(next()));

                    if (std::holds_alternative<std::monostate>(value))
                        out += std::format("\n\t\t\tdefault {}", target);
                    else if (std::holds_alternative<std::string>(value))
                        out += std::format("\n\t\t\tcase {} {}", utils::string::to_literal(std::get<std::string>(value)), target);
                    else
                        out += std::format("\n\t\t\tcase {} {}", spell(value), target);
                }
                break;
            default:
                out += std::format(" {}", spell(next()));
                break;
        }
    }
};

auto to_number(token const& tok, int base = 10) -> i64
{
    try
    {
        // through unsigned for the values that only fit there, a 64 bit hash for one
        return base == 16 ? static_cast<i64>(std::stoull(tok.text, nullptr, 16)) : std::stoll(tok.text, nullptr, base);
    }
    catch (std::exception const&)
    {
        throw error(std::format("expected a number, got '{}'", tok.text));
    }
}

auto to_float(token const& tok) -> f32
{
    try
    {
        return std::stof(tok.text);
    }
    catch (std::exception const&)
    {
        throw error(std::format("expected a float, got '{}'", tok.text));
    }
}

// a slot or a parameter is a number on most engines and a name on the hashed ones
auto to_slot(token const& tok) -> operand
{
    if (!tok.quoted && !tok.text.empty() && std::ranges::all_of(tok.text, [](char c) { return c >= '0' && c <= '9'; }))
        return to_number(tok);

    return tok.text;
}

struct reader
{
    function* func{ nullptr };
    std::unordered_map<std::string, u32> labels;
    std::vector<bool> bound;
    std::span<token const> toks;

    auto next() -> token const&
    {
        if (toks.empty())
            throw error("missing operand");

        auto const& tok = toks.front();
        toks = toks.subspan(1);
        return tok;
    }

    // the id a label name stands for, made the first time the name shows up
    auto label_of(std::string const& name) -> label
    {
        auto const itr = labels.try_emplace(name, static_cast<u32>(labels.size())).first;

        if (itr->second >= func->labels.size())
        {
            func->labels.resize(itr->second + 1, 0);
            bound.resize(itr->second + 1, false);
        }

        return label{ itr->second };
    }

    auto push(operand value) -> void
    {
        func->operands.push_back(std::move(value));
    }

    // false for the table of a switch, which goes on for a line per case
    auto part(enc kind) -> bool
    {
        switch (kind)
        {
            case enc::none:
            case enc::unhandled:
            case enc::skip:
                break;
            case enc::int_or_tree:
                if (!toks.empty() && toks.front().quoted)
                    push(next().text);

                push(to_number(next()));
                break;
            case enc::import:
                push(next().text);
                push(next().text);
                push(to_number(next()));
                push(to_number(next()));
                break;
            case enc::imm_u8:
            case enc::imm_u16:
            case enc::imm_u32:
            case enc::imm_i32:
            case enc::imm_i64:
                push(to_number(next()));
                break;
            case enc::hash32:
            case enc::hash64:
                push(to_number(next(), 16));
                break;
            case enc::imm_f32:
                push(to_float(next()));
                break;
            case enc::vec3:
                push(to_float(next()));
                push(to_float(next()));
                push(to_float(next()));
                break;
            case enc::anim:
            case enc::call_far:
                push(next().text);
                push(next().text);
                break;
            case enc::local:
                push(to_slot(next()));
                break;
            case enc::jump16:
            case enc::jump_back:
            case enc::jump32:
            case enc::begin_switch:
                push(label_of(next().text));
                break;
            case enc::func_args:
            case enc::meth_args:
            case enc::class_call:
                push(next().text);
                push(to_number(next()));
                break;
            case enc::params:
                while (!toks.empty())
                    push(to_slot(next()));
                break;
            case enc::switch_table:
                return false;
            default:
                push(next().text);
                break;
        }

        return true;
    }
};

} // namespace

auto print_assembly(assembly const& data, layout_table const& layouts, std::string_view title) -> std::string
{
    auto print = printer{};

    print.out.reserve(0x10000);
    print.out += std::format("// {} GSC ASSEMBLY\n", title);
    print.out += "// Generated by https://github.com/xensik/gsc-tool\n";

    if (!data.name.empty())
        print.out += std::format("\nname {}\n", utils::string::to_operand(data.name));

    for (auto const& entry : data.includes)
        print.out += std::format("include {}\n", utils::string::to_operand(entry));

    for (auto const& func : data.functions)
    {
        // which instructions a label stands before
        auto marked = std::vector<bool>(func.instructions.size() + 1, false);

        for (auto const at : func.labels)
        {
            if (at < marked.size())
                marked[at] = true;
        }

        print.func = &func;
        print.out += std::format("\nsub:{}\n", head_of(func));

        for (auto i = usize{ 0 }; i < func.instructions.size(); i++)
        {
            auto const& inst = func.instructions[i];

            if (marked[i])
                print.out += std::format("\tloc_{:X}\n", inst.index);

            print.out += std::format("\t\t{}", opcode_name(inst.opcode));
            print.ops = func.operands_of(inst);

            for (auto const part : layouts[static_cast<usize>(inst.opcode)].parts)
                print.part(part);

            print.out += "\n";
        }

        if (marked[func.instructions.size()])
            print.out += std::format("\tloc_{:X}\n", func.index + func.size);

        print.out += std::format("end:{}\n", head_of(func));
    }

    return std::move(print.out);
}

auto parse_assembly(std::span<u8 const> text, layout_table const& layouts) -> assembly
{
    auto out = assembly{};
    auto read = reader{};
    auto cases = usize{ 0 };

    for (auto& line : utils::string::clean_buffer_lines(text.data(), text.size()))
    {
        line.erase(0, line.find_first_not_of(" \t"));

        if (line.empty() || line.starts_with("//"))
            continue;

        if (line.starts_with("sub:"))
        {
            if (read.func != nullptr)
                throw error(std::format("unclosed function \"{}\"", read.func->name));

            auto const head = utils::string::parse_operands(std::string_view{ line }.substr(4));

            if (head.size() != 1 && head.size() != 3 && head.size() != 4)
                throw error(std::format("invalid function header \"{}\"", line));

            auto const space = head.size() == 4 ? usize{ 1 } : usize{ 0 };

            out.functions.emplace_back();
            read.func = &out.functions.back();
            read.func->name = head[space].text;

            if (space != 0)
                read.func->space = head[0].text;

            if (head.size() > 1)
            {
                read.func->params = static_cast<u8>(to_number(head[space + 1]));
                read.func->flags = static_cast<u8>(to_number(head[space + 2]));
            }

            read.labels.clear();
            read.bound.clear();
            continue;
        }

        if (read.func == nullptr)
        {
            // what a Treyarch script says about itself before its functions
            auto const head = utils::string::parse_operands(line);

            if (head.size() == 2 && head[0].text == "name")
                out.name = head[1].text;
            else if (head.size() == 2 && head[0].text == "include")
                out.includes.push_back(head[1].text);
            else
                throw error(std::format("instruction outside function \"{}\"", line));

            continue;
        }

        if (line.starts_with("end:"))
        {
            if (cases != 0)
                throw error(std::format("unclosed switch table in function \"{}\"", read.func->name));

            if (std::ranges::find(read.bound, false) != read.bound.end())
                throw error(std::format("a label is used and never placed in function \"{}\"", read.func->name));

            read.func = nullptr;
            continue;
        }

        if (line.starts_with("loc_"))
        {
            auto const id = read.label_of(line).id;

            read.func->labels[id] = static_cast<u32>(read.func->instructions.size());
            read.bound[id] = true;
            continue;
        }

        auto const toks = utils::string::parse_operands(line);

        read.toks = std::span{ toks }.subspan(1);

        if (cases != 0)
        {
            // one line of a switch table: 'case value label' or 'default label'
            if (toks[0].text == "case" && toks.size() == 3)
            {
                auto const& value = read.next();

                if (value.quoted)
                    read.push(value.text);
                else
                    read.push(to_number(value));
            }
            else if (toks[0].text == "default" && toks.size() == 2)
            {
                read.push(std::monostate{});
            }
            else
            {
                throw error(std::format("invalid line inside a switch table \"{}\"", line));
            }

            read.push(read.label_of(read.next().text));
            read.func->instructions.back().count += 2;
            cases--;
            continue;
        }

        auto inst = instruction{};

        inst.opcode = opcode_from_name(toks[0].text);
        inst.first = static_cast<u32>(read.func->operands.size());

        if (inst.opcode == opcode::count)
            throw error(std::format("unknown opcode \"{}\"", toks[0].text));

        for (auto const part : layouts[static_cast<usize>(inst.opcode)].parts)
        {
            if (!read.part(part))
                cases = static_cast<usize>(to_number(read.next()));
        }

        if (!read.toks.empty())
            throw error(std::format("too many operands \"{}\"", line));

        inst.count = static_cast<u16>(read.func->operands.size() - inst.first);
        read.func->instructions.push_back(inst);
    }

    if (read.func != nullptr)
        throw error(std::format("unclosed function \"{}\"", read.func->name));

    return out;
}

} // namespace xsk::gsc
