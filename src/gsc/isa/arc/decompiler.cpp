// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/decompiler.hpp"
#include "xsk/gsc/isa/arc/import_flags.hpp"
#include "xsk/gsc/lang/export_flags.hpp"

namespace xsk::gsc::arc
{

namespace
{

// the nodes built here have no place in a source: the line is the offset of an instruction
auto at(usize index) -> location
{
    auto loc = location{};

    loc.begin.line = static_cast<i32>(index);
    loc.end.line = static_cast<i32>(index);
    return loc;
}

// the first operand of an instruction of any function, a name
auto text(function const& func, instruction const& inst) -> std::string const&
{
    return std::get<std::string>(func.operands_of(inst)[0]);
}

} // namespace

decompiler::decompiler(engine const* eng, syntax flags) : eng_{ eng }, syntax_{ flags }
{
}

auto decompiler::decompile(assembly const& data) -> program::ptr
{
    program_ = program::make();
    data_ = &data;

    namespace_ = {};
    classes_.clear();
    methods_.clear();
    class_ = nullptr;

    if (syntax_ & syntax::namespaces)
        find_classes();

    for (auto it = data.includes.rbegin(); it != data.includes.rend(); it++)
    {
        program_->includes.push_back(include::make(location{}, expr_path::make(location{}, *it)));
    }

    for (auto const& func : data.functions)
    {
        decompile_function(func);
    }

    return std::move(program_);
}

// Classes do not survive compilation as such. What is left of one is a 'private autoexec'
// function named after it that fills 'classes.<name>[0].__vtable', and its methods, which
// are ordinary functions exported under the class name right before that function.
auto decompiler::find_classes() -> void
{
    auto const flags = static_cast<u8>(export_flags::export_autoexec) | static_cast<u8>(export_flags::export_private);
    auto order = std::vector<std::string const*>{};

    for (auto i = 0u; i < data_->functions.size(); i++)
    {
        auto const& init = data_->functions[i];

        if (init.flags != flags)
            continue;

        auto info = class_info{};
        auto vtable = false;

        for (auto const& inst : init.instructions)
        {
            if (inst.opcode == opcode::eval_field_variable_ref && text(init, inst) == "__vtable")
                vtable = true;

            // slots are bound root class first, so the last foreign one belongs to the direct base
            if (inst.opcode == opcode::get_function && text(init, inst) != init.name)
                info.base = text(init, inst);
        }

        if (!vtable || classes_.contains(init.name))
            continue;

        auto first = i;

        while (first > 0 && data_->functions[first - 1].space == init.name && !methods_.contains(&data_->functions[first - 1]) && data_->functions[first - 1].flags != flags)
            first--;

        // A class named like the script's namespace cannot be told from the functions around
        // it by name. A constructor that was written out, so not one of the two stock appends,
        // is taken as the start of the class then.
        if (init.space == init.name)
        {
            for (auto j = first; j + 2 < i; j++)
            {
                if (data_->functions[j].name == "__constructor")
                    first = j;
            }
        }

        info.init = &init;

        for (auto j = first; j < i; j++)
            info.methods.push_back(&data_->functions[j]);

        auto const res = classes_.emplace(init.name, std::move(info));
        order.push_back(&res.first->first);

        for (auto const* method : res.first->second.methods)
            methods_.emplace(method, &res.first->second);

        methods_.emplace(&init, &res.first->second);
    }

    // A field of self is written back as a member when nothing in the way stops it: assigning
    // to a member name never makes a local, so a name some method of the class or of a class
    // extending it uses for a local has to stay 'self.name' everywhere.
    auto blocked = std::unordered_map<std::string, std::unordered_set<std::string>>{};

    for (auto const& [name, info] : classes_)
    {
        for (auto const* method : info.methods)
        {
            if (method->instructions.empty() || method->instructions[0].opcode != opcode::safe_create_local_variables)
                continue;

            auto const frame = method->operands_of(method->instructions[0]);

            for (auto k = usize{ method->params } * 2; k < frame.size(); k += 2)
            {
                // the local counts against the class and every class it extends
                for (auto const* entry = &name; classes_.contains(*entry); entry = &classes_.at(*entry).base)
                    blocked[*entry].insert(std::get<std::string>(frame[k]));
            }
        }
    }

    // base before derived, a derived class only declares what it does not inherit
    auto done = std::unordered_set<std::string>{};

    auto const resolve = [&](auto const& self, std::string const& name) -> void {
        if (!done.insert(name).second)
            return;

        auto& info = classes_.at(name);

        if (classes_.contains(info.base))
        {
            self(self, info.base);
            info.members = classes_.at(info.base).members;
        }

        for (auto const* method : info.methods)
        {
            for (auto const& inst : method->instructions)
            {
                if (inst.opcode != opcode::eval_self_field_variable && inst.opcode != opcode::eval_self_field_variable_ref)
                    continue;

                auto const& field = text(*method, inst);

                if (blocked[name].contains(field) || !info.members.insert(field).second)
                    continue;

                info.vars.push_back(field);
            }
        }
    };

    for (auto const* name : order)
        resolve(resolve, *name);
}

auto decompiler::decompile_class(class_info& info) -> void
{
    auto const loc = at(info.init->index);

    // the generated function lives in the script's namespace, the class is declared there
    if (namespace_ != info.init->space)
    {
        namespace_ = info.init->space;
        program_->declarations.push_back(decl_namespace::make(loc, expr_identifier::make(loc, namespace_)));
    }

    auto body = decl_list::make(loc);

    for (auto const& name : info.vars)
        body->list.push_back(decl_variable::make(loc, expr_identifier::make(loc, name)));

    if (info.body != nullptr)
    {
        auto& list = info.body->list;

        // Stock appends the constructor and destructor a class does not write, in that order
        // and with nothing in them. Those are left for the compiler to append again.
        for (auto const* special : { "__destructor", "__constructor" })
        {
            if (list.empty())
                break;

            auto const& last = list.back()->as<decl_function>();

            if (last.name->value == special && last.params->list.empty() && last.body->block->list.empty() && last.flags == export_flags::export_none)
                list.pop_back();
        }

        for (auto& entry : list)
            body->list.push_back(std::move(entry));
    }

    program_->declarations.push_back(decl_class::make(loc, expr_identifier::make(loc, info.init->name), expr_identifier::make(loc, info.base), std::move(body)));
}

auto decompiler::decompile_function(function const& func) -> void
{
    auto const owner = methods_.find(&func);
    class_ = (owner != methods_.end()) ? owner->second : nullptr;

    // the vtable function is the compiler's to generate again, the class goes in its place
    if (class_ != nullptr && class_->init == &func)
        return decompile_class(*std::exchange(class_, nullptr));

    expr_labels_.clear();
    tern_labels_.clear();
    locals_.clear();
    params_.clear();
    vars_.clear();
    code_ = &func;
    tables_.clear();
    labels_.clear();

    // a label is named after the offset it stands for, the end of the function included
    for (auto id = u32{ 0 }; id < func.labels.size(); id++)
    {
        auto const at = func.labels[id];
        auto const offset = at < func.instructions.size() ? func.instructions[at].index : func.index + func.size;

        labels_.try_emplace(offset, std::format("loc_{:X}", offset));
    }
    in_waittill_ = false;
    retbool_ = true;
    locs_ = {};
    stack_ = {};

    auto loc = at(func.index);
    auto space = expr_identifier::make(loc, func.space);
    auto name = expr_identifier::make(loc, func.name);
    auto prms = expr_parameters::make(loc);
    auto body = stmt_comp::make(loc, stmt_list::make(loc));
    auto flags = static_cast<export_flags>(func.flags);
    func_ = decl_function::make(loc, std::move(space), std::move(name), std::move(prms), std::move(body), flags);

    for (auto const& inst : func.instructions)
    {
        decompile_instruction(inst, &inst == &func.instructions.back());
    }

    for (auto i = 0u; i < func.params; i++)
    {
        auto const& param = locals_.at(locals_.size() - 1 - i);

        if (syntax_ & syntax::refvarg)
        {
            auto const& type = params_.at(params_.size() - 1 - i);

            if (type == param_type::reference)
                func_->params->list.push_back(expr_reference::make(loc, expr_path::make(loc), expr_identifier::make(loc, param)));
            else if (type == param_type::vararg)
                func_->params->list.push_back(expr_ellipsis::make(loc));
            else
                func_->params->list.push_back(expr_identifier::make(loc, param));
        }
        else
        {
            func_->params->list.push_back(expr_identifier::make(loc, param));
        }
    }

    if (!stack_.empty())
    {
        throw error("stack isn't empty at function end");
    }

    auto& list = func_->body->block->list;
    locs_.end = std::format("loc_{:X}", list.back()->loc().begin.line + 1);

    // A devblock cannot hold another inside a function, apart from the one an assert brings
    // along. So a function that is one devblock from start to end and still has devblocks
    // inside was declared in '/# #/' itself: the outer one is the declaration's, not a statement.
    auto dev = false;

    if ((eng_->features & feature::size64) && class_ == nullptr && list.front()->is<stmt_jmp_dev>() && list.front()->as<stmt_jmp_dev>().value == list.back()->label())
    {
        auto const lone_assert = [&](usize i) {
            if (i + 2 >= list.size() || !list[i + 1]->is<stmt_expr>() || list[i + 2]->label() != list[i]->as<stmt_jmp_dev>().value)
                return false;

            auto const& value = *list[i + 1]->as<stmt_expr>().value;

            if (!value.is<expr_call>() || !value.as<expr_call>().value->is<expr_function>())
                return false;

            auto const& callee = value.as<expr_call>().value->as<expr_function>().name->value;
            return callee == "assert" || callee == "assertmsg";
        };

        for (auto i = usize{ 1 }; i < list.size() && !dev; i++)
            dev = list[i]->is<stmt_jmp_dev>() && !lone_assert(i);

        if (dev)
            list.erase(list.begin());
    }

    // where each switch breaks to: the statement after its table. Collected while the
    // function is still flat, before a block swallows the statement that carries the label.
    switch_ends_.clear();

    for (auto i = usize{ 0 }; i + 1 < list.size(); i++)
    {
        if (list[i]->is<stmt_jmp_endswitch>())
            switch_ends_.insert(list[i + 1]->label());
    }

    decompile_statements(*func_->body->block);

    if (!list.empty() && list.back()->is<stmt_return>())
    {
        if (list.back()->as<stmt_return>().value->is<expr_empty>())
            list.pop_back();
    }

    if (eng_->features & feature::size64)
        decompile_constants(func);

    process_function(*func_);

    if (dev)
    {
        auto& decls = program_->declarations;

        // dev functions that follow each other share one block
        if (!decls.empty() && decls.back()->is<decl_dev_end>())
            decls.pop_back();
        else
            decls.push_back(decl_dev_begin::make(loc));

        decls.push_back(std::move(func_));
        return decls.push_back(decl_dev_end::make(loc));
    }

    if (class_ == nullptr)
        return program_->declarations.push_back(std::move(func_));

    // the compiler puts the call to the base back: first thing in a constructor, last in a destructor
    auto const base_call = [&](stmt const& stm) {
        if (!stm.is<stmt_expr>() || !stm.as<stmt_expr>().value->is<expr_call>() || !stm.as<stmt_expr>().value->as<expr_call>().value->is<expr_function>())
            return false;

        auto const& call = stm.as<stmt_expr>().value->as<expr_call>().value->as<expr_function>();
        return !class_->base.empty() && call.path->value == class_->base && call.name->value == func.name && call.args->list.empty();
    };

    if (func.name == "__constructor" && !list.empty() && base_call(*list.front()))
        list.erase(list.begin());
    else if (func.name == "__destructor" && !list.empty() && base_call(*list.back()))
        list.pop_back();

    if (class_->body == nullptr)
        class_->body = decl_list::make(loc);

    class_->body->list.push_back(std::move(func_));
}

// Stock t7 gives a constant a slot in the frame and inlines every use of it, which leaves
// a local that no instruction touches. It is declared again at the spot that keeps the
// frame in its order. Its value is gone with the name, 'undefined' stands in for it.
auto decompiler::decompile_constants(function const& func) -> void
{
    auto used = std::unordered_set<std::string>{};

    for (auto const& inst : func.instructions)
    {
        switch (inst.opcode)
        {
            case opcode::eval_local_variable_cached:
            case opcode::eval_local_variable_ref_cached:
            case opcode::eval_local_array_ref_cached:
            case opcode::safe_set_waittill_variable_field_cached:
                used.insert(locals_.at(num(inst)));
                break;
            default:
                break;
        }
    }

    auto& body = *func_->body->block;
    auto const loc = func_->loc();

    // locals_ is newest first, so walking it backwards is the order the frame was laid out in
    auto const count = locals_.size() - func.params;

    for (auto i = usize{ 0 }; i < count; i++)
    {
        auto const& name = locals_[count - 1 - i];

        if (used.contains(name))
            continue;

        auto decl = stmt_expr::make(loc, expr_const::make(loc, expr_identifier::make(loc, name), expr_undefined::make(loc)));
        auto placed = false;

        // right before the statement that brings in the next local of the frame
        for (auto j = i + 1; j < count && !placed; j++)
        {
            if (!used.contains(locals_[count - 1 - j]))
                continue;

            if (auto const [list, index] = find_declaration(body, locals_[count - 1 - j]); list != nullptr)
            {
                list->list.insert(list->list.begin() + static_cast<std::ptrdiff_t>(index), std::move(decl));
                placed = true;
            }
        }

        // or, when it is the last one, right after the statement that brought in the one before
        for (auto j = i; j > 0 && !placed; j--)
        {
            if (auto const [list, index] = find_declaration(body, locals_[count - j]); list != nullptr)
            {
                list->list.insert(list->list.begin() + static_cast<std::ptrdiff_t>(index) + 1, std::move(decl));
                placed = true;
            }
        }

        if (!placed)
            body.list.insert(body.list.begin(), std::move(decl));
    }
}

// The statement that makes 'name' a local, as the list holding it and its index there. The
// compiler registers a local at the first statement that assigns it, walking in this order.
auto decompiler::find_declaration(stmt_list& list, std::string const& name) -> std::pair<stmt_list*, usize>
{
    auto const names = [&](expr const& exp) {
        auto const* base = &exp;

        // 'name[ i ] = x' and 'name.field = x' make a local of 'name' too
        while (base->is<expr_array>() || base->is<expr_field>())
            base = base->is<expr_array>() ? base->as<expr_array>().obj.get() : base->as<expr_field>().obj.get();

        return base->is<expr_identifier>() && base->as<expr_identifier>().value == name;
    };

    auto const declares = [&](auto const& self, stmt const& stm) -> bool {
        switch (stm.kind())
        {
            case node::stmt_expr:
            {
                auto const& value = *stm.as<stmt_expr>().value;

                if (value.is<expr_assign>())
                    return names(*value.as<expr_assign>().lvalue);

                if (value.is<expr_increment>())
                    return names(*value.as<expr_increment>().lvalue);

                if (value.is<expr_decrement>())
                    return names(*value.as<expr_decrement>().lvalue);

                return value.is<expr_const>() && value.as<expr_const>().lvalue->value == name;
            }
            case node::stmt_waittill:
                return std::ranges::any_of(stm.as<stmt_waittill>().args->list, [&](auto const& arg) { return names(*arg); });
            case node::stmt_foreach:
                return names(*stm.as<stmt_foreach>().key) || names(*stm.as<stmt_foreach>().value);
            case node::stmt_for:
                return self(self, *stm.as<stmt_for>().init);
            default:
                return false;
        }
    };

    // a body is either a block with a list of its own or one bare statement
    auto const inside = [&](stmt& stm, usize index) -> std::pair<stmt_list*, usize> {
        if (stm.is<stmt_comp>())
            return find_declaration(*stm.as<stmt_comp>().block, name);

        if (stm.is<stmt_list>())
            return find_declaration(stm.as<stmt_list>(), name);

        // a bare statement has no list, the statement it hangs off is the place then
        return { declares(declares, stm) ? &list : nullptr, index };
    };

    for (auto i = usize{ 0 }; i < list.list.size(); i++)
    {
        auto& entry = *list.list[i];

        if (declares(declares, entry))
            return { &list, i };

        auto bodies = std::vector<stmt*>{};

        switch (entry.kind())
        {
            case node::stmt_comp:
            case node::stmt_list:
                bodies = { &entry };
                break;
            case node::stmt_dev:
                bodies = { entry.as<stmt_dev>().block.get() };
                break;
            case node::stmt_if:
                bodies = { entry.as<stmt_if>().body.get() };
                break;
            case node::stmt_ifelse:
                bodies = { entry.as<stmt_ifelse>().stmt_if.get(), entry.as<stmt_ifelse>().stmt_else.get() };
                break;
            case node::stmt_while:
                bodies = { entry.as<stmt_while>().body.get() };
                break;
            case node::stmt_dowhile:
                bodies = { entry.as<stmt_dowhile>().body.get() };
                break;
            case node::stmt_for:
                bodies = { entry.as<stmt_for>().body.get(), entry.as<stmt_for>().iter.get() };
                break;
            case node::stmt_foreach:
                bodies = { entry.as<stmt_foreach>().body.get() };
                break;
            case node::stmt_switch:
                bodies = { entry.as<stmt_switch>().body.get() };
                break;
            case node::stmt_case:
                bodies = { entry.as<stmt_case>().body.get() };
                break;
            case node::stmt_default:
                bodies = { entry.as<stmt_default>().body.get() };
                break;
            default:
                break;
        }

        for (auto* body : bodies)
        {
            if (auto const found = inside(*body, i); found.first != nullptr)
                return found;
        }
    }

    return { nullptr, 0 };
}

auto decompiler::decompile_instruction(instruction const& inst, bool last) -> void
{
    decompile_expressions(inst);

    auto loc = at(inst.index);

    switch (inst.opcode)
    {
        case opcode::end:
        {
            retbool_ = !last ? false : retbool_;
            func_->body->block->list.push_back(stmt_return::make(loc, expr_empty::make(loc)));
            break;
        }
        case opcode::ret:
        {
            auto value = pop_stack_expr();
            retbool_ = !value->is_boolean() ? false : retbool_;
            func_->body->block->list.push_back(stmt_return::make(value->loc(), std::move(value)));
            break;
        }
        case opcode::get_zero:
        {
            stack_.push(expr_integer::make(loc, "0"));
            break;
        }
        case opcode::get_byte:
        case opcode::get_unsigned_short:
        {
            stack_.push(expr_integer::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::get_neg_byte:
        case opcode::get_neg_unsigned_short:
        {
            stack_.push(expr_integer::make(loc, std::format("-{}", num(inst))));
            break;
        }
        case opcode::get_integer:
        {
            // an animtree stands in front of the number when the number stands for one
            if (inst.count == 2)
            {
                auto found = false;

                for (auto i = program_->declarations.rbegin(); i != program_->declarations.rend(); i++)
                {
                    if ((*i)->is<decl_usingtree>())
                    {
                        found = (*i)->as<decl_usingtree>().name->value == str(inst);
                        break;
                    }
                }

                if (!found)
                {
                    auto dec = decl_usingtree::make(loc, expr_string::make(loc, str(inst)));
                    program_->declarations.push_back(std::move(dec));
                }

                stack_.push(expr_animtree::make(loc));
            }
            else
            {
                stack_.push(expr_integer::make(loc, std::format("{}", num(inst))));
            }
            break;
        }
        case opcode::get_float:
        {
            stack_.push(expr_float::make(loc, real(inst)));
            break;
        }
        case opcode::get_vector:
        {
            auto x = expr_float::make(loc, real(inst));
            auto y = expr_float::make(loc, real(inst, 1));
            auto z = expr_float::make(loc, real(inst, 2));
            stack_.push(expr_vector::make(loc, std::move(x), std::move(y), std::move(z)));
            break;
        }
        case opcode::get_string:
        {
            stack_.push(expr_string::make(loc, str(inst)));
            break;
        }
        case opcode::get_istring:
        {
            stack_.push(expr_istring::make(loc, str(inst)));
            break;
        }
        case opcode::get_undefined:
        case opcode::safe_dec_top:
        {
            stack_.push(expr_undefined::make(loc));
            break;
        }
        case opcode::empty_array:
        {
            stack_.push(expr_empty_array::make(loc));
            break;
        }
        case opcode::get_classes:
        case opcode::get_classes_object:
        {
            stack_.push(expr_classes::make(loc));
            break;
        }
        case opcode::get_world:
        case opcode::get_world_object:
        {
            stack_.push(expr_world::make(loc));
            break;
        }
        case opcode::get_level:
        case opcode::get_level_object:
        {
            stack_.push(expr_level::make(loc));
            break;
        }
        case opcode::get_anim:
        case opcode::get_anim_object:
        {
            stack_.push(expr_anim::make(loc));
            break;
        }
        case opcode::get_self:
        case opcode::get_self_object:
        {
            stack_.push(expr_self::make(loc));
            break;
        }
        case opcode::get_game:
        case opcode::get_game_ref:
        {
            stack_.push(expr_game::make(loc));
            break;
        }
        case opcode::get_animation:
        {
            auto found = false;
            auto space = ""s;

            for (auto i = program_->declarations.rbegin(); i != program_->declarations.rend(); i++)
            {
                if ((*i)->is<decl_usingtree>())
                {
                    found = (*i)->as<decl_usingtree>().name->value == str(inst);
                    space = (*i)->as<decl_usingtree>().name->value;
                    break;
                }
            }

            if (!found)
            {
                if (space.empty())
                {
                    auto dec = decl_usingtree::make(loc, expr_string::make(loc, str(inst)));
                    program_->declarations.push_back(std::move(dec));
                    stack_.push(expr_animation::make(loc, "", str(inst, 1)));
                }
                else
                {
                    stack_.push(expr_animation::make(loc, str(inst), str(inst, 1)));
                }
            }
            else if (space == str(inst))
            {
                stack_.push(expr_animation::make(loc, "", str(inst, 1)));
            }
            else
            {
                stack_.push(expr_animation::make(loc, str(inst), str(inst, 1)));
            }

            break;
        }
        case opcode::get_function:
        {
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));
            stack_.push(expr_reference::make(loc, std::move(path), std::move(name)));
            break;
        }
        case opcode::safe_create_local_variables:
        {
            if (syntax_ & syntax::refvarg)
            {
                for (auto i = usize{ 0 }; i < inst.count; i += 2)
                {
                    locals_.insert(locals_.begin(), str(inst, i));
                    params_.insert(params_.begin(), static_cast<param_type>(num(inst, i + 1)));
                }
            }
            else
            {
                for (auto i = usize{ 0 }; i < inst.count; i++)
                    locals_.insert(locals_.begin(), str(inst, i));
            }

            break;
        }
        case opcode::eval_local_variable_cached:
        {
            if (!eng_->fixup)
            {
                stack_.push(expr_identifier::make(loc, locals_.at(num(inst))));
                break;
            }
            else // fix old compiler bug
            {
                try
                {
                    stack_.push(expr_identifier::make(loc, locals_.at(num(inst))));
                }
                catch (const std::exception&)
                {
                    stack_.push(expr_identifier::make(loc, "broken_code!!"));
                }
                break;
            }
        }
        case opcode::eval_array:
        {
            auto obj = pop_stack_expr();
            auto key = pop_stack_expr();
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_local_array_ref_cached:
        {
            auto key = pop_stack_expr();
            auto obj = expr_identifier::make(loc, locals_.at(num(inst)));
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_array_ref:
        {
            auto obj = pop_stack_expr();
            auto key = pop_stack_expr();
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::clear_array:
        {
            auto obj = pop_stack_expr();
            auto key = pop_stack_expr();
            loc = key->loc();
            auto lvalue = expr_array::make(loc, std::move(obj), std::move(key));
            auto rvalue = expr_undefined::make(loc);
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::eval_field_variable:
        {
            auto obj = pop_stack_expr();
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(obj->loc(), std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_field_variable_ref:
        {
            auto obj = pop_stack_expr();
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(obj->loc(), std::move(obj), std::move(field)));
            break;
        }
        case opcode::clear_field_variable:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();
            auto name = expr_identifier::make(loc, str(inst));
            auto field = expr_field::make(loc, std::move(obj), std::move(name));
            auto undef = expr_undefined::make(loc);
            auto exp = expr_assign::make(loc, std::move(field), std::move(undef), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::safe_set_waittill_variable_field_cached:
        {
            stack_.push(expr_identifier::make(loc, locals_.at(num(inst))));
            break;
        }
        case opcode::clear_params:
        {
            if (in_waittill_)
            {
                auto args = expr_arguments::make(loc);
                auto arg = pop_stack_node();

                while (arg->kind() != node::stmt_waittill)
                {
                    args->list.push_back(node::as<expr>(std::move(arg)));
                    arg = pop_stack_node();
                }

                if (arg->kind() == node::stmt_waittill)
                {
                    std::ranges::reverse(args->list);
                    reinterpret_cast<stmt_waittill*>(arg.get())->args = std::move(args);
                    in_waittill_ = false;
                }

                func_->body->block->list.push_back(node::as<stmt>(std::move(arg)));
            }
            break;
        }
        case opcode::eval_local_variable_ref_cached:
        {
            stack_.push(expr_identifier::make(loc, locals_.at(num(inst))));
            break;
        }
        case opcode::set_variable_field:
        {
            auto lvalue = pop_stack_expr();
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::call_builtin:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::call_builtin_method:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::wait:
        {
            auto exp = pop_stack_expr();
            func_->body->block->list.push_back(stmt_wait::make(exp->loc(), std::move(exp)));
            break;
        }
        case opcode::waittill_frame_end:
        {
            func_->body->block->list.push_back(stmt_waittillframeend::make(loc));
            break;
        }
        case opcode::pre_script_call:
        {
            stack_.push(node_prescriptcall::make(loc));
            break;
        }
        case opcode::script_function_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_function_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_call::make(loc, expr_pointer::make(loc, std::move(func), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_method_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_method_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto obj = pop_stack_expr();
            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_pointer::make(loc, std::move(func), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_thread_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            loc = func->loc();

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_call::make(loc, expr_pointer::make(loc, std::move(func), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_method_thread_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, import_path(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_method_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_prescriptcall)
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_pointer::make(loc, std::move(func), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::dec_top:
        {
            if (stack_.top()->kind() != node::expr_new)
            {
                auto exp = pop_stack_expr();
                func_->body->block->list.push_back(stmt_expr::make(exp->loc(), std::move(exp)));
            }

            break;
        }
        case opcode::bool_not:
        {
            auto lvalue = pop_stack_expr();
            stack_.push(expr_not::make(lvalue->loc(), std::move(lvalue)));
            break;
        }
        case opcode::bool_complement:
        {
            auto lvalue = pop_stack_expr();

            // '~256' would be folded, see make_arithmetic
            if (lvalue->is<expr_integer>())
                lvalue = expr_paren::make(lvalue->loc(), std::move(lvalue));

            stack_.push(expr_complement::make(lvalue->loc(), std::move(lvalue)));
            break;
        }
        case opcode::jump_on_true:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();

            if (inst.index > resolve_label(target(inst)))
            {
                func_->body->block->list.push_back(stmt_jmp_cond::make(loc, std::move(lvalue), target(inst)));
            }
            else
            {
                auto test = expr_not::make(loc, std::move(lvalue));
                func_->body->block->list.push_back(stmt_jmp_cond::make(loc, std::move(test), target(inst)));
            }
            break;
        }
        case opcode::jump_on_false:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();

            if (inst.index > resolve_label(target(inst)))
            {
                auto test = expr_not::make(loc, std::move(lvalue));
                func_->body->block->list.push_back(stmt_jmp_cond::make(loc, std::move(test), target(inst)));
            }
            else
            {
                func_->body->block->list.push_back(stmt_jmp_cond::make(lvalue->loc(), std::move(lvalue), target(inst)));
            }
            break;
        }
        case opcode::jump_on_true_expr:
        {
            auto test = pop_stack_expr();
            stack_.push(stmt_jmp_true::make(test->loc(), std::move(test), target(inst)));
            expr_labels_.push_back(target(inst));
            break;
        }
        case opcode::jump_on_false_expr:
        {
            auto test = pop_stack_expr();
            stack_.push(stmt_jmp_false::make(test->loc(), std::move(test), target(inst)));
            expr_labels_.push_back(target(inst));
            break;
        }
        case opcode::jump:
        {
            func_->body->block->list.push_back(stmt_jmp::make(loc, target(inst)));
            if (!stack_.empty()) tern_labels_.push_back(target(inst));
            break;
        }
        case opcode::jump_back:
        {
            func_->body->block->list.push_back(stmt_jmp_back::make(loc, target(inst)));
            break;
        }
        case opcode::inc:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();
            auto exp = expr_increment::make(lvalue->loc(), std::move(lvalue), false);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::dec:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();
            auto exp = expr_decrement::make(loc, std::move(lvalue), false);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::bit_or:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::bwor));
            break;
        }
        case opcode::bit_xor:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::bwexor));
            break;
        }
        case opcode::bit_and:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::bwand));
            break;
        }
        case opcode::super_equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::seq));
            break;
        }
        case opcode::super_not_equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::sne));
            break;
        }
        case opcode::equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::eq));
            break;
        }
        case opcode::not_equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::ne));
            break;
        }
        case opcode::less:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::lt));
            break;
        }
        case opcode::greater:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::gt));
            break;
        }
        case opcode::less_equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::le));
            break;
        }
        case opcode::greater_equal:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::ge));
            break;
        }
        case opcode::shift_left:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::shl));
            break;
        }
        case opcode::shift_right:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::shr));
            break;
        }
        case opcode::plus:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::add));
            break;
        }
        case opcode::minus:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::sub));
            break;
        }
        case opcode::multiply:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::mul));
            break;
        }
        case opcode::divide:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::div));
            break;
        }
        case opcode::mod:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(make_arithmetic(std::move(lvalue), std::move(rvalue), expr_binary::op::mod));
            break;
        }
        case opcode::size:
        {
            auto lvalue = pop_stack_expr();
            stack_.push(expr_size::make(lvalue->loc(), std::move(lvalue)));
            break;
        }
        case opcode::waittillmatch:
        {
            auto args = expr_arguments::make(loc);
            auto obj = pop_stack_expr();
            auto event = pop_stack_expr();
            loc = event->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto arg = pop_stack_expr();
                loc = arg->loc();
                args->list.push_back(std::move(arg));
            }

            func_->body->block->list.push_back(stmt_waittillmatch::make(loc, std::move(obj), std::move(event), std::move(args)));
            break;
        }
        case opcode::waittill:
        {
            auto args = expr_arguments::make(loc);
            auto obj = pop_stack_expr();
            auto event = pop_stack_expr();
            stack_.push(stmt_waittill::make(event->loc(), std::move(obj), std::move(event), std::move(args)));
            in_waittill_ = true;
            break;
        }
        case opcode::notify:
        {
            auto args = expr_arguments::make(loc);
            auto obj = pop_stack_expr();
            auto event = pop_stack_expr();
            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != ((eng_->features & feature::size64) ? node::node_prescriptcall : node::node_voidcodepos))
            {
                args->list.push_back(node::as<expr>(std::move(var)));
                var = pop_stack_node();
                loc = var->loc();
            }

            func_->body->block->list.push_back(stmt_notify::make(loc, std::move(obj), std::move(event), std::move(args)));
            break;
        }
        case opcode::endon:
        {
            auto obj = pop_stack_expr();
            auto event = pop_stack_expr();
            func_->body->block->list.push_back(stmt_endon::make(event->loc(), std::move(obj), std::move(event)));
            break;
        }
        case opcode::void_codepos:
        {
            stack_.push(node_voidcodepos::make(loc));
            break;
        }
        case opcode::begin_switch:
        {
            auto test = pop_stack_expr();
            func_->body->block->list.push_back(stmt_jmp_switch::make(test->loc(), std::move(test), target(inst)));
            break;
        }
        case opcode::end_switch:
        {
            tables_.insert({ inst.index, &inst });
            func_->body->block->list.push_back(stmt_jmp_endswitch::make(loc));
            break;
        }
        case opcode::vector:
        {
            auto x = pop_stack_expr();
            auto y = pop_stack_expr();
            auto z = pop_stack_expr();

            // The compiler ships a vector of literals that share one magnitude as a unit vector.
            // One that is built in full all the same had a component it could not read as a
            // literal, a parenthesised one, and is printed with the parentheses back on.
            auto const literal = [](expr const& exp) { return exp.is<expr_integer>() || exp.is<expr_float>(); };

            if (literal(*x) && literal(*y) && literal(*z))
            {
                auto const value = [](expr const& exp) { return std::abs(std::stof(exp.is<expr_integer>() ? exp.as<expr_integer>().value : exp.as<expr_float>().value)); };
                auto const vx = value(*x), vy = value(*y), vz = value(*z);
                auto const scale = std::max({ vx, vy, vz });
                auto unit = (vx == 0.0f || vx == scale) && (vy == 0.0f || vy == scale) && (vz == 0.0f || vz == scale);

                if (eng_->features & feature::size64)
                    unit = unit && !(vx == 0.0f && vy != 0.0f && vz != 0.0f);
                else
                    unit = unit && (scale == 0.0f || scale == 1.0f);

                if (unit)
                {
                    if (vx != 0.0f || scale == 0.0f) x = expr_paren::make(x->loc(), std::move(x));
                    if (vy != 0.0f) y = expr_paren::make(y->loc(), std::move(y));
                    if (vz != 0.0f) z = expr_paren::make(z->loc(), std::move(z));
                }
            }

            stack_.push(expr_vector::make(z->loc(), std::move(x), std::move(y), std::move(z)));
            break;
        }
        case opcode::get_hash:
        {
            stack_.push(expr_hash::make(loc, str(inst)));
            break;
        }
        case opcode::real_wait:
        {
            auto exp = pop_stack_expr();
            func_->body->block->list.push_back(stmt_waitrealtime::make(exp->loc(), std::move(exp)));
            break;
        }
        case opcode::vector_constant:
        {
            auto flags = static_cast<std::uint8_t>(num(inst));
            auto x = expr_float::make(loc, (flags & 0x20) ? "1" : ((flags & 0x10) ? "-1" : "0"));
            auto y = expr_float::make(loc, (flags & 0x08) ? "1" : ((flags & 0x04) ? "-1" : "0"));
            auto z = expr_float::make(loc, (flags & 0x02) ? "1" : ((flags & 0x01) ? "-1" : "0"));
            stack_.push(expr_vector::make(loc, std::move(x), std::move(y), std::move(z)));
            break;
        }
        case opcode::is_defined:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_isdefined::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::vector_scale:
        {
            auto arg1 = pop_stack_expr();
            auto arg2 = pop_stack_expr();
            stack_.push(expr_vectorscale::make(arg2->loc(), std::move(arg1), std::move(arg2)));
            break;
        }
        case opcode::angles_to_up:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_anglestoup::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::angles_to_right:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_anglestoright::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::angles_to_forward:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_anglestoforward::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::angle_clamp180:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_angleclamp180::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::vector_to_angles:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_vectortoangles::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::abs:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_abs::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_time:
        {
            stack_.push(expr_gettime::make(loc));
            break;
        }
        case opcode::get_dvar:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvar::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_int:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarint::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_float:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarfloat::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_vector:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarvector::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_color_red:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarcolorred::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_color_green:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarcolorgreen::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_color_blue:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarcolorblue::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::get_dvar_color_alpha:
        {
            auto arg = pop_stack_expr();
            stack_.push(expr_getdvarcoloralpha::make(arg->loc(), std::move(arg)));
            break;
        }
        case opcode::first_array_key:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, "getfirstarraykey");
            auto var = pop_stack_expr();
            loc = var->loc();
            args->list.push_back(std::move(var));
            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::next_array_key:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, "getnextarraykey");
            auto var = pop_stack_expr();
            args->list.push_back(std::move(var));
            var = pop_stack_expr();
            loc = var->loc();
            args->list.push_back(std::move(var));
            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::eval_level_field_variable:
        case opcode::eval_level_field_variable_ref:
        {
            auto obj = expr_level::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_self_field_variable:
        case opcode::eval_self_field_variable_ref:
        {
            // a member of the class, unless a parameter of that name hides it here
            if (class_ != nullptr && class_->members.contains(str(inst)) && std::ranges::find(locals_, str(inst)) == locals_.end())
            {
                stack_.push(expr_identifier::make(loc, str(inst)));
                break;
            }

            auto obj = expr_self::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::devblock_begin:
        {
            func_->body->block->list.push_back(stmt_jmp_dev::make(loc, target(inst)));
            break;
        }
        case opcode::new_object:
        {
            stack_.push(expr_new::make(loc, expr_identifier::make(loc, str(inst))));
            break;
        }
        case opcode::script_function_call_class:
        {
            if (stack_.top()->kind() != node::expr_new || str(inst) != "__constructor")
            {
                auto args = expr_arguments::make(loc);
                auto obj = pop_stack_expr();
                auto var = pop_stack_node();
                loc = var->loc();

                while (var->kind() != node::node_prescriptcall)
                {
                    args->list.push_back(node::as<expr>(std::move(var)));
                    var = pop_stack_node();
                    loc = var->loc();
                }

                stack_.push(expr_call::make(loc, expr_member::make(loc, std::move(obj), expr_identifier::make(loc, str(inst)), std::move(args), call::mode::normal)));
            }
            break;
        }
        case opcode::script_thread_call_class:
        {
            if (stack_.top()->kind() != node::expr_new)
            {
                auto args = expr_arguments::make(loc);
                auto obj = pop_stack_expr();
                auto var = pop_stack_node();
                loc = var->loc();

                while (var->kind() != node::node_prescriptcall)
                {
                    args->list.push_back(node::as<expr>(std::move(var)));
                    var = pop_stack_node();
                    loc = var->loc();
                }

                stack_.push(expr_call::make(loc, expr_member::make(loc, std::move(obj), expr_identifier::make(loc, str(inst)), std::move(args), call::mode::thread)));
            }
            break;
        }
        case opcode::check_clear_params:
        case opcode::cast_field_object:
        case opcode::cast_bool:
            break;
        case opcode::create_local_variable:
        case opcode::remove_local_variables:
        case opcode::safe_set_variable_field_cached:
        case opcode::prof_begin:
        case opcode::prof_end:
        case opcode::nop:
        case opcode::abort:
        case opcode::object:
        case opcode::thread_object:
        case opcode::eval_local_variable:
        case opcode::eval_local_variable_ref:
        case opcode::devblock_end:
        case opcode::get_uintptr:
        case opcode::get_api_function:
        case opcode::eval_local_variable_cached_debug:
        case opcode::eval_local_variable_ref_cached_debug:
        default:
            throw error(std::format("unhandled opcode {}", opcode_name(inst.opcode)));
    }
}

// A call written without a namespace is imported under the script's own. The import flag
// is what tells it from one that spells the same namespace out, so the source keeps it.
auto decompiler::import_path(instruction const& inst) const -> std::string
{
    if ((syntax_ & syntax::namespaces) && inst.count > 3 && (num(inst, 3) & static_cast<u8>(import_flags::unscoped)))
        return {};

    return str(inst);
}

// The compilers fold arithmetic on two literals. Two literals that reach the bytecode
// unfolded were written in parentheses, '( 240 ) * ( 240 )', and are printed that way so
// compiling the source again leaves them unfolded too.
auto decompiler::make_arithmetic(expr::ptr lvalue, expr::ptr rvalue, expr_binary::op oper) -> expr::ptr
{
    auto const literal = [](expr const& exp) { return exp.is<expr_integer>() || exp.is<expr_float>(); };

    if (literal(*lvalue) && literal(*rvalue))
    {
        lvalue = expr_paren::make(lvalue->loc(), std::move(lvalue));
        rvalue = expr_paren::make(rvalue->loc(), std::move(rvalue));
    }

    auto const loc = lvalue->loc();
    return expr_binary::make(loc, std::move(lvalue), std::move(rvalue), oper);
}

// The operands of the function being read, each asked for as what its layout says it is.
auto decompiler::operand_at(instruction const& inst, usize at) const -> operand const&
{
    if (at >= inst.count)
        throw error(std::format("missing operand for {}", opcode_name(inst.opcode)));

    return code_->operands[inst.first + at];
}

auto decompiler::num(instruction const& inst, usize at) const -> i64
{
    return std::get<i64>(operand_at(inst, at));
}

auto decompiler::str(instruction const& inst, usize at) const -> std::string const&
{
    return std::get<std::string>(operand_at(inst, at));
}

// a float the way the printer writes one, 'whole' with no fraction when it has none
auto decompiler::real(instruction const& inst, usize at, bool whole) const -> std::string
{
    return utils::string::float_string(std::get<f32>(operand_at(inst, at)), whole);
}

auto decompiler::target(instruction const& inst, usize at) const -> std::string
{
    return label_name(std::get<label>(operand_at(inst, at)));
}

// The nodes a jump becomes know their target by name: 'loc_' and the offset of the
// instruction the label stands before, or of the end of the function.
auto decompiler::label_name(label target) const -> std::string
{
    auto const at = target.id < code_->labels.size() ? code_->labels[target.id] : u32{ 0 };

    return std::format("loc_{:X}", at < code_->instructions.size() ? code_->instructions[at].index : code_->index + code_->size);
}

auto decompiler::decompile_expressions(instruction const& inst) -> void
{
    auto const itr = labels_.find(inst.index);

    if (itr == labels_.end())
        return;

    for (auto const& exp : expr_labels_)
    {
        if (exp == itr->second)
        {
            auto rvalue = pop_stack_expr();
            auto jump = pop_stack_node();
            auto loc = jump->loc();

            if (jump->kind() == node::stmt_jmp_true)
            {
                auto lvalue = std::move(reinterpret_cast<stmt_jmp_true*>(jump.get())->test);
                stack_.push(expr_binary::make(loc, std::move(lvalue), std::move(rvalue), expr_binary::op::bool_or));
            }
            else if (jump->kind() == node::stmt_jmp_false)
            {
                auto lvalue = std::move(reinterpret_cast<stmt_jmp_false*>(jump.get())->test);
                stack_.push(expr_binary::make(loc, std::move(lvalue), std::move(rvalue), expr_binary::op::bool_and));
            }
            else
            {
                throw error("invalid conditional expression");
            }
        }
    }

    for (auto const& tern : tern_labels_)
    {
        if (tern == itr->second)
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();

            func_->body->block->list.pop_back();
            auto stm = std::move(func_->body->block->list.back());
            func_->body->block->list.pop_back();

            if (stm->is<stmt_jmp_cond>())
            {
                auto loc = stm->as<stmt_jmp_cond>().loc();
                stack_.push(expr_ternary::make(loc, std::move(stm->as<stmt_jmp_cond>().test), std::move(lvalue), std::move(rvalue)));
            }
            else
            {
                throw error("invalid ternary expression");
            }
        }
    }
}

auto decompiler::decompile_statements(stmt_list& stm) -> void
{
    decompile_infinites(stm);
    decompile_loops(stm);
    decompile_switches(stm);
    decompile_ifelses(stm);
    decompile_aborts(stm);
    decompile_devblocks(stm);
}

auto decompiler::decompile_infinites(stmt_list& stm) -> void
{
    if (stm.list.empty())
        return;

    for (auto i = static_cast<i32>(stm.list.size() - 1); i > 0; i--)
    {
        if (stm.list.at(i)->is<stmt_jmp>())
        {
            if (stm.list.at(i)->loc().begin.line < std::stol(stm.list.at(i)->as<stmt_jmp>().value.substr(4), nullptr, 16))
                continue;

            if (stm.list.at(i)->as<stmt_jmp>().value == locs_.cnt)
                continue;

            auto break_loc = last_location_index(stm, i) ? locs_.end : stm.list.at(i + 1)->label();
            auto start = find_location_index(stm, stm.list.at(i)->as<stmt_jmp>().value);

            if (stm.list.at(i - 1)->is<stmt_jmp_cond>() && stm.list.at(i - 1)->as<stmt_jmp_cond>().value == break_loc)
            {
                continue;
            }
            else if (!stm.list.at(start)->is<stmt_jmp_cond>())
            {
                decompile_inf(stm, start, i);
                i = static_cast<i32>(stm.list.size());
            }
            else if (stm.list.at(start)->as<stmt_jmp_cond>().value != break_loc)
            {
                decompile_inf(stm, start, i);
                i = static_cast<i32>(stm.list.size());
            }
            else if (stm.list.at(start)->as<stmt_jmp_cond>().value == break_loc)
            {
                decompile_loop(stm, start, i);
                i = static_cast<i32>(stm.list.size());
            }
        }
    }
}

auto decompiler::decompile_loops(stmt_list& stm) -> void
{
    for (auto i = 0u; i < stm.list.size(); i++)
    {
        auto& entry = stm.list.at(i);

        if (entry->is<stmt_jmp_cond>())
        {
            auto j = find_location_index(stm, entry->as<stmt_jmp_cond>().value);

            if (j < i)
            {
                decompile_dowhile(stm, j, i);
                i = 0;
                continue;
            }

            j -= 1;

            if (stm.list.at(j)->is<stmt_jmp>())
            {
                if (stm.list.at(j)->loc().begin.line < std::stol(stm.list.at(j)->as<stmt_jmp>().value.substr(4), nullptr, 16))
                    continue;

                if (stm.list.at(i)->loc().label() == stm.list.at(j)->as<stmt_jmp>().value)
                {
                    decompile_loop(stm, i, j);
                    i = 0;
                }
            }
        }
    }
}

auto decompiler::decompile_switches(stmt_list& stm) -> void
{
    for (auto i = 0u; i < stm.list.size(); i++)
    {
        if (stm.list[i]->is<stmt_jmp_switch>())
        {
            auto end = find_location_index(stm, stm.list[i]->as<stmt_jmp_switch>().value);
            decompile_switch(stm, i, end);
        }
    }
}

auto decompiler::decompile_ifelses(stmt_list& stm) -> void
{
    for (auto i = 0u; i < stm.list.size(); i++)
    {
        const auto& entry = stm.list.at(i);

        if (entry->is<stmt_jmp_cond>())
        {
            auto j = find_location_index(stm, entry->as<stmt_jmp_cond>().value) - 1;

            if (stm.list.at(j)->is<stmt_jmp>())
            {
                // if block is a loop check break, continue
                if (stm.list.at(j)->as<stmt_jmp>().value == locs_.cnt)
                {
                    // if its a while, continue jumps back
                    if (stm.list.at(j)->loc().begin.line > std::stol(stm.list.at(j)->as<stmt_jmp>().value.substr(4), nullptr, 16))
                    {
                        decompile_if(stm, i, j);
                    }
                    // a dowhile, for or foreach, check for if/else or if/continue
                    else if (j - i > 1 && stm.list.at(j - 1)->is<stmt_return>())
                    {
                        // block ends with a return, so jump belows to if/else
                        decompile_ifelse(stm, i, j);
                    }
                    else if (j - i > 1 && stm.list.at(j - 1)->is<stmt_jmp>())
                    {
                        if (stm.list.at(j - 1)->as<stmt_jmp>().value == locs_.brk)
                        {
                            // block ends with a break, so jump belows to if/else
                            decompile_ifelse(stm, i, j);
                        }
                        else if (stm.list.at(j - 1)->as<stmt_jmp>().value == locs_.cnt)
                        {
                            // block ends with a continue, so jump belows to if/else
                            decompile_ifelse(stm, i, j);
                        }
                        else
                        {
                            // jump belows to if/continue
                            decompile_if(stm, i, j);
                        }
                    }
                    else
                    {
                        decompile_if(stm, i, j);
                    }
                }
                else if (stm.list.at(j)->as<stmt_jmp>().value == locs_.brk)
                {
                    decompile_if(stm, i, j);
                }
                else if (stm.list.at(j)->as<stmt_jmp>().value == locs_.end)
                {
                    if (find_location_reference(stm, i + 1, j, entry->as<stmt_jmp_cond>().value))
                        decompile_if(stm, i, j);
                    else
                        decompile_ifelse(stm, i, j);
                }
                else if (stm.list.at(j)->as<stmt_jmp>().value == entry->as<stmt_jmp_cond>().value)
                {
                    if (find_location_reference(stm, i + 1, j, entry->as<stmt_jmp_cond>().value))
                        decompile_if(stm, i, j);
                    else
                        decompile_ifelse(stm, i, j);
                }
                else
                {
                    // fix treyarch compiler bug: breaks outside loops or switches
                    auto out_of_scope = stm.list.at(stm.list.size() - 1)->loc().begin.line < std::stol(stm.list.at(j)->as<stmt_jmp>().value.substr(4), nullptr, 16);

                    // an else is entered by its own test alone: when a nested test skips
                    // to the same place, the jump that ends the block is a stray break
                    if ((locs_.brk.empty() && out_of_scope) || find_location_reference(stm, i + 1, j, entry->as<stmt_jmp_cond>().value))
                        decompile_if(stm, i, j);
                    else
                        decompile_ifelse(stm, i, j);

                    // decompile_ifelse(stm, i, j);
                }
            }
            else
            {
                decompile_if(stm, i, j);
            }
        }
    }
}

auto decompiler::decompile_aborts(stmt_list& stm) -> void
{
    for (auto i = static_cast<std::make_signed_t<std::size_t>>(stm.list.size() - 1); i >= 0; i--)
    {
        if (stm.list[i]->is<stmt_jmp>())
        {
            auto const loc = stm.list[i]->loc();
            auto const jmp = stm.list[i]->as<stmt_jmp>().value;

            if (jmp == locs_.brk)
            {
                stm.list.erase(stm.list.begin() + i);
                stm.list.insert(stm.list.begin() + i, stmt_break::make(loc));
            }
            else if (jmp == locs_.cnt)
            {
                stm.list.erase(stm.list.begin() + i);
                stm.list.insert(stm.list.begin() + i, stmt_continue::make(loc));
            }
            else
            {
                // fix treyarch compiler bug: breaks outside loops or switches
                if (locs_.brk.empty())
                {
                    stm.list.erase(stm.list.begin() + i);
                    stm.list.insert(stm.list.begin() + i, stmt_break::make(loc));
                }
                // fix treyarch compiler bug: nested switch break locs are not preserved. A
                // break of the enclosing loop or switch lands on the end of a switch nested
                // further down, which by now can sit inside a block of its own.
                else if (jmp != locs_.end && switch_ends_.contains(jmp))
                {
                    stm.list.erase(stm.list.begin() + i);
                    stm.list.insert(stm.list.begin() + i, stmt_break::make(loc));
                    continue;
                }
                else if (jmp != locs_.end && stm.list.at(find_location_index(stm, jmp))->is<stmt_break>())
                {
                    stm.list.erase(stm.list.begin() + i);
                    stm.list.insert(stm.list.begin() + i, stmt_break::make(loc));
                    continue;
                }
                else if (locs_.is_switch && stm.list.at(stm.list.size() - 1)->is<stmt_switch>())
                {
                    stm.list.erase(stm.list.begin() + i);
                    stm.list.insert(stm.list.begin() + i, stmt_break::make(loc));
                    continue;
                }

                std::cout << "WARNING: unresolved jump to '" + jmp + "', maybe incomplete for loop\n";
            }
        }
    }
}

auto decompiler::decompile_devblocks(stmt_list& stm) -> void
{
    for (auto i = 0u; i < stm.list.size(); i++)
    {
        if (stm.list.at(i)->is<stmt_jmp_dev>())
        {
            if (locs_.is_dev)
            {
                stm.list.erase(stm.list.begin() + i--);
                continue;
            }

            // an assert brings a devblock of its own, two that end together are '/# assert( x ); #/'
            auto doubled = false;

            if (i + 1 < stm.list.size())
            {
                if (stm.list.at(i + 1)->is<stmt_jmp_dev>() && stm.list.at(i + 1)->as<stmt_jmp_dev>().value == stm.list.at(i)->as<stmt_jmp_dev>().value)
                {
                    stm.list.erase(stm.list.begin() + i + 1);
                    doubled = true;
                }
            }

            auto loc = stm.list.at(i)->loc();
            auto end = find_location_index(stm, stm.list.at(i)->as<stmt_jmp_dev>().value);

            auto save = locs_;
            locs_.end = stm.list.at(i)->as<stmt_jmp_dev>().value;
            locs_.is_dev = true;

            stm.list.erase(stm.list.begin() + i);
            end -= 1;

            auto list_stmt = stmt_list::make(loc);

            for (auto j = i; j < end; j++)
            {
                list_stmt->list.push_back(std::move(stm.list[i]));
                stm.list.erase(stm.list.begin() + i);
            }

            decompile_statements(*list_stmt);
            locs_ = save;

            if (!doubled && list_stmt->list.size() == 1 && list_stmt->list.at(0)->is<stmt_expr>())
            {
                const auto& st = list_stmt->list.at(0);

                if (st->as<stmt_expr>().value->is<expr_call>() && st->as<stmt_expr>().value->as<expr_call>().value->is<expr_function>())
                {
                    auto func = st->as<stmt_expr>().value->as<expr_call>().value->as<expr_function>().name->value;

                    if (func == "assert" || func == "assertmsg")
                    {
                        stm.list.insert(stm.list.begin() + i, std::move(list_stmt->list.at(0)));
                        continue;
                    }
                }
            }

            auto new_stmt = stmt_dev::make(loc, std::move(list_stmt));
            stm.list.insert(stm.list.begin() + i, std::move(new_stmt));
        }
    }
}

auto decompiler::decompile_if(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[begin]->as<stmt_jmp_cond>().value;

    auto loc = stm.list[begin]->loc();
    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);

    stm.list.erase(stm.list.begin() + begin);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_if::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_ifelse(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[end]->label();

    auto loc = stm.list[begin]->loc();
    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);

    stm.list.erase(stm.list.begin() + begin);
    end--;

    auto body_if = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body_if->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body_if);
    locs_ = save;

    auto end_loc = stm.list[begin]->as<stmt_jmp>().value;

    stm.list.erase(stm.list.begin() + begin);

    end = find_location_index(stm, end_loc);

    save = locs_;
    locs_.end = end_loc;

    auto body_else = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body_else->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body_else);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_ifelse::make(loc, std::move(test), stmt_comp::make(loc, std::move(body_if)), stmt_comp::make(loc, std::move(body_else))));
}

auto decompiler::decompile_inf(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.brk = last_location_index(stm, end) ? locs_.end : stm.list[end + 1]->label();
    locs_.end = stm.list[end]->label();
    locs_.cnt = stm.list[eng_->fixup ? begin : end]->label(); // fix old compiler bug

    auto loc = stm.list[begin]->loc();

    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_for::make(loc, stmt_empty::make(loc), expr_empty::make(loc), stmt_empty::make(loc), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_loop(stmt_list& stm, usize begin, usize end) -> void
{
    if (syntax_ & syntax::foreach_line && (begin + 2 < end))
    {
        auto& last = stm.list.at(begin + 2);

        if (last->is<stmt_expr>())
        {
            if (last->as<stmt_expr>().value->is<expr_assign>())
            {
                auto& val = last->as<stmt_expr>().value->as<expr_assign>().rvalue;

                if (val->is<expr_call>() && val->as<expr_call>().value->is<expr_function>())
                {
                    if (utils::string::to_lower(val->as<expr_call>().value->as<expr_function>().name->value) == "getnextarraykey")
                    {
                        auto ref = stm.list.at(begin)->label();

                        if (!find_location_reference(stm, 0, begin, ref))
                        {
                            decompile_foreach(stm, begin, end);
                            return;
                        }
                    }
                }
            }
        }
    }

    auto& last = stm.list.at(end - 1);

    if (last->is<stmt_expr>())
    {
        if (last->as<stmt_expr>().value->is<expr_assign>())
        {
            auto& val = last->as<stmt_expr>().value->as<expr_assign>().rvalue;

            if (val->is<expr_call>() && val->as<expr_call>().value->is<expr_function>())
            {
                if (utils::string::to_lower(val->as<expr_call>().value->as<expr_function>().name->value) == "getnextarraykey")
                {
                    auto ref = stm.list.at(begin)->label();

                    if (!find_location_reference(stm, 0, begin, ref))
                    {
                        decompile_foreach(stm, begin, end);
                        return;
                    }
                }
            }
        }

        if (begin > 0 && stm.list.at(begin - 1)->is<stmt_expr>()) // while at func start
        {
            if (stm.list.at(begin - 1)->as<stmt_expr>().value->is_assign())
            {
                if (!lvalues_match(stm.list.at(begin - 1)->as<stmt_expr>(), last->as<stmt_expr>()))
                {
                    decompile_while(stm, begin, end);
                    return;
                }

                auto ref1 = stm.list.at(end)->label();
                auto ref2 = stm.list.at(begin)->label();

                if (find_location_reference(stm, begin, end, ref1))
                {
                    // jump is referenced, not post-expr
                    decompile_while(stm, begin, end);
                    return;
                }
                else if (find_location_reference(stm, begin, end, ref2))
                {
                    // continue is at begin, not post-expr
                    decompile_while(stm, begin, end);
                    return;
                }
                else if (find_location_reference(stm, 0, begin, ref2))
                {
                    // begin is at condition, not pre-expr
                    decompile_while(stm, begin, end);
                    return;
                }
                else
                {
                    decompile_for(stm, begin, end);
                    return;
                }
            }
        }
    }

    decompile_while(stm, begin, end);
}

auto decompiler::decompile_while(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[end]->label();
    locs_.cnt = stm.list[begin]->label();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    auto loc = stm.list[begin]->loc();
    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);

    end--;
    stm.list.erase(stm.list.begin() + begin);
    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_while::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_dowhile(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[end]->label();
    locs_.cnt = stm.list[end]->label();
    locs_.brk = last_location_index(stm, end) ? save.end : stm.list[end + 1]->label();

    auto test = std::move(stm.list[end]->as<stmt_jmp_cond>().test);
    auto loc = stm.list[begin]->loc();
    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_dowhile::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_for(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[end - 1]->label();
    locs_.cnt = stm.list[end - 1]->label();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    begin--;
    auto loc = stm.list[begin]->loc();
    auto init = std::move(stm.list[begin]);
    stm.list.erase(stm.list.begin() + begin);

    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);
    stm.list.erase(stm.list.begin() + begin);

    end -= 3;
    auto iter = std::move(stm.list[end]);
    stm.list.erase(stm.list.begin() + end);
    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_for::make(loc, std::move(init), std::move(test), std::move(iter), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_foreach(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.end = stm.list[end - 1]->label();
    locs_.cnt = stm.list[end - 1]->label();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    begin -= 2;

    auto loc = stm.list[begin]->loc();
    auto container = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().rvalue);
    auto array = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);

    auto key = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);
    stm.list.erase(stm.list.begin() + begin);

    auto value = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);

    end -= (syntax_ & syntax::foreach_line) ? 6 : 5;

    if (syntax_ & syntax::foreach_line)
        stm.list.erase(stm.list.begin() + begin);

    stm.list.erase(stm.list.begin() + end);
    stm.list.erase(stm.list.begin() + end);

    auto use_key = !key->as<expr_identifier>().value.starts_with("_k");

    if ((syntax_ & syntax::foreach_line) && key->as<expr_identifier>().value.starts_with("_id_"))
        use_key = false;

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_foreach::make(loc, std::move(container), std::move(value), expr_empty::make(loc), std::move(array), std::move(key), stmt_comp::make(loc, std::move(body)), use_key));
}

auto decompiler::decompile_switch(stmt_list& stm, usize begin, usize end) -> void
{
    // per case its value, nothing for the default, then the label
    auto const table = code_->operands_of(*tables_.at(static_cast<u32>(stm.list[end]->loc().begin.line)));
    auto const count = table.size() / 2;

    for (auto i = usize{ 0 }; i < count; i++)
    {
        auto const& value = table[i * 2];
        auto pos = find_location_index(stm, label_name(std::get<label>(table[i * 2 + 1])));
        auto loc = stm.list[pos]->loc();

        while (stm.list[pos]->is<stmt_case>())
            pos++;

        if (std::holds_alternative<std::monostate>(value))
        {
            stm.list.insert(stm.list.begin() + pos, stmt_default::make(loc, stmt_list::make(loc)));
            continue;
        }

        auto exp = std::holds_alternative<i64>(value) ? expr::ptr{ expr_integer::make(loc, std::format("{}", std::get<i64>(value))) } : expr::ptr{ expr_string::make(loc, std::get<std::string>(value)) };

        stm.list.insert(stm.list.begin() + pos, stmt_case::make(loc, std::move(exp), stmt_list::make(loc)));
    }

    end += count;

    auto save = locs_;
    locs_.brk = last_location_index(stm, end) ? locs_.end : stm.list[end + 1]->label();
    locs_.end = stm.list[begin]->as<stmt_jmp_switch>().value;
    locs_.is_switch = true;

    auto loc = stm.list[begin]->loc();
    auto test = std::move(stm.list[begin]->as<stmt_jmp_switch>().test);

    end--;
    stm.list.erase(stm.list.begin() + begin);
    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;

    auto temp = stmt::ptr{ stmt_empty::make(location{}) };

    for (auto i = 0u; i < body->list.size();)
    {
        if (body->list[i]->is<stmt_case>() || body->list[i]->is<stmt_default>())
        {
            if (!temp->is<stmt_empty>())
            {
                body->list.insert(body->list.begin() + i, std::move(temp));
                i++;
            }

            temp = std::move(body->list[i]);
            body->list.erase(body->list.begin() + i);
        }
        else
        {
            if (temp->is<stmt_case>())
            {
                temp->as<stmt_case>().body->list.push_back(std::move(body->list[i]));
                body->list.erase(body->list.begin() + i);
            }
            else if (temp->is<stmt_default>())
            {
                temp->as<stmt_default>().body->list.push_back(std::move(body->list[i]));
                body->list.erase(body->list.begin() + i);
            }
            else
            {
                throw error("missing case or default before stmt inside a switch");
            }
        }
    }

    if (!temp->is<stmt_empty>())
    {
        body->list.push_back(std::move(temp));
    }

    stm.list.insert(stm.list.begin() + begin, stmt_switch::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::find_location_reference(stmt_list const& stm, usize begin, usize end, std::string const& loc) -> bool
{
    for (auto i = begin; i < end; i++)
    {
        auto const& entry = stm.list.at(i);

        if (entry->is<stmt_jmp_cond>() && entry->as<stmt_jmp_cond>().value == loc)
        {
            return true;
        }
        else if (entry->is<stmt_jmp>() && entry->as<stmt_jmp>().value == loc)
        {
            return true;
        }
        else if (entry->is<stmt_jmp_dev>() && entry->as<stmt_jmp_dev>().value == loc)
        {
            return true;
        }
    }

    return false;
}

auto decompiler::find_location_index(stmt_list const& stm, std::string const& loc) const -> usize
{
    auto index = 0u;

    if (loc == locs_.end)
        return stm.list.size();

    for (auto const& entry : stm.list)
    {
        if (entry->label() == loc)
            return index;

        index++;
    }

    throw error(std::format("location '{}' not found", loc));
}

auto decompiler::last_location_index(stmt_list const& stm, usize index) -> bool
{
    return (index == stm.list.size() - 1);
}

auto decompiler::lvalues_match(stmt_expr const& stm1, stmt_expr const& stm2) -> bool
{
    expr* lvalue1{};
    expr* lvalue2{};

    switch (stm1.value->kind())
    {
        case node::expr_increment:
            lvalue1 = stm1.value->as<expr_increment>().lvalue.get();
            break;
        case node::expr_decrement:
            lvalue1 = stm1.value->as<expr_decrement>().lvalue.get();
            break;
        case node::expr_assign:
            lvalue1 = stm1.value->as<expr_assign>().lvalue.get();
            break;
        default:
            break;
    }

    switch (stm2.value->kind())
    {
        case node::expr_increment:
            lvalue2 = stm2.value->as<expr_increment>().lvalue.get();
            break;
        case node::expr_decrement:
            lvalue2 = stm2.value->as<expr_decrement>().lvalue.get();
            break;
        case node::expr_assign:
            lvalue2 = stm2.value->as<expr_assign>().lvalue.get();
            break;
        default:
            break;
    }

    return lvalue1 && lvalue2 && *lvalue1 == *lvalue2;
}

auto decompiler::resolve_label(std::string const& name) const -> usize
{
    for (auto const& entry : labels_)
    {
        if (entry.second == name)
        {
            return entry.first;
        }
    }

    throw error(std::format("couldn't resolve label address of '{}'", name));
}

auto decompiler::process_function(decl_function& func) -> void
{
    process_stmt_comp(*func.body);
    process_expr_parameters(*func.params);

    // a method takes its namespace from the class it is declared in
    if ((syntax_ & syntax::namespaces) && class_ == nullptr)
    {
        if (namespace_ != func.space->value)
        {
            namespace_ = func.space->value;
            program_->declarations.push_back(decl_namespace::make(func.loc(), expr_identifier::make(func.loc(), func.space->value)));
        }
    }

    func.space->value = {};
}

auto decompiler::process_stmt(stmt& stm) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            process_stmt_list(stm.as<stmt_list>());
            break;
        case node::stmt_comp:
            process_stmt_comp(stm.as<stmt_comp>());
            break;
        case node::stmt_dev:
            process_stmt_dev(stm.as<stmt_dev>());
            break;
        case node::stmt_expr:
            process_stmt_expr(stm.as<stmt_expr>());
            break;
        case node::stmt_endon:
            process_stmt_endon(stm.as<stmt_endon>());
            break;
        case node::stmt_notify:
            process_stmt_notify(stm.as<stmt_notify>());
            break;
        case node::stmt_wait:
            process_stmt_wait(stm.as<stmt_wait>());
            break;
        case node::stmt_waitrealtime:
            process_stmt_waitrealtime(stm.as<stmt_waitrealtime>());
            break;
        case node::stmt_waittill:
            process_stmt_waittill(stm.as<stmt_waittill>());
            break;
        case node::stmt_waittillmatch:
            process_stmt_waittillmatch(stm.as<stmt_waittillmatch>());
            break;
        case node::stmt_if:
            process_stmt_if(stm.as<stmt_if>());
            break;
        case node::stmt_ifelse:
            process_stmt_ifelse(stm.as<stmt_ifelse>());
            break;
        case node::stmt_while:
            process_stmt_while(stm.as<stmt_while>());
            break;
        case node::stmt_dowhile:
            process_stmt_dowhile(stm.as<stmt_dowhile>());
            break;
        case node::stmt_for:
            process_stmt_for(stm.as<stmt_for>());
            break;
        case node::stmt_foreach:
            process_stmt_foreach(stm.as<stmt_foreach>());
            break;
        case node::stmt_switch:
            process_stmt_switch(stm.as<stmt_switch>());
            break;
        case node::stmt_return:
            process_stmt_return(stm.as<stmt_return>());
            break;
        default:
            break;
    }
}

auto decompiler::process_stmt_list(stmt_list& stm) -> void
{
    for (auto& entry : stm.list)
    {
        process_stmt(*entry);
    }
}

auto decompiler::process_stmt_comp(stmt_comp& stm) -> void
{
    process_stmt_list(*stm.block);
}

auto decompiler::process_stmt_dev(stmt_dev& stm) -> void
{
    process_stmt_list(*stm.block);
}

auto decompiler::process_stmt_expr(stmt_expr& stm) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            process_expr_increment(stm.value->as<expr_increment>());
            break;
        case node::expr_decrement:
            process_expr_decrement(stm.value->as<expr_decrement>());
            break;
        case node::expr_assign:
            process_expr_assign(*reinterpret_cast<expr_assign::ptr*>(&stm.value));
            break;
        case node::expr_call:
            process_expr_call(stm.value->as<expr_call>());
            break;
        case node::expr_method:
            process_expr_method(stm.value->as<expr_method>());
            break;
        default:
            break;
    }
}

auto decompiler::process_stmt_endon(stmt_endon& stm) -> void
{
    process_expr(stm.event);
    process_expr(stm.obj);
}

void decompiler::process_stmt_notify(stmt_notify& stm)
{
    process_expr_arguments(*stm.args);
    process_expr(stm.event);
    process_expr(stm.obj);
}

auto decompiler::process_stmt_wait(stmt_wait& stm) -> void
{
    process_expr(stm.time);
}

auto decompiler::process_stmt_waitrealtime(stmt_waitrealtime& stm) -> void
{
    process_expr(stm.time);
}

auto decompiler::process_stmt_waittill(stmt_waittill& stm) -> void
{
    process_expr(stm.event);
    process_expr(stm.obj);

    for (auto& entry : stm.args->list)
    {
        process_expr(entry);
    }
}

auto decompiler::process_stmt_waittillmatch(stmt_waittillmatch& stm) -> void
{
    process_expr_arguments(*stm.args);
    process_expr(stm.event);
    process_expr(stm.obj);
}

auto decompiler::process_stmt_if(stmt_if& stm) -> void
{
    process_expr(stm.test);

    process_stmt(*stm.body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_ifelse(stmt_ifelse& stm) -> void
{
    process_expr(stm.test);
    process_stmt(*stm.stmt_if);
    process_stmt(*stm.stmt_else);

    if (stm.stmt_if->as<stmt_comp>().block->list.size() == 1 && !stm.stmt_if->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.stmt_if = std::move(stm.stmt_if->as<stmt_comp>().block->list.back());
    }

    if (stm.stmt_else->as<stmt_comp>().block->list.size() == 1 && !stm.stmt_else->as<stmt_comp>().block->list[0]->is_special_stmt_dev_noif(true))
    {
        stm.stmt_else = std::move(stm.stmt_else->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_while(stmt_while& stm) -> void
{
    if (stm.test->is<expr_integer>() && stm.test->as<expr_integer>().value == "1")
    {
        stm.test = expr_true::make(stm.test->loc());
    }

    process_expr(stm.test);
    process_stmt(*stm.body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_dowhile(stmt_dowhile& stm) -> void
{
    if (stm.test->is<expr_integer>() && stm.test->as<expr_integer>().value == "1")
    {
        stm.test = expr_true::make(stm.test->loc());
    }

    process_expr(stm.test);
    process_stmt(*stm.body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_for(stmt_for& stm) -> void
{
    process_stmt(*stm.init);
    process_expr(stm.test);
    process_stmt(*stm.body);
    process_stmt(*stm.iter);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_foreach(stmt_foreach& stm) -> void
{
    process_expr(stm.container);
    process_expr(stm.array);
    process_expr(stm.key);
    process_expr(stm.value);

    if ((syntax_ & syntax::foreach_line) && !stm.use_key)
        vars_.insert(stm.key->as<expr_identifier>().value);

    process_stmt(*stm.body);

    if ((syntax_ & syntax::foreach_line) && !stm.use_key)
    {
        auto const it = vars_.find(stm.key->as<expr_identifier>().value);

        if (it != vars_.end())
            vars_.erase(it);
        else
            stm.use_key = true;
    }

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt_dev(true))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_switch(stmt_switch& stm) -> void
{
    process_expr(stm.test);

    for (auto& entry : stm.body->block->list)
    {
        if (entry->is<stmt_case>())
        {
            process_stmt_list(*entry->as<stmt_case>().body);
        }
        else if (entry->is<stmt_default>())
        {
            process_stmt_list(*entry->as<stmt_default>().body);
        }
    }
}

auto decompiler::process_stmt_return(stmt_return& stm) -> void
{
    if (!stm.value->is<expr_empty>())
    {
        if (retbool_ && stm.value->is<expr_integer>())
            stm.value = stm.value->as<expr_integer>().value == "1" ? expr::ptr{ expr_true::make(stm.loc()) } : expr::ptr{ expr_false::make(stm.loc()) };
        else
            process_expr(stm.value);
    }
}

auto decompiler::process_expr(expr::ptr& exp) -> void
{
    switch (exp->kind())
    {
        case node::expr_ternary:
            process_expr_ternary(exp->as<expr_ternary>());
            break;
        case node::expr_binary:
            process_expr_binary(exp->as<expr_binary>());
            break;
        case node::expr_complement:
            process_expr_complement(exp->as<expr_complement>());
            break;
        case node::expr_not:
            process_expr_not(exp->as<expr_not>());
            break;
        case node::expr_call:
            process_expr_call(exp->as<expr_call>());
            break;
        case node::expr_method:
            process_expr_method(exp->as<expr_method>());
            break;
        case node::expr_getnextarraykey:
            process_expr(exp->as<expr_getnextarraykey>().arg2);
            process_expr(exp->as<expr_getnextarraykey>().arg1);
            break;
        case node::expr_getfirstarraykey:
            process_expr(exp->as<expr_getfirstarraykey>().arg);
            break;
        case node::expr_getdvarcoloralpha:
            process_expr(exp->as<expr_getdvarcoloralpha>().arg);
            break;
        case node::expr_getdvarcolorblue:
            process_expr(exp->as<expr_getdvarcolorblue>().arg);
            break;
        case node::expr_getdvarcolorgreen:
            process_expr(exp->as<expr_getdvarcolorgreen>().arg);
            break;
        case node::expr_getdvarcolorred:
            process_expr(exp->as<expr_getdvarcolorred>().arg);
            break;
        case node::expr_getdvarvector:
            process_expr(exp->as<expr_getdvarvector>().arg);
            break;
        case node::expr_getdvarfloat:
            process_expr(exp->as<expr_getdvarfloat>().arg);
            break;
        case node::expr_getdvarint:
            process_expr(exp->as<expr_getdvarint>().arg);
            break;
        case node::expr_getdvar:
            process_expr(exp->as<expr_getdvar>().arg);
            break;
        case node::expr_abs:
            process_expr(exp->as<expr_abs>().arg);
            break;
        case node::expr_vectortoangles:
            process_expr(exp->as<expr_vectortoangles>().arg);
            break;
        case node::expr_angleclamp180:
            process_expr(exp->as<expr_angleclamp180>().arg);
            break;
        case node::expr_anglestoforward:
            process_expr(exp->as<expr_anglestoforward>().arg);
            break;
        case node::expr_anglestoright:
            process_expr(exp->as<expr_anglestoright>().arg);
            break;
        case node::expr_anglestoup:
            process_expr(exp->as<expr_anglestoup>().arg);
            break;
        case node::expr_vectorscale:
            process_expr(exp->as<expr_vectorscale>().arg2);
            process_expr(exp->as<expr_vectorscale>().arg1);
            break;
        case node::expr_isdefined:
            process_expr(exp->as<expr_isdefined>().value);
            break;
        case node::expr_reference:
            process_expr_reference(exp->as<expr_reference>());
            break;
        case node::expr_array:
            process_expr_array(exp->as<expr_array>());
            break;
        case node::expr_field:
            process_expr_field(exp->as<expr_field>());
            break;
        case node::expr_size:
            process_expr_size(exp->as<expr_size>());
            break;
        case node::expr_vector:
            process_expr_vector(exp->as<expr_vector>());
            break;
        case node::expr_identifier:
            process_expr_identifier(exp->as<expr_identifier>());
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_increment(expr_increment& exp) -> void
{
    process_expr(exp.lvalue);
}

auto decompiler::process_expr_decrement(expr_decrement& exp) -> void
{
    process_expr(exp.lvalue);
}

auto decompiler::process_expr_assign(expr_assign::ptr& exp) -> void
{
    process_expr(exp->rvalue);
    process_expr(exp->lvalue);

    if (exp->oper != expr_assign::op::eq)
        return;

    if (exp->rvalue->kind() != node::expr_binary)
        return;

    auto& rval = exp->rvalue->as<expr_binary>();

    if (exp->lvalue != rval.lvalue)
        return;

    switch (rval.oper)
    {
        case expr_binary::op::add:
            exp->oper = expr_assign::op::add;
            break;
        case expr_binary::op::sub:
            exp->oper = expr_assign::op::sub;
            break;
        case expr_binary::op::mul:
            exp->oper = expr_assign::op::mul;
            break;
        case expr_binary::op::div:
            exp->oper = expr_assign::op::div;
            break;
        case expr_binary::op::mod:
            exp->oper = expr_assign::op::mod;
            break;
        case expr_binary::op::shl:
            exp->oper = expr_assign::op::shl;
            break;
        case expr_binary::op::shr:
            exp->oper = expr_assign::op::shr;
            break;
        case expr_binary::op::bwor:
            exp->oper = expr_assign::op::bwor;
            break;
        case expr_binary::op::bwand:
            exp->oper = expr_assign::op::bwand;
            break;
        case expr_binary::op::bwexor:
            exp->oper = expr_assign::op::bwexor;
            break;
        default:
            return;
    }

    exp->rvalue = std::move(rval.rvalue);
}

auto decompiler::process_expr_ternary(expr_ternary& exp) -> void
{
    process_expr(exp.test);
    process_expr(exp.true_expr);
    process_expr(exp.false_expr);

    if (exp.test->is<expr_ternary>())
        exp.test = expr_paren::make(exp.loc(), std::move(exp.test));

    if (exp.true_expr->is<expr_ternary>())
        exp.true_expr = expr_paren::make(exp.loc(), std::move(exp.true_expr));
}

auto decompiler::process_expr_binary(expr_binary& exp) -> void
{
    process_expr(exp.lvalue);
    process_expr(exp.rvalue);

    auto prec = exp.lvalue->precedence();

    // a ternary binds looser than every operator it can be an operand of
    if ((prec && prec < exp.precedence()) || exp.lvalue->is<expr_ternary>())
    {
        exp.lvalue = expr_paren::make(exp.loc(), std::move(exp.lvalue));
    }

    prec = exp.rvalue->precedence();

    if ((prec && prec < exp.precedence()) || (prec == exp.precedence() && exp.kind() == exp.rvalue->kind()) || exp.rvalue->is<expr_ternary>())
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_complement(expr_complement& exp) -> void
{
    process_expr(exp.rvalue);

    if (exp.rvalue->is<expr_binary>() || exp.rvalue->is<expr_ternary>())
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_not(expr_not& exp) -> void
{
    process_expr(exp.rvalue);

    if (exp.rvalue->is<expr_binary>() || exp.rvalue->is<expr_ternary>())
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_call(expr_call& exp) -> void
{
    switch (exp.value->kind())
    {
        case node::expr_member:
            process_expr_call_member(exp.value->as<expr_member>());
            break;
        case node::expr_pointer:
            process_expr_call_pointer(exp.value->as<expr_pointer>());
            break;
        case node::expr_function:
            process_expr_call_function(exp.value->as<expr_function>());
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_method(expr_method& exp) -> void
{
    switch (exp.value->kind())
    {
        case node::expr_pointer:
            process_expr_method_pointer(exp.value->as<expr_pointer>(), exp.obj);
            break;
        case node::expr_function:
            process_expr_method_function(exp.value->as<expr_function>(), exp.obj);
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_call_member(expr_member& exp) -> void
{
    process_expr_arguments(*exp.args);
    process_expr(exp.obj);
}

auto decompiler::process_expr_call_pointer(expr_pointer& exp) -> void
{
    process_expr_arguments(*exp.args);
    process_expr(exp.func);
}

auto decompiler::process_expr_call_function(expr_function& exp) -> void
{
    process_expr_arguments(*exp.args);
}

auto decompiler::process_expr_method_pointer(expr_pointer& exp, expr::ptr& obj) -> void
{
    process_expr_arguments(*exp.args);
    process_expr(obj);
    process_expr(exp.func);
}

auto decompiler::process_expr_method_function(expr_function& exp, expr::ptr& obj) -> void
{
    process_expr_arguments(*exp.args);
    process_expr(obj);
}

auto decompiler::process_expr_parameters(expr_parameters& exp) -> void
{
    if (exp.list.empty()) return;

    while (!func_->body->block->list.empty())
    {
        auto& stmt = func_->body->block->list.at(0);

        if (!stmt->is<stmt_if>() || !stmt->as<stmt_if>().test->is<expr_not>())
            return;

        auto& test = stmt->as<stmt_if>().test->as<expr_not>().rvalue;

        if (!test->is<expr_isdefined>() || !test->as<expr_isdefined>().value->is<expr_identifier>())
            return;

        if (!stmt->as<stmt_if>().body->is<stmt_expr>() || !stmt->as<stmt_if>().body->as<stmt_expr>().value->is<expr_assign>())
            return;

        if (stmt->as<stmt_if>().body->as<stmt_expr>().value->as<expr_assign>().oper != expr_assign::op::eq)
            return;

        if (test->as<expr_isdefined>().value != stmt->as<stmt_if>().body->as<stmt_expr>().value->as<expr_assign>().lvalue)
            return;

        auto index = 0u;

        for (auto& entry : exp.list)
        {
            if (entry->is<expr_identifier>() && entry->as<expr_identifier>().value == test->as<expr_isdefined>().value->as<expr_identifier>().value)
            {
                exp.list.erase(exp.list.begin() + index);
                exp.list.insert(exp.list.begin() + index, std::move(stmt->as<stmt_if>().body->as<stmt_expr>().value));
                func_->body->block->list.erase(func_->body->block->list.begin());
                break;
            }
            index++;
        }

        if (index == exp.list.size()) return;
    }
}

auto decompiler::process_expr_arguments(expr_arguments& exp) -> void
{
    for (auto i = exp.list.size(); i > 0; i--)
    {
        process_expr(exp.list[i - 1]);
    }
}

auto decompiler::process_expr_reference(expr_reference& /*unused*/) -> void
{
}

auto decompiler::process_expr_array(expr_array& exp) -> void
{
    process_expr(exp.key);
    process_expr(exp.obj);
}

auto decompiler::process_expr_field(expr_field& exp) -> void
{
    process_expr(exp.obj);
}

auto decompiler::process_expr_size(expr_size& exp) -> void
{
    process_expr(exp.obj);
}

auto decompiler::process_expr_vector(expr_vector& exp) -> void
{
    process_expr(exp.z);
    process_expr(exp.y);
    process_expr(exp.x);
}

auto decompiler::process_expr_identifier(expr_identifier& exp) -> void
{
    auto const it = vars_.find(exp.value);
    if (it != vars_.end()) vars_.erase(it);
}

auto decompiler::pop_stack_node() -> node::ptr
{
    auto value = std::move(stack_.top());
    stack_.pop();
    return value;
}

auto decompiler::pop_stack_expr() -> expr::ptr
{
    return node::as<expr>(pop_stack_node());
}

} // namespace xsk::gsc::arc
