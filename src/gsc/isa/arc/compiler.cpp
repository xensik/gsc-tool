// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/compiler.hpp"
#include "xsk/gsc/isa/arc/param_type.hpp"
#include "xsk/gsc/lang/export_flags.hpp"
#include "xsk/gsc/lang/parser.hpp"

namespace xsk::gsc::arc
{

namespace
{

// where a label points until it is placed
constexpr auto unplaced = std::numeric_limits<u32>::max();

} // namespace

compiler::compiler(engine const* eng, source_env const* env, diagnostics* diag) : eng_{ eng }, env_{ env }, diag_{ diag }
{
}

// 'file' is the script as it was found on disk, for what is derived from its name
auto compiler::compile(program const& data, std::string const& file) -> assembly
{
    // where functions have a namespace, a script without '#namespace' gets one named after its file
    namespace_ = (env_->syntax & syntax::namespaces) ? std::filesystem::path{ file }.stem().string() : std::string{};
    extension_ = std::filesystem::path{ file }.extension().string();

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
    localfuncs_.clear();
    classes_.clear();
    class_ = nullptr;
    developer_thread_ = false;
    animtree_ = {};
    debug_pos_ = { .line = 0, .column = 0 };

    for (auto const& include : prog.includes)
    {
        emit_include(*include);
    }

    // a name is taken per namespace, and a script can switch namespace as it goes
    auto space = namespace_;

    for (auto const& dec : prog.declarations)
    {
        if (dec->is<decl_namespace>())
        {
            space = dec->as<decl_namespace>().name->value;
        }
        else if (dec->is<decl_function>())
        {
            auto const name = space + "::" + dec->as<decl_function>().name->value;

            for (auto const& entry : localfuncs_)
            {
                if (entry == name)
                    fail(dec->loc(), std::format("function name '{}' already defined as local function", dec->as<decl_function>().name->value));
            }

            localfuncs_.push_back(name);
        }
    }

    // a class can extend one declared further down
    for (auto const& dec : prog.declarations)
    {
        if (dec->is<decl_class>())
            register_class(dec->as<decl_class>(), false);
    }

    for (auto const& dec : prog.declarations)
    {
        emit_decl(*dec);
    }
}

auto compiler::emit_include(include const& inc) -> void
{
    auto const& path = inc.path->value;

    for (auto const& entry : assembly_.includes)
    {
        if (entry == path)
        {
            // original t7 source repeats a '#using' now and then
            if (eng_->features & feature::size64)
                return;

            fail(inc.loc(), std::format("duplicated include file {}", path));
        }
    }

    assembly_.includes.push_back(path);
}

auto compiler::emit_decl(decl const& dec) -> void
{
    switch (dec.kind())
    {
        case node::decl_dev_begin:
            developer_thread_ = true;
            break;
        case node::decl_dev_end:
            developer_thread_ = false;
            break;
        case node::decl_usingtree:
            emit_decl_usingtree(dec.as<decl_usingtree>());
            break;
        case node::decl_namespace:
            namespace_ = dec.as<decl_namespace>().name->value;
            break;
        case node::decl_precache:
            break;
        case node::decl_class:
            emit_decl_class(dec.as<decl_class>());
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

    animtree_ = animtree.name->value;
}

auto compiler::emit_decl_class(decl_class const& cls) -> void
{
    auto const& name = cls.name->value;
    auto& info = classes_.at(name);

    // the whole chain has to be known before a method is compiled
    for (auto const* entry = &info; !entry->base.empty();)
        entry = &find_class(entry->base, cls.loc());

    // inside a class its name is the namespace
    auto const space = std::exchange(namespace_, name);
    class_ = &info;

    for (auto const& entry : cls.body->list)
    {
        if (entry->is<decl_function>())
            emit_decl_function(entry->as<decl_function>());
    }

    // stock generates whichever of the two was not written, after the written methods
    for (auto const* special : { "__constructor", "__destructor" })
    {
        auto const written = std::ranges::any_of(cls.body->list, [special](auto const& entry) {
            return entry->template is<decl_function>() && entry->template as<decl_function>().name->value == special;
        });

        if (written)
            continue;

        auto const& loc = cls.loc();
        auto const func = decl_function::make(loc, expr_identifier::make(loc, ""), expr_identifier::make(loc, special), expr_parameters::make(loc), stmt_comp::make(loc, stmt_list::make(loc)), export_flags::export_none);
        emit_decl_function(*func);
        info.methods.emplace_back(special);
    }

    class_ = nullptr;
    namespace_ = space;

    emit_decl_class_vtable(name);
}

// The function stock generates next to every class and runs on load:
//
//   classes.<name>[0] = spawnstruct();
//   classes.<name>[0].__vtable[<hash of method>] = &<class>::<method>;
//
// with one line per method, inherited ones first, each list last declared first.
auto compiler::emit_decl_class_vtable(std::string const& name) -> void
{
    function_ = function{};
    ids_.clear();
    placed_.clear();
    function_.name = name;
    function_.space = namespace_;
    function_.flags = static_cast<u8>(export_flags::export_autoexec) | static_cast<u8>(export_flags::export_private);

    emit_opcode(opcode::check_clear_params);
    emit_opcode(opcode::pre_script_call);
    emit_import(opcode::script_function_call, "", "spawnstruct", 0, import_flags::func_call);
    emit_opcode(opcode::get_zero);
    emit_opcode(opcode::get_classes_object);
    emit_opcode(opcode::eval_field_variable_ref, name);
    emit_opcode(opcode::eval_array_ref);
    emit_opcode(opcode::set_variable_field);

    auto const bind = [&](std::string const& space, std::string const& method) {
        emit_import(opcode::get_function, space, method, 0, import_flags::func_reference);
        emit_opcode(opcode::get_integer, static_cast<i64>(static_cast<i32>(eng_->hash_id(method))));
        emit_opcode(opcode::get_zero);
        emit_opcode(opcode::get_classes_object);
        emit_opcode(opcode::eval_field_variable, name);
        emit_opcode(opcode::eval_array);
        emit_opcode(opcode::cast_field_object);
        emit_opcode(opcode::eval_field_variable_ref, "__vtable");
        emit_opcode(opcode::eval_array_ref);
        emit_opcode(opcode::set_variable_field);
    };

    // root class first, so a method that is overridden gets bound last
    auto chain = std::vector<std::string const*>{};

    for (auto base = &classes_.at(name).base; !base->empty(); base = &classes_.at(*base).base)
        chain.push_back(base);

    for (auto it = chain.rbegin(); it != chain.rend(); it++)
    {
        auto const& methods = classes_.at(**it).methods;

        for (auto method = methods.rbegin(); method != methods.rend(); method++)
            bind(**it, *method);
    }

    // The class's own list is every function exported under its name so far. That takes in
    // a script level function when class and '#namespace' are named alike, as stock does.
    auto own = std::vector<std::string>{};

    for (auto const& func : assembly_.functions)
    {
        if (func.space == name)
            own.push_back(func.name);
    }

    for (auto method = own.rbegin(); method != own.rend(); method++)
        bind(name, *method);

    emit_opcode(opcode::end);

    close_function();
}

auto compiler::emit_decl_function(decl_function const& func) -> void
{
    label_idx_ = 0;
    can_break_ = false;
    can_continue_ = false;
    scopes_.clear();
    constants_.clear();
    stackframe_.clear();

    function_ = function{};
    ids_.clear();
    placed_.clear();
    function_.name = func.name->value;
    function_.space = namespace_;
    function_.params = static_cast<u8>(func.params->list.size());
    function_.flags = static_cast<u8>(func.flags);

    if (!func.params->list.empty() && func.params->list.back()->is<expr_ellipsis>())
        function_.flags |= static_cast<u8>(export_flags::export_varargs);

    process_function(func);

    scopes_.emplace_back();

    // a function declared inside '/# #/' runs as one devblock, default parameters included
    auto const dev = developer_thread_ && (eng_->features & feature::devstr);
    end_label_ = dev ? create_label() : 0;

    emit_expr_parameters(*func.params, dev ? end_label_ : 0);

    // A derived class runs the base constructor before its own. The destructor call is put
    // last: every derived destructor in the stock scripts is empty, so its place is a guess.
    auto const base_call = [&]() {
        emit_opcode(opcode::pre_script_call);
        emit_import(opcode::script_function_call, class_->base, func.name->value, 0, import_flags::func_call);
        emit_opcode(opcode::dec_top);
    };

    auto const derived = class_ != nullptr && !class_->base.empty();

    if (derived && func.name->value == "__constructor")
        base_call();

    emit_stmt_comp(*func.body);

    if (derived && func.name->value == "__destructor")
        base_call();

    // the target of a devblock, or of a break outside of a loop
    if (end_label_ != 0)
        insert_label(end_label_);

    // t6 leaves the end out once the body has returned, t7 only when a return is its last statement
    auto const& list = func.body->block->list;
    auto const open = (eng_->features & feature::size64) ? (list.empty() || !list.back()->is<stmt_return>()) : (scopes_.back().abort == scope::abort_none);

    if (open || placed_.contains(function_.instructions.size()))
        emit_opcode(opcode::end);

    scopes_.pop_back();

    close_function();
}

auto compiler::emit_stmt(stmt const& stm) -> void
{
    debug_pos_ = { .line = stm.loc().begin.line, .column = stm.loc().begin.column };

    switch (stm.kind())
    {
        case node::stmt_list:
            emit_stmt_list(stm.as<stmt_list>());
            break;
        case node::stmt_comp:
            emit_stmt_comp(stm.as<stmt_comp>());
            break;
        case node::stmt_dev:
            emit_stmt_dev(stm.as<stmt_dev>());
            break;
        case node::stmt_expr:
            emit_stmt_expr(stm.as<stmt_expr>());
            break;
        case node::stmt_endon:
            emit_stmt_endon(stm.as<stmt_endon>());
            break;
        case node::stmt_notify:
            emit_stmt_notify(stm.as<stmt_notify>());
            break;
        case node::stmt_wait:
            emit_stmt_wait(stm.as<stmt_wait>());
            break;
        case node::stmt_waitrealtime:
            emit_stmt_waitrealtime(stm.as<stmt_waitrealtime>());
            break;
        case node::stmt_waittill:
            emit_stmt_waittill(stm.as<stmt_waittill>());
            break;
        case node::stmt_waittillmatch:
            emit_stmt_waittillmatch(stm.as<stmt_waittillmatch>());
            break;
        case node::stmt_waittillframeend:
            emit_stmt_waittillframeend(stm.as<stmt_waittillframeend>());
            break;
        case node::stmt_if:
            emit_stmt_if(stm.as<stmt_if>());
            break;
        case node::stmt_ifelse:
            emit_stmt_ifelse(stm.as<stmt_ifelse>());
            break;
        case node::stmt_while:
            emit_stmt_while(stm.as<stmt_while>());
            break;
        case node::stmt_dowhile:
            emit_stmt_dowhile(stm.as<stmt_dowhile>());
            break;
        case node::stmt_for:
            emit_stmt_for(stm.as<stmt_for>());
            break;
        case node::stmt_foreach:
            emit_stmt_foreach(stm.as<stmt_foreach>());
            break;
        case node::stmt_switch:
            emit_stmt_switch(stm.as<stmt_switch>());
            break;
        case node::stmt_case:
            emit_stmt_case(stm.as<stmt_case>());
            break;
        case node::stmt_default:
            emit_stmt_default(stm.as<stmt_default>());
            break;
        case node::stmt_break:
            emit_stmt_break(stm.as<stmt_break>());
            break;
        case node::stmt_continue:
            emit_stmt_continue(stm.as<stmt_continue>());
            break;
        case node::stmt_return:
            emit_stmt_return(stm.as<stmt_return>());
            break;
        case node::stmt_breakpoint:
            emit_stmt_breakpoint(stm.as<stmt_breakpoint>());
            break;
        case node::stmt_prof_begin:
            emit_stmt_prof_begin(stm.as<stmt_prof_begin>());
            break;
        case node::stmt_prof_end:
            emit_stmt_prof_end(stm.as<stmt_prof_end>());
            break;
        default:
            fail(stm.loc(), "unknown statement");
    }
}

auto compiler::emit_stmt_list(stmt_list const& stm) -> void
{
    for (auto const& entry : stm.list)
    {
        emit_stmt(*entry);
    }
}

auto compiler::emit_stmt_comp(stmt_comp const& stm) -> void
{
    emit_stmt_list(*stm.block);
}

auto compiler::emit_stmt_dev(stmt_dev const& stm) -> void
{
    auto end = create_label();
    auto const was_dev = developer_thread_;
    developer_thread_ = true;
    emit_jump(opcode::devblock_begin, end);

    auto& paren = scopes_.back();
    scopes_.emplace_back(paren.brk, paren.cnt);
    emit_stmt_list(*stm.block);
    scopes_.pop_back();

    insert_label(end);
    developer_thread_ = was_dev;
}

auto compiler::emit_stmt_expr(stmt_expr const& stm) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            emit_expr_increment(stm.value->as<expr_increment>(), true);
            break;
        case node::expr_decrement:
            emit_expr_decrement(stm.value->as<expr_decrement>(), true);
            break;
        case node::expr_assign:
            emit_expr_assign(stm.value->as<expr_assign>());
            break;
        case node::expr_call:
            emit_expr_call(stm.value->as<expr_call>(), true);
            break;
        case node::expr_method:
            emit_expr_method(stm.value->as<expr_method>(), true);
            break;
        case node::expr_const:
            emit_expr_const(stm.value->as<expr_const>());
            break;
        case node::expr_empty:
            break;
        default:
            fail(stm.loc(), "unknown expr statement expression");
    }
}

auto compiler::emit_stmt_endon(stmt_endon const& stm) -> void
{
    emit_expr_event(*stm.event);
    emit_expr(*stm.obj);
    emit_opcode(opcode::endon);
}

auto compiler::emit_stmt_notify(stmt_notify const& stm) -> void
{
    emit_opcode((eng_->features & feature::size64) ? opcode::pre_script_call : opcode::void_codepos);

    for (auto it = stm.args->list.rbegin(); it != stm.args->list.rend(); it++)
    {
        emit_expr(**it);
    }

    emit_expr_event(*stm.event);
    emit_expr(*stm.obj);
    emit_opcode(opcode::notify);
}

auto compiler::emit_expr_event(expr const& exp) -> void
{
    // Engines with hashed names take an event name as a name hash, not a string. The
    // decompiler prints one as '#"death"', which here means that same name hash.
    if ((eng_->features & feature::hashids) && exp.is<expr_string>())
        emit_opcode(opcode::get_hash, exp.as<expr_string>().value);
    else if ((eng_->features & feature::hashids) && exp.is<expr_hash>())
        emit_opcode(opcode::get_hash, exp.as<expr_hash>().value);
    else
        emit_expr(exp);
}

auto compiler::emit_stmt_wait(stmt_wait const& stm) -> void
{
    emit_expr(*stm.time);
    emit_opcode(opcode::wait);
}

auto compiler::emit_stmt_waitrealtime(stmt_waitrealtime const& stm) -> void
{
    emit_expr(*stm.time);
    emit_opcode(opcode::real_wait);
}

auto compiler::emit_stmt_waittill(stmt_waittill const& stm) -> void
{
    emit_expr_event(*stm.event);
    emit_expr(*stm.obj);
    emit_opcode(opcode::waittill);

    for (auto const& entry : stm.args->list)
    {
        if (entry->is<expr_undefined>())
            emit_opcode(opcode::safe_dec_top);
        else
            emit_opcode(opcode::safe_set_waittill_variable_field_cached, static_cast<i64>(variable_access(entry->as<expr_identifier>())));
    }

    emit_opcode(opcode::clear_params);
}

auto compiler::emit_stmt_waittillmatch(stmt_waittillmatch const& stm) -> void
{
    emit_expr_arguments(*stm.args);
    emit_expr_event(*stm.event);
    emit_expr(*stm.obj);
    emit_opcode(opcode::waittillmatch, static_cast<i64>(stm.args->list.size()));
    emit_opcode(opcode::clear_params);
}

auto compiler::emit_stmt_waittillframeend(stmt_waittillframeend const& /*unused*/) -> void
{
    emit_opcode(opcode::waittill_frame_end);
}

// Jumps to 'loc' when the test fails. A negated test jumps on true instead of
// evaluating the '!'; stock t7 does that through parentheses too.
auto compiler::emit_expr_test(expr const& exp, u32 loc) -> void
{
    auto const* test = &exp;

    while ((eng_->features & feature::size64) && test->is<expr_paren>())
        test = test->as<expr_paren>().value.get();

    if (test->is<expr_not>())
    {
        emit_expr(*test->as<expr_not>().rvalue);
        emit_jump(opcode::jump_on_true, loc);
    }
    else
    {
        emit_expr(exp);
        emit_jump(opcode::jump_on_false, loc);
    }
}

auto compiler::emit_stmt_if(stmt_if const& stm) -> void
{
    auto end_loc = create_label();

    emit_expr_test(*stm.test, end_loc);

    auto& paren = scopes_.back();
    scopes_.emplace_back(paren.brk, paren.cnt);

    emit_stmt(*stm.body);

    scopes_.pop_back();

    insert_label(end_loc);
}

auto compiler::emit_stmt_ifelse(stmt_ifelse const& stm) -> void
{
    auto else_loc = create_label();
    auto end_loc = create_label();

    emit_expr_test(*stm.test, else_loc);

    auto& paren = scopes_.back();
    scopes_.emplace_back(paren.brk, paren.cnt);
    emit_stmt(*stm.stmt_if);
    scopes_.pop_back();

    emit_jump(opcode::jump, end_loc);

    insert_label(else_loc);

    auto& paren2 = scopes_.back();
    scopes_.emplace_back(paren2.brk, paren2.cnt);
    emit_stmt(*stm.stmt_else);
    scopes_.pop_back();

    insert_label(end_loc);
}

auto compiler::emit_stmt_while(stmt_while const& stm) -> void
{
    auto break_loc = create_label();
    auto continue_loc = insert_label();
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    can_break_ = true;
    can_continue_ = true;

    emit_expr_test(*stm.test, break_loc);

    scopes_.emplace_back(break_loc, continue_loc);
    emit_stmt(*stm.body);
    scopes_.pop_back();

    emit_jump(opcode::jump, continue_loc);
    insert_label(break_loc);

    can_break_ = old_break;
    can_continue_ = old_continue;
}

auto compiler::emit_stmt_dowhile(stmt_dowhile const& stm) -> void
{
    auto old_break = can_break_;
    auto old_continue = can_continue_;
    can_break_ = true;
    can_continue_ = true;

    auto break_loc = create_label();
    auto continue_loc = create_label();
    auto begin_loc = insert_label();

    scopes_.emplace_back(break_loc, continue_loc);
    emit_stmt(*stm.body);
    scopes_.pop_back();

    insert_label(continue_loc);

    // stock t7 does not drop the '!' of a do-while test
    if (stm.test->is<expr_not>() && !(eng_->features & feature::size64))
    {
        emit_expr(*stm.test->as<expr_not>().rvalue);
        emit_jump(opcode::jump_on_false, begin_loc);
    }
    else
    {
        emit_expr(*stm.test);
        emit_jump(opcode::jump_on_true, begin_loc);
    }

    insert_label(break_loc);

    can_break_ = old_break;
    can_continue_ = old_continue;
}

auto compiler::emit_stmt_for(stmt_for const& stm) -> void
{
    auto old_break = can_break_;
    auto old_continue = can_continue_;

    emit_stmt(*stm.init);

    auto break_loc = create_label();
    auto continue_loc = create_label();

    auto begin_loc = insert_label();

    // t7 only leaves the test out when there is none: 'for ( ;; )' loops, 'for ( ; 1; )' still tests
    bool const_cond = (eng_->features & feature::size64) ? stm.test->is<expr_empty>() : is_constant_condition(*stm.test);

    if (!const_cond && (eng_->features & feature::size64))
    {
        emit_expr_test(*stm.test, break_loc);
    }
    else if (!const_cond)
    {
        emit_expr(*stm.test);
        emit_jump(opcode::jump_on_false, break_loc);
    }

    can_break_ = true;
    can_continue_ = true;

    scopes_.emplace_back(break_loc, continue_loc);
    emit_stmt(*stm.body);
    scopes_.pop_back();

    can_break_ = false;
    can_continue_ = false;

    insert_label(continue_loc);
    emit_stmt(*stm.iter);
    emit_jump(opcode::jump, begin_loc);
    insert_label(break_loc);

    can_break_ = old_break;
    can_continue_ = old_continue;
}

auto compiler::emit_stmt_foreach(stmt_foreach const& stm) -> void
{
    auto old_break = can_break_;
    auto old_continue = can_continue_;

    emit_expr(*stm.container);
    emit_expr_variable_ref(*stm.array, true);
    emit_expr_variable(*stm.array);
    emit_opcode(opcode::first_array_key);
    emit_expr_variable_ref(*stm.key, true);

    auto break_loc = create_label();
    auto continue_loc = create_label();
    auto begin_loc = insert_label();

    emit_expr_variable(*stm.key);
    emit_opcode(opcode::is_defined);
    emit_jump(opcode::jump_on_false, break_loc);

    can_break_ = true;
    can_continue_ = true;

    emit_expr_variable(*stm.key);
    emit_opcode(opcode::eval_local_variable_cached, static_cast<i64>(variable_access(stm.array->as<expr_identifier>())));
    emit_opcode(opcode::eval_array);
    emit_expr_variable_ref(*stm.value, true);

    // t7 reads the next key before the body runs and keeps it in a local of its own
    auto const next = expr_identifier{ stm.loc(), "__new_" + stm.key->as<expr_identifier>().value };

    if (env_->syntax & syntax::foreach_line)
    {
        emit_expr_variable(*stm.key);
        emit_expr_variable(*stm.array);
        emit_opcode(opcode::next_array_key);
        emit_expr_local_ref(next, true);
    }

    scopes_.emplace_back(break_loc, continue_loc);
    emit_stmt(*stm.body);
    scopes_.pop_back();

    can_break_ = false;
    can_continue_ = false;

    insert_label(continue_loc);

    if (env_->syntax & syntax::foreach_line)
    {
        emit_expr_local(next);
    }
    else
    {
        emit_expr_variable(*stm.key);
        emit_expr_variable(*stm.array);
        emit_opcode(opcode::next_array_key);
    }

    emit_expr_variable_ref(*stm.key, true);
    emit_jump(opcode::jump, begin_loc);
    insert_label(break_loc);

    can_break_ = old_break;
    can_continue_ = old_continue;
}

auto compiler::emit_stmt_switch(stmt_switch const& stm) -> void
{
    auto old_break = can_break_;
    can_break_ = false;

    auto table_loc = create_label();
    auto break_loc = create_label();

    emit_expr(*stm.test);
    emit_jump(opcode::begin_switch, table_loc);

    can_break_ = true;

    // Treyarch's compiler sorts the table -- integers ascending by value, strings
    // ascending by text, default last. Every one of the 583 tables in data/bin/t6 agrees.
    // The case bodies stay in source order, only the table is sorted, so each entry keeps
    // its own label.
    struct entry_t
    {
        operand value;
        u32 label;
    };

    auto cases = std::vector<entry_t>{};

    auto loc_default = u32{ 0 };
    auto has_default = false;

    for (const auto& entry : stm.body->block->list)
    {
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

            auto& paren = scopes_.back();
            scopes_.emplace_back(break_loc, paren.cnt);
            emit_stmt_list(*entry->as<stmt_case>().body);
            scopes_.pop_back();
        }
        else if (entry->is<stmt_default>())
        {
            loc_default = insert_label();
            has_default = true;

            auto& paren = scopes_.back();
            scopes_.emplace_back(break_loc, paren.cnt);
            emit_stmt_list(*entry->as<stmt_default>().body);
            scopes_.pop_back();
        }
        else
        {
            fail(entry->loc(), "missing case statement");
        }
    }

    std::ranges::stable_sort(cases, [](auto const& a, auto const& b) {
        auto const* lhs = std::get_if<i64>(&a.value);
        auto const* rhs = std::get_if<i64>(&b.value);

        // integers come before strings
        if ((lhs != nullptr) != (rhs != nullptr))
            return lhs != nullptr;

        return lhs != nullptr ? *lhs < *rhs : std::get<std::string>(a.value) < std::get<std::string>(b.value);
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
    }

    insert_label(table_loc);
    emit_opcode(opcode::end_switch, data);
    insert_label(break_loc);

    can_break_ = old_break;
}

auto compiler::emit_stmt_case(stmt_case const& stm) -> void
{
    fail(stm.loc(), "illegal case statement");
}

auto compiler::emit_stmt_default(stmt_default const& stm) -> void
{
    fail(stm.loc(), "illegal default statement");
}

auto compiler::emit_stmt_break(stmt_break const& stm) -> void
{
    if (!can_break_ /*|| scopes_.back().abort != scope::abort_none*/ || scopes_.back().brk == 0)
    {
        if (!(eng_->features & feature::size64))
            fail(stm.loc(), "illegal break statement");

        // stock t7 accepts a break outside of a loop and jumps to the end of the function
        if (end_label_ == 0)
            end_label_ = create_label();

        return emit_jump(opcode::jump, end_label_);
    }

    if (scopes_.back().abort == scope::abort_none)
        scopes_.back().abort = scope::abort_break;

    emit_jump(opcode::jump, scopes_.back().brk);
}

auto compiler::emit_stmt_continue(stmt_continue const& stm) -> void
{
    if (!can_continue_ /*|| scopes_.back().abort != scope::abort_none*/ || scopes_.back().cnt == 0)
        fail(stm.loc(), "illegal continue statement");

    if (scopes_.back().abort == scope::abort_none)
        scopes_.back().abort = scope::abort_continue;

    emit_jump(opcode::jump, scopes_.back().cnt);
}

auto compiler::emit_stmt_return(stmt_return const& stm) -> void
{
    if (scopes_.back().abort == scope::abort_none)
        scopes_.back().abort = scope::abort_return;

    if (!stm.value->is<expr_empty>())
    {
        emit_expr(*stm.value);
        emit_opcode(opcode::ret);
    }
    else
        emit_opcode(opcode::end);
}

auto compiler::emit_stmt_breakpoint(stmt_breakpoint const& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_prof_begin(stmt_prof_begin const& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_stmt_prof_end(stmt_prof_end const& /*unused*/) -> void
{
    // TODO:
}

auto compiler::emit_expr(expr const& exp) -> void
{
    debug_pos_ = { .line = exp.loc().begin.line, .column = exp.loc().begin.column };

    // constant arithmetic is done here, the stock compilers ship '15 * 1000' as 15000
    if (exp.is<expr_binary>() || exp.is<expr_not>() || exp.is<expr_negate>() || exp.is<expr_complement>())
    {
        if (auto const value = fold_expr(exp); value.has_value())
        {
            if (std::holds_alternative<i32>(*value))
                return emit_expr_integer(expr_integer{ exp.loc(), std::format("{}", std::get<i32>(*value)) });

            return emit_expr_float(expr_float{ exp.loc(), utils::string::float_string(std::get<f32>(*value)) });
        }
    }

    switch (exp.kind())
    {
        case node::expr_paren:
            emit_expr(*exp.as<expr_paren>().value);
            break;
        case node::expr_ternary:
            emit_expr_ternary(exp.as<expr_ternary>());
            break;
        case node::expr_binary:
            emit_expr_binary(exp.as<expr_binary>());
            break;
        case node::expr_complement:
            emit_expr_complement(exp.as<expr_complement>());
            break;
        case node::expr_negate:
            emit_expr_negate(exp.as<expr_negate>());
            break;
        case node::expr_not:
            emit_expr_not(exp.as<expr_not>());
            break;
        case node::expr_call:
            emit_expr_call(exp.as<expr_call>(), false);
            break;
        case node::expr_method:
            emit_expr_method(exp.as<expr_method>(), false);
            break;
        case node::expr_isdefined:
            emit_expr_isdefined(exp.as<expr_isdefined>());
            break;
        case node::expr_vectorscale:
            emit_expr_vectorscale(exp.as<expr_vectorscale>());
            break;
        case node::expr_anglestoup:
            emit_expr_anglestoup(exp.as<expr_anglestoup>());
            break;
        case node::expr_anglestoright:
            emit_expr_anglestoright(exp.as<expr_anglestoright>());
            break;
        case node::expr_anglestoforward:
            emit_expr_anglestoforward(exp.as<expr_anglestoforward>());
            break;
        case node::expr_angleclamp180:
            emit_expr_angleclamp180(exp.as<expr_angleclamp180>());
            break;
        case node::expr_vectortoangles:
            emit_expr_vectortoangles(exp.as<expr_vectortoangles>());
            break;
        case node::expr_abs:
            emit_expr_abs(exp.as<expr_abs>());
            break;
        case node::expr_gettime:
            emit_expr_gettime(exp.as<expr_gettime>());
            break;
        case node::expr_getdvar:
            emit_expr_getdvar(exp.as<expr_getdvar>());
            break;
        case node::expr_getdvarint:
            emit_expr_getdvarint(exp.as<expr_getdvarint>());
            break;
        case node::expr_getdvarfloat:
            emit_expr_getdvarfloat(exp.as<expr_getdvarfloat>());
            break;
        case node::expr_getdvarvector:
            emit_expr_getdvarvector(exp.as<expr_getdvarvector>());
            break;
        case node::expr_getdvarcolorred:
            emit_expr_getdvarcolorred(exp.as<expr_getdvarcolorred>());
            break;
        case node::expr_getdvarcolorgreen:
            emit_expr_getdvarcolorgreen(exp.as<expr_getdvarcolorgreen>());
            break;
        case node::expr_getdvarcolorblue:
            emit_expr_getdvarcolorblue(exp.as<expr_getdvarcolorblue>());
            break;
        case node::expr_getdvarcoloralpha:
            emit_expr_getdvarcoloralpha(exp.as<expr_getdvarcoloralpha>());
            break;
        case node::expr_getfirstarraykey:
            emit_expr_getfirstarraykey(exp.as<expr_getfirstarraykey>());
            break;
        case node::expr_getnextarraykey:
            emit_expr_getnextarraykey(exp.as<expr_getnextarraykey>());
            break;
        case node::expr_reference:
            emit_expr_reference(exp.as<expr_reference>());
            break;
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>());
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>());
            break;
        case node::expr_size:
            emit_expr_size(exp.as<expr_size>());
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
        case node::expr_world:
            emit_opcode(opcode::get_world);
            break;
        case node::expr_classes:
            emit_opcode(opcode::get_classes);
            break;
        case node::expr_new:
            emit_expr_new(exp.as<expr_new>());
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
            emit_expr_local(exp.as<expr_identifier>());
            break;
        case node::expr_istring:
            emit_expr_istring(exp.as<expr_istring>());
            break;
        case node::expr_string:
            emit_expr_string(exp.as<expr_string>());
            break;
        case node::expr_vector:
            emit_expr_vector(exp.as<expr_vector>());
            break;
        case node::expr_hash:
            emit_expr_hash(exp.as<expr_hash>());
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

auto compiler::fold_expr(expr const& exp) const -> std::optional<std::variant<i32, f32>>
{
    using value = std::variant<i32, f32>;

    auto const as_float = [](value const& v) { return std::holds_alternative<i32>(v) ? static_cast<f32>(std::get<i32>(v)) : std::get<f32>(v); };

    switch (exp.kind())
    {
        // no expr_paren: stock folds '15 * 1000' and leaves '( 240 ) * ( 240 )' alone
        case node::expr_integer:
            return value{ static_cast<i32>(std::strtoll(exp.as<expr_integer>().value.data(), nullptr, 0)) };
        case node::expr_float:
            return value{ std::stof(exp.as<expr_float>().value) };
        case node::expr_true:
            return value{ 1 };
        case node::expr_false:
            return value{ 0 };
        case node::expr_not:
        {
            auto const rhs = fold_expr(*exp.as<expr_not>().rvalue);

            if (!rhs.has_value())
                return std::nullopt;

            return value{ as_float(*rhs) == 0.0f ? 1 : 0 };
        }
        case node::expr_complement:
        {
            auto const rhs = fold_expr(*exp.as<expr_complement>().rvalue);

            if (!rhs.has_value() || !std::holds_alternative<i32>(*rhs))
                return std::nullopt;

            return value{ ~std::get<i32>(*rhs) };
        }
        case node::expr_negate:
        {
            auto const rhs = fold_expr(*exp.as<expr_negate>().rvalue);

            if (!rhs.has_value())
                return std::nullopt;

            if (std::holds_alternative<i32>(*rhs))
                return value{ -std::get<i32>(*rhs) };

            return value{ -std::get<f32>(*rhs) };
        }
        case node::expr_binary:
        {
            auto const& bin = exp.as<expr_binary>();
            auto const lhs = fold_expr(*bin.lvalue);
            auto const rhs = fold_expr(*bin.rvalue);

            if (!lhs.has_value() || !rhs.has_value())
                return std::nullopt;

            if (std::holds_alternative<i32>(*lhs) && std::holds_alternative<i32>(*rhs))
            {
                // unsigned so that overflow wraps the way the engine's 32 bit integers do
                auto const a = static_cast<u32>(std::get<i32>(*lhs));
                auto const b = static_cast<u32>(std::get<i32>(*rhs));

                switch (bin.oper)
                {
                    case expr_binary::op::add: return value{ static_cast<i32>(a + b) };
                    case expr_binary::op::sub: return value{ static_cast<i32>(a - b) };
                    case expr_binary::op::mul: return value{ static_cast<i32>(a * b) };
                    case expr_binary::op::shl: return value{ static_cast<i32>(a << (b & 31)) };
                    case expr_binary::op::shr: return value{ static_cast<i32>(a) >> (b & 31) };
                    case expr_binary::op::bwor: return value{ static_cast<i32>(a | b) };
                    case expr_binary::op::bwand: return value{ static_cast<i32>(a & b) };
                    case expr_binary::op::bwexor: return value{ static_cast<i32>(a ^ b) };
                    case expr_binary::op::mod:
                        if (b == 0) return std::nullopt;
                        return value{ std::get<i32>(*lhs) % std::get<i32>(*rhs) };
                    case expr_binary::op::div:
                        // dividing two integers gives a float: '250 / 1000' is 0.25 and '4000 / 1000' is 4.0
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

auto compiler::emit_expr_const(expr_const const& exp) -> void
{
    auto const itr = constants_.find(exp.lvalue->value);

    if (itr != constants_.end())
        fail(exp.loc(), std::format("duplicated constant '{}'", exp.lvalue->value));

    if (!(eng_->features & feature::size64) && std::ranges::find(stackframe_, exp.lvalue->value) != stackframe_.end())
        fail(exp.loc(), std::format("constant already defined as local variable '{}'", exp.lvalue->value));

    constants_.insert({ exp.lvalue->value, exp.rvalue.get() });
}

auto compiler::emit_expr_assign(expr_assign const& exp) -> void
{
    if (exp.oper == expr_assign::op::eq)
    {
        if (exp.rvalue->is<expr_undefined>())
        {
            emit_expr_clear(*exp.lvalue);
        }
        else
        {
            emit_expr(*exp.rvalue);
            emit_expr_variable_ref(*exp.lvalue, true);
        }

        return;
    }

    emit_expr(*exp.lvalue);
    emit_expr(*exp.rvalue);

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

    emit_expr_variable_ref(*exp.lvalue, true);
}

auto compiler::emit_expr_clear(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr(*exp.as<expr_array>().key);
            exp.as<expr_array>().obj->is<expr_game>() ? emit_opcode(opcode::get_game_ref) : emit_expr_variable_ref(*exp.as<expr_array>().obj, false);
            emit_opcode(opcode::clear_array);
            break;
        case node::expr_field:
            emit_expr_object(*exp.as<expr_field>().obj);
            emit_opcode(opcode::clear_field_variable, exp.as<expr_field>().field->value);
            break;
        case node::expr_identifier:
            emit_opcode(opcode::get_undefined);
            emit_expr_local_ref(exp.as<expr_identifier>(), true);
            break;
        default:
            fail(exp.loc(), "unknown clear variable lvalue");
    }
}

auto compiler::emit_expr_increment(expr_increment const& exp, bool is_stmt) -> void
{
    if (is_stmt)
    {
        emit_expr_variable_ref(*exp.lvalue, false);
        emit_opcode(opcode::inc);
    }
    else
    {
        // TODO:
    }
}

auto compiler::emit_expr_decrement(expr_decrement const& exp, bool is_stmt) -> void
{
    if (is_stmt)
    {
        emit_expr_variable_ref(*exp.lvalue, false);
        emit_opcode(opcode::dec);
    }
    else
    {
        // TODO:
    }
}

auto compiler::emit_expr_ternary(expr_ternary const& exp) -> void
{
    auto else_loc = create_label();
    auto end_loc = create_label();

    emit_expr_test(*exp.test, else_loc);

    emit_expr(*exp.true_expr);
    emit_jump(opcode::jump, end_loc);

    insert_label(else_loc);
    emit_expr(*exp.false_expr);
    insert_label(end_loc);
}

auto compiler::emit_expr_binary(expr_binary const& exp) -> void
{
    if (exp.oper == expr_binary::op::bool_and)
    {
        auto label = create_label();

        emit_expr(*exp.lvalue);
        emit_jump(opcode::jump_on_false_expr, label);
        emit_expr(*exp.rvalue);

        insert_label(label);
    }
    else if (exp.oper == expr_binary::op::bool_or)
    {
        auto label = create_label();

        emit_expr(*exp.lvalue);
        emit_jump(opcode::jump_on_true_expr, label);
        emit_expr(*exp.rvalue);

        insert_label(label);
    }
    else
    {
        emit_expr(*exp.lvalue);
        emit_expr(*exp.rvalue);

        switch (exp.oper)
        {
            case expr_binary::op::seq:
                emit_opcode(opcode::super_equal);
                break;
            case expr_binary::op::sne:
                emit_opcode(opcode::super_not_equal);
                break;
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

auto compiler::emit_expr_complement(expr_complement const& exp) -> void
{
    emit_expr(*exp.rvalue);
    emit_opcode(opcode::bool_complement);
}

auto compiler::emit_expr_negate(expr_negate const& exp) -> void
{
    // stock t7 multiplies by -1 where t6 subtracts from 0
    if (eng_->features & feature::size64)
    {
        emit_expr(*exp.rvalue);
        emit_opcode(opcode::get_neg_byte, i64{ 1 });
        return emit_opcode(opcode::multiply);
    }

    emit_opcode(opcode::get_zero);
    emit_expr(*exp.rvalue);
    emit_opcode(opcode::minus);
}

auto compiler::emit_expr_not(expr_not const& exp) -> void
{
    emit_expr(*exp.rvalue);
    emit_opcode(opcode::bool_not);
}

auto compiler::emit_expr_call(expr_call const& exp, bool is_stmt) -> void
{
    if (exp.value->is<expr_pointer>())
        emit_expr_call_pointer(exp.value->as<expr_pointer>(), is_stmt);
    else if (exp.value->is<expr_function>())
        emit_expr_call_function(exp.value->as<expr_function>(), is_stmt);
    else if (exp.value->is<expr_member>())
        emit_expr_call_member(exp.value->as<expr_member>(), is_stmt);
    else
        fail(exp.loc(), "unknown function call expression");
}

auto compiler::emit_expr_call_member(expr_member const& exp, bool is_stmt) -> void
{
    emit_opcode(opcode::pre_script_call);
    emit_expr_arguments(*exp.args);
    emit_expr(*exp.obj);

    auto const op = (exp.mode == call::mode::thread) ? opcode::script_thread_call_class : opcode::script_function_call_class;
    emit_opcode(op, { exp.name->value, static_cast<i64>(exp.args->list.size()) });

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_new(expr_new const& exp) -> void
{
    // the constructor takes no arguments and its result is dropped, the object stays
    emit_opcode(opcode::new_object, exp.name->value);
    emit_opcode(opcode::script_function_call_class, { "__constructor", i64{ 0 } });
    emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_call_pointer(expr_pointer const& exp, bool is_stmt) -> void
{
    emit_opcode(opcode::pre_script_call);
    emit_expr_arguments(*exp.args);
    emit_expr(*exp.func);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_opcode(opcode::script_function_call_pointer, argcount);
            break;
        case call::mode::thread:
            emit_opcode(opcode::script_thread_call_pointer, argcount);
            break;
        default:
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_call_function(expr_function const& exp, bool is_stmt) -> void
{
    bool as_dev = false;
    auto const was_dev = developer_thread_;
    auto end = u32{ 0 };

    // an assert gets a devblock of its own, also when it already sits inside one
    if (is_stmt && (exp.name->value == "assert" || exp.name->value == "assertmsg"))
    {
        as_dev = true;
        developer_thread_ = true;
        end = create_label();
        emit_jump(opcode::devblock_begin, end);
    }

    emit_opcode(opcode::pre_script_call);
    emit_expr_arguments(*exp.args);

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_import(opcode::script_function_call, exp.path->value, exp.name->value, exp.args->list.size(), import_flags::func_call);
            break;
        case call::mode::thread:
            emit_import(opcode::script_thread_call, exp.path->value, exp.name->value, exp.args->list.size(), import_flags::func_call_thread);
            break;
        default:
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);

    if (as_dev)
    {
        insert_label(end);
        developer_thread_ = was_dev;
    }
}

auto compiler::emit_expr_method(expr_method const& exp, bool is_stmt) -> void
{
    if (exp.value->is<expr_pointer>())
        emit_expr_method_pointer(exp.value->as<expr_pointer>(), *exp.obj, is_stmt);
    else if (exp.value->is<expr_function>())
        emit_expr_method_function(exp.value->as<expr_function>(), *exp.obj, is_stmt);
    else
        fail(exp.loc(), "unknown method call expression");
}

auto compiler::emit_expr_method_pointer(expr_pointer const& exp, expr const& obj, bool is_stmt) -> void
{
    emit_opcode(opcode::pre_script_call);
    emit_expr_arguments(*exp.args);
    emit_expr(obj);
    emit_expr(*exp.func);

    auto const argcount = static_cast<i64>(exp.args->list.size());

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_opcode(opcode::script_method_call_pointer, argcount);
            break;
        case call::mode::thread:
            emit_opcode(opcode::script_method_thread_call_pointer, argcount);
            break;
        default:
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_method_function(expr_function const& exp, expr const& obj, bool is_stmt) -> void
{
    emit_opcode(opcode::pre_script_call);
    emit_expr_arguments(*exp.args);
    emit_expr(obj);

    switch (exp.mode)
    {
        case call::mode::normal:
            emit_import(opcode::script_method_call, exp.path->value, exp.name->value, exp.args->list.size(), import_flags::meth_call);
            break;
        case call::mode::thread:
            emit_import(opcode::script_method_thread_call, exp.path->value, exp.name->value, exp.args->list.size(), import_flags::meth_call_thread);
            break;
        default:
            break;
    }

    if (is_stmt)
        emit_opcode(opcode::dec_top);
}

auto compiler::emit_expr_parameters(expr_parameters const& exp, u32 devblock) -> void
{
    if (stackframe_.empty())
    {
        emit_opcode(opcode::check_clear_params);
    }
    else if (env_->syntax & syntax::refvarg)
    {
        auto data = std::vector<operand>{};

        for (auto i = 0u; i < stackframe_.size(); i++)
        {
            auto type = param_type::value;

            if (i < exp.list.size() && exp.list[i]->is<expr_reference>())
                type = param_type::reference;
            else if (i < exp.list.size() && exp.list[i]->is<expr_ellipsis>())
                type = param_type::vararg;

            data.emplace_back(stackframe_[i]);
            data.emplace_back(i64{ static_cast<u8>(type) });
        }

        emit_opcode(opcode::safe_create_local_variables, data);
    }
    else
    {
        emit_opcode(opcode::safe_create_local_variables, std::vector<operand>{ stackframe_.begin(), stackframe_.end() });
    }

    if (devblock != 0)
        emit_jump(opcode::devblock_begin, devblock);

    for (auto const& entry : exp.list)
    {
        if (entry->is<expr_assign>())
        {
            auto end_loc = create_label();
            emit_expr_variable(*(entry->as<expr_assign>().lvalue));
            emit_opcode(opcode::is_defined);
            emit_jump(opcode::jump_on_true, end_loc);
            emit_expr(*(entry->as<expr_assign>().rvalue));
            emit_expr_variable_ref(*(entry->as<expr_assign>().lvalue), true);
            insert_label(end_loc);
        }
    }
}

auto compiler::emit_expr_arguments(expr_arguments const& exp) -> void
{
    for (auto it = exp.list.rbegin(); it != exp.list.rend(); ++it)
    {
        emit_expr(**it);
    }
}

auto compiler::emit_expr_isdefined(expr_isdefined const& exp) -> void
{
    emit_expr(*exp.value);
    emit_opcode(opcode::is_defined);
}

auto compiler::emit_expr_vectorscale(expr_vectorscale const& exp) -> void
{
    emit_expr(*exp.arg2);
    emit_expr(*exp.arg1);
    emit_opcode(opcode::vector_scale);
}

auto compiler::emit_expr_anglestoup(expr_anglestoup const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::angles_to_up);
}

auto compiler::emit_expr_anglestoright(expr_anglestoright const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::angles_to_right);
}

auto compiler::emit_expr_anglestoforward(expr_anglestoforward const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::angles_to_forward);
}

auto compiler::emit_expr_angleclamp180(expr_angleclamp180 const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::angle_clamp180);
}

auto compiler::emit_expr_vectortoangles(expr_vectortoangles const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::vector_to_angles);
}

auto compiler::emit_expr_abs(expr_abs const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::abs);
}

auto compiler::emit_expr_gettime(expr_gettime const& /*unused*/) -> void
{
    emit_opcode(opcode::get_time);
}

auto compiler::emit_expr_getdvar(expr_getdvar const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar);
}

auto compiler::emit_expr_getdvarint(expr_getdvarint const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_int);
}

auto compiler::emit_expr_getdvarfloat(expr_getdvarfloat const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_float);
}

auto compiler::emit_expr_getdvarvector(expr_getdvarvector const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_vector);
}

auto compiler::emit_expr_getdvarcolorred(expr_getdvarcolorred const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_color_red);
}

auto compiler::emit_expr_getdvarcolorgreen(expr_getdvarcolorgreen const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_color_green);
}

auto compiler::emit_expr_getdvarcolorblue(expr_getdvarcolorblue const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_color_blue);
}

auto compiler::emit_expr_getdvarcoloralpha(expr_getdvarcoloralpha const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::get_dvar_color_alpha);
}

auto compiler::emit_expr_getfirstarraykey(expr_getfirstarraykey const& exp) -> void
{
    emit_expr(*exp.arg);
    emit_opcode(opcode::first_array_key);
}

auto compiler::emit_expr_getnextarraykey(expr_getnextarraykey const& exp) -> void
{
    emit_expr(*exp.arg2);
    emit_expr(*exp.arg1);
    emit_opcode(opcode::next_array_key);
}

auto compiler::emit_expr_reference(expr_reference const& exp) -> void
{
    emit_import(opcode::get_function, exp.path->value, exp.name->value, 0, import_flags::func_reference);
}

auto compiler::emit_import(opcode op, std::string const& path, std::string const& name, usize args, import_flags type) -> void
{
    auto flags = static_cast<u8>(type);

    if (developer_thread_)
        flags |= static_cast<u8>(import_flags::developer);

    if (env_->syntax & syntax::namespaces)
    {
        // inside a class an inherited method is reached through the class that declares it
        if (auto const* owner = path.empty() ? method_owner(name) : nullptr; owner != nullptr)
            return emit_opcode(op, { *owner, name, static_cast<i64>(args), i64{ flags } });

        // a name with no namespace is looked up from the script's own, 'assert' from none at all
        if (path.empty())
            flags |= static_cast<u8>(import_flags::unscoped);

        auto const& space = (path.empty() && name != "assert" && name != "assertmsg") ? namespace_ : path;

        return emit_opcode(op, { space, name, static_cast<i64>(args), i64{ flags } });
    }

    if (!path.empty() && std::ranges::find(assembly_.includes, path) == assembly_.includes.end())
    {
        assembly_.includes.push_back(path);
    }

    emit_opcode(op, { path, name, static_cast<i64>(args), i64{ flags } });
}

auto compiler::emit_expr_size(expr_size const& exp) -> void
{
    emit_expr(*exp.obj);
    emit_opcode(opcode::size);
}

auto compiler::emit_expr_variable_ref(expr const& exp, bool set) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr_array_ref(exp.as<expr_array>(), set);
            break;
        case node::expr_field:
            emit_expr_field_ref(exp.as<expr_field>(), set);
            break;
        case node::expr_identifier:
            emit_expr_local_ref(exp.as<expr_identifier>(), set);
            break;
        default:
            fail(exp.loc(), "invalid lvalue");
    }
}

auto compiler::emit_expr_array_ref(expr_array const& exp, bool set) -> void
{
    emit_expr(*exp.key);

    switch (exp.obj->kind())
    {
        case node::expr_game:
            emit_opcode(opcode::get_game_ref);
            emit_opcode(opcode::eval_array_ref);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_array:
        case node::expr_field:
        case node::expr_identifier:
            emit_expr_variable_ref(*exp.obj, false);
            emit_opcode(opcode::eval_array_ref);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_call:
        case node::expr_method:
        default:
            fail(exp.loc(), "invalid array lvalue");
    }
}

auto compiler::emit_expr_field_ref(expr_field const& exp, bool set) -> void
{
    auto const& field = exp.field->value;

    if ((eng_->features & feature::size64) && (exp.obj->is<expr_level>() || exp.obj->is<expr_self>()))
    {
        emit_opcode(exp.obj->is<expr_level>() ? opcode::eval_level_field_variable_ref : opcode::eval_self_field_variable_ref, field);
        if (set) emit_opcode(opcode::set_variable_field);
        return;
    }

    switch (exp.obj->kind())
    {
        case node::expr_level:
            emit_opcode(opcode::get_level_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_anim:
            emit_opcode(opcode::get_anim_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_world:
        case node::expr_classes:
            emit_opcode(exp.obj->is<expr_world>() ? opcode::get_world_object : opcode::get_classes_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_self:
            emit_opcode(opcode::get_self_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_array:
            emit_expr_array(exp.obj->as<expr_array>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_field:
            emit_expr_field(exp.obj->as<expr_field>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_identifier:
            emit_expr_local(exp.obj->as<expr_identifier>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_call:
            emit_expr_call(exp.obj->as<expr_call>(), false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        case node::expr_method:
            emit_expr_method(exp.obj->as<expr_method>(), false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable_ref, field);
            if (set) emit_opcode(opcode::set_variable_field);
            break;
        default:
            fail(exp.obj->loc(), "not an object");
    }
}

auto compiler::emit_expr_local_ref(expr_identifier const& exp, bool set) -> void
{
    auto const it = constants_.find(exp.value);

    if (it != constants_.end())
    {
        fail(exp.loc(), std::format("variable name already defined as constant '{}'", exp.value));
    }

    if (is_member(exp.value))
        emit_opcode(opcode::eval_self_field_variable_ref, exp.value);
    else
        emit_opcode(opcode::eval_local_variable_ref_cached, static_cast<i64>(variable_access(exp)));

    if (set)
    {
        emit_opcode(opcode::set_variable_field);
    }
}

auto compiler::emit_expr_variable(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>());
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>());
            break;
        case node::expr_identifier:
            emit_expr_local(exp.as<expr_identifier>());
            break;
        default:
            fail(exp.loc(), "invalid variable type.");
    }
}

auto compiler::emit_expr_array(expr_array const& exp) -> void
{
    emit_expr(*exp.key);
    emit_expr(*exp.obj);
    emit_opcode(opcode::eval_array);
}

auto compiler::emit_expr_field(expr_field const& exp) -> void
{
    auto const& field = exp.field->value;

    if ((eng_->features & feature::size64) && (exp.obj->is<expr_level>() || exp.obj->is<expr_self>()))
    {
        return emit_opcode(exp.obj->is<expr_level>() ? opcode::eval_level_field_variable : opcode::eval_self_field_variable, field);
    }

    switch (exp.obj->kind())
    {
        case node::expr_level:
            emit_opcode(opcode::get_level_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_anim:
            emit_opcode(opcode::get_anim_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_world:
        case node::expr_classes:
            emit_opcode(exp.obj->is<expr_world>() ? opcode::get_world_object : opcode::get_classes_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_self:
            emit_opcode(opcode::get_self_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_array:
            emit_expr_array(exp.obj->as<expr_array>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_field:
            emit_expr_field(exp.obj->as<expr_field>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_call:
            emit_expr_call(exp.obj->as<expr_call>(), false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_method:
            emit_expr_method(exp.obj->as<expr_method>(), false);
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        case node::expr_identifier:
            emit_expr_local(exp.obj->as<expr_identifier>());
            emit_opcode(opcode::cast_field_object);
            emit_opcode(opcode::eval_field_variable, field);
            break;
        default:
            fail(exp.loc(), "unknown field variable object type");
    }
}

auto compiler::emit_expr_local(expr_identifier const& exp) -> void
{
    auto const it = constants_.find(exp.value);

    if (it != constants_.end())
        emit_expr(*it->second);
    else if (is_member(exp.value))
        emit_opcode(opcode::eval_self_field_variable, exp.value);
    else if ((eng_->features & feature::size64) && exp.value == "__function__")
        emit_opcode(opcode::get_string, std::format("{}::{}", function_.space, function_.name));
    else
        emit_opcode(opcode::eval_local_variable_cached, static_cast<i64>(variable_access(exp)));
}

auto compiler::emit_expr_object(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_level:
            emit_opcode(opcode::get_level_object);
            break;
        case node::expr_anim:
            emit_opcode(opcode::get_anim_object);
            break;
        case node::expr_world:
            emit_opcode(opcode::get_world_object);
            break;
        case node::expr_classes:
            emit_opcode(opcode::get_classes_object);
            break;
        case node::expr_self:
            emit_opcode(opcode::get_self_object);
            break;
        case node::expr_array:
            emit_expr_array(exp.as<expr_array>());
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_field:
            emit_expr_field(exp.as<expr_field>());
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_call:
            emit_expr_call(exp.as<expr_call>(), false);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_method:
            emit_expr_method(exp.as<expr_method>(), false);
            emit_opcode(opcode::cast_field_object);
            break;
        case node::expr_identifier:
            emit_expr_local(exp.as<expr_identifier>());
            emit_opcode(opcode::cast_field_object);
            break;
        default:
            fail(exp.loc(), "not an object");
    }
}

auto compiler::emit_expr_vector(expr_vector const& exp) -> void
{
    // A vector of literals whose non zero components share one magnitude is a unit
    // vector, one flag pair per axis, scaled when that magnitude is not 1.
    auto const axes = std::array<expr const*, 3>{ exp.x.get(), exp.y.get(), exp.z.get() };
    auto isconst = true;
    auto scale = 0.0f;
    auto flags = 0;

    for (auto i = 0u; i < axes.size() && isconst; i++)
    {
        // folded first: stock ships ( 0, 0, 72 / 2 ) as a scaled unit vector too
        auto const folded = fold_expr(*axes[i]);
        auto value = 0.0f;

        if (!folded.has_value())
            isconst = false;
        else if (std::holds_alternative<i32>(*folded))
            value = static_cast<f32>(std::get<i32>(*folded));
        else
            value = std::get<f32>(*folded);

        if (value == 0.0f)
            continue;

        if (scale == 0.0f)
            scale = std::abs(value);
        else if (std::abs(value) != scale)
            isconst = false;

        flags |= ((value > 0.0f) ? 0x20 : 0x10) >> (i * 2);
    }

    if (!(eng_->features & feature::size64))
    {
        // t6 only knows the unit vector itself
        isconst = isconst && (scale == 0.0f || scale == 1.0f);
    }
    else if (!(flags & 0x30) && (flags & 0x0C) && (flags & 0x03))
    {
        // stock t7 never does this for ( 0, y, z ): all 25 shipped ( 0, 1, 1 ) are built in full
        isconst = false;
    }

    if (!isconst)
    {
        // get_vector seems to be broken, always use vector
        emit_expr(*exp.z);
        emit_expr(*exp.y);
        emit_expr(*exp.x);
        return emit_opcode(opcode::vector);
    }

    auto const scaled = scale != 0.0f && scale != 1.0f;

    if (scaled)
        emit_opcode(opcode::get_float, scale);

    emit_opcode(opcode::vector_constant, static_cast<i64>(flags));

    if (scaled)
        emit_opcode(opcode::vector_scale);
}

auto compiler::emit_expr_animation(expr_animation const& exp) -> void
{
    if (exp.space.empty() && animtree_.empty())
    {
        fail(exp.loc(), "trying to use animation without specified using animtree");
    }

    if (!exp.space.empty())
        emit_opcode(opcode::get_animation, { exp.space, exp.value });
    else
        emit_opcode(opcode::get_animation, { animtree_, exp.value });
}

auto compiler::emit_expr_animtree(expr_animtree const& exp) -> void
{
    if (animtree_.empty())
    {
        fail(exp.loc(), "trying to use animtree without specified using animtree");
    }

    emit_opcode(opcode::get_integer, { animtree_, i64{ -1 } });
}

auto compiler::emit_expr_istring(expr_istring const& exp) -> void
{
    emit_opcode(opcode::get_istring, exp.value);
}

auto compiler::emit_expr_string(expr_string const& exp) -> void
{
    emit_opcode(opcode::get_string, exp.value);
}

auto compiler::emit_expr_hash(expr_hash const& exp) -> void
{
    // On engines with hashed names '#"name"' is still the older djb2 hash, not the one
    // names are stored under. '_id_' spells out a value and passes through.
    if ((eng_->features & feature::hashids) && !exp.value.starts_with("_id_"))
    {
        auto hash = 5381u;

        for (auto const c : exp.value)
            hash = static_cast<u32>(std::tolower(static_cast<u8>(c))) + 33 * hash;

        return emit_opcode(opcode::get_hash, std::format("_id_{:08X}", hash));
    }

    emit_opcode(opcode::get_hash, exp.value);
}

auto compiler::emit_expr_float(expr_float const& exp) -> void
{
    emit_opcode(opcode::get_float, std::stof(exp.value));
}

auto compiler::emit_expr_integer(expr_integer const& exp) -> void
{
    auto const value = i64{ std::atoi(exp.value.data()) };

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
    else if (value > 0 && value < 32768)
    {
        // the stock compilers stop at 32767 despite the opcode name, on t6 and t7 alike
        emit_opcode(opcode::get_unsigned_short, value);
    }
    else if (value < 0 && value > -32768)
    {
        emit_opcode(opcode::get_neg_unsigned_short, -value);
    }
    else
    {
        // read again in any base and cut to 32 bits when it is written, as it always was
        emit_opcode(opcode::get_integer, i64{ std::strtoll(exp.value.data(), nullptr, 0) });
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

auto compiler::process_function(decl_function const& func) -> void
{
    process_expr_parameters(*func.params);
    process_stmt_comp(*func.body);
}

auto compiler::process_stmt(stmt const& stm) -> void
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
        case node::stmt_waittill:
            process_stmt_waittill(stm.as<stmt_waittill>());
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
        case node::stmt_endon:
        case node::stmt_notify:
        case node::stmt_wait:
        case node::stmt_waitrealtime:
        case node::stmt_waittillmatch:
        case node::stmt_waittillframeend:
        case node::stmt_case:
        case node::stmt_default:
        case node::stmt_break:
        case node::stmt_continue:
        case node::stmt_return:
        case node::stmt_breakpoint:
        case node::stmt_prof_begin:
        case node::stmt_prof_end:
            break;
        default:
            fail(stm.loc(), "unknown statement");
    }
}

auto compiler::process_stmt_list(stmt_list const& stm) -> void
{
    for (auto const& entry : stm.list)
    {
        process_stmt(*entry);
    }
}

auto compiler::process_stmt_comp(stmt_comp const& stm) -> void
{
    process_stmt_list(*stm.block);
}

auto compiler::process_stmt_dev(stmt_dev const& stm) -> void
{
    process_stmt_list(*stm.block);
}

auto compiler::process_stmt_expr(stmt_expr const& stm) -> void
{
    switch (stm.value->kind())
    {
        case node::expr_increment:
            process_expr(*stm.value->as<expr_increment>().lvalue);
            break;
        case node::expr_decrement:
            process_expr(*stm.value->as<expr_decrement>().lvalue);
            break;
        case node::expr_assign:
            process_expr(*stm.value->as<expr_assign>().lvalue);
            break;
        case node::expr_const:
            // stock t7 reserves a frame slot for a constant even though every use is inlined
            if (eng_->features & feature::size64)
                variable_register(*stm.value->as<expr_const>().lvalue);
            break;
        case node::expr_call:
        case node::expr_method:
        case node::expr_empty:
            break;
        default:
            fail(stm.loc(), "unknown expr statement expression");
    }
}

auto compiler::process_stmt_waittill(stmt_waittill const& stm) -> void
{
    for (auto const& entry : stm.args->list)
    {
        if (!entry->is<expr_identifier>() && !entry->is<expr_undefined>())
        {
            fail(entry->loc(), "illegal waittill param, must be a local variable or undefined");
        }

        if (entry->is<expr_identifier>())
        {
            variable_register(entry->as<expr_identifier>());
        }
    }
}

auto compiler::process_stmt_if(stmt_if const& stm) -> void
{
    process_stmt(*stm.body);
}

auto compiler::process_stmt_ifelse(stmt_ifelse const& stm) -> void
{
    process_stmt(*stm.stmt_if);
    process_stmt(*stm.stmt_else);
}

auto compiler::process_stmt_while(stmt_while const& stm) -> void
{
    process_stmt(*stm.body);
}

auto compiler::process_stmt_dowhile(stmt_dowhile const& stm) -> void
{
    process_stmt(*stm.body);
}

auto compiler::process_stmt_for(stmt_for const& stm) -> void
{
    process_stmt(*stm.init);
    process_stmt(*stm.body);
    process_stmt(*stm.iter);
}

auto compiler::process_stmt_foreach(stmt_foreach const& stm) -> void
{
    if (env_->syntax & syntax::foreach_line)
    {
        // stock t7 frame order: 'key, value, next, array' when the key is written out,
        // 'value, key, array, next' when it is hidden
        auto const next = expr_identifier{ stm.loc(), "__new_" + stm.key->as<expr_identifier>().value };

        if (stm.use_key)
        {
            process_expr(*stm.key);
            process_expr(*stm.value);
            variable_register(next);
            process_expr(*stm.array);
        }
        else
        {
            process_expr(*stm.value);
            process_expr(*stm.key);
            process_expr(*stm.array);
            variable_register(next);
        }

        return process_stmt(*stm.body);
    }

    if (stm.use_key)
    {
        process_expr(*stm.key);
        process_expr(*stm.value);
    }
    else
    {
        process_expr(*stm.value);
        process_expr(*stm.key);
    }

    process_expr(*stm.array);
    process_stmt(*stm.body);
}

auto compiler::process_stmt_switch(stmt_switch const& stm) -> void
{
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

auto compiler::process_expr(expr const& exp) -> void
{
    if (exp.is<expr_identifier>())
    {
        variable_register(exp.as<expr_identifier>());
    }
    else if (exp.is<expr_array>())
    {
        process_expr(*exp.as<expr_array>().obj);
    }
    else if (exp.is<expr_field>() && (eng_->features & feature::size64))
    {
        // stock t7 makes a local out of 'name.field = value' even when nothing assigns 'name'
        process_expr(*exp.as<expr_field>().obj);
    }
}

auto compiler::process_expr_parameters(expr_parameters const& exp) -> void
{
    for (auto const& entry : exp.list)
    {
        if (entry->is<expr_identifier>())
        {
            variable_register(entry->as<expr_identifier>(), true);
        }
        else if (entry->is<expr_assign>())
        {
            variable_register(entry->as<expr_assign>().lvalue->as<expr_identifier>(), true);
        }
        else if (entry->is<expr_reference>())
        {
            variable_register(*entry->as<expr_reference>().name, true);
        }
        else if (entry->is<expr_ellipsis>())
        {
            stackframe_.emplace_back("vararg");
        }
    }
}

auto compiler::register_class(decl_class const& cls, bool compiled) -> void
{
    auto info = class_info{ .base = cls.base->value, .vars = {}, .methods = {} };

    for (auto const& entry : cls.body->list)
    {
        if (entry->is<decl_variable>())
            info.vars.push_back(entry->as<decl_variable>().name->value);
        else if (entry->is<decl_function>())
            info.methods.push_back(entry->as<decl_function>().name->value);
    }

    // A class always ends up with both, see emit_decl_class. One of this script only gets the
    // missing one once it is compiled: stock leaves it out of the vtable of a class that
    // extends a base declared further down.
    for (auto const* special : { "__constructor", "__destructor" })
    {
        if (compiled && std::ranges::find(info.methods, special) == info.methods.end())
            info.methods.emplace_back(special);
    }

    // first one wins: the script's own classes are registered before any it pulls in
    classes_.try_emplace(cls.name->value, std::move(info));
}

// A base class can live in another script. Its members and methods decide what the derived
// class compiles to, so the scripts named by '#using' are parsed until one declares it.
auto compiler::find_class(std::string const& name, location const& loc) -> class_info const&
{
    for (auto i = 0u; i < assembly_.includes.size() && !classes_.contains(name); i++)
    {
        // a script that is missing or does not parse cannot be the one, the error below covers it
        auto const file = env_->files->load(assembly_.includes[i] + extension_);

        if (file == 0 || env_->files->text(file).find("class") == std::string_view::npos)
            continue;

        auto scratch = diagnostics{};
        auto const prog = parser{ env_, &scratch, file }.parse();

        if (scratch.errors != 0)
            continue;

        for (auto const& dec : prog->declarations)
        {
            if (dec->is<decl_class>())
                register_class(dec->as<decl_class>(), true);
        }
    }

    if (auto const itr = classes_.find(name); itr != classes_.end())
        return itr->second;

    fail(loc, std::format("class '{}' not found in this script or in the ones it is #using", name));
}

// the base class that declares 'name', when the class being compiled inherits it
auto compiler::method_owner(std::string const& name) const -> std::string const*
{
    if (class_ == nullptr || std::ranges::find(class_->methods, name) != class_->methods.end())
        return nullptr;

    for (auto const* base = &class_->base; !base->empty();)
    {
        auto const itr = classes_.find(*base);

        if (itr == classes_.end())
            return nullptr;

        if (std::ranges::find(itr->second.methods, name) != itr->second.methods.end())
            return &itr->first;

        base = &itr->second.base;
    }

    return nullptr;
}

// a name that is not a local reads as a field of self when the class or a base declares it
auto compiler::is_member(std::string const& name) const -> bool
{
    if (class_ == nullptr || std::ranges::find(stackframe_, name) != stackframe_.end())
        return false;

    for (auto const* entry = class_; entry != nullptr;)
    {
        if (std::ranges::find(entry->vars, name) != entry->vars.end())
            return true;

        auto const itr = classes_.find(entry->base);
        entry = (itr != classes_.end()) ? &itr->second : nullptr;
    }

    return false;
}

auto compiler::variable_register(expr_identifier const& exp, bool param) -> void
{
    // assigning to a member does not make a local, a parameter of that name still hides it
    if (!param && is_member(exp.value))
        return;

    auto found = false;

    for (const auto& i : stackframe_)
    {
        if (i == exp.value)
        {
            found = true;
            break;
        }
    }

    if (!found) stackframe_.push_back(exp.value);
}

auto compiler::variable_access(expr_identifier const& exp) -> u8
{
    for (auto i = 0u; i < stackframe_.size(); i++)
    {
        if (stackframe_[i] == exp.value)
        {
            return static_cast<u8>(stackframe_.size() - 1 - i);
        }
    }

    fail(exp.loc(), std::format("local variable '{}' not found", exp.value));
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

} // namespace xsk::gsc::arc
