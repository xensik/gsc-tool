// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/frame_checker.hpp"

namespace xsk::gsc
{

frame_checker::frame_checker(source_env const* env, diagnostics* diag, std::unordered_set<std::string> const* constants) : env_{ env }, diag_{ diag }, constants_{ constants }
{
}

auto frame_checker::check(decl_function const& func) -> void
{
    frame_.clear();
    assigned_.clear();

    // a parameter is a local that arrives assigned
    for (auto const& param : func.params->list)
    {
        if (param->is<expr_identifier>())
            assigned_.insert(param->as<expr_identifier>().value);
        else if (param->is<expr_assign>())
            assigned_.insert(param->as<expr_assign>().lvalue->as<expr_identifier>().value);
        else if (param->is<expr_reference>())
            assigned_.insert(param->as<expr_reference>().name->value);
        else if (param->is<expr_ellipsis>())
            assigned_.insert("vararg");
    }

    frame_ = assigned_;
    collect_stmt(*func.body, frame_);

    for (auto const& param : func.params->list)
    {
        if (param->is<expr_assign>())
            read(*param->as<expr_assign>().rvalue);
    }

    walk_stmt_list(*func.body->block);
}

// --- the frame: every name something in the statement assigns to ---

auto frame_checker::collect_stmt(stmt const& stm, std::unordered_set<std::string>& out) const -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            for (auto const& entry : stm.as<stmt_list>().list)
                collect_stmt(*entry, out);
            break;
        case node::stmt_comp:
            collect_stmt(*stm.as<stmt_comp>().block, out);
            break;
        case node::stmt_dev:
            collect_stmt(*stm.as<stmt_dev>().block, out);
            break;
        case node::stmt_expr:
        {
            auto const& value = *stm.as<stmt_expr>().value;

            if (value.is<expr_assign>())
                collect_expr(*value.as<expr_assign>().lvalue, out);
            else if (value.is<expr_increment>())
                collect_expr(*value.as<expr_increment>().lvalue, out);
            else if (value.is<expr_decrement>())
                collect_expr(*value.as<expr_decrement>().lvalue, out);
            else if (value.is<expr_const>() && (env_->syntax & syntax::t7))
                out.insert(value.as<expr_const>().lvalue->value); // stock t7 reserves a slot for a constant

            break;
        }
        case node::stmt_waittill:
            for (auto const& entry : stm.as<stmt_waittill>().args->list)
            {
                if (entry->is<expr_identifier>())
                    out.insert(entry->as<expr_identifier>().value);
            }
            break;
        case node::stmt_if:
            collect_stmt(*stm.as<stmt_if>().body, out);
            break;
        case node::stmt_ifelse:
            collect_stmt(*stm.as<stmt_ifelse>().stmt_if, out);
            collect_stmt(*stm.as<stmt_ifelse>().stmt_else, out);
            break;
        case node::stmt_while:
            collect_stmt(*stm.as<stmt_while>().body, out);
            break;
        case node::stmt_dowhile:
            collect_stmt(*stm.as<stmt_dowhile>().body, out);
            break;
        case node::stmt_for:
            collect_stmt(*stm.as<stmt_for>().init, out);
            collect_stmt(*stm.as<stmt_for>().body, out);
            collect_stmt(*stm.as<stmt_for>().iter, out);
            break;
        case node::stmt_foreach:
        {
            auto const& loop = stm.as<stmt_foreach>();

            collect_expr(*loop.key, out);
            collect_expr(*loop.value, out);
            collect_expr(*loop.array, out);

            // stock t7 keeps the next key in a hidden local of its own
            if ((env_->syntax & syntax::foreach_line) && loop.key->is<expr_identifier>())
                out.insert("__new_" + loop.key->as<expr_identifier>().value);

            collect_stmt(*loop.body, out);
            break;
        }
        case node::stmt_switch:
            for (auto const& entry : stm.as<stmt_switch>().body->block->list)
            {
                if (entry->is<stmt_case>())
                    collect_stmt(*entry->as<stmt_case>().body, out);
                else if (entry->is<stmt_default>())
                    collect_stmt(*entry->as<stmt_default>().body, out);
            }
            break;
        default:
            break;
    }
}

// the name an assignment makes a local of: the variable itself, or the base of 'a[0]'
auto frame_checker::collect_expr(expr const& exp, std::unordered_set<std::string>& out) const -> void
{
    if (exp.is<expr_identifier>())
    {
        out.insert(exp.as<expr_identifier>().value);
    }
    else if (exp.is<expr_array>())
    {
        collect_expr(*exp.as<expr_array>().obj, out);
    }
    else if (exp.is<expr_field>() && (env_->syntax & syntax::t7))
    {
        // stock t7 makes a local out of 'name.field = value' even when nothing assigns 'name'
        collect_expr(*exp.as<expr_field>().obj, out);
    }
}

// --- the walk, in the order the code runs ---

auto frame_checker::walk_stmt(stmt const& stm) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            walk_stmt_list(stm.as<stmt_list>());
            break;
        case node::stmt_comp:
            walk_stmt_list(*stm.as<stmt_comp>().block);
            break;
        case node::stmt_dev:
            walk_stmt_list(*stm.as<stmt_dev>().block);
            break;
        case node::stmt_expr:
            walk_stmt_expr(*stm.as<stmt_expr>().value);
            break;
        case node::stmt_endon:
            read(*stm.as<stmt_endon>().obj);
            read(*stm.as<stmt_endon>().event);
            break;
        case node::stmt_notify:
            read(*stm.as<stmt_notify>().obj);
            read(*stm.as<stmt_notify>().event);
            read_arguments(*stm.as<stmt_notify>().args);
            break;
        case node::stmt_wait:
            read(*stm.as<stmt_wait>().time);
            break;
        case node::stmt_waitrealtime:
            read(*stm.as<stmt_waitrealtime>().time);
            break;
        case node::stmt_waittill:
            read(*stm.as<stmt_waittill>().obj);
            read(*stm.as<stmt_waittill>().event);

            for (auto const& entry : stm.as<stmt_waittill>().args->list)
            {
                if (entry->is<expr_identifier>())
                    assigned_.insert(entry->as<expr_identifier>().value);
            }
            break;
        case node::stmt_waittillmatch:
            read(*stm.as<stmt_waittillmatch>().obj);
            read(*stm.as<stmt_waittillmatch>().event);
            read_arguments(*stm.as<stmt_waittillmatch>().args);
            break;
        case node::stmt_if:
            read(*stm.as<stmt_if>().test);
            walk_stmt(*stm.as<stmt_if>().body);
            break;
        case node::stmt_ifelse:
            read(*stm.as<stmt_ifelse>().test);
            walk_stmt(*stm.as<stmt_ifelse>().stmt_if);
            walk_stmt(*stm.as<stmt_ifelse>().stmt_else);
            break;
        case node::stmt_while:
            walk_loop(*stm.as<stmt_while>().body, nullptr);
            read(*stm.as<stmt_while>().test);
            walk_stmt(*stm.as<stmt_while>().body);
            break;
        case node::stmt_dowhile:
            walk_loop(*stm.as<stmt_dowhile>().body, nullptr);
            walk_stmt(*stm.as<stmt_dowhile>().body);
            read(*stm.as<stmt_dowhile>().test);
            break;
        case node::stmt_for:
            walk_stmt(*stm.as<stmt_for>().init);
            walk_loop(*stm.as<stmt_for>().body, stm.as<stmt_for>().iter.get());
            read(*stm.as<stmt_for>().test);
            walk_stmt(*stm.as<stmt_for>().body);
            walk_stmt(*stm.as<stmt_for>().iter);
            break;
        case node::stmt_foreach:
        {
            auto const& loop = stm.as<stmt_foreach>();

            read(*loop.container);
            store(*loop.array);
            store(*loop.key);
            store(*loop.value);
            walk_loop(*loop.body, nullptr);
            walk_stmt(*loop.body);
            break;
        }
        case node::stmt_switch:
            read(*stm.as<stmt_switch>().test);

            for (auto const& entry : stm.as<stmt_switch>().body->block->list)
            {
                if (entry->is<stmt_case>())
                    walk_stmt_list(*entry->as<stmt_case>().body);
                else if (entry->is<stmt_default>())
                    walk_stmt_list(*entry->as<stmt_default>().body);
            }
            break;
        case node::stmt_return:
            read(*stm.as<stmt_return>().value);
            break;
        case node::stmt_prof_begin:
            read_arguments(*stm.as<stmt_prof_begin>().args);
            break;
        case node::stmt_prof_end:
            read_arguments(*stm.as<stmt_prof_end>().args);
            break;
        default:
            break;
    }
}

auto frame_checker::walk_stmt_list(stmt_list const& stm) -> void
{
    for (auto const& entry : stm.list)
        walk_stmt(*entry);
}

auto frame_checker::walk_stmt_expr(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_assign:
            // 'a += b' reads a before it stores into it
            if (exp.as<expr_assign>().oper != expr_assign::op::eq)
                read(*exp.as<expr_assign>().lvalue);

            read(*exp.as<expr_assign>().rvalue);
            store(*exp.as<expr_assign>().lvalue);
            break;
        case node::expr_increment:
            read(*exp.as<expr_increment>().lvalue);
            store(*exp.as<expr_increment>().lvalue);
            break;
        case node::expr_decrement:
            read(*exp.as<expr_decrement>().lvalue);
            store(*exp.as<expr_decrement>().lvalue);
            break;
        case node::expr_const:
            read(*exp.as<expr_const>().rvalue);
            break;
        default:
            read(exp);
            break;
    }
}

// A loop can run its body before the code above it in the text runs again, so what
// the body assigns counts as assigned from the top of the loop on.
auto frame_checker::walk_loop(stmt const& body, stmt const* iter) -> void
{
    collect_stmt(body, assigned_);

    if (iter != nullptr)
        collect_stmt(*iter, assigned_);
}

auto frame_checker::store(expr const& exp) -> void
{
    if (exp.is<expr_identifier>())
    {
        assigned_.insert(exp.as<expr_identifier>().value);
    }
    else if (exp.is<expr_array>())
    {
        read(*exp.as<expr_array>().key);

        // 'a[0] = 1' makes the array when a holds nothing yet
        if (exp.as<expr_array>().obj->is<expr_identifier>())
            assigned_.insert(exp.as<expr_array>().obj->as<expr_identifier>().value);
        else
            store(*exp.as<expr_array>().obj);
    }
    else if (exp.is<expr_field>())
    {
        // 'name.field = value' on a name nothing assigns is something stock source
        // does, so the name is checked for existing and for nothing more
        if (exp.as<expr_field>().obj->is<expr_identifier>())
            read_local(exp.as<expr_field>().obj->as<expr_identifier>(), false);
        else
            read(*exp.as<expr_field>().obj);
    }
}

auto frame_checker::read(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_identifier:
            read_local(exp.as<expr_identifier>(), true);
            break;
        case node::expr_isdefined:
            // asking whether a local holds anything is the one read that expects it might not
            if (exp.as<expr_isdefined>().value->is<expr_identifier>())
                read_local(exp.as<expr_isdefined>().value->as<expr_identifier>(), false);
            else
                read(*exp.as<expr_isdefined>().value);
            break;
        case node::expr_vector:
            read(*exp.as<expr_vector>().x);
            read(*exp.as<expr_vector>().y);
            read(*exp.as<expr_vector>().z);
            break;
        case node::expr_paren:
            read(*exp.as<expr_paren>().value);
            break;
        case node::expr_size:
            read(*exp.as<expr_size>().obj);
            break;
        case node::expr_field:
            read(*exp.as<expr_field>().obj);
            break;
        case node::expr_array:
            read(*exp.as<expr_array>().obj);
            read(*exp.as<expr_array>().key);
            break;
        case node::expr_getnextarraykey:
            read(*exp.as<expr_getnextarraykey>().arg1);
            read(*exp.as<expr_getnextarraykey>().arg2);
            break;
        case node::expr_vectorscale:
            read(*exp.as<expr_vectorscale>().arg1);
            read(*exp.as<expr_vectorscale>().arg2);
            break;
        case node::expr_getfirstarraykey:
            read(*exp.as<expr_getfirstarraykey>().arg);
            break;
        case node::expr_getdvarcoloralpha:
            read(*exp.as<expr_getdvarcoloralpha>().arg);
            break;
        case node::expr_getdvarcolorblue:
            read(*exp.as<expr_getdvarcolorblue>().arg);
            break;
        case node::expr_getdvarcolorgreen:
            read(*exp.as<expr_getdvarcolorgreen>().arg);
            break;
        case node::expr_getdvarcolorred:
            read(*exp.as<expr_getdvarcolorred>().arg);
            break;
        case node::expr_getdvarvector:
            read(*exp.as<expr_getdvarvector>().arg);
            break;
        case node::expr_getdvarfloat:
            read(*exp.as<expr_getdvarfloat>().arg);
            break;
        case node::expr_getdvarint:
            read(*exp.as<expr_getdvarint>().arg);
            break;
        case node::expr_getdvar:
            read(*exp.as<expr_getdvar>().arg);
            break;
        case node::expr_abs:
            read(*exp.as<expr_abs>().arg);
            break;
        case node::expr_vectortoangles:
            read(*exp.as<expr_vectortoangles>().arg);
            break;
        case node::expr_angleclamp180:
            read(*exp.as<expr_angleclamp180>().arg);
            break;
        case node::expr_anglestoforward:
            read(*exp.as<expr_anglestoforward>().arg);
            break;
        case node::expr_anglestoright:
            read(*exp.as<expr_anglestoright>().arg);
            break;
        case node::expr_anglestoup:
            read(*exp.as<expr_anglestoup>().arg);
            break;
        case node::expr_call:
        case node::expr_method:
        {
            auto const& value = exp.is<expr_call>() ? *exp.as<expr_call>().value : *exp.as<expr_method>().value;

            if (exp.is<expr_method>())
                read(*exp.as<expr_method>().obj);

            if (value.is<expr_function>())
            {
                read_arguments(*value.as<expr_function>().args);
            }
            else if (value.is<expr_pointer>())
            {
                read(*value.as<expr_pointer>().func);
                read_arguments(*value.as<expr_pointer>().args);
            }
            else if (value.is<expr_member>())
            {
                read(*value.as<expr_member>().obj);
                read_arguments(*value.as<expr_member>().args);
            }
            break;
        }
        case node::expr_complement:
            read(*exp.as<expr_complement>().rvalue);
            break;
        case node::expr_negate:
            read(*exp.as<expr_negate>().rvalue);
            break;
        case node::expr_cast:
            read(*exp.as<expr_cast>().rvalue);
            break;
        case node::expr_not:
            read(*exp.as<expr_not>().rvalue);
            break;
        case node::expr_binary:
            read(*exp.as<expr_binary>().lvalue);
            read(*exp.as<expr_binary>().rvalue);
            break;
        case node::expr_ternary:
            read(*exp.as<expr_ternary>().test);
            read(*exp.as<expr_ternary>().true_expr);
            read(*exp.as<expr_ternary>().false_expr);
            break;
        default:
            break;
    }
}

auto frame_checker::read_arguments(expr_arguments const& args) -> void
{
    for (auto const& entry : args.list)
        read(*entry);
}

auto frame_checker::read_local(expr_identifier const& exp, bool warn) -> void
{
    // a constant is its value, and t7 has one name that is the function's own
    if (constants_->contains(exp.value) || ((env_->syntax & syntax::t7) && exp.value == "__function__"))
        return;

    if (!frame_.contains(exp.value))
    {
        if (env_->syntax & syntax::known_locals)
            diag_->error(exp.loc(), std::format("local variable '{}' not found", exp.value), {}, "unknown-local");
        else if (assigned_.insert(exp.value).second)
            diag_->warning(exp.loc(), std::format("local variable '{}' is never assigned, it reads undefined", exp.value), {}, "unknown-local");
    }
    else if (warn && assigned_.insert(exp.value).second)
    {
        // said once per local: from here on the function is read as if it had been assigned
        diag_->warning(exp.loc(), std::format("local variable '{}' is read before it is assigned", exp.value), {}, "read-before-assign");
    }
}

} // namespace xsk::gsc
