// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/checker.hpp"

namespace xsk::gsc
{

namespace
{

// The one statement a loop or a branch runs when it has no braces, the last branch
// of an if-else chain; null when it has braces.
auto bare_body(stmt const& stm) -> stmt const*
{
    auto const* body = static_cast<stmt const*>(nullptr);

    switch (stm.kind())
    {
        case node::stmt_if: body = stm.as<stmt_if>().body.get(); break;
        case node::stmt_ifelse:
        {
            auto const& other = *stm.as<stmt_ifelse>().stmt_else;

            // 'else if' goes on, down to the branch that comes last
            if (other.is<stmt_if>() || other.is<stmt_ifelse>())
                return bare_body(other);

            body = &other;
            break;
        }
        case node::stmt_while: body = stm.as<stmt_while>().body.get(); break;
        case node::stmt_for: body = stm.as<stmt_for>().body.get(); break;
        case node::stmt_foreach: body = stm.as<stmt_foreach>().body.get(); break;
        default: break;
    }

    return body != nullptr && !body->is<stmt_comp>() ? body : nullptr;
}

// the spaces and tabs a line of a text starts with, lines from 1
auto indent(std::string_view text, i32 line) -> std::string_view
{
    auto at = usize{ 0 };

    for (auto i = 1; i < line && at != std::string_view::npos; i++)
    {
        at = text.find('\n', at);
        at = at != std::string_view::npos ? at + 1 : at;
    }

    if (at == std::string_view::npos || at >= text.size())
        return {};

    auto const rest = text.substr(at);

    return rest.substr(0, std::min(rest.find_first_not_of(" \t"), rest.size()));
}

} // namespace

// A Treyarch dev block is always compiled, behind an opcode that skips it at run
// time, so there is no build that leaves it unchecked.
checker::checker(source_env const* env, diagnostics* diag, index* scripts, builtins const* natives, bool dev, meta::library const* library) : env_{ env }, diag_{ diag }, scripts_{ scripts }, natives_{ natives }, library_{ library }, locals_{ env, diag, &constants_, dev }, frame_{ env, diag, &constants_ }, arc_{ static_cast<bool>(env->syntax & syntax::arc) }, dev_{ dev || arc_ }
{
}

auto checker::check(program const& prog) -> analysis
{
    result_ = {};
    includes_.clear();
    functions_.clear();
    constants_.clear();
    indev_ = false;
    animtree_ = false;

    for (auto const& inc : prog.includes)
        check_include(*inc);

    declare(prog);

    for (auto const& dec : prog.declarations)
        check_decl(*dec);

    return std::move(result_);
}

auto checker::error(location const& loc, std::string message, std::string_view code) const -> void
{
    diag_->error(loc, std::move(message), {}, code);
}

auto checker::check_include(include const& inc) -> void
{
    auto const& path = inc.path->value;

    if (std::ranges::find(includes_, path) != includes_.end())
    {
        // original t7 source repeats a '#using' now and then
        if (!(env_->syntax & syntax::t7))
            error(inc.loc(), std::format("duplicated include file {}", path));

        return;
    }

    includes_.push_back(path);

    // a Treyarch script is linked by name when the game loads it, there is nothing
    // to resolve against here
    if (arc_ || scripts_ == nullptr)
        return;

    if (auto const& script = scripts_->script(path); !script.found)
        error(inc.loc(), std::format("couldn't open include file '{}'", path), "missing-include");
    else if (script.errors != 0)
        error(inc.loc(), std::format("include file '{}' has errors", path), "include-errors");
}

// Every function is known before any body is looked at: a call can come before the
// declaration it names.
auto checker::declare(program const& prog) -> void
{
    // a Treyarch name is taken per namespace, and a script can switch namespace as it goes
    auto space = std::string{};
    auto indev = false;

    for (auto const& dec : prog.declarations)
    {
        if (dec->is<decl_dev_begin>())
        {
            indev = true;
        }
        else if (dec->is<decl_dev_end>())
        {
            indev = false;
        }
        else if (indev && !dev_)
        {
            continue;
        }
        else if (dec->is<decl_namespace>())
        {
            space = dec->as<decl_namespace>().name->value;
        }
        else if (dec->is<decl_function>())
        {
            auto const& name = dec->as<decl_function>().name->value;

            if ((env_->syntax & syntax::reserved_builtins) && natives_ != nullptr && (natives_->is_function(name) || natives_->is_method(name)))
                error(dec->loc(), std::format("function name '{}' already defined as builtin", name));
            else if (!functions_.insert(arc_ ? std::format("{}::{}", space, name) : name).second)
                error(dec->loc(), std::format("function name '{}' already defined as local function", name));
        }
    }
}

auto checker::check_decl(decl const& dec) -> void
{
    if (dec.is<decl_dev_begin>())
    {
        indev_ = true;
        return;
    }

    if (dec.is<decl_dev_end>())
    {
        indev_ = false;
        return;
    }

    if (indev_ && !dev_)
        return;

    switch (dec.kind())
    {
        case node::decl_usingtree:
            if (indev_)
                error(dec.loc(), "cannot put #using_animtree inside developer comment");

            animtree_ = true;
            break;
        case node::decl_constant:
        {
            // known from here down, like the #define it stands in for
            auto const& name = dec.as<decl_constant>().name->value;

            if (!constants_.insert(name).second)
                error(dec.loc(), std::format("duplicated constant '{}'", name));

            break;
        }
        case node::decl_function:
            check_function(dec.as<decl_function>(), false);
            break;
        case node::decl_class:
            for (auto const& member : dec.as<decl_class>().body->list)
            {
                if (member->is<decl_function>())
                    check_function(member->as<decl_function>(), true);
            }
            break;
        default:
            break;
    }
}

auto checker::check_function(decl_function const& func, bool member) -> void
{
    auto const before = diag_->errors;

    loops_ = 0;
    switches_ = 0;

    // a Treyarch constant belongs to the function that declares it
    if (arc_)
        constants_.clear();

    for (auto const& param : func.params->list)
    {
        if (param->is<expr_assign>())
            check_expr(*param->as<expr_assign>().rvalue);
    }

    check_stmt_list(*func.body->block);

    // The rules for locals take the function as sound, so one that already has
    // something wrong with it is left for the next run.
    if (diag_->errors != before)
        return;

    // ponytail: a method of a Treyarch class is skipped. A name in it can be a member
    // of the class or of one it extends, and classes are not in the index yet.
    if (env_->syntax & syntax::block_scope)
        locals_.check(func);
    else if (!member)
        frame_.check(func);
}

// What follows a return, a break or a continue in the same block never runs. The
// stock compilers take it without a word, so it is a warning, said once a block.
//
// And a statement indented like the brace-less body of the loop or branch above it
// reads as part of it and is not:
//
//     if ( a )
//         x();
//         y();
auto checker::check_stmt_list(stmt_list const& stm) -> void
{
    auto aborted = false;
    auto said = false;
    auto const* prev = static_cast<stmt const*>(nullptr);

    for (auto const& entry : stm.list)
    {
        if (auto const* body = prev != nullptr ? bare_body(*prev) : nullptr; body != nullptr)
        {
            auto const& head = prev->loc().begin;
            auto const& inner = body->loc().begin;
            auto const& next = entry->loc().begin;

            // the same column in bytes, then the same whitespace: a tab and a space
            // can make the same column look different, and a reader goes by the look
            auto const text = entry->loc().file != 0 ? env_->files->text(entry->loc().file) : std::string_view{};
            auto const looks = [&]() {
                auto const outer = indent(text, head.line);
                auto const deeper = indent(text, inner.line);

                return deeper.size() > outer.size() && deeper.starts_with(outer) && indent(text, next.line) == deeper;
            };

            // right below it: a blank line or a comment between says the author meant it,
            // as a header left commented out above code that kept its indentation
            if (inner.line > head.line && next.line == inner.line + 1 && next.column == inner.column && looks())
                diag_->warning(entry->loc(), "misleading indentation: only the statement above belongs to the loop or branch", {}, "misleading-indentation");
        }

        prev = entry.get();

        // a case label is a way in from the switch
        if (entry->is<stmt_case>() || entry->is<stmt_default>())
        {
            aborted = false;
            said = false;
        }
        else if (aborted && !said)
        {
            diag_->warning(entry->loc(), "unreachable code", {}, "unreachable-code");
            said = true;
        }

        check_stmt(*entry);
        aborted = aborted || entry->is<stmt_return>() || entry->is<stmt_break>() || entry->is<stmt_continue>();
    }
}

auto checker::check_stmt(stmt const& stm) -> void
{
    switch (stm.kind())
    {
        case node::stmt_list:
            check_stmt_list(stm.as<stmt_list>());
            break;
        case node::stmt_comp:
            check_stmt_list(*stm.as<stmt_comp>().block);
            break;
        case node::stmt_dev:
            if (dev_)
                check_stmt_list(*stm.as<stmt_dev>().block);
            break;
        case node::stmt_expr:
            check_stmt_expr(*stm.as<stmt_expr>().value);
            break;
        case node::stmt_endon:
            check_object(*stm.as<stmt_endon>().obj);
            check_expr(*stm.as<stmt_endon>().event);
            break;
        case node::stmt_notify:
            check_object(*stm.as<stmt_notify>().obj);
            check_expr(*stm.as<stmt_notify>().event);
            check_arguments(*stm.as<stmt_notify>().args);
            break;
        case node::stmt_wait:
            check_expr(*stm.as<stmt_wait>().time);
            break;
        case node::stmt_waitrealtime:
            check_expr(*stm.as<stmt_waitrealtime>().time);
            break;
        case node::stmt_waittill:
            check_stmt_waittill(stm.as<stmt_waittill>());
            break;
        case node::stmt_waittillmatch:
            check_object(*stm.as<stmt_waittillmatch>().obj);
            check_expr(*stm.as<stmt_waittillmatch>().event);
            check_arguments(*stm.as<stmt_waittillmatch>().args);
            break;
        case node::stmt_if:
            check_expr(*stm.as<stmt_if>().test);
            check_stmt(*stm.as<stmt_if>().body);
            break;
        case node::stmt_ifelse:
            check_expr(*stm.as<stmt_ifelse>().test);
            check_stmt(*stm.as<stmt_ifelse>().stmt_if);
            check_stmt(*stm.as<stmt_ifelse>().stmt_else);
            break;
        case node::stmt_while:
            // the Treyarch compilers take 'while ( false )' as written
            if (!arc_)
                check_condition(*stm.as<stmt_while>().test);

            check_expr(*stm.as<stmt_while>().test);
            check_loop(*stm.as<stmt_while>().body);
            break;
        case node::stmt_dowhile:
            if (!arc_)
                check_condition(*stm.as<stmt_dowhile>().test);

            check_expr(*stm.as<stmt_dowhile>().test);
            check_loop(*stm.as<stmt_dowhile>().body);
            break;
        case node::stmt_for:
        {
            auto const& loop = stm.as<stmt_for>();

            check_stmt(*loop.init);

            // t7 only asks whether there is a test at all
            if (!(env_->syntax & syntax::t7))
                check_condition(*loop.test);

            check_expr(*loop.test);
            check_stmt(*loop.iter);
            check_loop(*loop.body);
            break;
        }
        case node::stmt_foreach:
            check_expr(*stm.as<stmt_foreach>().container);
            check_loop(*stm.as<stmt_foreach>().body);
            break;
        case node::stmt_switch:
            check_stmt_switch(stm.as<stmt_switch>());
            break;
        case node::stmt_case:
            // the cases of a switch are read by check_stmt_switch, this one is on its own
            error(stm.loc(), "illegal case statement");
            check_stmt_list(*stm.as<stmt_case>().body);
            break;
        case node::stmt_default:
            error(stm.loc(), "illegal default statement");
            check_stmt_list(*stm.as<stmt_default>().body);
            break;
        case node::stmt_break:
            // stock t7 accepts a break outside of a loop and jumps to the end of the function
            if (loops_ == 0 && switches_ == 0 && !(env_->syntax & syntax::t7))
                error(stm.loc(), "illegal break statement");
            break;
        case node::stmt_continue:
            if (loops_ == 0)
                error(stm.loc(), "illegal continue statement");
            break;
        case node::stmt_return:
            check_expr(*stm.as<stmt_return>().value);
            break;
        case node::stmt_prof_begin:
            check_arguments(*stm.as<stmt_prof_begin>().args);
            break;
        case node::stmt_prof_end:
            check_arguments(*stm.as<stmt_prof_end>().args);
            break;
        case node::stmt_assert:
            check_arguments(*stm.as<stmt_assert>().args);
            break;
        case node::stmt_assertex:
            check_arguments(*stm.as<stmt_assertex>().args);
            break;
        case node::stmt_assertmsg:
            check_arguments(*stm.as<stmt_assertmsg>().args);
            break;
        default:
            break;
    }
}

// What can stand alone as a statement: an assignment, a step, a call, a constant.
auto checker::check_stmt_expr(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_assign:
            check_expr(*exp.as<expr_assign>().rvalue);
            check_lvalue(*exp.as<expr_assign>().lvalue);
            break;
        case node::expr_increment:
            check_lvalue(*exp.as<expr_increment>().lvalue);
            break;
        case node::expr_decrement:
            check_lvalue(*exp.as<expr_decrement>().lvalue);
            break;
        case node::expr_const:
        {
            auto const& name = exp.as<expr_const>().lvalue->value;

            if (!constants_.insert(name).second)
                error(exp.loc(), std::format("duplicated constant '{}'", name));

            check_expr(*exp.as<expr_const>().rvalue);
            break;
        }
        default:
            check_expr(exp);
            break;
    }
}

auto checker::check_stmt_waittill(stmt_waittill const& stm) -> void
{
    check_object(*stm.obj);
    check_expr(*stm.event);

    // what the event carries is stored into locals, so each has to be a name
    for (auto const& entry : stm.args->list)
    {
        if (entry->is<expr_identifier>())
            continue;

        if (!arc_)
            error(entry->loc(), "illegal waittill param, must be a local variable");
        else if (!entry->is<expr_undefined>())
            error(entry->loc(), "illegal waittill param, must be a local variable or undefined");
    }
}

auto checker::check_stmt_switch(stmt_switch const& stm) -> void
{
    check_expr(*stm.test);
    switches_++;

    for (auto const& entry : stm.body->block->list)
    {
        if (entry->is<stmt_case>())
        {
            auto const& value = *entry->as<stmt_case>().value;

            if (!value.is<expr_integer>() && !value.is<expr_string>())
                error(entry->loc(), "case type must be int or string");

            check_stmt_list(*entry->as<stmt_case>().body);
        }
        else if (entry->is<stmt_default>())
        {
            check_stmt_list(*entry->as<stmt_default>().body);
        }
        else
        {
            error(entry->loc(), "missing case statement");
        }
    }

    switches_--;
}

auto checker::check_loop(stmt const& body) -> void
{
    loops_++;
    check_stmt(body);
    loops_--;
}

// A loop whose test is a literal false never runs, which is never what was meant.
auto checker::check_condition(expr const& test) -> void
{
    // Only whether the literal is zero matters, and it can be wider than an int:
    // 'while ( 4294967295 )' is a perfectly good always-true condition.
    if (test.is<expr_false>() || (test.is<expr_integer>() && std::strtoull(test.as<expr_integer>().value.data(), nullptr, 0) == 0))
        error(test.loc(), "condition can't be always false");
}

auto checker::check_expr(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_animation:
            // a Treyarch animation can name its tree, '%tree::name'
            if (!animtree_ && exp.as<expr_animation>().space.empty())
                error(exp.loc(), "trying to use animation without specified using animtree");
            break;
        case node::expr_animtree:
            if (!animtree_)
                error(exp.loc(), "trying to use animtree without specified using animtree");
            break;
        case node::expr_vector:
            check_expr(*exp.as<expr_vector>().x);
            check_expr(*exp.as<expr_vector>().y);
            check_expr(*exp.as<expr_vector>().z);
            break;
        case node::expr_paren:
            check_expr(*exp.as<expr_paren>().value);
            break;
        case node::expr_size:
            check_expr(*exp.as<expr_size>().obj);
            break;
        case node::expr_field:
            check_object(*exp.as<expr_field>().obj);
            break;
        case node::expr_array:
            check_expr(*exp.as<expr_array>().obj);
            check_expr(*exp.as<expr_array>().key);
            break;
        case node::expr_reference:
            check_reference(exp.as<expr_reference>());
            break;
        case node::expr_istrue:
            check_expr(*exp.as<expr_istrue>().value);
            break;
        case node::expr_isdefined:
            check_expr(*exp.as<expr_isdefined>().value);
            break;
        case node::expr_getnextarraykey:
            check_expr(*exp.as<expr_getnextarraykey>().arg1);
            check_expr(*exp.as<expr_getnextarraykey>().arg2);
            break;
        case node::expr_vectorscale:
            check_expr(*exp.as<expr_vectorscale>().arg1);
            check_expr(*exp.as<expr_vectorscale>().arg2);
            break;
        case node::expr_getfirstarraykey:
            check_expr(*exp.as<expr_getfirstarraykey>().arg);
            break;
        case node::expr_getdvarcoloralpha:
            check_expr(*exp.as<expr_getdvarcoloralpha>().arg);
            break;
        case node::expr_getdvarcolorblue:
            check_expr(*exp.as<expr_getdvarcolorblue>().arg);
            break;
        case node::expr_getdvarcolorgreen:
            check_expr(*exp.as<expr_getdvarcolorgreen>().arg);
            break;
        case node::expr_getdvarcolorred:
            check_expr(*exp.as<expr_getdvarcolorred>().arg);
            break;
        case node::expr_getdvarvector:
            check_expr(*exp.as<expr_getdvarvector>().arg);
            break;
        case node::expr_getdvarfloat:
            check_expr(*exp.as<expr_getdvarfloat>().arg);
            break;
        case node::expr_getdvarint:
            check_expr(*exp.as<expr_getdvarint>().arg);
            break;
        case node::expr_getdvar:
            check_expr(*exp.as<expr_getdvar>().arg);
            break;
        case node::expr_abs:
            check_expr(*exp.as<expr_abs>().arg);
            break;
        case node::expr_vectortoangles:
            check_expr(*exp.as<expr_vectortoangles>().arg);
            break;
        case node::expr_angleclamp180:
            check_expr(*exp.as<expr_angleclamp180>().arg);
            break;
        case node::expr_anglestoforward:
            check_expr(*exp.as<expr_anglestoforward>().arg);
            break;
        case node::expr_anglestoright:
            check_expr(*exp.as<expr_anglestoright>().arg);
            break;
        case node::expr_anglestoup:
            check_expr(*exp.as<expr_anglestoup>().arg);
            break;
        case node::expr_add_array:
            check_arguments(*exp.as<expr_add_array>().args);
            break;
        case node::expr_call:
            check_call(*exp.as<expr_call>().value);
            break;
        case node::expr_method:
            check_object(*exp.as<expr_method>().obj);
            // only a named call is looked up as a method; what a pointer call evaluates
            // to find its function is called on nothing
            method_ = exp.as<expr_method>().value->is<expr_function>();
            check_call(*exp.as<expr_method>().value);
            method_ = false;
            break;
        case node::expr_complement:
            check_expr(*exp.as<expr_complement>().rvalue);
            break;
        case node::expr_negate:
            check_expr(*exp.as<expr_negate>().rvalue);
            break;
        case node::expr_cast:
            check_expr(*exp.as<expr_cast>().rvalue);
            break;
        case node::expr_not:
            check_expr(*exp.as<expr_not>().rvalue);
            break;
        case node::expr_binary:
            check_expr(*exp.as<expr_binary>().lvalue);
            check_expr(*exp.as<expr_binary>().rvalue);
            break;
        case node::expr_ternary:
            check_expr(*exp.as<expr_ternary>().test);
            check_expr(*exp.as<expr_ternary>().true_expr);
            check_expr(*exp.as<expr_ternary>().false_expr);
            break;
        case node::expr_assign:
        case node::expr_increment:
        case node::expr_decrement:
            check_stmt_expr(exp);
            break;
        default:
            break;
    }
}

auto checker::check_arguments(expr_arguments const& args) -> void
{
    for (auto const& entry : args.list)
        check_expr(*entry);
}

auto checker::check_call(call const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_function:
            check_function_call(exp.as<expr_function>());
            break;
        case node::expr_pointer:
            check_expr(*exp.as<expr_pointer>().func);
            check_arguments(*exp.as<expr_pointer>().args);
            break;
        case node::expr_member:
            check_expr(*exp.as<expr_member>().obj);
            check_arguments(*exp.as<expr_member>().args);
            break;
        default:
            break;
    }
}

// The order a plain name is looked up in is the old compiler's: the engine first,
// then this script, then the includes in the order they are written.
auto checker::check_function_call(expr_function const& exp) -> void
{
    // what the arguments call is called on nothing, whatever this call is
    auto const method = std::exchange(method_, false);

    check_arguments(*exp.args);

    auto const& name = exp.name->value;

    if (!exp.path->value.empty())
    {
        result_.bindings.insert({ &exp, { binding::kind::far, exp.path->value } });
    }
    else if (arc_)
    {
        // linked by name when the game loads the script
    }
    else if (auto const kind = builtin_kind(name, method); kind.has_value())
    {
        result_.bindings.insert({ &exp, { *kind, {} } });

        if (exp.mode != call::mode::normal)
            error(exp.loc(), "builtin calls can't be threaded");

        check_builtin_call(exp, method);
    }
    else if (functions_.contains(name))
    {
        result_.bindings.insert({ &exp, { binding::kind::local, {} } });
    }
    else if (auto const* path = find_include(name); path != nullptr)
    {
        result_.bindings.insert({ &exp, { binding::kind::far, *path } });
    }
    else if (natives_ != nullptr && scripts_ != nullptr)
    {
        // without the table of builtins this could still be one, so it is only said
        // when both are there to say it
        error(exp.loc(), std::format("unknown function '{}'", name), "unknown-function");
    }
}

// The builtin a call names, if any. Where builtin names are reserved a call is the
// builtin however it is made. Where they are not, a function of the script comes first,
// and then a call on an object is a method and any other a function.
auto checker::builtin_kind(std::string const& name, bool method) const -> std::optional<binding::kind>
{
    if (natives_ == nullptr || (!(env_->syntax & syntax::reserved_builtins) && functions_.contains(name)))
        return std::nullopt;

    auto const function = natives_->is_function(name) && (!method || (env_->syntax & syntax::reserved_builtins));
    auto const as_method = natives_->is_method(name) && (method || (env_->syntax & syntax::reserved_builtins));

    if (function)
        return binding::kind::builtin_function;

    if (as_method)
        return binding::kind::builtin_method;

    return std::nullopt;
}

// A builtin the database has counts for from the engine's own code, called with
// fewer or more arguments than the engine takes: the game stops the script there.
auto checker::check_builtin_call(expr_function const& exp, bool method) -> void
{
    if (library_ == nullptr)
        return;

    auto const& name = exp.name->value;

    // a name the engine only has one way is that one, however it is called
    auto const* info = library_->find(name, method);

    if (info == nullptr)
        info = library_->find(name, !method);

    if (info == nullptr || !info->checked)
        return;

    auto const given = static_cast<usize>(std::ranges::count_if(exp.args->list, [](auto const& arg) { return !arg->template is<expr_empty>(); }));
    auto const most = info->params.size();
    auto const say = [](usize count) { return std::format("{} argument{}", count, count == 1 ? "" : "s"); };

    // Too few reads a parameter that is not there, which stops the script. Too many
    // is only wrong when the engine checks for it, and even then a retail build lets
    // it go: shipped scripts do it.
    if (given < info->required)
        error(exp.loc(), std::format("'{}' takes {}{}, {} given", name, info->required == most && !info->variadic ? "" : "at least ", say(info->required), given), "builtin-arg-count");
    else if (info->bounded && !info->variadic && given > most)
        diag_->warning(exp.loc(), std::format("'{}' takes {}{}, {} given", name, info->required == most ? "" : "at most ", say(most), given), {}, "builtin-arg-count");
}

auto checker::check_reference(expr_reference const& exp) -> void
{
    auto const& name = exp.name->value;

    if (!exp.path->value.empty())
    {
        result_.bindings.insert({ &exp, { binding::kind::far, exp.path->value } });
    }
    else if (arc_)
    {
    }
    else if (auto const kind = builtin_kind(name, false); kind.has_value())
    {
        result_.bindings.insert({ &exp, { *kind, {} } });
    }
    else if (functions_.contains(name))
    {
        result_.bindings.insert({ &exp, { binding::kind::local, {} } });
    }
    else if (auto const* path = find_include(name); path != nullptr)
    {
        result_.bindings.insert({ &exp, { binding::kind::far, *path } });
    }
    else if (natives_ != nullptr && scripts_ != nullptr)
    {
        error(exp.loc(), std::format("unknown function '{}'", name), "unknown-function");
    }
}

// What an assignment or a step can target: a local, a field, an array element, or
// for Infinity Ward a tuple of those.
auto checker::check_lvalue(expr const& exp) -> void
{
    switch (exp.kind())
    {
        case node::expr_identifier:
            if (constants_.contains(exp.as<expr_identifier>().value))
                error(exp.loc(), std::format("variable name already defined as constant '{}'", exp.as<expr_identifier>().value));
            break;
        case node::expr_field:
            check_object(*exp.as<expr_field>().obj);
            break;
        case node::expr_array:
        {
            auto const& obj = *exp.as<expr_array>().obj;

            check_expr(*exp.as<expr_array>().key);

            switch (obj.kind())
            {
                case node::expr_array:
                case node::expr_field:
                    check_lvalue(obj);
                    break;
                case node::expr_game:
                case node::expr_identifier:
                case node::expr_call:
                case node::expr_method:
                    check_expr(obj);
                    break;
                default:
                    error(exp.loc(), "invalid array lvalue");
                    break;
            }
            break;
        }
        case node::expr_tuple:
            for (auto const& entry : exp.as<expr_tuple>().list)
                check_lvalue(*entry);
            break;
        default:
            error(exp.loc(), "invalid lvalue");
            break;
    }
}

// The left side of a field access, a method call or an event statement.
auto checker::check_object(expr const& exp) -> void
{
    if (!is_object(exp))
        error(exp.loc(), "not an object");

    check_expr(exp);
}

auto checker::is_object(expr const& exp) const -> bool
{
    switch (exp.kind())
    {
        case node::expr_level:
        case node::expr_anim:
        case node::expr_self:
        case node::expr_array:
        case node::expr_field:
        case node::expr_call:
        case node::expr_method:
        case node::expr_identifier:
            return true;
        case node::expr_world:
        case node::expr_classes:
            return arc_;
        default:
            return false;
    }
}

// the first include that declares the name, null when none does
auto checker::find_include(std::string const& name) const -> std::string const*
{
    if (scripts_ == nullptr)
        return nullptr;

    for (auto const& path : includes_)
    {
        if (scripts_->script(path).find(name) != nullptr)
            return &path;
    }

    return nullptr;
}

} // namespace xsk::gsc
