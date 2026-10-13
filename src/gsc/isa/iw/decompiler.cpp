// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/iw/decompiler.hpp"

namespace xsk::gsc::iw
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

} // namespace

decompiler::decompiler(engine const* eng, syntax flags) : eng_{ eng }, syntax_{ flags }
{
}

auto decompiler::decompile(assembly const& data) -> program::ptr
{
    program_ = program::make();

    for (auto const& func : data.functions)
    {
        decompile_function(func);
    }

    return std::move(program_);
}

auto decompiler::decompile_function(function const& func) -> void
{
    expr_labels_.clear();
    tern_labels_.clear();
    in_waittill_ = false;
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
    locs_ = {};
    stack_ = {};

    auto loc = at(func.index);
    auto name = expr_identifier::make(loc, func.name);
    auto prms = expr_parameters::make(loc);
    auto body = stmt_comp::make(loc, stmt_list::make(loc));
    func_ = decl_function::make(loc, expr_identifier::make(loc, ""), std::move(name), std::move(prms), std::move(body), export_flags::export_none);

    for (auto const& inst : func.instructions)
    {
        decompile_instruction(inst);
    }

    if (!stack_.empty())
    {
        std::cout << std::format("[WRN]: orphan stack data at function {}\n", func.name);
        // throw error("stack isn't empty at function end");
    }

    locs_.last = true;
    locs_.end = func_->body->block->list.back()->label();
    func_->body->block->list.pop_back();

    decompile_statements(*func_->body->block);
    process_function(*func_);

    program_->declarations.push_back(std::move(func_));
}

auto decompiler::decompile_instruction(instruction const& inst) -> void
{
    decompile_expressions(inst);

    auto loc = at(inst.index);

    switch (inst.opcode)
    {
        case opcode::end:
        {
            func_->body->block->list.push_back(stmt_return::make(loc, expr_empty::make(loc)));
            break;
        }
        case opcode::ret:
        {
            auto value = pop_stack_expr();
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
        case opcode::get_unsigned_int:
        case opcode::get_integer:
        case opcode::get_integer64:
        {
            stack_.push(expr_integer::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::get_neg_byte:
        case opcode::get_neg_unsigned_short:
        case opcode::get_neg_unsigned_int:
        {
            stack_.push(expr_integer::make(loc, std::format("-{}", num(inst))));
            break;
        }
        case opcode::get_float:
        {
            stack_.push(expr_float::make(loc, real(inst)));
            break;
        }
        case opcode::get_vector:
        {
            auto x = expr_float::make(loc, real(inst, 0, true));
            auto y = expr_float::make(loc, real(inst, 1, true));
            auto z = expr_float::make(loc, real(inst, 2, true));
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
        {
            stack_.push(expr_undefined::make(loc));
            break;
        }
        case opcode::empty_array:
        {
            stack_.push(expr_empty_array::make(loc));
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
            if (!str(inst).empty())
            {
                auto dec = decl_usingtree::make(loc, expr_string::make(loc, str(inst)));
                program_->declarations.push_back(std::move(dec));
            }

            stack_.push(expr_animation::make(loc, "", str(inst, 1)));
            break;
        }
        case opcode::get_anim_tree:
        {
            if (!str(inst).empty())
            {
                auto dec = decl_usingtree::make(loc, expr_string::make(loc, str(inst)));
                program_->declarations.push_back(std::move(dec));
            }

            stack_.push(expr_animtree::make(loc));
            break;
        }
        case opcode::get_thisthread:
        {
            stack_.push(expr_thisthread::make(loc));
            break;
        }
        case opcode::get_builtin_function:
        case opcode::get_builtin_method:
        {
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));
            stack_.push(expr_reference::make(loc, std::move(path), std::move(name)));
            break;
        }
        case opcode::get_local_function:
        {
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));
            stack_.push(expr_reference::make(loc, std::move(path), std::move(name)));
            break;
        }
        case opcode::get_far_function:
        {
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));
            stack_.push(expr_reference::make(loc, std::move(path), std::move(name)));
            break;
        }
        case opcode::create_local_variable:
        {
            if (in_waittill_)
            {
                stack_.push(expr_var_create::make(loc, slot(inst)));
            }
            else
            {
                func_->body->block->list.push_back(stmt_create::make(loc, slot(inst)));
            }
            break;
        }
        case opcode::remove_local_variables:
        {
            func_->body->block->list.push_back(stmt_remove::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::eval_local_variable_cached0:
        {
            stack_.push(expr_var_access::make(loc, "0"));
            break;
        }
        case opcode::eval_local_variable_cached1:
        {
            stack_.push(expr_var_access::make(loc, "1"));
            break;
        }
        case opcode::eval_local_variable_cached2:
        {
            stack_.push(expr_var_access::make(loc, "2"));
            break;
        }
        case opcode::eval_local_variable_cached3:
        {
            stack_.push(expr_var_access::make(loc, "3"));
            break;
        }
        case opcode::eval_local_variable_cached4:
        {
            stack_.push(expr_var_access::make(loc, "4"));
            break;
        }
        case opcode::eval_local_variable_cached5:
        {
            stack_.push(expr_var_access::make(loc, "5"));
            break;
        }
        case opcode::eval_local_variable_cached:
        {
            stack_.push(expr_var_access::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::eval_local_array_cached:
        {
            auto key = pop_stack_expr();
            auto obj = expr_var_access::make(loc, std::format("{}", num(inst)));
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_array:
        {
            auto obj = pop_stack_expr();
            auto key = pop_stack_expr();
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_new_local_array_ref_cached0:
        {
            auto key = pop_stack_expr();
            auto obj = expr_var_create::make(loc, slot(inst));
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_local_array_ref_cached0:
        {
            auto key = pop_stack_expr();
            auto obj = expr_var_access::make(loc, "0");
            stack_.push(expr_array::make(key->loc(), std::move(obj), std::move(key)));
            break;
        }
        case opcode::eval_local_array_ref_cached:
        {
            auto key = pop_stack_expr();
            auto obj = expr_var_access::make(loc, std::format("{}", num(inst)));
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
        case opcode::add_array:
        {
            auto value = pop_stack_expr();
            auto array = pop_stack_node();

            if (array->kind() == node::expr_empty_array)
            {
                auto args = expr_arguments::make(loc);
                args->list.push_back(std::move(value));
                stack_.push(expr_add_array::make(array->loc(), std::move(args)));
            }
            else if (array->kind() == node::expr_add_array)
            {
                reinterpret_cast<expr_add_array*>(array.get())->args->list.push_back(std::move(value));
                stack_.push(std::move(array));
            }
            else
            {
                throw error("unknown add array type (could be an array variable name?)");
            }
            break;
        }
        case opcode::pre_script_call:
        {
            stack_.push(node_prescriptcall::make(loc));
            break;
        }
        case opcode::script_local_function_call2:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));
            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_local_function_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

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
        case opcode::script_local_method_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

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
        case opcode::script_local_thread_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_local_child_thread_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::childthread)));
            break;
        }
        case opcode::script_local_method_thread_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_local_method_child_thread_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::childthread)));
            break;
        }
        case opcode::script_far_function_call2:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));
            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal)));
            break;
        }
        case opcode::script_far_function_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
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
        case opcode::script_far_method_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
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
        case opcode::script_far_thread_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            for (auto i = num(inst, 2); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_far_child_thread_call:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            for (auto i = num(inst, 2); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::childthread)));
            break;
        }
        case opcode::script_far_method_thread_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            for (auto i = num(inst, 2); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_far_method_child_thread_call:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();

            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc, str(inst));
            auto name = expr_identifier::make(loc, str(inst, 1));

            for (auto i = num(inst, 2); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::childthread)));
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
        case opcode::script_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            loc = func->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_pointer::make(loc, std::move(func), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_child_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            loc = func->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_pointer::make(loc, std::move(func), std::move(args), call::mode::childthread)));
            break;
        }
        case opcode::script_method_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto obj = pop_stack_expr();
            loc = obj->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_pointer::make(loc, std::move(func), std::move(args), call::mode::thread)));
            break;
        }
        case opcode::script_method_child_thread_call_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto obj = pop_stack_expr();
            loc = obj->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_pointer::make(loc, std::move(func), std::move(args), call::mode::childthread)));
            break;
        }
        case opcode::call_builtin_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            loc = func->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_call::make(loc, expr_pointer::make(loc, std::move(func), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method_pointer:
        {
            auto args = expr_arguments::make(loc);
            auto func = pop_stack_expr();
            auto obj = pop_stack_expr();
            loc = obj->loc();

            for (auto i = num(inst); i > 0; i--)
            {
                auto var = pop_stack_node();
                loc = var->loc();
                args->list.push_back(node::as<expr>(std::move(var)));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_pointer::make(loc, std::move(func), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin0:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));
            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin1:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 1u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin2:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 2u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin3:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 3u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin4:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 4u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin5:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 5u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin:
        {
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_call::make(loc, expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method0:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));
            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method1:
        {
            auto obj = pop_stack_expr();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 1u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method2:
        {
            auto obj = pop_stack_expr();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 2u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method3:
        {
            auto obj = pop_stack_expr();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 3u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method4:
        {
            auto obj = pop_stack_expr();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 4u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method5:
        {
            auto obj = pop_stack_expr();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = 5u; i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::call_builtin_method:
        {
            auto obj = pop_stack_expr();
            loc = obj->loc();
            auto args = expr_arguments::make(loc);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(loc, str(inst));

            for (auto i = num(inst, 1); i > 0; i--)
            {
                auto var = pop_stack_expr();
                loc = var->loc();
                args->list.push_back(std::move(var));
            }

            stack_.push(expr_method::make(loc, std::move(obj), expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::builtin)));
            break;
        }
        case opcode::dec_top:
        {
            auto exp = pop_stack_expr();
            func_->body->block->list.push_back(stmt_expr::make(exp->loc(), std::move(exp)));
            break;
        }
        case opcode::inc:
        {
            auto lvalue = pop_stack_expr();
            stack_.push(expr_increment::make(lvalue->loc(), std::move(lvalue), false));
            break;
        }
        case opcode::dec:
        {
            auto lvalue = pop_stack_expr();
            stack_.push(expr_decrement::make(lvalue->loc(), std::move(lvalue), false));
            break;
        }
        case opcode::bit_or:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::bwor));
            break;
        }
        case opcode::bit_xor:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::bwexor));
            break;
        }
        case opcode::bit_and:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::bwand));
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
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::shl));
            break;
        }
        case opcode::shift_right:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::shr));
            break;
        }
        case opcode::plus:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::add));
            break;
        }
        case opcode::minus:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::sub));
            break;
        }
        case opcode::multiply:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::mul));
            break;
        }
        case opcode::divide:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::div));
            break;
        }
        case opcode::mod:
        {
            auto rvalue = pop_stack_expr();
            auto lvalue = pop_stack_expr();
            stack_.push(expr_binary::make(lvalue->loc(), std::move(lvalue), std::move(rvalue), expr_binary::op::mod));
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
        case opcode::waitframe:
        {
            func_->body->block->list.push_back(stmt_waitframe::make(loc));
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
        case opcode::notify:
        {
            auto args = expr_arguments::make(loc);
            auto obj = pop_stack_expr();
            auto event = pop_stack_expr();
            auto var = pop_stack_node();
            loc = var->loc();

            while (var->kind() != node::node_voidcodepos)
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
        case opcode::vector:
        {
            auto x = pop_stack_expr();
            auto y = pop_stack_expr();
            auto z = pop_stack_expr();
            stack_.push(expr_vector::make(z->loc(), std::move(x), std::move(y), std::move(z)));
            break;
        }
        case opcode::size:
        {
            auto lvalue = pop_stack_expr();
            stack_.push(expr_size::make(lvalue->loc(), std::move(lvalue)));
            break;
        }
        case opcode::eval_level_field_variable:
        {
            auto obj = expr_level::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_anim_field_variable:
        {
            auto obj = expr_anim::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_self_field_variable:
        {
            auto obj = expr_self::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_field_variable:
        {
            auto obj = pop_stack_expr();
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(obj->loc(), std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_level_field_variable_ref:
        {
            auto obj = expr_level::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_anim_field_variable_ref:
        {
            auto obj = expr_anim::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
            break;
        }
        case opcode::eval_self_field_variable_ref:
        {
            auto obj = expr_self::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            stack_.push(expr_field::make(loc, std::move(obj), std::move(field)));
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
        case opcode::safe_create_variable_field_cached:
        {
            auto name = (eng_->features & feature::hash) ? slot(inst) : std::format("var_{}", slot(inst));
            func_->params->list.push_back(expr_identifier::make(loc, name));
            break;
        }
        case opcode::safe_set_waittill_variable_field_cached:
        {
            if (stack_.top()->kind() != node::expr_var_create)
            {
                stack_.push(expr_var_access::make(loc, std::format("{}", num(inst))));
            }
            break;
        }
        case opcode::safe_set_variable_field_cached0:
        {
            if (func_->params->list.empty())
                func_->params->list.push_back(expr_identifier::make(loc, "<error>"));
            else
                func_->params->list.push_back(expr_identifier::make(loc, func_->params->list.at(func_->params->list.size() - 1)->as<expr_identifier>().value));
            break;
        }
        case opcode::safe_set_variable_field_cached:
        {
            if (auto index = func_->params->list.size() - 1 - static_cast<usize>(num(inst)); index > func_->params->list.size())
                func_->params->list.push_back(expr_identifier::make(loc, "<error>"));
            else
                func_->params->list.push_back(expr_identifier::make(loc, func_->params->list.at(index)->as<expr_identifier>().value));
            break;
        }
        case opcode::eval_local_variable_ref_cached0:
        {
            stack_.push(expr_var_access::make(loc, "0"));
            break;
        }
        case opcode::eval_local_variable_ref_cached:
        {
            stack_.push(expr_var_access::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::set_level_field_variable_field:
        {
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto obj = expr_level::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            auto lvalue = expr_field::make(loc, std::move(obj), std::move(field));
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::set_variable_field:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();

            if (lvalue->is<expr_increment>())
            {
                func_->body->block->list.push_back(stmt_expr::make(loc, std::move(lvalue)));
            }
            else if (lvalue->is<expr_decrement>())
            {
                func_->body->block->list.push_back(stmt_expr::make(loc, std::move(lvalue)));
            }
            else
            {
                auto rvalue = pop_stack_expr();
                loc = rvalue->loc();
                auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
                func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            }
            break;
        }
        case opcode::set_anim_field_variable_field:
        {
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto obj = expr_anim::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            auto lvalue = expr_field::make(loc, std::move(obj), std::move(field));
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::set_self_field_variable_field:
        {
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto obj = expr_self::make(loc);
            auto field = expr_identifier::make(loc, str(inst));
            auto lvalue = expr_field::make(loc, std::move(obj), std::move(field));
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::set_local_variable_field_cached0:
        {
            auto lvalue = expr_var_access::make(loc, "0");
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::set_new_local_variable_field_cached0:
        {
            auto lvalue = expr_var_create::make(loc, slot(inst));
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();

            if (!func_->body->block->list.empty())
            {
                std::vector<std::string> vars;

                while (func_->body->block->list.back()->is<stmt_create>())
                {
                    auto& entry = func_->body->block->list.back();
                    if (loc.begin.line < entry->loc().begin.line)
                    {
                        vars.push_back(entry->as<stmt_create>().index);
                        func_->body->block->list.pop_back();
                        continue;
                    }
                    break;
                }

                std::ranges::reverse(vars);
                lvalue->vars = vars;
            }

            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::set_local_variable_field_cached:
        {
            auto lvalue = expr_var_access::make(loc, std::format("{}", num(inst)));
            auto rvalue = pop_stack_expr();
            loc = rvalue->loc();
            auto exp = expr_assign::make(loc, std::move(lvalue), std::move(rvalue), expr_assign::op::eq);
            func_->body->block->list.push_back(stmt_expr::make(loc, std::move(exp)));
            break;
        }
        case opcode::clear_local_variable_field_cached:
        {
            func_->body->block->list.push_back(stmt_clear::make(loc, std::format("{}", num(inst))));
            break;
        }
        case opcode::clear_local_variable_field_cached0:
        {
            func_->body->block->list.push_back(stmt_clear::make(loc, "0"));
            break;
        }
        case opcode::eval_local_variable_object_cached:
        {
            stack_.push(expr_var_access::make(loc, std::format("{}", num(inst))));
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
            stack_.push(expr_complement::make(lvalue->loc(), std::move(lvalue)));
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
        case opcode::jump_on_true:
        {
            auto lvalue = pop_stack_expr();
            loc = lvalue->loc();
            auto test = expr_not::make(loc, std::move(lvalue));
            func_->body->block->list.push_back(stmt_jmp_cond::make(loc, std::move(test), target(inst)));
            break;
        }
        case opcode::jump_on_false:
        {
            auto test = pop_stack_expr();
            func_->body->block->list.push_back(stmt_jmp_cond::make(test->loc(), std::move(test), target(inst)));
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
        case opcode::formal_params:
        {
            for (auto i = usize{ 0 }; i < inst.count; i++)
            {
                auto name = (eng_->features & feature::hash) ? slot(inst, i) : std::format("var_{}", slot(inst, i));
                func_->params->list.push_back(expr_identifier::make(loc, name));
            }
            break;
        }
        case opcode::is_defined:
        {
            auto value = pop_stack_expr();
            stack_.push(expr_isdefined::make(value->loc(), std::move(value)));
            break;
        }
        case opcode::is_true:
        {
            auto value = pop_stack_expr();
            stack_.push(expr_istrue::make(value->loc(), std::move(value)));
            break;
        }
        case opcode::bool_not_after_and:
        {
            auto value = pop_stack_expr();
            stack_.push(expr_not::make(value->loc(), std::move(value)));
            break;
        }
        case opcode::get_stat_hash:
        {
            stack_.push(expr_string::make(loc, std::format("stat_{:016X}", static_cast<u64>(num(inst)))));
            break;
        }
        case opcode::get_unkx_hash:
        {
            stack_.push(expr_string::make(loc, std::format("hunk_{:08X}", static_cast<u32>(num(inst)))));
            break;
        }
        case opcode::get_enum_hash:
        {
            stack_.push(expr_string::make(loc, std::format("enum_{:016X}", static_cast<u64>(num(inst)))));
            break;
        }
        case opcode::get_dvar_hash:
        {
            stack_.push(expr_string::make(loc, std::format("dvar_{:016X}", static_cast<u64>(num(inst)))));
            break;
        }
        case opcode::waittillmatch2:
        case opcode::check_clear_params:
        case opcode::cast_field_object:
        case opcode::cast_bool:
            break;
        default:
            throw error(std::format("unhandled opcode {}", opcode_name(inst.opcode)));
    }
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

// a local is its slot, or its name on the engine that hashes them
auto decompiler::slot(instruction const& inst, usize at) const -> std::string
{
    auto const& op = operand_at(inst, at);

    if (auto const* name = std::get_if<std::string>(&op); name != nullptr)
        return *name;

    return std::format("{}", std::get<i64>(op));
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
    decompile_loops(stm);
    decompile_switches(stm);
    decompile_ifelses(stm);
    decompile_aborts(stm);
    decompile_tuples(stm);
}

auto decompiler::decompile_loops(stmt_list& stm) -> void
{
    if (stm.list.empty())
        return;

    for (auto i = static_cast<i32>(stm.list.size() - 1); i >= 0; i--)
    {
        if (stm.list.at(i)->is<stmt_jmp_back>())
        {
            auto break_loc = last_location_index(stm, i) ? locs_.end : stm.list.at(i + 1)->label();
            auto start = find_location_index(stm, stm.list.at(i)->as<stmt_jmp_back>().value);

            if (i > 0 && stm.list.at(i - 1)->is<stmt_jmp_cond>())
            {
                if (i - 1 == static_cast<i32>(start)) // condition belongs to empty loop
                {
                    decompile_while(stm, start, i);
                    i = static_cast<i32>(stm.list.size());
                    continue;
                }
                else if (static_cast<usize>(i) < find_location_index(stm, stm.list.at(i - 1)->as<stmt_jmp_cond>().value))
                {
                    decompile_dowhile(stm, i - 1, i);
                    i = static_cast<i32>(stm.list.size());
                    continue;
                }
            }

            if (std::cmp_equal(i, start)) // empty inf loop
            {
                decompile_inf(stm, start, i);
            }
            else if (!stm.list.at(start)->is<stmt_jmp_cond>()) // no condition
            {
                decompile_inf(stm, start, i);
            }
            else if (stm.list.at(start)->as<stmt_jmp_cond>().value != break_loc) // condition belong to other stmt
            {
                decompile_inf(stm, start, i);
            }
            else // condition belong to loop
            {
                decompile_loop(stm, start, i);
            }

            i = static_cast<i32>(stm.list.size());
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
        auto const& entry = stm.list.at(i);

        if (entry->is<stmt_jmp_cond>())
        {
            auto j = find_location_index(stm, entry->as<stmt_jmp_cond>().value) - 1;
            auto last_loc = locs_.end;

            // An else is entered by its own test alone, and it ends inside the scope it is
            // in. When a nested test skips to the same place, or the jump before it leaves
            // the scope, that jump is a statement of its own and there is no else.
            auto const nested = [&] {
                for (auto k = i + 1; k < j; k++)
                {
                    if (stm.list[k]->is<stmt_jmp_cond>() && stm.list[k]->as<stmt_jmp_cond>().value == entry->as<stmt_jmp_cond>().value)
                        return true;
                }

                return false;
            };

            auto const leaves = [&] {
                auto const& loc = stm.list[j]->as<stmt_jmp>().value;
                return loc != locs_.end && std::ranges::none_of(stm.list, [&](auto const& s) { return s->label() == loc; });
            };

            if (stm.list.at(j)->is<stmt_jmp>() && (nested() || leaves()))
            {
                decompile_if(stm, i, j);
            }
            else if (stm.list.at(j)->is<stmt_jmp>())
            {
                // if scope is a loop check break, continue
                if (stm.list.at(j)->as<stmt_jmp>().value == locs_.cnt)
                {
                    // check for if/else or if/continue
                    if (j - i > 1 && stm.list.at(j - 1)->is<stmt_return>())
                    {
                        // scope ends with a return, so jump belows to if/else
                        decompile_ifelse(stm, i, j);
                    }
                    else if (j - i > 1 && stm.list.at(j - 1)->is<stmt_jmp>())
                    {
                        if (stm.list.at(j - 1)->as<stmt_jmp>().value == locs_.brk)
                        {
                            // scope ends with a break, so jump belows to if/else
                            decompile_ifelse(stm, i, j);
                        }
                        else if (stm.list.at(j - 1)->as<stmt_jmp>().value == locs_.cnt)
                        {
                            // if { break/return } else { continue } at loop scope end
                            if (j - i > 2 && (stm.list.at(j - 2)->is<stmt_jmp>() || stm.list.at(j - 2)->is<stmt_return>()))
                            {
                                decompile_if(stm, i, j);
                            }
                            else
                            {
                                // scope ends with a continue, so jump belows to if/else
                                decompile_ifelse(stm, i, j);
                            }
                        }
                        else
                        {
                            // jump belows to if/continue
                            decompile_if(stm, i, j);
                        }
                    }
                    else
                    { // last if/else inside a loop still trigger this :(
                        decompile_if(stm, i, j);
                    }
                }
                else if (stm.list.at(j)->as<stmt_jmp>().value == locs_.brk)
                {
                    decompile_if(stm, i, j);
                }
                else if (stm.list.at(j)->as<stmt_jmp>().value == entry->as<stmt_jmp_cond>().value)
                {
                    if (find_location_reference(stm, i + 1, j, entry->as<stmt_jmp_cond>().value))
                    {
                        // if scope, have a empty else inside at end
                        decompile_if(stm, i, j);
                    }
                    else
                    {
                        decompile_ifelse(stm, i, j); // if scope with empty else
                    }
                }
                else
                {
                    decompile_ifelse(stm, i, j);
                }
            }
            else if (stm.list.at(j)->is<stmt_return>() && stm.list.at(j)->as<stmt_return>().value->is<expr_empty>())
            {
                if (entry->as<stmt_jmp_cond>().value != locs_.end)
                {
                    auto ref = stm.list.at(j + 1)->label();

                    if (find_location_reference(stm, i + 1, j, ref))
                    {
                        // after return is referenced inside the scope
                        decompile_if(stm, i, j);
                        continue;
                    }
                }

                if (!locs_.brk.empty() || !locs_.cnt.empty())
                {
                    decompile_if(stm, i, j); // inside a loop cant be last
                }
                else if (locs_.last && j + 1 == stm.list.size())
                {
                    // the if closes a scope the compiler emitted with 'last' set, so the end
                    // at j is that scope's epilogue and not a source return
                    decompile_if_last(stm, i, j);
                }
                else if (j - i == 1)
                {
                    decompile_if(stm, i, j); // only one explicit return
                }
                else if (!stm.list.back()->is<stmt_return>() || !stm.list.back()->as<stmt_return>().value->is<expr_empty>())
                {
                    // Not a last return, or a 'return <value>;' that carries something.
                    // decompile_ifelse_end drops the statement it ends on, which is only
                    // safe when that statement is the implicit function end.
                    decompile_if(stm, i, j);
                }
                else if (locs_.last && !stm.list.back()->is<stmt_return>())
                {
                    decompile_if(stm, i, j); // inside a last scope but is not and inner last
                }
                else if (find_location_reference(stm, j, stm.list.size(), last_loc))
                {
                    decompile_if(stm, i, j); // reference to func end after the if
                }
                else if (!locs_.last)
                {
                    decompile_if(stm, i, j); // fake last ifelse
                }
                else
                {
                    decompile_ifelse_end(stm, i, j); // special case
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
    for (auto i = 0u; i < stm.list.size(); i++)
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
            else if (!locs_.itr.empty() && jmp == locs_.itr)
            {
                // a continue of 'for ( ;; iter )', decompile_inf moves the clause out
                stm.list.erase(stm.list.begin() + i);
                stm.list.insert(stm.list.begin() + i, stmt_continue::make(loc));
                iters_.insert(jmp);
            }
            else
            {
                std::cout << std::format("[WRN]: unresolved jump to '{}', maybe incomplete for loop at {}\n", jmp, func_->name->value);
            }
        }
    }
}

auto decompiler::decompile_tuples(stmt_list& stm) -> void
{
    for (auto i = 1u; i < stm.list.size(); i++)
    {
        if (stm.list.at(i)->is<stmt_clear>())
        {
            auto j = i - 1;
            auto found = false;
            auto done = false;

            // j is unsigned: stepping below zero wraps it past i
            while (j < i && stm.list.at(j)->is<stmt_expr>())
            {
                auto const& exp = stm.list.at(j)->as<stmt_expr>().value;

                if (!exp->is<expr_assign>())
                    break;

                if (!done)
                {
                    if (!exp->as<expr_assign>().rvalue->is<expr_array>())
                        break;

                    if (!exp->as<expr_assign>().rvalue->as<expr_array>().key->is<expr_integer>())
                        break;

                    if (exp->as<expr_assign>().rvalue->as<expr_array>().key->as<expr_integer>().value == "0")
                        done = true;

                    j--;
                }
                else
                {
                    if (exp->as<expr_assign>().lvalue->is<expr_var_create>() || exp->as<expr_assign>().lvalue->is<expr_var_access>())
                        found = true;

                    break;
                }
            }

            if (found)
            {
                auto& entry = stm.list.at(j); // temp = expr;
                auto tuple = expr_tuple::make(entry->loc());
                tuple->temp = std::move(entry->as<stmt_expr>().value->as<expr_assign>().lvalue);
                j++;

                while (j < i)
                {
                    tuple->list.push_back(std::move(stm.list.at(j)->as<stmt_expr>().value->as<expr_assign>().lvalue));
                    stm.list.erase(stm.list.begin() + j);
                    i--;
                }

                stm.list.erase(stm.list.begin() + j); // clear temp array
                i--;

                entry->as<stmt_expr>().value->as<expr_assign>().lvalue = std::move(tuple);
            }
        }
    }
}

auto decompiler::decompile_if(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.last = false;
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
    locs_.last = false;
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
    locs_.last = false;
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

auto decompiler::decompile_ifelse_end(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.last = true;
    locs_.end = stm.list[find_location_index(stm, stm.list[begin]->as<stmt_jmp_cond>().value) - 1]->label();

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

    stm.list.erase(stm.list.begin() + begin);

    decompile_statements(*body_if);
    locs_ = save;

    if (begin == stm.list.size())
    {
        stm.list.insert(stm.list.begin() + begin, stmt_if::make(loc, std::move(test), stmt_comp::make(loc, std::move(body_if))));
    }
    else
    {
        end = stm.list.size() - 1;
        save = locs_;
        locs_.last = true;
        locs_.end = stm.list[end]->label();

        auto body_else = stmt_list::make(loc);

        for (auto i = begin; i < end; i++)
        {
            body_else->list.push_back(std::move(stm.list[begin]));
            stm.list.erase(stm.list.begin() + begin);
        }

        stm.list.erase(stm.list.begin() + begin);

        decompile_statements(*body_else);
        locs_ = save;
        stm.list.insert(stm.list.begin() + begin, stmt_ifelse::make(loc, std::move(test), stmt_comp::make(loc, std::move(body_if)), stmt_comp::make(loc, std::move(body_else))));
    }
}

auto decompiler::decompile_if_last(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.last = true;
    locs_.end = stm.list[end]->label();

    auto loc = stm.list[begin]->loc();
    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);

    stm.list.erase(stm.list.begin() + begin);
    end--;

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    stm.list.erase(stm.list.begin() + begin); // the epilogue the compiler added for 'last'

    decompile_statements(*body);
    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_if::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_inf(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.last = false;
    locs_.brk = last_location_index(stm, end) ? locs_.end : stm.list[end + 1]->label();
    locs_.end = stm.list[end]->label();
    locs_.cnt = stm.list[end]->label();
    locs_.itr.clear();

    // 'for ( ;; wait 0.05 )' has no test to tell it from an endless loop that ends on the
    // wait. Only a continue does: it lands on that last statement and not on the jump back.
    if (end > begin)
    {
        auto const& last = stm.list[end - 1];

        if (last->is<stmt_wait>() || last->is<stmt_waitframe>() || last->is<stmt_expr>())
            locs_.itr = last->label();
    }

    auto loc = stm.list[begin]->loc();

    stm.list.erase(stm.list.begin() + end);

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);

    auto iter = stmt::ptr{ stmt_empty::make(loc) };

    if (!locs_.itr.empty() && iters_.erase(locs_.itr) != 0)
    {
        if (body->list.empty() || body->list.back()->label() != locs_.itr)
            throw error(std::format("continue to '{}', which is not the last statement of its loop", locs_.itr));

        iter = std::move(body->list.back());
        body->list.pop_back();
    }

    locs_ = save;
    stm.list.insert(stm.list.begin() + begin, stmt_for::make(loc, stmt_empty::make(loc), expr_empty::make(loc), std::move(iter), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_loop(stmt_list& stm, usize begin, usize end) -> void
{
    auto const& last = stm.list.at(end - 1);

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

        if (begin > 0 && last->as<stmt_expr>().value->is_assign()) // while at func start
        {
            auto index = 1;
            while (stm.list.at(begin - index)->is<stmt_create>())
            {
                if (begin - index > 0)
                    index++;
                else
                    break;
            }

            if (stm.list.at(begin - index)->is<stmt_expr>() && stm.list.at(begin - index)->as<stmt_expr>().value->is_assign())
            {
                auto ref = stm.list.at(end)->label();
                auto ref2 = stm.list.at(begin - index + 1)->label();

                if (find_location_reference(stm, begin, end, ref))
                {
                    // jump is referenced, not post-expr
                    decompile_while(stm, begin, end);
                    return;
                }
                else if (find_location_reference(stm, 0, begin, ref2))
                {
                    // begin is at condition or localVarCreate, not pre-expr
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
    locs_.last = false;
    locs_.end = stm.list[end]->label();
    locs_.cnt = stm.list[end]->label();
    locs_.itr.clear();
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
    locs_.last = false;
    locs_.end = stm.list[begin]->label();
    locs_.cnt = stm.list[begin]->label();
    locs_.itr.clear();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);
    begin = find_location_index(stm, stm.list[end]->as<stmt_jmp_back>().value);
    auto loc = stm.list[begin]->loc();

    end--;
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
    stm.list.insert(stm.list.begin() + begin, stmt_dowhile::make(loc, std::move(test), stmt_comp::make(loc, std::move(body))));
}

auto decompiler::decompile_for(stmt_list& stm, usize begin, usize end) -> void
{
    auto save = locs_;
    locs_.last = false;
    locs_.end = stm.list[end - 1]->label();
    locs_.cnt = stm.list[end - 1]->label();
    locs_.itr.clear();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    for (begin -= 1; stm.list[begin]->is<stmt_create>(); begin--)
        ;

    auto loc = stm.list[begin]->loc();
    auto init = stmt_list::make(loc);

    while (!stm.list[begin]->is<stmt_jmp_cond>())
    {
        init->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    auto test = std::move(stm.list[begin]->as<stmt_jmp_cond>().test);
    stm.list.erase(stm.list.begin() + begin);

    end -= 2 + init->list.size();

    auto iter = stmt_list::make(loc);
    iter->list.push_back(std::move(stm.list[end]));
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
    locs_.last = false;
    locs_.end = stm.list[end - 1]->label();
    locs_.cnt = stm.list[end - 1]->label();
    locs_.itr.clear();
    locs_.brk = stm.list[begin]->as<stmt_jmp_cond>().value;

    for (begin -= 1; stm.list[begin]->is<stmt_create>(); begin--)
        ;

    auto use_index = false;

    if ((syntax_ & syntax::foreach_index) && stm.list[begin]->is<stmt_expr>() && stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().rvalue->is<expr_undefined>())
    {
        use_index = true;
        begin--;
    }

    begin--;

    auto loc = stm.list[begin]->loc();

    auto container = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().rvalue);
    auto array = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);

    auto key = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);

    auto index = (use_index) ? std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue) : expr_empty::make(location{});

    if (use_index)
    {
        stm.list.erase(stm.list.begin() + begin);
    }

    auto init = stmt_list::make(loc);

    while (!stm.list[begin]->is<stmt_jmp_cond>())
    {
        init->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    stm.list.erase(stm.list.begin() + begin);

    auto value = std::move(stm.list[begin]->as<stmt_expr>().value->as<expr_assign>().lvalue);
    stm.list.erase(stm.list.begin() + begin);

    if (use_index)
    {
        stm.list.erase(stm.list.begin() + begin);
    }

    end -= (use_index ? 7 : 5) + init->list.size();
    stm.list.erase(stm.list.begin() + end);
    stm.list.erase(stm.list.begin() + end);

    auto use_key = true;

    if (stm.list.size() > end && stm.list[end]->is<stmt_clear>())
    {
        stm.list.erase(stm.list.begin() + end);
    }

    if (stm.list.size() > end && stm.list[end]->is<stmt_clear>())
    {
        stm.list.erase(stm.list.begin() + end);
        use_key = false;
    }

    auto body = stmt_list::make(loc);

    for (auto i = begin; i < end; i++)
    {
        body->list.push_back(std::move(stm.list[begin]));
        stm.list.erase(stm.list.begin() + begin);
    }

    decompile_statements(*body);
    locs_ = save;
    body->list.insert(body->list.begin(), std::move(init));
    stm.list.insert(stm.list.begin() + begin, stmt_foreach::make(loc, std::move(container), std::move(value), std::move(index), std::move(array), std::move(key), stmt_comp::make(loc, std::move(body)), (syntax_ & syntax::foreach_index) ? use_index : use_key));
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

    // check if last case is empty and shift location
    auto last = find_location_index(stm, stm.list[begin]->as<stmt_jmp_switch>().value);

    auto save = locs_;
    locs_.last = false;
    locs_.brk = last_location_index(stm, end) ? locs_.end : stm.list[end + 1]->label();
    locs_.end = (last == end) ? stm.list[begin]->as<stmt_jmp_switch>().value : std::format("loc_{:X}", stm.list[end]->as<stmt_jmp_endswitch>().loc().begin.line + 1);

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
    return index == stm.list.size() - 1;
}

auto decompiler::process_function(decl_function& func) -> void
{
    auto scp_body = std::make_unique<scope>();

    for (auto const& entry : func.params->list)
    {
        auto const& name = entry->as<expr_identifier>().value;

        if (scp_body->find(0, name) == -1)
        {
            scp_body->vars.push_back({ name, static_cast<u8>(scp_body->create_count), true });
            scp_body->create_count++;
        }
    }

    process_stmt_comp(*func.body, *scp_body);
}

auto decompiler::process_stmt(stmt& stm, scope& scp) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            process_stmt_list(stm.as<stmt_list>(), scp);
            break;
        case node::stmt_comp:
            process_stmt_comp(stm.as<stmt_comp>(), scp);
            break;
        case node::stmt_dev:
            process_stmt_dev(stm.as<stmt_dev>(), scp);
            break;
        case node::stmt_expr:
            process_stmt_expr(stm.as<stmt_expr>(), scp);
            break;
        case node::stmt_endon:
            process_stmt_endon(stm.as<stmt_endon>(), scp);
            break;
        case node::stmt_notify:
            process_stmt_notify(stm.as<stmt_notify>(), scp);
            break;
        case node::stmt_wait:
            process_stmt_wait(stm.as<stmt_wait>(), scp);
            break;
        case node::stmt_waittill:
            process_stmt_waittill(stm.as<stmt_waittill>(), scp);
            break;
        case node::stmt_waittillmatch:
            process_stmt_waittillmatch(stm.as<stmt_waittillmatch>(), scp);
            break;
        case node::stmt_if:
            process_stmt_if(stm.as<stmt_if>(), scp);
            break;
        case node::stmt_ifelse:
            process_stmt_ifelse(stm.as<stmt_ifelse>(), scp);
            break;
        case node::stmt_while:
            process_stmt_while(stm.as<stmt_while>(), scp);
            break;
        case node::stmt_dowhile:
            process_stmt_dowhile(stm.as<stmt_dowhile>(), scp);
            break;
        case node::stmt_for:
            process_stmt_for(stm.as<stmt_for>(), scp);
            break;
        case node::stmt_foreach:
            process_stmt_foreach(stm.as<stmt_foreach>(), scp);
            break;
        case node::stmt_switch:
            process_stmt_switch(stm.as<stmt_switch>(), scp);
            break;
        case node::stmt_break:
            process_stmt_break(stm.as<stmt_break>(), scp);
            break;
        case node::stmt_continue:
            process_stmt_continue(stm.as<stmt_continue>(), scp);
            break;
        case node::stmt_return:
            process_stmt_return(stm.as<stmt_return>(), scp);
            break;
        case node::stmt_create:
            process_stmt_create(stm.as<stmt_create>(), scp);
            break;
        case node::stmt_remove:
            process_stmt_remove(stm.as<stmt_remove>(), scp);
            break;
        default:
            break;
    }
}

auto decompiler::process_stmt_list(stmt_list& stm, scope& scp) -> void
{
    for (auto& entry : stm.list)
    {
        process_stmt(*entry, scp);
    }

    for (auto i = 0u; i < stm.list.size();)
    {
        if (stm.list[i]->is<stmt_create>() || stm.list[i]->is<stmt_remove>())
            stm.list.erase(stm.list.begin() + i);
        else
            i++;
    }
}

auto decompiler::process_stmt_comp(stmt_comp& stm, scope& scp) -> void
{
    process_stmt_list(*stm.block, scp);
}

auto decompiler::process_stmt_dev(stmt_dev& stm, scope& scp) -> void
{
    process_stmt_list(*stm.block, scp);
}

auto decompiler::process_stmt_expr(stmt_expr& stm, scope& scp) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            process_expr_increment(stm.value->as<expr_increment>(), scp);
            break;
        case node::expr_decrement:
            process_expr_decrement(stm.value->as<expr_decrement>(), scp);
            break;
        case node::expr_assign:
            process_expr_assign(*reinterpret_cast<expr_assign::ptr*>(&stm.value), scp);
            break;
        case node::expr_call:
            process_expr_call(stm.value->as<expr_call>(), scp);
            break;
        case node::expr_method:
            process_expr_method(stm.value->as<expr_method>(), scp);
            break;
        default:
            break;
    }
}

auto decompiler::process_stmt_endon(stmt_endon& stm, scope& scp) -> void
{
    process_expr(stm.event, scp);
    process_expr(stm.obj, scp);
}

void decompiler::process_stmt_notify(stmt_notify& stm, scope& scp)
{
    process_expr_arguments(*stm.args, scp);
    process_expr(stm.event, scp);
    process_expr(stm.obj, scp);
}

auto decompiler::process_stmt_wait(stmt_wait& stm, scope& scp) -> void
{
    process_expr(stm.time, scp);
}

auto decompiler::process_stmt_waittill(stmt_waittill& stm, scope& scp) -> void
{
    process_expr(stm.event, scp);
    process_expr(stm.obj, scp);

    for (auto& entry : stm.args->list)
    {
        process_expr(entry, scp);
    }
}

auto decompiler::process_stmt_waittillmatch(stmt_waittillmatch& stm, scope& scp) -> void
{
    process_expr_arguments(*stm.args, scp);
    process_expr(stm.event, scp);
    process_expr(stm.obj, scp);
}

auto decompiler::process_stmt_if(stmt_if& stm, scope& scp) -> void
{
    auto scp_then = std::make_unique<scope>();

    process_expr(stm.test, scp);

    scp.transfer_dec(scp_then);

    process_stmt(*stm.body, *scp_then);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_ifelse(stmt_ifelse& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};
    auto abort = scope::abort_return;
    auto scp_then = std::make_unique<scope>();
    auto scp_else = std::make_unique<scope>();

    process_expr(stm.test, scp);

    scp.transfer_dec(scp_then);

    process_stmt(*stm.stmt_if, *scp_then);

    if (scp_then->abort <= scope::abort_return)
    {
        abort = scp_then->abort;

        if (abort == scope::abort_none)
            childs.push_back(scp_then.get());
    }

    scp.transfer_dec(scp_else);

    process_stmt(*stm.stmt_else, *scp_else);

    if (scp_else->abort <= abort)
    {
        abort = scp_else->abort;

        if (abort == scope::abort_none)
            childs.push_back(scp_else.get());
    }

    if (scp.abort == scope::abort_none)
        scp.abort = abort;

    scp.append(childs);

    if (stm.stmt_if->as<stmt_comp>().block->list.size() == 1 && !stm.stmt_if->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.stmt_if = std::move(stm.stmt_if->as<stmt_comp>().block->list.back());
    }

    if (stm.stmt_else->as<stmt_comp>().block->list.size() == 1 && !stm.stmt_else->as<stmt_comp>().block->list[0]->is_special_stmt_noif(false))
    {
        stm.stmt_else = std::move(stm.stmt_else->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_while(stmt_while& stm, scope& scp) -> void
{
    auto scp_body = std::make_unique<scope>();

    process_expr(stm.test, scp);

    scp.transfer_dec(scp_body);

    process_stmt(*stm.body, *scp_body);

    if (stm.test->is<expr_empty>())
        scp.append_dec(scp_body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_dowhile(stmt_dowhile& stm, scope& scp) -> void
{
    auto scp_body = std::make_unique<scope>();

    process_expr(stm.test, scp);

    scp.transfer_dec(scp_body);

    process_stmt(*stm.body, *scp_body);

    if (stm.test->is<expr_empty>())
        scp.append_dec(scp_body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_for(stmt_for& stm, scope& scp) -> void
{
    auto scp_body = std::make_unique<scope>();

    process_stmt(*stm.init, scp);

    if (stm.init->is<stmt_list>() && stm.init->as<stmt_list>().list[0]->is<stmt_expr>())
    {
        stm.init = stmt_expr::make(stm.init->loc(), std::move(stm.init->as<stmt_list>().list[0]->as<stmt_expr>().value));
    }

    scp.transfer_dec(scp_body);

    process_expr(stm.test, scp);

    process_stmt(*stm.body, *scp_body);

    process_stmt(*stm.iter, scp);

    if (stm.iter->is<stmt_list>() && stm.iter->as<stmt_list>().list[0]->is<stmt_expr>())
    {
        stm.iter = stmt_expr::make(stm.iter->loc(), std::move(stm.iter->as<stmt_list>().list[0]->as<stmt_expr>().value));
    }

    if (stm.test->is<expr_empty>())
        scp.append_dec(scp_body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_foreach(stmt_foreach& stm, scope& scp) -> void
{
    auto scp_body = std::make_unique<scope>();

    process_expr(stm.container, scp);
    process_expr(stm.array, scp);
    process_expr(stm.key, scp);

    if ((syntax_ & syntax::foreach_index) && stm.use_key)
    {
        process_expr(stm.index, scp);
    }

    process_stmt(*stm.body->as<stmt_comp>().block->list[0], scp);

    stm.body->as<stmt_comp>().block->list.erase(stm.body->as<stmt_comp>().block->list.begin());

    scp.transfer_dec(scp_body);

    process_expr(stm.value, *scp_body);
    process_stmt(*stm.body, *scp_body);

    if (stm.body->as<stmt_comp>().block->list.size() == 1 && !stm.body->as<stmt_comp>().block->list[0]->is_special_stmt(false))
    {
        stm.body = std::move(stm.body->as<stmt_comp>().block->list.back());
    }
}

auto decompiler::process_stmt_switch(stmt_switch& stm, scope& scp) -> void
{
    auto scopes = std::vector<scope::ptr>{};
    auto childs = std::vector<scope*>{};
    auto has_default = false;

    process_expr(stm.test, scp);

    for (auto& entry : stm.body->block->list)
    {
        if (entry->is<stmt_case>())
        {
            auto scp_case = std::make_unique<scope>();

            scp.transfer_dec(scp_case);

            process_stmt_list(*entry->as<stmt_case>().body, *scp_case);

            if (scp_case->abort == scope::abort_break)
            {
                childs.push_back(scp_case.get());
                scopes.push_back(std::move(scp_case));
            }
        }
        else if (entry->is<stmt_default>())
        {
            has_default = true;
            auto scp_case = std::make_unique<scope>();

            scp.transfer_dec(scp_case);

            process_stmt_list(*entry->as<stmt_default>().body, *scp_case);

            if (scp_case->abort == scope::abort_break)
            {
                childs.push_back(scp_case.get());
                scopes.push_back(std::move(scp_case));
            }
        }
    }

    if (has_default)
    {
        scp.append(childs);
    }
}

auto decompiler::process_stmt_break(stmt_break& /*unused*/, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        scp.abort = scope::abort_break;
    }
}

auto decompiler::process_stmt_continue(stmt_continue& /*unused*/, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        scp.abort = scope::abort_continue;
    }
}

auto decompiler::process_stmt_return(stmt_return& stm, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        scp.abort = scope::abort_return;
    }

    if (!stm.value->is<expr_empty>())
    {
        process_expr(stm.value, scp);
    }
}

auto decompiler::process_stmt_create(stmt_create& stm, scope& scp) -> void
{
    auto var = (eng_->features & feature::hash) ? stm.index : std::format("var_{}", stm.index);
    scp.vars.push_back({ var, static_cast<u8>(scp.create_count), true });
    scp.create_count++;
}

auto decompiler::process_stmt_remove(stmt_remove& stm, scope& scp) -> void
{
    scp.public_count = static_cast<u32>(scp.vars.size() - std::stoi(stm.index));
}

auto decompiler::process_expr(expr::ptr& exp, scope& scp) -> void
{
    switch (exp->kind())
    {
        case node::expr_ternary:
            process_expr_ternary(exp->as<expr_ternary>(), scp);
            break;
        case node::expr_binary:
            process_expr_binary(exp->as<expr_binary>(), scp);
            break;
        case node::expr_complement:
            process_expr_complement(exp->as<expr_complement>(), scp);
            break;
        case node::expr_not:
            process_expr_not(exp->as<expr_not>(), scp);
            break;
        case node::expr_call:
            process_expr_call(exp->as<expr_call>(), scp);
            break;
        case node::expr_method:
            process_expr_method(exp->as<expr_method>(), scp);
            break;
        case node::expr_isdefined:
            process_expr(exp->as<expr_isdefined>().value, scp);
            break;
        case node::expr_istrue:
            process_expr(exp->as<expr_istrue>().value, scp);
            break;
        case node::expr_add_array:
            process_expr_add_array(exp->as<expr_add_array>(), scp);
            break;
        case node::expr_size:
            process_expr_size(exp->as<expr_size>(), scp);
            break;
        case node::expr_tuple:
            process_expr_tuple(exp->as<expr_tuple>(), scp);
            break;
        case node::expr_array:
            process_expr_array(exp->as<expr_array>(), scp);
            break;
        case node::expr_field:
            process_expr_field(exp->as<expr_field>(), scp);
            break;
        case node::expr_vector:
            process_expr_vector(exp->as<expr_vector>(), scp);
            break;
        case node::expr_var_create:
            process_expr_var_create(exp, scp);
            break;
        case node::expr_var_access:
            process_expr_var_access(exp, scp);
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_increment(expr_increment& exp, scope& scp) -> void
{
    process_expr(exp.lvalue, scp);
}

auto decompiler::process_expr_decrement(expr_decrement& exp, scope& scp) -> void
{
    process_expr(exp.lvalue, scp);
}

auto decompiler::process_expr_assign(expr_assign::ptr& exp, scope& scp) -> void
{
    process_expr(exp->rvalue, scp);
    process_expr(exp->lvalue, scp);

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

auto decompiler::process_expr_ternary(expr_ternary& exp, scope& scp) -> void
{
    process_expr(exp.test, scp);
    process_expr(exp.true_expr, scp);
    process_expr(exp.false_expr, scp);
}

auto decompiler::process_expr_binary(expr_binary& exp, scope& scp) -> void
{
    process_expr(exp.lvalue, scp);
    process_expr(exp.rvalue, scp);

    auto prec = exp.lvalue->precedence();

    if (prec && prec < exp.precedence())
    {
        exp.lvalue = expr_paren::make(exp.loc(), std::move(exp.lvalue));
    }

    prec = exp.rvalue->precedence();

    if ((prec && prec < exp.precedence()) || (prec == exp.precedence() && exp.kind() == exp.rvalue->kind()))
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_complement(expr_complement& exp, scope& scp) -> void
{
    process_expr(exp.rvalue, scp);

    if (exp.rvalue->is<expr_binary>())
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_not(expr_not& exp, scope& scp) -> void
{
    process_expr(exp.rvalue, scp);

    if (exp.rvalue->is<expr_binary>())
    {
        exp.rvalue = expr_paren::make(exp.loc(), std::move(exp.rvalue));
    }
}

auto decompiler::process_expr_call(expr_call& exp, scope& scp) -> void
{
    switch (exp.value->kind())
    {
        case node::expr_pointer:
            process_expr_call_pointer(exp.value->as<expr_pointer>(), scp);
            break;
        case node::expr_function:
            process_expr_call_function(exp.value->as<expr_function>(), scp);
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_method(expr_method& exp, scope& scp) -> void
{
    switch (exp.value->kind())
    {
        case node::expr_pointer:
            process_expr_method_pointer(exp.value->as<expr_pointer>(), exp.obj, scp);
            break;
        case node::expr_function:
            process_expr_method_function(exp.value->as<expr_function>(), exp.obj, scp);
            break;
        default:
            break;
    }
}

auto decompiler::process_expr_call_pointer(expr_pointer& exp, scope& scp) -> void
{
    process_expr_arguments(*exp.args, scp);
    process_expr(exp.func, scp);
}

auto decompiler::process_expr_call_function(expr_function& exp, scope& scp) -> void
{
    process_expr_arguments(*exp.args, scp);
}

auto decompiler::process_expr_method_pointer(expr_pointer& exp, expr::ptr& obj, scope& scp) -> void
{
    process_expr_arguments(*exp.args, scp);
    process_expr(obj, scp);
    process_expr(exp.func, scp);
}

auto decompiler::process_expr_method_function(expr_function& exp, expr::ptr& obj, scope& scp) -> void
{
    process_expr_arguments(*exp.args, scp);
    process_expr(obj, scp);
}

auto decompiler::process_expr_arguments(expr_arguments& exp, scope& scp) -> void
{
    for (auto i = exp.list.size(); i > 0; i--)
    {
        process_expr(exp.list[i - 1], scp);
    }
}

auto decompiler::process_expr_add_array(expr_add_array& exp, scope& scp) -> void
{
    for (auto& entry : exp.args->list)
    {
        process_expr(entry, scp);
    }
}

auto decompiler::process_expr_size(expr_size& exp, scope& scp) -> void
{
    process_expr(exp.obj, scp);
}

auto decompiler::process_expr_tuple(expr_tuple& exp, scope& scp) -> void
{
    process_expr(exp.temp, scp);

    for (auto& entry : exp.list)
    {
        process_expr(entry, scp);
    }
}

auto decompiler::process_expr_array(expr_array& exp, scope& scp) -> void
{
    process_expr(exp.key, scp);
    process_expr(exp.obj, scp);
}

auto decompiler::process_expr_field(expr_field& exp, scope& scp) -> void
{
    process_expr(exp.obj, scp);
}

auto decompiler::process_expr_vector(expr_vector& exp, scope& scp) -> void
{
    process_expr(exp.z, scp);
    process_expr(exp.y, scp);
    process_expr(exp.x, scp);
}

auto decompiler::process_expr_var_create(expr::ptr& exp, scope& scp) -> void
{
    for (auto const& entry : exp->as<expr_var_create>().vars)
    {
        auto var = (eng_->features & feature::hash) ? entry : std::format("var_{}", entry);
        scp.vars.push_back({ var, static_cast<u8>(scp.create_count), true });
        scp.create_count++;
    }

    auto var = (eng_->features & feature::hash) ? exp->as<expr_var_create>().index : std::format("var_{}", exp->as<expr_var_create>().index);
    scp.vars.push_back({ var, static_cast<u8>(scp.create_count), true });
    scp.create_count++;

    exp = expr_identifier::make(exp->loc(), var);
}

auto decompiler::process_expr_var_access(expr::ptr& exp, scope& scp) -> void
{
    auto const index = std::stoul(exp->as<expr_var_access>().index);

    if (scp.vars.size() <= index)
    {
        std::cout << std::format("[WRN]: bad variable access {} at {} \n", index, func_->name->value);
    }
    else
    {
        exp = expr_identifier::make(exp->loc(), scp.vars[scp.vars.size() - 1 - index].name);
    }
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

} // namespace xsk::gsc::iw
