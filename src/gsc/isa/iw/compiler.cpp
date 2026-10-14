// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/iw/compiler.hpp"

namespace xsk::gsc::iw
{

namespace
{

// where a label points until it is placed
constexpr auto unplaced = std::numeric_limits<u32>::max();

} // namespace

compiler::compiler(engine const* eng, source_env const* env, analysis const* names, diagnostics* diag, bool dev) : eng_{ eng }, env_{ env }, names_{ names }, diag_{ diag }, dev_{ dev }
{
}

auto compiler::compile(program const& data) -> assembly
{
    emit_program(data);
    return std::move(assembly_);
}

// reports where the script is wrong, and gives up on it
auto compiler::fail(location const& loc, std::string const& message) const -> void
{
    diag_->error(loc, message);
    throw error(message);
}

auto compiler::emit_program(program const& prog) -> void
{
    assembly_ = assembly{};
    constants_.clear();
    developer_thread_ = false;
    animload_ = false;
    animname_ = {};
    debug_pos_ = { .line = 0, .column = 0 };

    developer_thread_ = false;

    for (auto const& dec : prog.declarations)
    {
        emit_decl(*dec);
    }
}

// A '/# #/' block is developer-only code. It is lexed and parsed in both builds so that
// its syntax is checked either way, and a prod build drops it here instead.
auto compiler::drop_dev() const -> bool
{
    return developer_thread_ && !dev_;
}

auto compiler::emit_decl(decl const& dec) -> void
{
    if (dec.is<decl_dev_begin>())
    {
        developer_thread_ = true;
        return;
    }

    if (dec.is<decl_dev_end>())
    {
        developer_thread_ = false;
        return;
    }

    if (drop_dev())
        return;

    switch (dec.kind())
    {
        case node::decl_usingtree:
            emit_decl_usingtree(dec.as<decl_usingtree>());
            break;
        case node::decl_constant:
            emit_decl_constant(dec.as<decl_constant>());
            break;
        case node::decl_function:
            emit_decl_function(dec.as<decl_function>());
            break;
        default:
            fail(dec.loc(), "unknown declaration");
    }
}

auto compiler::emit_decl_usingtree(decl_usingtree const& animtree) -> void
{
    if (developer_thread_)
        fail(animtree.loc(), "cannot put #using_animtree inside developer comment");

    animname_ = animtree.name->value;
    animload_ = false;
}

auto compiler::emit_decl_constant(decl_constant const& constant) -> void
{
    auto const it = constants_.find(constant.name->value);

    if (it != constants_.end())
        fail(constant.loc(), std::format("duplicated constant '{}'", constant.name->value));

    constants_.insert({ constant.name->value, constant.value.get() });
}

auto compiler::emit_decl_function(decl_function const& func) -> void
{
    label_idx_ = 0;
    can_break_ = false;
    can_continue_ = false;
    scopes_.clear();
    stackframe_.clear();
    break_blks_.clear();
    continue_blks_.clear();

    function_ = function{};
    ids_.clear();
    placed_.clear();
    function_.name = func.name->value;

    process_function(func);

    auto& scp = scopes_.at(func.body.get());

    emit_expr_parameters(*func.params, *scp);
    emit_stmt_comp(*func.body, *scp, true);
    emit_opcode(opcode::end);

    close_function();
}

auto compiler::emit_stmt(stmt const& stm, scope& scp, bool last) -> void
{
    debug_pos_ = { .line = stm.loc().begin.line, .column = stm.loc().begin.column };

    switch (stm.kind())
    {
        case node::stmt_list:
            emit_stmt_list(stm.as<stmt_list>(), scp, last);
            break;
        case node::stmt_comp:
            emit_stmt_comp(stm.as<stmt_comp>(), scp, last);
            break;
        case node::stmt_dev:
            emit_stmt_dev(stm.as<stmt_dev>(), scp, last);
            break;
        case node::stmt_expr:
            emit_stmt_expr(stm.as<stmt_expr>(), scp);
            break;
        case node::stmt_endon:
            emit_stmt_endon(stm.as<stmt_endon>(), scp);
            break;
        case node::stmt_notify:
            emit_stmt_notify(stm.as<stmt_notify>(), scp);
            break;
        case node::stmt_wait:
            emit_stmt_wait(stm.as<stmt_wait>(), scp);
            break;
        case node::stmt_waittill:
            emit_stmt_waittill(stm.as<stmt_waittill>(), scp);
            break;
        case node::stmt_waittillmatch:
            emit_stmt_waittillmatch(stm.as<stmt_waittillmatch>(), scp);
            break;
        case node::stmt_waittillframeend:
            emit_stmt_waittillframeend(stm.as<stmt_waittillframeend>(), scp);
            break;
        case node::stmt_waitframe:
            emit_stmt_waitframe(stm.as<stmt_waitframe>(), scp);
            break;
        case node::stmt_if:
            emit_stmt_if(stm.as<stmt_if>(), scp, last);
            break;
        case node::stmt_ifelse:
            emit_stmt_ifelse(stm.as<stmt_ifelse>(), scp, last);
            break;
        case node::stmt_while:
            emit_stmt_while(stm.as<stmt_while>(), scp);
            break;
        case node::stmt_dowhile:
            emit_stmt_dowhile(stm.as<stmt_dowhile>(), scp);
            break;
        case node::stmt_for:
            emit_stmt_for(stm.as<stmt_for>(), scp);
            break;
        case node::stmt_foreach:
            emit_stmt_foreach(stm.as<stmt_foreach>(), scp);
            break;
        case node::stmt_switch:
            emit_stmt_switch(stm.as<stmt_switch>(), scp);
            break;
        case node::stmt_case:
            emit_stmt_case(stm.as<stmt_case>(), scp);
            break;
        case node::stmt_default:
            emit_stmt_default(stm.as<stmt_default>(), scp);
            break;
        case node::stmt_break:
            emit_stmt_break(stm.as<stmt_break>(), scp);
            break;
        case node::stmt_continue:
            emit_stmt_continue(stm.as<stmt_continue>(), scp);
            break;
        case node::stmt_return:
            emit_stmt_return(stm.as<stmt_return>(), scp);
            break;
        case node::stmt_breakpoint:
            emit_stmt_breakpoint(stm.as<stmt_breakpoint>(), scp);
            break;
        case node::stmt_prof_begin:
            emit_stmt_prof_begin(stm.as<stmt_prof_begin>(), scp);
            break;
        case node::stmt_prof_end:
            emit_stmt_prof_end(stm.as<stmt_prof_end>(), scp);
            break;
        case node::stmt_assert:
            emit_stmt_assert(stm.as<stmt_assert>(), scp);
            break;
        case node::stmt_assertex:
            emit_stmt_assertex(stm.as<stmt_assertex>(), scp);
            break;
        case node::stmt_assertmsg:
            emit_stmt_assertmsg(stm.as<stmt_assertmsg>(), scp);
            break;
        default:
            fail(stm.loc(), "unknown statement");
    }
}

auto compiler::emit_stmt_list(stmt_list const& stm, scope& scp, bool last) -> void
{
    // 'last' decides whether a branch ends with end or jumps to the function epilogue,
    // so a dev block a prod build is going to drop must not take the flag off the
    // statement before it.
    auto const* tail = static_cast<stmt const*>(nullptr);

    for (auto const& entry : stm.list)
    {
        if (!(entry->is<stmt_dev>() && !dev_))
            tail = entry.get();
    }

    for (auto const& entry : stm.list)
    {
        emit_stmt(*entry, scp, entry.get() == tail && last);
    }
}

auto compiler::emit_stmt_comp(stmt_comp const& stm, scope& scp, bool last) -> void
{
    emit_stmt_list(*stm.block, scp, last);
}

auto compiler::emit_stmt_dev(stmt_dev const& stm, scope& scp, bool last) -> void
{
    if (!dev_)
        return;

    emit_stmt_list(*stm.block, scp, last);
}

auto compiler::emit_stmt_expr(stmt_expr const& stm, scope& scp) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            emit_expr_increment(stm.value->as<expr_increment>(), scp, true);
            break;
        case node::expr_decrement:
            emit_expr_decrement(stm.value->as<expr_decrement>(), scp, true);
            break;
        case node::expr_assign:
            emit_expr_assign(stm.value->as<expr_assign>(), scp);
            break;
        case node::expr_call:
            emit_expr_call(stm.value->as<expr_call>(), scp, true);
            break;
        case node::expr_method:
            emit_expr_method(stm.value->as<expr_method>(), scp, true);
            break;
        case node::expr_empty:
            break;
        default:
            fail(stm.loc(), "unknown expr statement expression");
    }
}

auto compiler::emit_stmt_endon(stmt_endon const& stm, scope& scp) -> void
{
    emit_expr(*stm.event, scp);
    emit_expr(*stm.obj, scp);
    emit_opcode(opcode::endon);
}

auto compiler::emit_stmt_notify(stmt_notify const& stm, scope& scp) -> void
{
    emit_opcode(opcode::void_codepos);

    for (auto it = stm.args->list.rbegin(); it != stm.args->list.rend(); it++)
    {
        emit_expr(**it, scp);
    }

    emit_expr(*stm.event, scp);
    emit_expr(*stm.obj, scp);
    emit_opcode(opcode::notify);
}

auto compiler::emit_stmt_wait(stmt_wait const& stm, scope& scp) -> void
{
    emit_expr(*stm.time, scp);
    emit_opcode(opcode::wait);
}

auto compiler::emit_stmt_waittill(stmt_waittill const& stm, scope& scp) -> void
{
    emit_expr(*stm.event, scp);
    emit_expr(*stm.obj, scp);
    emit_opcode(opcode::waittill);

    for (auto const& entry : stm.args->list)
    {
        emit_opcode(opcode::safe_set_waittill_variable_field_cached, static_cast<i64>(variable_create(entry->as<expr_identifier>(), scp)));
    }

    emit_opcode(opcode::clear_params);
}

auto compiler::emit_stmt_waittillmatch(stmt_waittillmatch const& stm, scope& scp) -> void
{
    emit_expr_arguments(*stm.args, scp);
    emit_expr(*stm.event, scp);
    emit_expr(*stm.obj, scp);
    emit_opcode(opcode::waittillmatch, static_cast<i64>(stm.args->list.size()));
    emit_opcode(opcode::waittillmatch2);
    emit_opcode(opcode::clear_params);
}

auto compiler::emit_stmt_waittillframeend(stmt_waittillframeend const& /*unused*/, scope& /*unused*/) -> void
{
    emit_opcode(opcode::waittill_frame_end);
}

auto compiler::emit_stmt_waitframe(stmt_waitframe const& /*unused*/, scope& /*unused*/) -> void
{
    emit_opcode(opcode::waitframe);
}

auto compiler::emit_stmt_if(stmt_if const& stm, scope& scp, bool last) -> void
{
    auto end_loc = create_label();

    if (stm.test->is<expr_not>())
    {
        emit_expr(*stm.test->as<expr_not>().rvalue, scp);
        emit_jump(opcode::jump_on_true, end_loc);
    }
    else
    {
        emit_expr(*stm.test, scp);
        emit_jump(opcode::jump_on_false, end_loc);
    }

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);

    emit_stmt(*stm.body, *scp_body, last);

    last ? emit_opcode(opcode::end) : emit_remove_local_vars(*scp_body);

    insert_label(end_loc);
}

auto compiler::emit_stmt_ifelse(stmt_ifelse const& stm, scope& scp, bool last) -> void
{
    auto childs = std::vector<scope*>{};
    auto else_loc = create_label();
    auto end_loc = create_label();

    if (stm.test->is<expr_not>())
    {
        emit_expr(*stm.test->as<expr_not>().rvalue, scp);
        emit_jump(opcode::jump_on_true, else_loc);
    }
    else
    {
        emit_expr(*stm.test, scp);
        emit_jump(opcode::jump_on_false, else_loc);
    }

    auto& scp_then = scopes_.at(stm.stmt_if.get());

    scp.transfer(scp_then);

    emit_stmt(*stm.stmt_if, *scp_then, last);

    emit_remove_local_vars(*scp_then);

    if (scp_then->abort == scope::abort_none)
        childs.push_back(scp_then.get());

    last ? emit_opcode(opcode::end) : emit_jump(opcode::jump, end_loc);

    insert_label(else_loc);

    auto& scp_else = scopes_.at(stm.stmt_else.get());

    scp.transfer(scp_else);

    emit_stmt(*stm.stmt_else, *scp_else, last);

    last ? emit_opcode(opcode::end) : emit_remove_local_vars(*scp_else);

    if (scp_else->abort == scope::abort_none)
        childs.push_back(scp_else.get());

    insert_label(end_loc);

    scp.init(childs);
}

auto compiler::emit_stmt_while(stmt_while const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    break_blks_.clear();
    continue_blks_.clear();
    can_break_ = true;
    can_continue_ = true;

    auto break_loc = create_label();
    auto continue_loc = create_label();

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);
    scp_body->loc_break = break_loc;
    scp_body->loc_cont = continue_loc;

    emit_create_local_vars(*scp_body);

    scp.init(scp_body);

    auto begin_loc = insert_label();

    bool const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
    {
        if (stm.test->is<expr_not>())
        {
            emit_expr(*stm.test->as<expr_not>().rvalue, scp);
            emit_jump(opcode::jump_on_true, break_loc);
        }
        else
        {
            emit_expr(*stm.test, scp);
            emit_jump(opcode::jump_on_false, break_loc);
        }
    }

    emit_stmt(*stm.body, *scp_body, false);

    insert_label(continue_loc);
    emit_jump(opcode::jump_back, begin_loc);

    insert_label(break_loc);

    if (const_cond)
        scp.init(break_blks_);

    can_break_ = old_break;
    can_continue_ = old_continue;
    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::emit_stmt_dowhile(stmt_dowhile const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    break_blks_.clear();
    continue_blks_.clear();
    can_break_ = true;
    can_continue_ = true;

    auto break_loc = create_label();
    auto continue_loc = create_label();

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);
    scp_body->loc_break = break_loc;
    scp_body->loc_cont = continue_loc;

    emit_create_local_vars(*scp_body);

    scp.init(scp_body);

    auto begin_loc = insert_label();

    emit_stmt(*stm.body, *scp_body, false);

    insert_label(continue_loc);

    bool const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
    {
        if (stm.test->is<expr_not>())
        {
            emit_expr(*stm.test->as<expr_not>().rvalue, scp);
            emit_jump(opcode::jump_on_true, break_loc);
        }
        else
        {
            emit_expr(*stm.test, scp);
            emit_jump(opcode::jump_on_false, break_loc);
        }
    }

    emit_jump(opcode::jump_back, begin_loc);

    insert_label(break_loc);

    if (const_cond)
        scp.init(break_blks_);

    can_break_ = old_break;
    can_continue_ = old_continue;
    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::emit_stmt_for(stmt_for const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    break_blks_.clear();
    continue_blks_.clear();
    can_break_ = false;
    can_continue_ = false;

    auto break_loc = create_label();
    auto continue_loc = create_label();

    emit_stmt(*stm.init, scp, false);

    auto& scp_body = scopes_.at(stm.body.get());

    scp.transfer(scp_body);
    scp_body->loc_break = break_loc;
    scp_body->loc_cont = continue_loc;

    emit_create_local_vars(*scp_body);

    scp.init(scp_body);

    auto& scp_iter = scopes_.at(stm.iter.get());

    scp.transfer(scp_iter);

    auto begin_loc = insert_label();

    bool const_cond = is_constant_condition(*stm.test);

    if (!const_cond)
    {
        if (stm.test->is<expr_not>())
        {
            emit_expr(*stm.test->as<expr_not>().rvalue, scp);
            emit_jump(opcode::jump_on_true, break_loc);
        }
        else
        {
            emit_expr(*stm.test, scp);
            emit_jump(opcode::jump_on_false, break_loc);
        }
    }

    can_break_ = true;
    can_continue_ = true;

    emit_stmt(*stm.body, *scp_body, false);

    if (scp_body->abort == scope::abort_none)
        continue_blks_.push_back(scp_body.get());

    can_break_ = false;
    can_continue_ = false;

    insert_label(continue_loc);

    scp_iter->init(continue_blks_);

    emit_stmt(*stm.iter, *scp_iter, false);
    emit_jump(opcode::jump_back, begin_loc);

    insert_label(break_loc);

    if (const_cond)
        scp.init(break_blks_);

    can_break_ = old_break;
    can_continue_ = old_continue;
    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::emit_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    break_blks_.clear();
    continue_blks_.clear();
    can_break_ = false;
    can_continue_ = false;

    auto break_loc = create_label();
    auto continue_loc = create_label();

    emit_expr(*stm.container, scp);
    emit_expr_variable_ref(*stm.array, scp, true);
    emit_expr_variable(*stm.array, scp);

    if (eng_->features & feature::farcall)
        emit_opcode(opcode::call_builtin, { "getfirstarraykey", i64{ 1 } });
    else
        emit_opcode(opcode::call_builtin1, "getfirstarraykey");

    emit_expr_variable_ref(*stm.key, scp, true);

    if (env_->syntax & syntax::foreach_index && stm.use_key)
    {
        emit_opcode(opcode::get_undefined);
        emit_expr_variable_ref(*stm.index, scp, true);
    }

    auto& scp_body = scopes_.at(stm.body.get());
    auto& scp_iter = scopes_.at(stm.key.get());

    scp.transfer(scp_body);
    scp_body->loc_break = break_loc;
    scp_body->loc_cont = continue_loc;

    emit_create_local_vars(*scp_body);

    scp.init(scp_body);

    scp.transfer(scp_iter);

    auto begin_loc = insert_label();

    emit_expr_variable(*stm.key, scp);

    if (env_->syntax & syntax::boolfuncs)
        emit_opcode(opcode::is_defined);
    else
        emit_opcode(opcode::call_builtin1, "isdefined");

    emit_jump(opcode::jump_on_false, break_loc);

    can_break_ = true;
    can_continue_ = true;

    emit_expr_variable(*stm.key, *scp_body);
    emit_opcode(opcode::eval_local_array_cached, static_cast<i64>(variable_access(stm.array->as<expr_identifier>(), *scp_body)));
    emit_expr_variable_ref(*stm.value, *scp_body, true);

    if (env_->syntax & syntax::foreach_index && stm.use_key)
    {
        emit_expr_variable(*stm.key, *scp_body);
        emit_expr_variable_ref(*stm.index, *scp_body, true);
    }

    emit_stmt(*stm.body, *scp_body, false);

    if (scp_body->abort == scope::abort_none)
        continue_blks_.push_back(scp_body.get());

    can_break_ = false;
    can_continue_ = false;

    insert_label(continue_loc);

    scp_iter->init(continue_blks_);

    emit_expr_variable(*stm.key, *scp_iter);
    emit_expr_variable(*stm.array, *scp_iter);

    if (eng_->features & feature::farcall)
        emit_opcode(opcode::call_builtin, { "getnextarraykey", i64{ 2 } });
    else
        emit_opcode(opcode::call_builtin2, "getnextarraykey");

    emit_expr_variable_ref(*stm.key, *scp_iter, true);
    emit_jump(opcode::jump_back, begin_loc);

    insert_label(break_loc);
    emit_expr_clear_local(stm.array->as<expr_identifier>(), scp);
    if (env_->syntax & syntax::foreach_index || !stm.use_key) emit_expr_clear_local(stm.key->as<expr_identifier>(), scp);

    can_break_ = old_break;
    can_continue_ = old_continue;
    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::emit_stmt_switch(stmt_switch const& stm, scope& scp) -> void
{
    auto old_breaks = break_blks_;
    auto old_break = can_break_;
    break_blks_.clear();
    can_break_ = false;

    auto table_loc = create_label();
    auto break_loc = create_label();

    emit_expr(*stm.test, scp);
    emit_jump(opcode::begin_switch, table_loc);

    can_break_ = true;

    // Infinity Ward's compiler sorts the table descending by case value and puts default
    // last -- 173 of 173 integer tables in data/bin/iw5 agree. The case bodies stay in
    // source order, only the table is sorted, so each entry keeps its own label.
    struct entry_t
    {
        operand value;
        u32 label;
    };

    auto cases = std::vector<entry_t>{};

    auto loc_default = u32{ 0 };
    auto has_default = false;
    scope* default_ctx = nullptr;

    for (auto i = 0u; i < stm.body->block->list.size(); i++)
    {
        auto const& entry = stm.body->block->list[i];

        if (entry->is<stmt_case>())
        {
            if (entry->as<stmt_case>().value->is<expr_integer>())
            {
                cases.push_back({ i64{ std::stoll(entry->as<stmt_case>().value->as<expr_integer>().value) }, insert_label() });
            }
            else if (entry->as<stmt_case>().value->is<expr_string>())
            {
                cases.push_back({ entry->as<stmt_case>().value->as<expr_string>().value, insert_label() });
            }
            else
            {
                fail(entry->loc(), "case type must be int or string");
            }

            auto& scp_body = scopes_.at(entry->as<stmt_case>().body.get());

            scp.transfer(scp_body);
            scp_body->loc_break = break_loc;
            emit_stmt_list(*entry->as<stmt_case>().body, *scp_body, false);

            if (!entry->as<stmt_case>().body->list.empty())
                emit_remove_local_vars(*scp_body);
        }
        else if (entry->is<stmt_default>())
        {
            loc_default = insert_label();
            has_default = true;

            auto& scp_body = scopes_.at(entry->as<stmt_default>().body.get());

            default_ctx = scp_body.get();

            scp.transfer(scp_body);
            scp_body->loc_break = break_loc;
            emit_stmt_list(*entry->as<stmt_default>().body, *scp_body, false);

            if (!entry->as<stmt_default>().body->list.empty())
                emit_remove_local_vars(*scp_body);
        }
        else
        {
            fail(entry->loc(), "missing case statement");
        }
    }

    // string cases keep source order: their key is the engine's string list id, which the
    // bytecode does not carry in a form we can reproduce -- see plan/iw5-failures.md
    std::ranges::stable_sort(cases, [](auto const& a, auto const& b) {
        auto const* lhs = std::get_if<i64>(&a.value);
        auto const* rhs = std::get_if<i64>(&b.value);

        return lhs != nullptr && rhs != nullptr && *lhs > *rhs;
    });

    // per case its value, nothing for the default, then the label
    auto data = std::vector<operand>{};

    for (auto const& entry : cases)
    {
        data.push_back(entry.value);
        data.emplace_back(label_of(entry.label));
    }

    if (has_default)
    {
        data.emplace_back(std::monostate{});
        data.emplace_back(label_of(loc_default));

        if (default_ctx->abort == scope::abort_none)
            break_blks_.push_back(default_ctx);

        scp.init(break_blks_);
    }

    insert_label(table_loc);
    emit_opcode(opcode::end_switch, data);

    insert_label(break_loc);

    can_break_ = old_break;
    break_blks_ = old_breaks;
}

auto compiler::emit_stmt_case(stmt_case const& stm, scope& /*unused*/) -> void
{
    fail(stm.loc(), "illegal case statement");
}

auto compiler::emit_stmt_default(stmt_default const& stm, scope& /*unused*/) -> void
{
    fail(stm.loc(), "illegal default statement");
}

auto compiler::emit_stmt_break(stmt_break const& stm, scope& scp) -> void
{
    if (!can_break_ /*|| scp.abort != scope::abort_none*/ || scp.loc_break == 0)
        fail(stm.loc(), "illegal break statement");

    if (scp.abort == scope::abort_none)
    {
        break_blks_.push_back(&scp);
        emit_remove_local_vars(scp);
        scp.abort = scope::abort_break;
    }

    emit_jump(opcode::jump, scp.loc_break);
}

auto compiler::emit_stmt_continue(stmt_continue const& stm, scope& scp) -> void
{
    if (!can_continue_ /*|| scp.abort != scope::abort_none*/ || scp.loc_cont == 0)
        fail(stm.loc(), "illegal continue statement");

    if (scp.abort == scope::abort_none)
    {
        continue_blks_.push_back(&scp);
        emit_remove_local_vars(scp);
        scp.abort = scope::abort_continue;
    }

    emit_jump(opcode::jump, scp.loc_cont);
}

auto compiler::emit_stmt_return(stmt_return const& stm, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
        scp.abort = scope::abort_return;

    if (!stm.value->is<expr_empty>())
    {
        emit_expr(*stm.value, scp);
        emit_opcode(opcode::ret);
    }
    else
        emit_opcode(opcode::end);
}

auto compiler::emit_stmt_breakpoint(stmt_breakpoint const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_prof_begin(stmt_prof_begin const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_prof_end(stmt_prof_end const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_assert(stmt_assert const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_assertex(stmt_assertex const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_assertmsg(stmt_assertmsg const& /*unused*/, scope& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_expr(expr const& exp, scope& scp) -> void
{
    debug_pos_ = { .line = exp.loc().begin.line, .column = exp.loc().begin.column };

    // constant arithmetic is done here: stock bytecode has '1000 * 1000' as 1000000 and
    // not one operator left between two constants
    if (exp.is<expr_binary>() || exp.is<expr_negate>())
    {
        if (auto const value = fold_expr(exp); value.has_value())
        {
            if (std::holds_alternative<i64>(*value))
                return emit_expr_integer(expr_integer{ exp.loc(), std::format("{}", std::get<i64>(*value)) });

            return emit_expr_float(expr_float{ exp.loc(), utils::string::float_string(std::get<f32>(*value)) });
        }
    }

    switch (exp.kind())
    {
        case node::expr_paren:
            emit_expr(*exp.as<expr_paren>().value, scp);
            break;
        case node::expr_ternary:
            emit_expr_ternary(exp.as<expr_ternary>(), scp);
            break;
        case node::expr_binary:
            emit_expr_binary(exp.as<expr_binary>(), scp);
            break;
        case node::expr_complement:
            emit_expr_complement(exp.as<expr_complement>(), scp);
            break;
        case node::expr_negate:
            emit_expr_negate(exp.as<expr_negate>(), scp);
            break;
        case node::expr_not:
            emit_expr_not(exp.as<expr_not>(), scp);
            break;
        case node::expr_call:
            emit_expr_call(exp.as<expr_call>(), scp, false);
            break;
        case node::expr_method:
            emit_expr_method(exp.as<expr_method>(), scp, false);
            break;
        case node::expr_isdefined:
            emit_expr_isdefined(exp.as<expr_isdefined>(), scp);
            break;
        case node::expr_istrue:
            emit_expr_istrue(exp.as<expr_istrue>(), scp);
            break;
        case node::expr_reference:
            emit_expr_reference(exp.as<expr_reference>(), scp);
            break;
        case node::expr_add_array:
            emit_expr_add_array(exp.as<expr_add_array>(), scp);
            break;
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>(), scp);
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>(), scp);
            break;
        case node::expr_size:
            emit_expr_size(exp.as<expr_size>(), scp);
            break;
        case node::expr_thisthread:
            emit_opcode(opcode::get_thisthread);
            break;
        case node::expr_empty_array:
            emit_opcode(opcode::empty_array);
            break;
        case node::expr_undefined:
            emit_opcode(opcode::get_undefined);
            break;
        case node::expr_game:
            emit_opcode(opcode::get_game);
            break;
        case node::expr_self:
            emit_opcode(opcode::get_self);
            break;
        case node::expr_anim:
            emit_opcode(opcode::get_anim);
            break;
        case node::expr_level:
            emit_opcode(opcode::get_level);
            break;
        case node::expr_animation:
            emit_expr_animation(exp.as<expr_animation>());
            break;
        case node::expr_animtree:
            emit_expr_animtree(exp.as<expr_animtree>());
            break;
        case node::expr_identifier:
            emit_expr_local(exp.as<expr_identifier>(), scp);
            break;
        case node::expr_istring:
            emit_expr_istring(exp.as<expr_istring>());
            break;
        case node::expr_string:
            emit_expr_string(exp.as<expr_string>());
            break;
        case node::expr_vector:
            emit_expr_vector(exp.as<expr_vector>(), scp);
            break;
        case node::expr_float:
            emit_expr_float(exp.as<expr_float>());
            break;
        case node::expr_integer:
            emit_expr_integer(exp.as<expr_integer>());
            break;
        case node::expr_false:
            emit_expr_false(exp.as<expr_false>());
            break;
        case node::expr_true:
            emit_expr_true(exp.as<expr_true>());
            break;
        case node::expr_empty:
            break;
        default:
            fail(exp.loc(), "unknown expression");
    }
}

// The value of an expression made of numbers only. Original source keeps most of its
// numbers in named constants, 'sqr8 = 8 * 8;', so those and parentheses are seen through.
auto compiler::fold_expr(expr const& exp) const -> std::optional<std::variant<i64, f32>>
{
    using value = std::variant<i64, f32>;

    auto const as_float = [](value const& v) { return std::holds_alternative<i64>(v) ? static_cast<f32>(std::get<i64>(v)) : std::get<f32>(v); };

    switch (exp.kind())
    {
        case node::expr_paren:
            return fold_expr(*exp.as<expr_paren>().value);
        case node::expr_identifier:
        {
            auto const itr = constants_.find(exp.as<expr_identifier>().value);
            return (itr != constants_.end()) ? fold_expr(*itr->second) : std::nullopt;
        }
        case node::expr_integer:
            return value{ static_cast<i64>(std::atoll(exp.as<expr_integer>().value.data())) };
        case node::expr_float:
            return value{ std::stof(exp.as<expr_float>().value) };
        case node::expr_negate:
        {
            auto const rhs = fold_expr(*exp.as<expr_negate>().rvalue);

            if (!rhs.has_value())
                return std::nullopt;

            if (std::holds_alternative<i64>(*rhs))
                return value{ -std::get<i64>(*rhs) };

            return value{ -std::get<f32>(*rhs) };
        }
        case node::expr_binary:
        {
            auto const& bin = exp.as<expr_binary>();
            auto const lhs = fold_expr(*bin.lvalue);
            auto const rhs = fold_expr(*bin.rvalue);

            if (!lhs.has_value() || !rhs.has_value())
                return std::nullopt;

            if (std::holds_alternative<i64>(*lhs) && std::holds_alternative<i64>(*rhs))
            {
                auto const a = std::get<i64>(*lhs);
                auto const b = std::get<i64>(*rhs);

                switch (bin.oper)
                {
                    case expr_binary::op::add: return value{ a + b };
                    case expr_binary::op::sub: return value{ a - b };
                    case expr_binary::op::mul: return value{ a * b };
                    case expr_binary::op::shl: return value{ a << (b & 63) };
                    case expr_binary::op::shr: return value{ a >> (b & 63) };
                    case expr_binary::op::bwor: return value{ a | b };
                    case expr_binary::op::bwand: return value{ a & b };
                    case expr_binary::op::bwexor: return value{ a ^ b };
                    case expr_binary::op::mod:
                        if (b == 0) return std::nullopt;
                        return value{ a % b };
                    case expr_binary::op::div:
                        // dividing two integers gives a float: '60 / 130' is 0.46153846
                        break;
                    default:
                        return std::nullopt;
                }
            }

            auto const a = as_float(*lhs);
            auto const b = as_float(*rhs);

            switch (bin.oper)
            {
                case expr_binary::op::add: return value{ a + b };
                case expr_binary::op::sub: return value{ a - b };
                case expr_binary::op::mul: return value{ a * b };
                case expr_binary::op::div: return (b == 0.0f) ? std::nullopt : std::optional{ value{ a / b } };
                default: return std::nullopt;
            }
        }
        default:
            return std::nullopt;
    }
}

auto compiler::emit_expr_assign(expr_assign const& exp, scope& scp) -> void
{
    if (exp.oper == expr_assign::op::eq)
    {
        if (exp.rvalue->is<expr_undefined>())
        {
            emit_expr_clear(*exp.lvalue, scp);
        }
        else if (exp.lvalue->is<expr_tuple>())
        {
            emit_expr(*exp.rvalue, scp);
            emit_expr_tuple(exp.lvalue->as<expr_tuple>(), scp);
        }
        else
        {
            emit_expr(*exp.rvalue, scp);
            emit_expr_variable_ref(*exp.lvalue, scp, true);
        }

        return;
    }

    emit_expr(*exp.lvalue, scp);
    emit_expr(*exp.rvalue, scp);

    switch (exp.oper)
    {
        case expr_assign::op::add:
            emit_opcode(opcode::plus);
            break;
        case expr_assign::op::sub:
            emit_opcode(opcode::minus);
            break;
        case expr_assign::op::mul:
            emit_opcode(opcode::multiply);
            break;
        case expr_assign::op::div:
            emit_opcode(opcode::divide);
            break;
        case expr_assign::op::mod:
            emit_opcode(opcode::mod);
            break;
        case expr_assign::op::shl:
            emit_opcode(opcode::shift_left);
            break;
        case expr_assign::op::shr:
            emit_opcode(opcode::shift_right);
            break;
        case expr_assign::op::bwor:
            emit_opcode(opcode::bit_or);
            break;
        case expr_assign::op::bwand:
            emit_opcode(opcode::bit_and);
            break;
        case expr_assign::op::bwexor:
            emit_opcode(opcode::bit_xor);
            break;
        default:
            fail(exp.loc(), "unknown assign operation");
    }

    emit_expr_variable_ref(*exp.lvalue, scp, true);
}

auto compiler::emit_expr_clear(expr const& exp, scope& scp) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr(*exp.as<expr_array>().key, scp);
            exp.as<expr_array>().obj->is<expr_game>() ? emit_opcode(opcode::get_game_ref) : emit_expr_variable_ref(*exp.as<expr_array>().obj, scp, false);
            emit_opcode(opcode::clear_array);
            break;
        case node::expr_field:
            emit_expr_object(*exp.as<expr_field>().obj, scp);
            emit_opcode(opcode::clear_field_variable, exp.as<expr_field>().field->value);
            break;
        case node::expr_identifier:
            emit_opcode(opcode::get_undefined);
            emit_expr_local_ref(exp.as<expr_identifier>(), scp, true);
            break;
        default:
            fail(exp.loc(), "unknown clear variable lvalue");
    }
}

auto compiler::emit_expr_clear_local(expr_identifier const& exp, scope& scp) -> void
{
    auto index = variable_access(exp, scp);

    if (index == 0)
        emit_opcode(opcode::clear_local_variable_field_cached0);
    else
        emit_opcode(opcode::clear_local_variable_field_cached, static_cast<i64>(index));
}

auto compiler::emit_expr_increment(expr_increment const& exp, scope& scp, bool is_stmt) -> void
{
    if (is_stmt)
    {
        emit_expr_variable_ref(*exp.lvalue, scp, false);
        emit_opcode(opcode::inc);
        emit_opcode(opcode::set_variable_field);
    }
    else
    {
        // TODO:
    }
}

auto compiler::emit_expr_decrement(expr_decrement const& exp, scope& scp, bool is_stmt) -> void
{
    if (is_stmt)
    {
        emit_expr_variable_ref(*exp.lvalue, scp, false);
        emit_opcode(opcode::dec);
        emit_opcode(opcode::set_variable_field);
    }
    else
    {
        // TODO:
    }
}

auto compiler::emit_expr_ternary(expr_ternary const& exp, scope& scp) -> void
{
    auto else_loc = create_label();
    auto end_loc = create_label();

    if (exp.test->is<expr_not>())
    {
        emit_expr(*exp.test->as<expr_not>().rvalue, scp);
        emit_jump(opcode::jump_on_true, else_loc);
    }
    else
    {
        emit_expr(*exp.test, scp);
        emit_jump(opcode::jump_on_false, else_loc);
    }

    emit_expr(*exp.true_expr, scp);
    emit_jump(opcode::jump, end_loc);

    insert_label(else_loc);
    emit_expr(*exp.false_expr, scp);
    insert_label(end_loc);
}

auto compiler::emit_expr_binary(expr_binary const& exp, scope& scp) -> void
{
    if (exp.oper == expr_binary::op::bool_and)
    {
        auto label = create_label();

        emit_expr(*exp.lvalue, scp);
        emit_jump(opcode::jump_on_false_expr, label);

        if (exp.rvalue->is<expr_not>() && eng_->has_opcode(opcode::bool_not_after_and))
        {
            emit_expr(*exp.rvalue->as<expr_not>().rvalue, scp);
            emit_opcode(opcode::bool_not_after_and);
        }
        else
        {
            emit_expr(*exp.rvalue, scp);
            emit_opcode(opcode::cast_bool);
        }

        insert_label(label);
    }
    else if (exp.oper == expr_binary::op::bool_or)
    {
        auto label = create_label();

        emit_expr(*exp.lvalue, scp);
        emit_jump(opcode::jump_on_true_expr, label);

        if (exp.rvalue->is<expr_not>() && eng_->has_opcode(opcode::bool_not_after_and))
        {
            emit_expr(*exp.rvalue->as<expr_not>().rvalue, scp);
            emit_opcode(opcode::bool_not_after_and);
        }
        else
        {
            emit_expr(*exp.rvalue, scp);
            emit_opcode(opcode::cast_bool);
        }

        insert_label(label);
    }
    else
    {
        emit_expr(*exp.lvalue, scp);
        emit_expr(*exp.rvalue, scp);

        switch (exp.oper)
        {
            case expr_binary::op::eq:
                emit_opcode(opcode::equal);
                break;
            case expr_binary::op::ne:
                emit_opcode(opcode::not_equal);
                break;
            case expr_binary::op::lt:
                emit_opcode(opcode::less);
                break;
            case expr_binary::op::gt:
                emit_opcode(opcode::greater);
                break;
            case expr_binary::op::le:
                emit_opcode(opcode::less_equal);
                break;
            case expr_binary::op::ge:
                emit_opcode(opcode::greater_equal);
                break;
            case expr_binary::op::bwor:
                emit_opcode(opcode::bit_or);
                break;
            case expr_binary::op::bwand:
                emit_opcode(opcode::bit_and);
                break;
            case expr_binary::op::bwexor:
                emit_opcode(opcode::bit_xor);
                break;
            case expr_binary::op::shl:
                emit_opcode(opcode::shift_left);
                break;
            case expr_binary::op::shr:
                emit_opcode(opcode::shift_right);
                break;
            case expr_binary::op::add:
                emit_opcode(opcode::plus);
                break;
            case expr_binary::op::sub:
                emit_opcode(opcode::minus);
                break;
            case expr_binary::op::mul:
                emit_opcode(opcode::multiply);
                break;
            case expr_binary::op::div:
                emit_opcode(opcode::divide);
                break;
            case expr_binary::op::mod:
                emit_opcode(opcode::mod);
                break;
            default:
                fail(exp.loc(), "unknown binary expression");
        }
    }
}

auto compiler::emit_expr_complement(expr_complement const& exp, scope& scp) -> void
{
    emit_expr(*exp.rvalue, scp);
    emit_opcode(opcode::bool_complement);
}

auto compiler::emit_expr_negate(expr_negate const& exp, scope& scp) -> void
{
    emit_opcode(opcode::get_zero);
    emit_expr(*exp.rvalue, scp);
    emit_opcode(opcode::minus);
}

auto compiler::emit_expr_not(expr_not const& exp, scope& scp) -> void
{
    emit_expr(*exp.rvalue, scp);
    emit_opcode(opcode::bool_not);
}

auto compiler::emit_expr_call(expr_call const& exp, scope& scp, bool is_stmt) -> void
{
    if (exp.value->is<expr_pointer>())
        emit_expr_call_pointer(exp.value->as<expr_pointer>(), scp, is_stmt);
    else if (exp.value->is<expr_function>())
        emit_expr_call_function(exp.value->as<expr_function>(), scp, is_stmt);
    else
        fail(exp.loc(), "unknown function call expression");
}

auto compiler::emit_expr_call_pointer(expr_pointer const& exp, scope& scp, bool is_stmt) -> void
{
    if (exp.mode == call::mode::normal)
        emit_opcode(opcode::pre_script_call);

    emit_expr_arguments(*exp.args, scp);
    emit_expr(*exp.func, scp);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_opcode(opcode::script_function_call_pointer);
            break;
        case call::mode::thread:
            emit_opcode(opcode::script_thread_call_pointer, argcount);
            break;
        case call::mode::childthread:
            emit_opcode(opcode::script_child_thread_call_pointer, argcount);
            break;
        case call::mode::builtin:
            emit_opcode(opcode::call_builtin_pointer, argcount);
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_call_function(expr_function const& exp, scope& scp, bool is_stmt) -> void
{
    auto path = std::string{};
    auto type = resolve_function_type(exp, path);

    if (eng_->features & feature::farcall && type == call::type::local)
    {
        type = call::type::far;
    }

    if (type != call::type::builtin && exp.mode == call::mode::normal && (eng_->features & feature::farcall || !exp.args->list.empty()))
        emit_opcode(opcode::pre_script_call);

    emit_expr_arguments(*exp.args, scp);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    if (type == call::type::local)
    {
        switch (exp.mode)
        {
            case call::mode::normal:
                if (!exp.args->list.empty())
                    emit_opcode(opcode::script_local_function_call, exp.name->value);
                else
                    emit_opcode(opcode::script_local_function_call2, exp.name->value);
                break;
            case call::mode::thread:
                emit_opcode(opcode::script_local_thread_call, { exp.name->value, argcount });
                break;
            case call::mode::childthread:
                emit_opcode(opcode::script_local_child_thread_call, { exp.name->value, argcount });
                break;
            case call::mode::builtin:
                // no local builtins
                break;
        }
    }
    else if (type == call::type::far)
    {
        switch (exp.mode)
        {
            case call::mode::normal:
                if (!(eng_->features & feature::farcall) && exp.args->list.empty())
                    emit_opcode(opcode::script_far_function_call2, { path, exp.name->value });
                else
                    emit_opcode(opcode::script_far_function_call, { path, exp.name->value });
                break;
            case call::mode::thread:
                emit_opcode(opcode::script_far_thread_call, { path, exp.name->value, argcount });
                break;
            case call::mode::childthread:
                emit_opcode(opcode::script_far_child_thread_call, { path, exp.name->value, argcount });
                break;
            case call::mode::builtin:
                // no far builtins
                break;
        }
    }
    else if (type == call::type::builtin)
    {
        if (exp.mode != call::mode::normal)
            fail(exp.loc(), "builtin calls can't be threaded");

        if (eng_->features & feature::farcall)
        {
            emit_opcode(opcode::call_builtin, { exp.name->value, argcount });
        }
        else
        {
            switch (exp.args->list.size())
            {
                case 0:
                    emit_opcode(opcode::call_builtin0, exp.name->value);
                    break;
                case 1:
                    emit_opcode(opcode::call_builtin1, exp.name->value);
                    break;
                case 2:
                    emit_opcode(opcode::call_builtin2, exp.name->value);
                    break;
                case 3:
                    emit_opcode(opcode::call_builtin3, exp.name->value);
                    break;
                case 4:
                    emit_opcode(opcode::call_builtin4, exp.name->value);
                    break;
                case 5:
                    emit_opcode(opcode::call_builtin5, exp.name->value);
                    break;
                default:
                    emit_opcode(opcode::call_builtin, { exp.name->value, argcount });
                    break;
            }
        }
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_method(expr_method const& exp, scope& scp, bool is_stmt) -> void
{
    if (exp.value->is<expr_pointer>())
        emit_expr_method_pointer(exp.value->as<expr_pointer>(), *exp.obj, scp, is_stmt);
    else if (exp.value->is<expr_function>())
        emit_expr_method_function(exp.value->as<expr_function>(), *exp.obj, scp, is_stmt);
    else
        fail(exp.loc(), "unknown method call expression");
}

auto compiler::emit_expr_method_pointer(expr_pointer const& exp, expr const& obj, scope& scp, bool is_stmt) -> void
{
    if (exp.mode == call::mode::normal)
        emit_opcode(opcode::pre_script_call);

    emit_expr_arguments(*exp.args, scp);
    emit_expr(obj, scp);
    emit_expr(*exp.func, scp);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_opcode(opcode::script_method_call_pointer);
            break;
        case call::mode::thread:
            emit_opcode(opcode::script_method_thread_call_pointer, argcount);
            break;
        case call::mode::childthread:
            emit_opcode(opcode::script_method_child_thread_call_pointer, argcount);
            break;
        case call::mode::builtin:
            emit_opcode(opcode::call_builtin_method_pointer, argcount);
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_method_function(expr_function const& exp, expr const& obj, scope& scp, bool is_stmt) -> void
{
    auto path = std::string{};
    auto type = resolve_function_type(exp, path);

    if (eng_->features & feature::farcall && type == call::type::local)
    {
        type = call::type::far;
    }

    if (type != call::type::builtin && exp.mode == call::mode::normal)
        emit_opcode(opcode::pre_script_call);

    emit_expr_arguments(*exp.args, scp);
    emit_expr(obj, scp);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    if (type == call::type::local)
    {
        switch (exp.mode)
        {
            case call::mode::normal:
                emit_opcode(opcode::script_local_method_call, exp.name->value);
                break;
            case call::mode::thread:
                emit_opcode(opcode::script_local_method_thread_call, { exp.name->value, argcount });
                break;
            case call::mode::childthread:
                emit_opcode(opcode::script_local_method_child_thread_call, { exp.name->value, argcount });
                break;
            case call::mode::builtin:
                // no local builtins
                break;
        }
    }
    else if (type == call::type::far)
    {
        switch (exp.mode)
        {
            case call::mode::normal:
                emit_opcode(opcode::script_far_method_call, { path, exp.name->value });
                break;
            case call::mode::thread:
                emit_opcode(opcode::script_far_method_thread_call, { path, exp.name->value, argcount });
                break;
            case call::mode::childthread:
                emit_opcode(opcode::script_far_method_child_thread_call, { path, exp.name->value, argcount });
                break;
            case call::mode::builtin:
                // no far builtins
                break;
        }
    }
    else if (type == call::type::builtin)
    {
        if (exp.mode != call::mode::normal)
            fail(exp.loc(), "builtin calls can't be threaded");

        if (eng_->features & feature::farcall)
        {
            emit_opcode(opcode::call_builtin_method, { exp.name->value, argcount });
        }
        else
        {
            switch (exp.args->list.size())
            {
                case 0:
                    emit_opcode(opcode::call_builtin_method0, exp.name->value);
                    break;
                case 1:
                    emit_opcode(opcode::call_builtin_method1, exp.name->value);
                    break;
                case 2:
                    emit_opcode(opcode::call_builtin_method2, exp.name->value);
                    break;
                case 3:
                    emit_opcode(opcode::call_builtin_method3, exp.name->value);
                    break;
                case 4:
                    emit_opcode(opcode::call_builtin_method4, exp.name->value);
                    break;
                case 5:
                    emit_opcode(opcode::call_builtin_method5, exp.name->value);
                    break;
                default:
                    emit_opcode(opcode::call_builtin_method, { exp.name->value, argcount });
                    break;
            }
        }
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_add_array(expr_add_array const& exp, scope& scp) -> void
{
    emit_opcode(opcode::empty_array);

    for (auto const& arg : exp.args->list)
    {
        emit_expr(*arg, scp);
        emit_opcode(opcode::add_array);
    }
}

auto compiler::emit_expr_parameters(expr_parameters const& exp, scope& scp) -> void
{
    if (eng_->features & feature::params)
    {
        auto num = static_cast<u32>(exp.list.size());

        if (num)
        {
            auto data = std::vector<operand>{};

            for (auto const& entry : exp.list)
            {
                auto index = variable_initialize(entry->as<expr_identifier>(), scp);
                data.push_back(slot(entry->as<expr_identifier>().value, index));
            }

            emit_opcode(opcode::formal_params, data);
        }
        else
        {
            emit_opcode(opcode::check_clear_params);
        }
    }
    else
    {
        for (auto const& entry : exp.list)
        {
            if (!variable_initialized(entry->as<expr_identifier>(), scp))
            {
                emit_opcode(opcode::safe_create_variable_field_cached, static_cast<i64>(variable_initialize(entry->as<expr_identifier>(), scp)));
            }
            else
            {
                auto index = variable_access(entry->as<expr_identifier>(), scp);

                if (index == 0)
                    emit_opcode(opcode::safe_set_variable_field_cached0);
                else
                    emit_opcode(opcode::safe_set_variable_field_cached, static_cast<i64>(index));
            }
        }

        emit_opcode(opcode::check_clear_params);
    }
}

auto compiler::emit_expr_arguments(expr_arguments const& exp, scope& scp) -> void
{
    for (auto it = exp.list.rbegin(); it != exp.list.rend(); ++it)
    {
        emit_expr(**it, scp);
    }
}

auto compiler::emit_expr_isdefined(expr_isdefined const& exp, scope& scp) -> void
{
    emit_expr(*exp.value, scp);
    emit_opcode(opcode::is_defined);
}

auto compiler::emit_expr_istrue(expr_istrue const& exp, scope& scp) -> void
{
    emit_expr(*exp.value, scp);
    emit_opcode(opcode::is_true);
}

auto compiler::emit_expr_reference(expr_reference const& exp, scope& /*unused*/) -> void
{
    bool method = false;
    auto path = std::string{};
    auto type = resolve_reference_type(exp, path, method);

    if (eng_->features & feature::farcall && type == call::type::local)
    {
        type = call::type::far;
    }

    switch (type)
    {
        case call::type::local:
            emit_opcode(opcode::get_local_function, exp.name->value);
            break;
        case call::type::far:
            emit_opcode(opcode::get_far_function, { path, exp.name->value });
            break;
        case call::type::builtin:
            if (method)
                emit_opcode(opcode::get_builtin_method, exp.name->value);
            else
                emit_opcode(opcode::get_builtin_function, exp.name->value);
            break;
    }
}

auto compiler::emit_expr_size(expr_size const& exp, scope& scp) -> void
{
    emit_expr(*exp.obj, scp);
    emit_opcode(opcode::size);
}

auto compiler::emit_expr_tuple(expr_tuple const& exp, scope& scp) -> void
{
    emit_expr_variable_ref(*exp.temp, scp, true);

    auto index = 0u;

    for (auto const& entry : exp.list)
    {
        if (index == 0)
            emit_opcode(opcode::get_zero);
        else
            emit_opcode(opcode::get_byte, static_cast<i64>(index));

        index++;

        emit_opcode(opcode::eval_local_array_cached, static_cast<i64>(variable_access(exp.temp->as<expr_identifier>(), scp)));

        emit_expr_variable_ref(*entry, scp, true);
    }

    emit_expr_clear_local(exp.temp->as<expr_identifier>(), scp);
}

auto compiler::emit_expr_variable_ref(expr const& exp, scope& scp, bool set) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr_array_ref(exp.as<expr_array>(), scp, set);
            break;
        case node::expr_field:
            emit_expr_field_ref(exp.as<expr_field>(), scp, set);
            break;
        case node::expr_identifier:
            emit_expr_local_ref(exp.as<expr_identifier>(), scp, set);
            break;
        default:
            fail(exp.loc(), "invalid lvalue");
    }
}

auto compiler::emit_expr_array_ref(expr_array const& exp, scope& scp, bool set) -> void
{
    emit_expr(*exp.key, scp);

    switch (exp.obj->kind())
    {
        case node::expr_game:
            emit_opcode(opcode::get_game_ref);
            emit_opcode(opcode::eval_array_ref);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_array:
        case node::expr_field:
            emit_expr_variable_ref(*exp.obj, scp, false);
            emit_opcode(opcode::eval_array_ref);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_identifier:
        {
            if (!variable_initialized(exp.obj->as<expr_identifier>(), scp))
            {
                auto index = variable_initialize(exp.obj->as<expr_identifier>(), scp);
                emit_opcode(opcode::eval_new_local_array_ref_cached0, slot(exp.obj->as<expr_identifier>().value, index));

                // trigger if nested array for lvalue 'var[1][2] = 3;' set is in outer array
                // if (!set) fail(exp.loc(), "INTERNAL: VAR CREATED BUT NOT SET");
            }
            else
            {
                auto index = variable_access(exp.obj->as<expr_identifier>(), scp);

                if (index == 0)
                    emit_opcode(opcode::eval_local_array_ref_cached0);
                else
                    emit_opcode(opcode::eval_local_array_ref_cached, static_cast<i64>(index));
            }

            if (set) emit_opcode(opcode::set_variable_field);
        }
        break;
        case node::expr_call:
        case node::expr_method:
        default:
            fail(exp.loc(), "invalid array lvalue");
    }
}

auto compiler::emit_expr_field_ref(expr_field const& exp, scope& scp, bool set) -> void
{
    auto const& field = exp.field->value;

    switch (exp.obj->kind())
    {
        case node::expr_level:
            set ? emit_opcode(opcode::set_level_field_variable_field, field) : emit_opcode(opcode::eval_level_field_variable_ref, field);
            break;
        case node::expr_anim:
            set ? emit_opcode(opcode::set_anim_field_variable_field, field) : emit_opcode(opcode::eval_anim_field_variable_ref, field);
            break;
        case node::expr_self:
            set ? emit_opcode(opcode::set_self_field_variable_field, field) : emit_opcode(opcode::eval_self_field_variable_ref, field);
            break;
        case node::expr_array:
            emit_expr_array(exp.obj->as<expr_array>(), scp);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_field:
            emit_expr_field(exp.obj->as<expr_field>(), scp);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_identifier:
            emit_opcode(opcode::eval_local_variable_object_cached, static_cast<i64>(variable_access(exp.obj->as<expr_identifier>(), scp)));
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_call:
            emit_expr_call(exp.obj->as<expr_call>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_method:
            emit_expr_method(exp.obj->as<expr_method>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        default:
            fail(exp.obj->loc(), "not an object");
    }
}

auto compiler::emit_expr_local_ref(expr_identifier const& exp, scope& scp, bool set) -> void
{
    auto const it = constants_.find(exp.value);

    if (it != constants_.end())
    {
        fail(exp.loc(), std::format("variable name already defined as constant '{}'", exp.value));
    }

    if (set)
    {
        if (!variable_initialized(exp, scp))
        {
            auto index = variable_initialize(exp, scp);
            emit_opcode(opcode::set_new_local_variable_field_cached0, slot(exp.value, index));
        }
        else
        {
            auto index = variable_access(exp, scp);

            if (index == 0)
                emit_opcode(opcode::set_local_variable_field_cached0);
            else
                emit_opcode(opcode::set_local_variable_field_cached, static_cast<i64>(index));
        }
    }
    else
    {
        auto index = variable_access(exp, scp);

        if (index == 0)
            emit_opcode(opcode::eval_local_variable_ref_cached0);
        else
            emit_opcode(opcode::eval_local_variable_ref_cached, static_cast<i64>(index));
    }
}

auto compiler::emit_expr_variable(expr const& exp, scope& scp) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>(), scp);
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>(), scp);
            break;
        case node::expr_identifier:
            emit_expr_local(exp.as<expr_identifier>(), scp);
            break;
        default:
            fail(exp.loc(), "invalid variable type.");
    }
}

auto compiler::emit_expr_array(expr_array const& exp, scope& scp) -> void
{
    emit_expr(*exp.key, scp);

    // A constant is not a local, so it cannot take the cached-local shortcut: let
    // emit_expr substitute its value the way a plain read of it would.
    if (exp.obj->is<expr_identifier>() && !constants_.contains(exp.obj->as<expr_identifier>().value))
    {
        emit_opcode(opcode::eval_local_array_cached, static_cast<i64>(variable_access(exp.obj->as<expr_identifier>(), scp)));
    }
    else
    {
        emit_expr(*exp.obj, scp);
        emit_opcode(opcode::eval_array);
    }
}

auto compiler::emit_expr_field(expr_field const& exp, scope& scp) -> void
{
    auto const& field = exp.field->value;

    switch (exp.obj->kind())
    {
        case node::expr_level:
            emit_opcode(opcode::eval_level_field_variable, field);
            break;
        case node::expr_anim:
            emit_opcode(opcode::eval_anim_field_variable, field);
            break;
        case node::expr_self:
            emit_opcode(opcode::eval_self_field_variable, field);
            break;
        case node::expr_array:
            emit_expr_array(exp.obj->as<expr_array>(), scp);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_field:
            emit_expr_field(exp.obj->as<expr_field>(), scp);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_call:
            emit_expr_call(exp.obj->as<expr_call>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_method:
            emit_expr_method(exp.obj->as<expr_method>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_identifier:
            emit_opcode(opcode::eval_local_variable_object_cached, static_cast<i64>(variable_access(exp.obj->as<expr_identifier>(), scp)));
            emit_opcode(opcode::eval_field_variable, field);
            break;
        default:
            fail(exp.loc(), "unknown field variable object type");
    }
}

auto compiler::emit_expr_local(expr_identifier const& exp, scope& scp) -> void
{
    auto const it = constants_.find(exp.value);

    if (it != constants_.end())
    {
        // should only allow: string, loc string, number, vector
        emit_expr(*it->second, scp);
        return;
    }

    auto index = variable_access(exp, scp);

    switch (index)
    {
        case 0:
            emit_opcode(opcode::eval_local_variable_cached0);
            break;
        case 1:
            emit_opcode(opcode::eval_local_variable_cached1);
            break;
        case 2:
            emit_opcode(opcode::eval_local_variable_cached2);
            break;
        case 3:
            emit_opcode(opcode::eval_local_variable_cached3);
            break;
        case 4:
            emit_opcode(opcode::eval_local_variable_cached4);
            break;
        case 5:
            emit_opcode(opcode::eval_local_variable_cached5);
            break;
        default:
            emit_opcode(opcode::eval_local_variable_cached, static_cast<i64>(index));
            break;
    }
}

auto compiler::emit_expr_object(expr const& exp, scope& scp) -> void
{
    switch (exp.kind())
    {
        case node::expr_level:
            emit_opcode(opcode::get_level_object);
            break;
        case node::expr_anim:
            emit_opcode(opcode::get_anim_object);
            break;
        case node::expr_self:
            emit_opcode(opcode::get_self_object);
            break;
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>(), scp);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>(), scp);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_call:
            emit_expr_call(exp.as<expr_call>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_method:
            emit_expr_method(exp.as<expr_method>(), scp, false);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_identifier:
            emit_opcode(opcode::eval_local_variable_object_cached, static_cast<i64>(variable_access(exp.as<expr_identifier>(), scp)));
            break;
        default:
            fail(exp.loc(), "not an object");
    }
}

auto compiler::emit_expr_vector(expr_vector const& exp, scope& scp) -> void
{
    // A vector of numbers is one get_vector. A component counts as a number once it folds
    // to one: stock has ( 30, 15, 1000 * 12 ) and ( RUN_PAIN_LONG, 0, 0 ) as literals too.
    auto data = std::vector<operand>{};
    auto isexpr = false;

    for (auto const* axis : { exp.x.get(), exp.y.get(), exp.z.get() })
    {
        if (auto const value = fold_expr(*axis); !value.has_value())
            isexpr = true;
        else if (std::holds_alternative<i64>(*value))
            data.emplace_back(static_cast<f32>(std::get<i64>(*value)));
        else
            data.emplace_back(std::get<f32>(*value));
    }

    if (!isexpr)
    {
        emit_opcode(opcode::get_vector, data);
    }
    else
    {
        emit_expr(*exp.z, scp);
        emit_expr(*exp.y, scp);
        emit_expr(*exp.x, scp);
        emit_opcode(opcode::vector);
    }
}

auto compiler::emit_expr_animation(expr_animation const& exp) -> void
{
    if (animname_.empty())
    {
        fail(exp.loc(), "trying to use animation without specified using animtree");
    }

    if (animload_)
    {
        emit_opcode(opcode::get_animation, { "", exp.value });
    }
    else
    {
        animload_ = true;
        emit_opcode(opcode::get_animation, { animname_, exp.value });
    }
}

auto compiler::emit_expr_animtree(expr_animtree const& exp) -> void
{
    if (animname_.empty())
    {
        fail(exp.loc(), "trying to use animtree without specified using animtree");
    }

    if (animload_)
    {
        emit_opcode(opcode::get_anim_tree, "");
    }
    else
    {
        animload_ = true;
        emit_opcode(opcode::get_anim_tree, animname_);
    }
}

auto compiler::emit_expr_istring(expr_istring const& exp) -> void
{
    emit_opcode(opcode::get_istring, exp.value);
}

auto compiler::emit_expr_string(expr_string const& exp) -> void
{
    emit_opcode(opcode::get_string, exp.value);
}

auto compiler::emit_expr_float(expr_float const& exp) -> void
{
    emit_opcode(opcode::get_float, std::stof(exp.value));
}

auto compiler::emit_expr_integer(expr_integer const& exp) -> void
{
    auto const value = i64{ std::atoll(exp.value.data()) };

    if (value == 0)
    {
        emit_opcode(opcode::get_zero);
    }
    else if (value > 0 && value < 256)
    {
        emit_opcode(opcode::get_byte, value);
    }
    else if (value < 0 && value > -256)
    {
        emit_opcode(opcode::get_neg_byte, -value);
    }
    else if (value > 0 && value < 65536)
    {
        emit_opcode(opcode::get_unsigned_short, value);
    }
    else if (value < 0 && value > -65536)
    {
        emit_opcode(opcode::get_neg_unsigned_short, -value);
    }
    else
    {
        if (eng_->has_opcode(opcode::get_unsigned_int))
        {
            if (value > 0 && value < 4294967296)
            {
                emit_opcode(opcode::get_unsigned_int, value);
            }
            else if (value < 0 && value > -4294967296)
            {
                emit_opcode(opcode::get_neg_unsigned_int, -value);
            }
            else
            {
                emit_opcode(opcode::get_integer64, i64{ std::stoll(exp.value) });
            }
        }
        else
        {
            // read again in any base and cut to 32 bits when it is written, as it always was
            emit_opcode(opcode::get_integer, i64{ std::strtoll(exp.value.data(), nullptr, 0) });
        }
    }
}

auto compiler::emit_expr_false(expr_false const& /*unused*/) -> void
{
    emit_opcode(opcode::get_zero);
}

auto compiler::emit_expr_true(expr_true const& /*unused*/) -> void
{
    emit_opcode(opcode::get_byte, i64{ 1 });
}

auto compiler::emit_create_local_vars(scope& scp) -> void
{
    if (scp.create_count != scp.public_count)
    {
        for (auto i = scp.create_count; i < scp.public_count; i++)
        {
            emit_opcode(opcode::create_local_variable, slot(scp.vars[i].name, scp.vars[i].create));
            scp.vars[i].init = true;
        }

        scp.create_count = scp.public_count;
    }
}

auto compiler::emit_remove_local_vars(scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        auto count = scp.create_count - scp.public_count;

        if (count > 0)
        {
            emit_opcode(opcode::remove_local_variables, static_cast<i64>(count));
        }
    }
}

// an instruction is known by its place: the assembler is the one that knows offsets
auto compiler::emit(opcode op, std::span<operand const> data) -> void
{
    auto inst = instruction{};

    inst.opcode = op;
    inst.first = static_cast<u32>(function_.operands.size());
    inst.count = static_cast<u16>(data.size());
    inst.pos = debug_pos_;

    function_.operands.insert(function_.operands.end(), data.begin(), data.end());
    function_.instructions.push_back(inst);
}

auto compiler::emit_opcode(opcode op) -> void
{
    emit(op, {});
}

auto compiler::emit_opcode(opcode op, operand data) -> void
{
    emit(op, { &data, 1 });
}

auto compiler::emit_opcode(opcode op, std::initializer_list<operand> data) -> void
{
    emit(op, { data.begin(), data.size() });
}

auto compiler::emit_opcode(opcode op, std::vector<operand> const& data) -> void
{
    emit(op, data);
}

auto compiler::emit_jump(opcode op, u32 handle) -> void
{
    emit_opcode(op, operand{ label_of(handle) });
}

// every jump of a function has to have somewhere to go before the function is kept
auto compiler::close_function() -> void
{
    for (auto handle = usize{ 0 }; handle < ids_.size(); handle++)
    {
        if (ids_[handle] != unplaced && function_.labels[ids_[handle]] == unplaced)
            throw error(std::format("couldn't resolve label address of loc_{}", handle));
    }

    assembly_.functions.push_back(std::move(function_));
}

// a local is its slot, or its name on the engine that hashes them
auto compiler::slot(std::string const& name, i64 index) const -> operand
{
    if (eng_->features & feature::hash)
        return name;

    return index;
}

auto compiler::process_function(decl_function const& func) -> void
{
    auto ins = scopes_.insert({ func.body.get(), std::make_unique<scope>() });
    auto& scp_body = ins.first->second;

    process_expr_parameters(*func.params, *scp_body);
    process_stmt_comp(*func.body, *scp_body);
}

auto compiler::process_stmt(stmt const& stm, scope& scp) -> void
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
        case node::stmt_endon:
        case node::stmt_notify:
        case node::stmt_wait:
        case node::stmt_waittillmatch:
        case node::stmt_waittillframeend:
        case node::stmt_waitframe:
        case node::stmt_case:
        case node::stmt_default:
        case node::stmt_breakpoint:
        case node::stmt_prof_begin:
        case node::stmt_prof_end:
        case node::stmt_assert:
        case node::stmt_assertex:
        case node::stmt_assertmsg:
            break;
        default:
            fail(stm.loc(), "unknown statement");
    }
}

auto compiler::process_stmt_list(stmt_list const& stm, scope& scp) -> void
{
    for (auto const& entry : stm.list)
    {
        process_stmt(*entry, scp);
    }
}

auto compiler::process_stmt_comp(stmt_comp const& stm, scope& scp) -> void
{
    process_stmt_list(*stm.block, scp);
}

auto compiler::process_stmt_dev(stmt_dev const& stm, scope& scp) -> void
{
    // Dropped code declares no locals, so a prod build must not walk it: the variables in
    // there would take stack slots and shift every index after them.
    if (!dev_)
        return;

    process_stmt_list(*stm.block, scp);
}

auto compiler::process_stmt_expr(stmt_expr const& stm, scope& scp) -> void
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
        case node::expr_call:
        case node::expr_method:
        case node::expr_empty:
            break;
        default:
            fail(stm.loc(), "unknown expr statement expression");
    }
}

auto compiler::process_stmt_waittill(stmt_waittill const& stm, scope& scp) -> void
{
    for (auto const& entry : stm.args->list)
    {
        if (!entry->is<expr_identifier>())
        {
            fail(entry->loc(), "illegal waittill param, must be a local variable");
        }

        variable_register(entry->as<expr_identifier>(), scp);
    }
}

auto compiler::process_stmt_if(stmt_if const& stm, scope& scp) -> void
{
    auto ins = scopes_.insert({ stm.body.get(), std::make_unique<scope>() });
    auto& scp_then = ins.first->second;

    scp.copy(scp_then);
    process_stmt(*stm.body, *scp_then);

    std::vector<scope*> childs({ scp_then.get() });
    scp.merge(childs);
}

auto compiler::process_stmt_ifelse(stmt_ifelse const& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};
    auto abort = scope::abort_return;

    auto ins1 = scopes_.insert({ stm.stmt_if.get(), std::make_unique<scope>() });
    auto ins2 = scopes_.insert({ stm.stmt_else.get(), std::make_unique<scope>() });
    auto& scp_then = ins1.first->second;
    auto& scp_else = ins2.first->second;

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

auto compiler::process_stmt_while(stmt_while const& stm, scope& scp) -> void
{
    bool const_cond = is_constant_condition(*stm.test);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    auto ins = scopes_.insert({ stm.body.get(), std::make_unique<scope>() });
    auto& scp_body = ins.first->second;

    scp.copy(scp_body);
    process_stmt(*stm.body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto& continue_blk : continue_blks_)
        scp.append({ continue_blk });

    if (const_cond) scp.append(break_blks_);

    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::process_stmt_dowhile(stmt_dowhile const& stm, scope& scp) -> void
{
    bool const_cond = is_constant_condition(*stm.test);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    auto ins = scopes_.insert({ stm.body.get(), std::make_unique<scope>() });
    auto& scp_body = ins.first->second;

    scp.copy(scp_body);
    process_stmt(*stm.body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto& continue_blk : continue_blks_)
        scp.append({ continue_blk });

    if (const_cond) scp.append(break_blks_);

    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::process_stmt_for(stmt_for const& stm, scope& scp) -> void
{
    bool const_cond = is_constant_condition(*stm.test);

    auto ins1 = scopes_.insert({ stm.body.get(), std::make_unique<scope>() });
    auto ins2 = scopes_.insert({ stm.iter.get(), std::make_unique<scope>() });
    auto& scp_body = ins1.first->second;
    auto& scp_iter = ins2.first->second;

    process_stmt(*stm.init, scp);

    auto old_breaks = break_blks_;
    auto old_continues = continue_blks_;
    break_blks_.clear();
    continue_blks_.clear();

    scp.copy(scp_body);
    scp.copy(scp_iter);

    process_stmt(*stm.body, *scp_body);

    continue_blks_.push_back(scp_body.get());

    for (auto& continue_blk : continue_blks_)
        scp.append({ continue_blk });

    process_stmt(*stm.iter, *scp_iter);

    scp.append({ scp_iter.get() });
    scp.merge({ scp_iter.get() });

    if (const_cond) scp.append(break_blks_);

    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::process_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void
{
    auto ins1 = scopes_.insert({ stm.body.get(), std::make_unique<scope>() });
    auto ins2 = scopes_.insert({ stm.key.get(), std::make_unique<scope>() });
    auto& scp_body = ins1.first->second;
    auto& scp_iter = ins2.first->second;

    process_expr(*stm.array, scp);

    if (env_->syntax & syntax::foreach_index)
        process_expr(*stm.key, scp);

    if (env_->syntax & syntax::foreach_index && stm.use_key)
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

    for (auto& continue_blk : continue_blks_)
        scp.append({ continue_blk });

    if (!(env_->syntax & syntax::foreach_index))
        process_expr(*stm.key, *scp_iter);

    scp.append({ scp_iter.get() });
    scp.merge({ scp_iter.get() });
    scp.merge({ scp_body.get() });

    break_blks_ = old_breaks;
    continue_blks_ = old_continues;
}

auto compiler::process_stmt_switch(stmt_switch const& stm, scope& scp) -> void
{
    auto childs = std::vector<scope*>{};
    auto abort = scope::abort_return;
    auto has_default = false;
    scope* default_ctx = nullptr;
    auto old_breaks = break_blks_;
    break_blks_.clear();

    for (auto& entry : stm.body->block->list)
    {
        if (entry->is<stmt_case>())
        {
            auto ins = scopes_.insert({ entry->as<stmt_case>().body.get(), std::make_unique<scope>() });
            auto& scp_body = ins.first->second;

            scp.copy(scp_body);
            process_stmt_list(*entry->as<stmt_case>().body, *scp_body);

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
        else if (entry->is<stmt_default>())
        {
            auto ins = scopes_.insert({ entry->as<stmt_default>().body.get(), std::make_unique<scope>() });
            auto& scp_body = ins.first->second;

            scp.copy(scp_body);
            process_stmt_list(*entry->as<stmt_default>().body, *scp_body);
            has_default = true;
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
    }

    if (has_default)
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

auto compiler::process_stmt_break(stmt_break const& /*unused*/, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        break_blks_.push_back(&scp);
        scp.abort = scope::abort_break;
    }
}

auto compiler::process_stmt_continue(stmt_continue const& /*unused*/, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        continue_blks_.push_back(&scp);
        scp.abort = scope::abort_continue;
    }
}

auto compiler::process_stmt_return(stmt_return const& /*unused*/, scope& scp) -> void
{
    if (scp.abort == scope::abort_none)
    {
        scp.abort = scope::abort_return;
    }
}

auto compiler::process_expr(expr const& exp, scope& scp) -> void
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
        process_expr_tuple(exp.as<expr_tuple>(), scp);
    }
}

auto compiler::process_expr_tuple(expr_tuple const& exp, scope& scp) -> void
{
    process_expr(*exp.temp, scp);

    for (auto const& entry : exp.list)
    {
        process_expr(*entry, scp);
    }
}

auto compiler::process_expr_parameters(expr_parameters const& exp, scope& scp) -> void
{
    for (auto const& entry : exp.list)
    {
        variable_register(entry->as<expr_identifier>(), scp);
    }
}

auto compiler::variable_register(expr_identifier const& exp, scope& scp) -> void
{
    auto it = std::ranges::find_if(scp.vars, [&](scope::var const& v) { return v.name == exp.value; });

    if (it == scp.vars.end())
    {
        auto found = false;

        for (auto i = 0u; i < stackframe_.size(); i++)
        {
            if (stackframe_[i] == exp.value)
            {
                scp.vars.push_back({ exp.value, static_cast<u8>(i), false });
                found = true;
                break;
            }
        }

        if (!found)
        {
            scp.vars.push_back({ exp.value, static_cast<u8>(stackframe_.size()), false });
            stackframe_.push_back(exp.value);
        }
    }
}

auto compiler::variable_initialized(expr_identifier const& exp, scope& scp) -> bool
{
    for (auto& var : scp.vars)
    {
        if (var.name == exp.value)
        {
            return var.init;
        }
    }

    fail(exp.loc(), std::format("local variable '{}' not found", exp.value));
}

auto compiler::variable_initialize(expr_identifier const& exp, scope& scp) -> u8
{
    for (auto i = 0u; i < scp.vars.size(); i++)
    {
        if (scp.vars[i].name == exp.value)
        {
            if (!scp.vars[i].init)
            {
                for (auto j = 0u; j < i; j++)
                {
                    if (!scp.vars[j].init)
                    {
                        scp.vars[j].init = true;
                        emit_opcode(opcode::create_local_variable, slot(scp.vars[j].name, scp.vars[j].create));
                    }
                }

                scp.vars[i].init = true;
                scp.create_count = i + 1;
                return scp.vars[i].create;
            }

            fail(exp.loc(), std::format("local variable '{}' already initialized", exp.value));
        }
    }

    fail(exp.loc(), std::format("local variable '{}' not found", exp.value));
}

auto compiler::variable_create(expr_identifier const& exp, scope& scp) -> u8
{
    for (auto i = 0u; i < scp.vars.size(); i++)
    {
        auto& var = scp.vars[i];

        if (var.name == exp.value)
        {
            if (!var.init)
            {
                emit_opcode(opcode::create_local_variable, slot(var.name, var.create));
                var.init = true;
                scp.create_count++;
            }

            return static_cast<u8>(scp.create_count - 1 - i);
        }
    }

    fail(exp.loc(), std::format("local variable '{}' not found", exp.value));
}

auto compiler::variable_access(expr_identifier const& exp, scope& scp) -> u8
{
    for (auto i = 0u; i < scp.vars.size(); i++)
    {
        if (scp.vars[i].name == exp.value)
        {
            if (scp.vars[i].init)
            {
                return static_cast<u8>(scp.create_count - 1 - i);
            }

            fail(exp.loc(), std::format("local variable '{}' not initialized", exp.value));
        }
    }

    fail(exp.loc(), std::format("local variable '{}' not found", exp.value));
}

// The checker has told every name apart already: a function of this script, of
// another one, or of the engine.
auto compiler::resolve_function_type(expr_function const& exp, std::string& path) -> call::type
{
    auto const* found = names_->find(exp);

    if (found == nullptr)
        fail(exp.loc(), "couldn't determine function call type");

    switch (found->type)
    {
        case binding::kind::local:
            return call::type::local;
        case binding::kind::far:
            path = found->path;
            return call::type::far;
        default:
            return call::type::builtin;
    }
}

auto compiler::resolve_reference_type(expr_reference const& exp, std::string& path, bool& method) -> call::type
{
    auto const* found = names_->find(exp);

    if (found == nullptr)
        fail(exp.loc(), "couldn't determine function reference type");

    switch (found->type)
    {
        case binding::kind::local:
            return call::type::local;
        case binding::kind::far:
            path = found->path;
            return call::type::far;
        default:
            method = found->type == binding::kind::builtin_method;
            return call::type::builtin;
    }
}

auto compiler::is_constant_condition(expr const& exp) -> bool
{
    switch (exp.kind())
    {
        case node::expr_empty:
        case node::expr_true:
            return true;
        case node::expr_false:
            fail(exp.loc(), "condition can't be always false");
        case node::expr_integer:
        {
            // Only whether the literal is non-zero matters, and a literal can be wider
            // than int, so it must not be parsed as one: 'while ( 4294967295 )' is a
            // perfectly good always-true condition. strtoull saturates instead of
            // throwing, and a saturated value is non-zero either way.
            auto const& val = exp.as<expr_integer>().value;

            if (std::strtoull(val.data(), nullptr, 0) != 0)
                return true;

            fail(exp.loc(), "condition can't be always false");
        }
        default:
            break;
    }

    return false;
}

// A label is a number of the compiler's own making, 0 for none. What the function
// keeps is the id that number stands for there, given out the first time the
// label is jumped to or placed, and the instruction the label ends up before.
auto compiler::label_of(u32 handle) -> label
{
    if (handle >= ids_.size())
        ids_.resize(handle + usize{ 1 }, unplaced);

    if (ids_[handle] == unplaced)
    {
        ids_[handle] = static_cast<u32>(function_.labels.size());
        function_.labels.push_back(unplaced);
    }

    return label{ ids_[handle] };
}

auto compiler::insert_label(u32 handle) -> void
{
    auto const at = function_.instructions.size();

    function_.labels[label_of(handle).id] = static_cast<u32>(at);
    placed_.try_emplace(at, handle);
}

// the label that stands here already, or a new one
auto compiler::insert_label() -> u32
{
    if (auto const itr = placed_.find(function_.instructions.size()); itr != placed_.end())
        return itr->second;

    auto const handle = create_label();

    insert_label(handle);
    return handle;
}

auto compiler::create_label() -> u32
{
    return ++label_idx_;
}

} // namespace xsk::gsc::iw
