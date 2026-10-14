// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/scope_checker.hpp"

namespace xsk::gsc
{

scope_checker::scope_checker(source_env const* env, diagnostics* diag, std::unordered_set<std::string> const* constants, bool dev) : env_{ env }, diag_{ diag }, constants_{ constants }, dev_{ dev }
{
}

auto scope_checker::check(decl_function const& func) -> void
{
    scopes_.clear();
    stackframe_.clear();
    break_blks_.clear();
    continue_blks_.clear();

    auto& body = block(func.body.get());

    for (auto const& param : func.params->list)
    {
        if (param->is<expr_identifier>())
            variable_register(param->as<expr_identifier>(), *body);
    }

    process_stmt_list(*func.body->block, *body);

    // every parameter has its slot before the first statement
    for (auto const& param : func.params->list)
    {
        if (!param->is<expr_identifier>())
            continue;

        if (auto* var = variable_find(param->as<expr_identifier>(), *body); var != nullptr && !var->init)
            variable_initialize(param->as<expr_identifier>(), *body);
    }

    walk_stmt_list(*func.body->block, *body);
}

// --- first walk: the locals of every block ---

auto scope_checker::process_stmt(stmt const& stm, scope& scp) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            process_stmt_list(stm.as<stmt_list>(), scp);
            break;
        case node::stmt_comp:
            process_stmt_list(*stm.as<stmt_comp>().block, scp);
            break;
        case node::stmt_dev:
            // Dropped code declares no locals, so a prod build must not walk it: the
            // variables in there would take stack slots and shift every index after them.
            if (dev_)
                process_stmt_list(*stm.as<stmt_dev>().block, scp);
            break;
        case node::stmt_expr:
            process_stmt_expr(stm.as<stmt_expr>(), scp);
            break;
        case node::stmt_waittill:
            process_stmt_waittill(stm.as<stmt_waittill>(), scp);
            break;
        case node::stmt_if:
            process_stmt_if(stm.as<stmt_if>(), scp);
            break;
        case node::stmt_ifelse:
            process_stmt_ifelse(stm.as<stmt_ifelse>(), scp);
            break;
        case node::stmt_while:
            process_stmt_while(*stm.as<stmt_while>().body, scp, is_constant_condition(*stm.as<stmt_while>().test));
            break;
        case node::stmt_dowhile:
            process_stmt_while(*stm.as<stmt_dowhile>().body, scp, is_constant_condition(*stm.as<stmt_dowhile>().test));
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
            if (scp.abort == scope::abort_none)
            {
                break_blks_.push_back(&scp);
                scp.abort = scope::abort_break;
            }
            break;
        case node::stmt_continue:
            if (scp.abort == scope::abort_none)
            {
                continue_blks_.push_back(&scp);
                scp.abort = scope::abort_continue;
            }
            break;
        case node::stmt_return:
            if (scp.abort == scope::abort_none)
                scp.abort = scope::abort_return;
            break;
        default:
            break;
    }
}

auto scope_checker::process_stmt_list(stmt_list const& stm, scope& scp) -> void
{
    for (auto const& entry : stm.list)
        process_stmt(*entry, scp);
}

// a local comes into being where it is first assigned to
auto scope_checker::process_stmt_expr(stmt_expr const& stm, scope& scp) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            process_expr(*stm.value->as<expr_increment>().lvalue, scp);
            break;
        case node::expr_decrement:
            process_expr(*stm.value->as<expr_decrement>().lvalue, scp);
            break;
        case node::expr_assign:
            process_expr(*stm.value->as<expr_assign>().lvalue, scp);
            break;
        default:
            break;
    }
}

auto scope_checker::process_stmt_waittill(stmt_waittill const& stm, scope& scp) -> void
{
    for (auto const& entry : stm.args->list)
    {
        if (entry->is<expr_identifier>())
            variable_register(entry->as<expr_identifier>(), scp);
    }
}

// what a lone 'if' declares stays inside it
auto scope_checker::process_stmt_if(stmt_if const& stm, scope& scp) -> void
{
    auto& scp_then = block(stm.body.get());

    scp.copy(scp_then);
    process_stmt(*stm.body, *scp_then);

    scp.merge({ scp_then.get() });
}

// what both branches declare is declared after them; a branch that leaves the block
// does not count
auto scope_checker::process_stmt_ifelse(stmt_ifelse const& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};
    auto abort = scope::abort_return;

    auto& scp_then = block(stm.stmt_if.get());
    auto& scp_else = block(stm.stmt_else.get());

    scp.copy(scp_then);
    process_stmt(*stm.stmt_if, *scp_then);

    if (scp_then->abort <= scope::abort_return)
    {
        abort = scp_then->abort;

        if (abort == scope::abort_none)
            childs.push_back(scp_then.get());
    }

    scp.copy(scp_else);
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
    scp.merge(childs);
}

// 'while' and 'do while' alike: what the body declares is declared after the loop
auto scope_checker::process_stmt_while(stmt const& body, scope& scp, bool const_cond) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    auto& scp_body = block(&body);

    scp.copy(scp_body);
    process_stmt(body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto* continue_blk : continue_blks_)
        scp.append({ continue_blk });

    if (const_cond) scp.append(break_blks_);

    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::process_stmt_for(stmt_for const& stm, scope& scp) -> void
{
    auto const const_cond = is_constant_condition(*stm.test);

    auto& scp_body = block(stm.body.get());
    auto& scp_iter = block(stm.iter.get());

    process_stmt(*stm.init, scp);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    scp.copy(scp_body);
    scp.copy(scp_iter);

    process_stmt(*stm.body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto* continue_blk : continue_blks_)
        scp.append({ continue_blk });

    process_stmt(*stm.iter, *scp_iter);

    scp.append({ scp_iter.get() });
    scp.merge({ scp_iter.get() });

    if (const_cond) scp.append(break_blks_);

    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::process_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void
{
    auto const index = static_cast<bool>(env_->syntax & syntax::foreach_index);

    auto& scp_body = block(stm.body.get());
    auto& scp_iter = block(stm.key.get());

    process_expr(*stm.array, scp);

    if (index)
        process_expr(*stm.key, scp);

    if (index && stm.use_key)
        process_expr(*stm.index, scp);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    scp.copy(scp_body);
    scp.copy(scp_iter);

    process_expr(*stm.value, *scp_body);
    process_stmt(*stm.body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto* continue_blk : continue_blks_)
        scp.append({ continue_blk });

    if (!index)
        process_expr(*stm.key, *scp_iter);

    scp.append({ scp_iter.get() });
    scp.merge({ scp_iter.get() });
    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

// only a switch with a default passes anything up: without one no case has to run
auto scope_checker::process_stmt_switch(stmt_switch const& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};
    auto abort = scope::abort_return;
    scope* default_ctx = nullptr;
    auto old_breaks = break_blks_;
    break_blks_.clear();

    for (auto const& entry : stm.body->block->list)
    {
        auto const* body = entry->is<stmt_case>() ? entry->as<stmt_case>().body.get() : (entry->is<stmt_default>() ? entry->as<stmt_default>().body.get() : nullptr);

        if (body == nullptr)
            continue;

        auto& scp_body = block(body);

        scp.copy(scp_body);
        process_stmt_list(*body, *scp_body);

        if (entry->is<stmt_default>())
            default_ctx = scp_body.get();

        if (scp_body->abort != scope::abort_none)
        {
            if (scp_body->abort == scope::abort_break)
            {
                scp_body->abort = scope::abort_none;
                abort = scope::abort_none;
                childs.push_back(scp_body.get());
            }
            else if (scp_body->abort <= abort)
            {
                abort = scp_body->abort;
            }
        }
    }

    if (default_ctx != nullptr)
    {
        if (default_ctx->abort == scope::abort_none)
        {
            break_blks_.push_back(default_ctx);
            childs.push_back(default_ctx);

            if (scp.abort == scope::abort_none)
                scp.abort = abort;
        }

        scp.append(break_blks_);
        scp.merge(childs);
    }

    break_blks_ = old_breaks;
}

auto scope_checker::process_expr(expr const& exp, scope& scp) -> void
{
    if (exp.is<expr_identifier>())
    {
        variable_register(exp.as<expr_identifier>(), scp);
    }
    else if (exp.is<expr_array>())
    {
        process_expr(*exp.as<expr_array>().obj, scp);
    }
    else if (exp.is<expr_tuple>())
    {
        process_expr(*exp.as<expr_tuple>().temp, scp);

        for (auto const& entry : exp.as<expr_tuple>().list)
            process_expr(*entry, scp);
    }
}

// --- second walk: which slots exist, in emission order ---

auto scope_checker::walk_stmt(stmt const& stm, scope& scp) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            walk_stmt_list(stm.as<stmt_list>(), scp);
            break;
        case node::stmt_comp:
            walk_stmt_list(*stm.as<stmt_comp>().block, scp);
            break;
        case node::stmt_dev:
            if (dev_)
                walk_stmt_list(*stm.as<stmt_dev>().block, scp);
            break;
        case node::stmt_expr:
            walk_stmt_expr(*stm.as<stmt_expr>().value, scp);
            break;
        case node::stmt_endon:
            read(*stm.as<stmt_endon>().event, scp);
            read(*stm.as<stmt_endon>().obj, scp);
            break;
        case node::stmt_notify:
            walk_arguments(*stm.as<stmt_notify>().args, scp);
            read(*stm.as<stmt_notify>().event, scp);
            read(*stm.as<stmt_notify>().obj, scp);
            break;
        case node::stmt_wait:
            read(*stm.as<stmt_wait>().time, scp);
            break;
        case node::stmt_waittill:
            read(*stm.as<stmt_waittill>().event, scp);
            read(*stm.as<stmt_waittill>().obj, scp);

            // the event stores into these, which gives each its slot
            for (auto const& entry : stm.as<stmt_waittill>().args->list)
            {
                if (entry->is<expr_identifier>())
                    variable_create(entry->as<expr_identifier>(), scp);
            }
            break;
        case node::stmt_waittillmatch:
            walk_arguments(*stm.as<stmt_waittillmatch>().args, scp);
            read(*stm.as<stmt_waittillmatch>().event, scp);
            read(*stm.as<stmt_waittillmatch>().obj, scp);
            break;
        case node::stmt_if:
        {
            read(*stm.as<stmt_if>().test, scp);

            auto& scp_body = scopes_.at(stm.as<stmt_if>().body.get());

            scp.transfer(scp_body);
            walk_stmt(*stm.as<stmt_if>().body, *scp_body);
            break;
        }
        case node::stmt_ifelse:
            walk_stmt_ifelse(stm.as<stmt_ifelse>(), scp);
            break;
        case node::stmt_while:
            walk_stmt_while(stm.as<stmt_while>(), scp);
            break;
        case node::stmt_dowhile:
            walk_stmt_dowhile(stm.as<stmt_dowhile>(), scp);
            break;
        case node::stmt_for:
            walk_stmt_for(stm.as<stmt_for>(), scp);
            break;
        case node::stmt_foreach:
            walk_stmt_foreach(stm.as<stmt_foreach>(), scp);
            break;
        case node::stmt_switch:
            walk_stmt_switch(stm.as<stmt_switch>(), scp);
            break;
        case node::stmt_break:
            if (scp.abort == scope::abort_none)
            {
                break_blks_.push_back(&scp);
                scp.abort = scope::abort_break;
            }
            break;
        case node::stmt_continue:
            if (scp.abort == scope::abort_none)
            {
                continue_blks_.push_back(&scp);
                scp.abort = scope::abort_continue;
            }
            break;
        case node::stmt_return:
            if (scp.abort == scope::abort_none)
                scp.abort = scope::abort_return;

            read(*stm.as<stmt_return>().value, scp);
            break;
        case node::stmt_prof_begin:
            walk_arguments(*stm.as<stmt_prof_begin>().args, scp);
            break;
        case node::stmt_prof_end:
            walk_arguments(*stm.as<stmt_prof_end>().args, scp);
            break;
        case node::stmt_assert:
            walk_arguments(*stm.as<stmt_assert>().args, scp);
            break;
        case node::stmt_assertex:
            walk_arguments(*stm.as<stmt_assertex>().args, scp);
            break;
        case node::stmt_assertmsg:
            walk_arguments(*stm.as<stmt_assertmsg>().args, scp);
            break;
        default:
            break;
    }
}

auto scope_checker::walk_stmt_list(stmt_list const& stm, scope& scp) -> void
{
    for (auto const& entry : stm.list)
        walk_stmt(*entry, scp);
}

auto scope_checker::walk_stmt_expr(expr const& exp, scope& scp) -> void
{
    switch (exp.kind())
    {
        case node::expr_increment:
            walk_ref(*exp.as<expr_increment>().lvalue, scp, false);
            break;
        case node::expr_decrement:
            walk_ref(*exp.as<expr_decrement>().lvalue, scp, false);
            break;
        case node::expr_assign:
            walk_assign(exp.as<expr_assign>(), scp);
            break;
        default:
            read(exp, scp);
            break;
    }
}

auto scope_checker::walk_stmt_ifelse(stmt_ifelse const& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};

    read(*stm.test, scp);

    auto& scp_then = scopes_.at(stm.stmt_if.get());

    scp.transfer(scp_then);
    walk_stmt(*stm.stmt_if, *scp_then);

    if (scp_then->abort == scope::abort_none)
        childs.push_back(scp_then.get());

    auto& scp_else = scopes_.at(stm.stmt_else.get());

    scp.transfer(scp_else);
    walk_stmt(*stm.stmt_else, *scp_else);

    if (scp_else->abort == scope::abort_none)
        childs.push_back(scp_else.get());

    scp.init(childs);
}

auto scope_checker::walk_stmt_while(stmt_while const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    auto& scp_body = scopes_.at(stm.body.get());

    // the slots of the body are made before the loop, so they exist after it too
    scp.transfer(scp_body);
    create_local_vars(*scp_body);
    scp.init(scp_body);

    auto const const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
        read(*stm.test, scp);

    walk_stmt(*stm.body, *scp_body);

    if (const_cond)
        scp.init(break_blks_);

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::walk_stmt_dowhile(stmt_dowhile const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);
    create_local_vars(*scp_body);
    scp.init(scp_body);

    walk_stmt(*stm.body, *scp_body);

    auto const const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
        read(*stm.test, scp);

    if (const_cond)
        scp.init(break_blks_);

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::walk_stmt_for(stmt_for const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    walk_stmt(*stm.init, scp);

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);
    create_local_vars(*scp_body);
    scp.init(scp_body);

    auto& scp_iter = scopes_.at(stm.iter.get());

    scp.transfer(scp_iter);

    auto const const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
        read(*stm.test, scp);

    walk_stmt(*stm.body, *scp_body);

    if (scp_body->abort == scope::abort_none)
        continue_blks_.push_back(scp_body.get());

    scp_iter->init(continue_blks_);
    walk_stmt(*stm.iter, *scp_iter);

    if (const_cond)
        scp.init(break_blks_);

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::walk_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void
{
    auto const index = static_cast<bool>(env_->syntax & syntax::foreach_index);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    // array = container; key = getfirstarraykey( array );
    read(*stm.container, scp);
    walk_ref(*stm.array, scp, true);
    read(*stm.array, scp);
    walk_ref(*stm.key, scp, true);

    if (index && stm.use_key)
        walk_ref(*stm.index, scp, true);

    auto& scp_body = scopes_.at(stm.body.get());
    auto& scp_iter = scopes_.at(stm.key.get());

    scp.transfer(scp_body);
    create_local_vars(*scp_body);
    scp.init(scp_body);

    scp.transfer(scp_iter);

    // while ( isdefined( key ) ) { value = array[key]; ... }
    read(*stm.key, scp);
    read(*stm.key, *scp_body);
    read(*stm.array, *scp_body);
    walk_ref(*stm.value, *scp_body, true);

    if (index && stm.use_key)
    {
        read(*stm.key, *scp_body);
        walk_ref(*stm.index, *scp_body, true);
    }

    walk_stmt(*stm.body, *scp_body);

    if (scp_body->abort == scope::abort_none)
        continue_blks_.push_back(scp_body.get());

    // key = getnextarraykey( array, key );
    scp_iter->init(continue_blks_);
    read(*stm.key, *scp_iter);
    read(*stm.array, *scp_iter);
    walk_ref(*stm.key, *scp_iter, true);

    // the hidden locals are cleared after the loop, which reads them once more
    read(*stm.array, scp);

    if (index || !stm.use_key)
        read(*stm.key, scp);

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto scope_checker::walk_stmt_switch(stmt_switch const& stm, scope& scp) -> void
{
    read(*stm.test, scp);

    auto old_breaks = break_blks_;
    break_blks_.clear();

    scope* default_ctx = nullptr;

    for (auto const& entry : stm.body->block->list)
    {
        auto const* body = entry->is<stmt_case>() ? entry->as<stmt_case>().body.get() : (entry->is<stmt_default>() ? entry->as<stmt_default>().body.get() : nullptr);

        if (body == nullptr)
            continue;

        auto& scp_body = scopes_.at(body);

        if (entry->is<stmt_default>())
            default_ctx = scp_body.get();

        scp.transfer(scp_body);
        walk_stmt_list(*body, *scp_body);
    }

    if (default_ctx != nullptr)
    {
        if (default_ctx->abort == scope::abort_none)
            break_blks_.push_back(default_ctx);

        scp.init(break_blks_);
    }

    break_blks_ = old_breaks;
}

auto scope_checker::walk_assign(expr_assign const& exp, scope& scp) -> void
{
    if (exp.oper != expr_assign::op::eq)
    {
        // 'a += b' reads a before it stores into it
        read(*exp.lvalue, scp);
        read(*exp.rvalue, scp);
        walk_ref(*exp.lvalue, scp, true);
        return;
    }

    if (exp.lvalue->is<expr_tuple>())
    {
        auto const& tuple = exp.lvalue->as<expr_tuple>();

        // temp = rvalue; a = temp[0]; b = temp[1]; and then temp is cleared
        read(*exp.rvalue, scp);
        walk_ref(*tuple.temp, scp, true);

        for (auto const& entry : tuple.list)
        {
            read(*tuple.temp, scp);
            walk_ref(*entry, scp, true);
        }

        read(*tuple.temp, scp);
        return;
    }

    if (exp.rvalue->is<expr_undefined>() && exp.lvalue->is<expr_array>())
    {
        // 'a[0] = undefined' removes the element, and there has to be an array to
        // remove it from: this one does not make it
        auto const& elem = exp.lvalue->as<expr_array>();

        read(*elem.key, scp);

        if (!elem.obj->is<expr_game>())
            walk_ref(*elem.obj, scp, false);

        return;
    }

    if (!exp.rvalue->is<expr_undefined>())
        read(*exp.rvalue, scp);

    walk_ref(*exp.lvalue, scp, true);
}

// A reference to a variable, to store into it when 'set' is on. Storing into a
// local that has no slot yet is what gives it one.
auto scope_checker::walk_ref(expr const& exp, scope& scp, bool set) -> void
{
    switch (exp.kind())
    {
        case node::expr_identifier:
            walk_local_ref(exp.as<expr_identifier>(), scp, set);
            break;
        case node::expr_field:
            read(*exp.as<expr_field>().obj, scp);
            break;
        case node::expr_array:
        {
            auto const& obj = *exp.as<expr_array>().obj;

            read(*exp.as<expr_array>().key, scp);

            if (obj.is<expr_identifier>())
            {
                // 'a[0] = 1' makes the array when a has no slot yet
                walk_local_ref(obj.as<expr_identifier>(), scp, true);
            }
            else if (obj.is<expr_array>() || obj.is<expr_field>())
            {
                walk_ref(obj, scp, false);
            }
            else
            {
                read(obj, scp);
            }
            break;
        }
        default:
            break;
    }
}

auto scope_checker::walk_local_ref(expr_identifier const& exp, scope& scp, bool set) -> void
{
    // storing into a constant is the checker's to report
    if (constants_->contains(exp.value))
        return;

    auto const* var = variable_find(exp, scp);

    if (var == nullptr)
        return;

    if (set && !var->init)
        variable_initialize(exp, scp);
    else
        variable_access(exp, scp);
}

auto scope_checker::walk_arguments(expr_arguments const& args, scope& scp) -> void
{
    for (auto const& entry : args.list)
        read(*entry, scp);
}

auto scope_checker::walk_call(call const& exp, scope& scp) -> void
{
    if (exp.is<expr_function>())
    {
        walk_arguments(*exp.as<expr_function>().args, scp);
    }
    else if (exp.is<expr_pointer>())
    {
        walk_arguments(*exp.as<expr_pointer>().args, scp);
        read(*exp.as<expr_pointer>().func, scp);
    }
}

// An expression evaluated for its value: every local in it has to have a slot.
auto scope_checker::read(expr const& exp, scope& scp) -> void
{
    switch (exp.kind())
    {
        case node::expr_identifier:
            // a constant is its value, not a local
            if (!constants_->contains(exp.as<expr_identifier>().value))
                variable_access(exp.as<expr_identifier>(), scp);
            break;
        case node::expr_vector:
            read(*exp.as<expr_vector>().x, scp);
            read(*exp.as<expr_vector>().y, scp);
            read(*exp.as<expr_vector>().z, scp);
            break;
        case node::expr_paren:
            read(*exp.as<expr_paren>().value, scp);
            break;
        case node::expr_size:
            read(*exp.as<expr_size>().obj, scp);
            break;
        case node::expr_field:
            read(*exp.as<expr_field>().obj, scp);
            break;
        case node::expr_array:
            read(*exp.as<expr_array>().key, scp);
            read(*exp.as<expr_array>().obj, scp);
            break;
        case node::expr_istrue:
            read(*exp.as<expr_istrue>().value, scp);
            break;
        case node::expr_isdefined:
            read(*exp.as<expr_isdefined>().value, scp);
            break;
        case node::expr_add_array:
            walk_arguments(*exp.as<expr_add_array>().args, scp);
            break;
        case node::expr_call:
            walk_call(*exp.as<expr_call>().value, scp);
            break;
        case node::expr_method:
            walk_call(*exp.as<expr_method>().value, scp);
            read(*exp.as<expr_method>().obj, scp);
            break;
        case node::expr_complement:
            read(*exp.as<expr_complement>().rvalue, scp);
            break;
        case node::expr_negate:
            read(*exp.as<expr_negate>().rvalue, scp);
            break;
        case node::expr_cast:
            read(*exp.as<expr_cast>().rvalue, scp);
            break;
        case node::expr_not:
            read(*exp.as<expr_not>().rvalue, scp);
            break;
        case node::expr_binary:
            read(*exp.as<expr_binary>().lvalue, scp);
            read(*exp.as<expr_binary>().rvalue, scp);
            break;
        case node::expr_ternary:
            read(*exp.as<expr_ternary>().test, scp);
            read(*exp.as<expr_ternary>().true_expr, scp);
            read(*exp.as<expr_ternary>().false_expr, scp);
            break;
        default:
            break;
    }
}

// the slots a block declares past what was there when it began
auto scope_checker::create_local_vars(scope& scp) -> void
{
    for (auto i = scp.create_count; i < scp.public_count; i++)
        scp.vars[i].init = true;

    scp.create_count = scp.public_count;
}

// a test that is always true: the loop only ends on a break
auto scope_checker::is_constant_condition(expr const& exp) const -> bool
{
    if (exp.is<expr_empty>() || exp.is<expr_true>())
        return true;

    // strtoull saturates instead of throwing, and a saturated value is non-zero either way
    return exp.is<expr_integer>() && std::strtoull(exp.as<expr_integer>().value.data(), nullptr, 0) != 0;
}

auto scope_checker::variable_register(expr_identifier const& exp, scope& scp) -> void
{
    if (std::ranges::find(scp.vars, exp.value, &scope::var::name) != scp.vars.end())
        return;

    // one slot number per name in the function, whichever blocks declare it
    auto const it = std::ranges::find(stackframe_, exp.value);
    auto const create = static_cast<u8>(it - stackframe_.begin());

    if (it == stackframe_.end())
        stackframe_.push_back(exp.value);

    scp.vars.push_back({ exp.value, create, false });
}

auto scope_checker::variable_find(expr_identifier const& exp, scope& scp) -> scope::var*
{
    auto const it = std::ranges::find(scp.vars, exp.value, &scope::var::name);

    if (it != scp.vars.end())
        return &*it;

    diag_->error(exp.loc(), std::format("local variable '{}' not found", exp.value), {}, "unknown-local");
    return nullptr;
}

// gives a local its slot, and with it every local declared before it that has none
auto scope_checker::variable_initialize(expr_identifier const& exp, scope& scp) -> void
{
    auto const* var = variable_find(exp, scp);

    if (var == nullptr || var->init)
        return;

    auto const index = static_cast<u32>(var - scp.vars.data());

    for (auto i = 0u; i <= index; i++)
        scp.vars[i].init = true;

    scp.create_count = index + 1;
}

auto scope_checker::variable_create(expr_identifier const& exp, scope& scp) -> void
{
    auto* var = variable_find(exp, scp);

    if (var == nullptr || var->init)
        return;

    var->init = true;
    scp.create_count++;
}

auto scope_checker::variable_access(expr_identifier const& exp, scope& scp) -> void
{
    auto const* var = variable_find(exp, scp);

    if (var != nullptr && !var->init)
        diag_->error(exp.loc(), std::format("local variable '{}' not initialized", exp.value), {}, "uninitialized-local");
}

auto scope_checker::block(node const* key) -> scope::ptr&
{
    return scopes_.insert({ key, std::make_unique<scope>() }).first->second;
}

} // namespace xsk::gsc
