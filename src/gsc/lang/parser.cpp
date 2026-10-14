// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/gsc/lang/keywords.hpp"

namespace xsk::gsc
{

parser::parser(source_env const* env, diagnostics* diag, u32 file) : env_{ env }, diag_{ diag }, ppr_{ env, diag, file }, tok_{ token::EOS, spacing::null, location{} }, arc_{ static_cast<bool>(env->syntax & syntax::arc) }
{
}

auto parser::parse() -> program::ptr
{
    advance();

    return parse_program();
}

auto parser::parse_program() -> program::ptr
{
    auto prog = program::make();

    while (!check(token::EOS))
    {
        auto const start = tok_.pos;
        auto const dev = indev_;

        try
        {
            if (check(token::INCLUDE) || check(token::USING))
            {
                prog->includes.push_back(parse_include_or_using());
            }
            else if (check(token::INLINE) || check(token::INSERT))
            {
                parse_inline_or_insert();
            }
            else if (check(token::SEMICOLON))
            {
                advance();
            }
            else
            {
                prog->declarations.push_back(parse_declaration());
            }
        }
        catch (bail const&)
        {
            // The error is reported. Skip to where a declaration can start again, and
            // never stand still: the token that opened this one has to be left behind.
            indev_ = dev;

            if (tok_.pos.file == start.file && tok_.pos.begin.line == start.begin.line && tok_.pos.begin.column == start.begin.column)
                advance();

            while (!check(token::EOS) && !at_decl_start())
                advance();
        }
    }

    if (indev_)
        report(tok_.pos, "unmatched devblock start ('/#')");

    return prog;
}

auto parser::parse_include_or_using() -> include::ptr
{
    auto loc = tok_.pos;

    if (env_->syntax & syntax::t7)
        expect(token::USING);
    else
        expect(token::INCLUDE);

    auto path = parse_expr_path();
    expect(token::SEMICOLON);
    return include::make(loc, std::move(path));
}

auto parser::parse_inline_or_insert() -> void
{
    auto loc = tok_.pos;

    if (env_->syntax & syntax::t7)
        expect(token::INSERT);
    else
        expect(token::INLINE);

    auto path = parse_expr_path();
    // push before consuming ';' so the next token is lexed from the header
    ppr_.push_header(loc, path->value);
    expect(token::SEMICOLON);
}

auto parser::parse_declaration() -> decl::ptr
{
    auto loc = tok_.pos;

    if (check(token::DEVBEGIN))
    {
        open_dev(loc);
        advance();
        return decl_dev_begin::make(loc);
    }

    if (check(token::DEVEND))
    {
        if (!indev_ && !arc_)
            report(loc, "unmatched devblock end ('#/')");

        indev_ = false;
        advance();
        return decl_dev_end::make(loc);
    }

    if (check(token::NAMESPACE))
    {
        return parse_decl_namespace();
    }

    if (check(token::PRECACHE))
    {
        return parse_decl_precache();
    }

    if (check(token::USINGTREE))
    {
        return parse_decl_usingtree();
    }

    if (check(token::CLASS))
    {
        return parse_decl_class();
    }

    // decl_constant: NAME ASSIGN expr SEMICOLON
    if ((env_->syntax & syntax::constants) && check(token::NAME) && peek().type == token::ASSIGN)
    {
        return parse_decl_constant();
    }

    return parse_decl_function();
}

auto parser::parse_decl_namespace() -> decl::ptr
{
    auto loc = tok_.pos;
    expect(token::NAMESPACE);
    auto name = parse_expr_identifier();
    expect(token::SEMICOLON);
    ban_header(loc);
    return decl_namespace::make(loc, std::move(name));
}

auto parser::parse_decl_precache() -> decl::ptr
{
    auto loc = tok_.pos;
    expect(token::PRECACHE);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    ban_header(loc);
    return decl_precache::make(loc, std::move(args));
}

auto parser::parse_decl_usingtree() -> decl::ptr
{
    auto loc = tok_.pos;
    expect(token::USINGTREE);
    expect(token::LPAREN);
    auto name = parse_expr_string();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    ban_header(loc);
    return decl_usingtree::make(loc, std::move(name));
}

auto parser::parse_decl_constant() -> decl::ptr
{
    auto loc = tok_.pos;
    auto name = parse_expr_identifier();
    expect(token::ASSIGN);
    auto value = parse_expr();
    expect(token::SEMICOLON);
    ban_header(loc);
    if (env_->syntax & syntax::deprecated_constants)
        diag_->warning(loc, "constants deprecated, use #define instead", {}, "deprecated-constant");

    return decl_constant::make(loc, std::move(name), std::move(value));
}

auto parser::parse_decl_class() -> decl::ptr
{
    auto loc = tok_.pos;
    expect(token::CLASS);
    auto name = parse_expr_identifier();

    auto base = expr_identifier::make(loc, "");

    if (check(token::COLON))
    {
        advance();
        base = parse_expr_identifier();
    }

    expect(token::LBRACE);

    auto body = decl_list::make(loc);

    while (!check(token::RBRACE))
    {
        if (check(token::FUNCTION))
        {
            body->list.push_back(parse_decl_function());
        }
        else if (check(token::CONSTRUCTOR))
        {
            auto cloc = tok_.pos;
            advance();
            expect(token::LPAREN);
            auto params = parse_expr_parameters();
            expect(token::RPAREN);
            auto cbody = parse_stmt_comp();
            body->list.push_back(decl_function::make(cloc, expr_identifier::make(cloc, ""),
                                                     expr_identifier::make(cloc, "__constructor"), std::move(params), std::move(cbody), export_flags::export_none));
        }
        else if (check(token::DESTRUCTOR))
        {
            auto dloc = tok_.pos;
            advance();
            expect(token::LPAREN);
            expect(token::RPAREN);
            auto dbody = parse_stmt_comp();
            body->list.push_back(decl_function::make(dloc, expr_identifier::make(dloc, ""),
                                                     expr_identifier::make(dloc, "__destructor"), expr_parameters::make(dloc), std::move(dbody), export_flags::export_none));
        }
        else if (check(token::VAR))
        {
            body->list.push_back(parse_decl_variable());
        }
        else
        {
            error("expected class member");
        }
    }

    expect(token::RBRACE);
    ban_header(loc);
    return decl_class::make(loc, std::move(name), std::move(base), std::move(body));
}

auto parser::parse_decl_variable() -> decl::ptr
{
    auto loc = tok_.pos;
    expect(token::VAR);
    auto name = parse_expr_identifier();
    expect(token::SEMICOLON);
    return decl_variable::make(loc, std::move(name));
}

auto parser::parse_decl_function() -> decl::ptr
{
    auto loc = tok_.pos;
    auto flags = export_flags::export_none;

    if (env_->syntax & syntax::t7)
        expect(token::FUNCTION);

    // Modifiers stack: the function stock generates for a class is 'private autoexec'.
    // Stock t7 exports a private function with 0x04, t6 keeps the value it always had.
    auto const priv = (env_->syntax & syntax::t7) ? export_flags::export_private : export_flags::export_private2;

    while (check(token::AUTOEXEC) || check(token::CODECALL) || check(token::PRIVATE))
    {
        auto const flag = check(token::AUTOEXEC) ? export_flags::export_autoexec : (check(token::CODECALL) ? export_flags::export_codecall : priv);
        flags = static_cast<export_flags>(static_cast<u8>(flags) | static_cast<u8>(flag));
        advance();
    }

    auto name = parse_expr_identifier();
    expect(token::LPAREN);
    auto params = parse_expr_parameters();
    expect(token::RPAREN);
    auto body = parse_stmt_comp();
    ban_header(loc);
    return decl_function::make(loc, expr_identifier::make(loc, ""), std::move(name), std::move(params), std::move(body), flags);
}

auto parser::parse_stmt() -> stmt::ptr
{
    switch (tok_.type)
    {
        case token::LBRACE: return parse_stmt_comp();
        case token::WAIT: return parse_stmt_wait();
        case token::WAITREALTIME: return parse_stmt_waitrealtime();
        case token::WAITTILLFRAMEEND: return parse_stmt_waittillframeend();
        case token::WAITFRAME: return parse_stmt_waitframe();
        case token::IF: return parse_stmt_if();
        case token::WHILE: return parse_stmt_while();
        case token::DO: return parse_stmt_dowhile();
        case token::FOR: return parse_stmt_for();
        case token::FOREACH: return parse_stmt_foreach();
        case token::SWITCH: return parse_stmt_switch();
        case token::CASE: return parse_stmt_case();
        case token::DEFAULT: return parse_stmt_default();
        case token::BREAK: return parse_stmt_break();
        case token::CONTINUE: return parse_stmt_continue();
        case token::RETURN: return parse_stmt_return();
        case token::BREAKPOINT: return parse_stmt_breakpoint();
        case token::CONST: return parse_stmt_const();

        // These read like calls and are only keywords when they are being called. Original
        // source also uses them as ordinary variables — maps/_spawner.gsc has both
        // 'assert( p == 1 );' and 'assert = false;' — the same way 'size' is allowed to be
        // a variable name. Without a '(' they fall through and parse as an identifier.
        case token::PROFBEGIN:
            if (peek().type == token::LPAREN)
                return parse_stmt_prof_begin();
            break;
        case token::PROFEND:
            if (peek().type == token::LPAREN)
                return parse_stmt_prof_end();
            break;
        case token::ASSERT:
            if (peek().type == token::LPAREN)
                return parse_stmt_assert();
            break;
        case token::ASSERTEX:
            if (peek().type == token::LPAREN)
                return parse_stmt_assertex();
            break;
        case token::ASSERTMSG:
            if (peek().type == token::LPAREN)
                return parse_stmt_assertmsg();
            break;

        default:
            break;
    }

    return parse_stmt_call_or_assign();
}

auto parser::parse_stmt_or_dev() -> stmt::ptr
{
    if (check(token::DEVBEGIN))
        return parse_stmt_dev();

    return parse_stmt();
}

auto parser::parse_stmt_or_dev_list() -> stmt_list::ptr
{
    auto loc = tok_.pos;
    auto list = stmt_list::make(loc);
    auto const dev = indev_;

    while (!check(token::RBRACE) && !check(token::EOS))
    {
        if (check(token::SEMICOLON))
        {
            advance();
            continue;
        }

        try
        {
            // a '}' is missing somewhere above: say so here, where it shows, and let
            // the declaration be read as one
            if (at_function())
                error(tok_.pos, "expected '}' before a function declaration");

            list->list.push_back(parse_stmt_or_dev());
        }
        catch (bail const&)
        {
            // ponytail: panic mode, one error per statement. If cascades show up,
            // make expect() insert the missing ';' or ')' and carry on.
            indev_ = dev;

            if (!sync_stmt(token::RBRACE))
                throw;
        }
    }

    return list;
}

auto parser::parse_stmt_list() -> stmt_list::ptr
{
    auto loc = tok_.pos;
    auto list = stmt_list::make(loc);
    auto const dev = indev_;

    while (!check(token::DEVEND) && !check(token::EOS))
    {
        if (check(token::SEMICOLON))
        {
            advance();
            continue;
        }

        try
        {
            // a '}' is missing somewhere above: say so here, where it shows, and let
            // the declaration be read as one
            if (at_function())
                error(tok_.pos, "expected '}' before a function declaration");

            list->list.push_back(parse_stmt());
        }
        catch (bail const&)
        {
            // ponytail: panic mode, one error per statement. If cascades show up,
            // make expect() insert the missing ';' or ')' and carry on.
            indev_ = dev;

            if (!sync_stmt(token::DEVEND))
                throw;
        }
    }

    return list;
}

auto parser::parse_stmt_comp() -> stmt_comp::ptr
{
    auto loc = tok_.pos;
    expect(token::LBRACE);

    if (check(token::RBRACE))
    {
        advance();
        return stmt_comp::make(loc, stmt_list::make(loc));
    }

    auto list = parse_stmt_or_dev_list();
    expect(token::RBRACE);
    return stmt_comp::make(loc, std::move(list));
}

auto parser::parse_stmt_dev() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::DEVBEGIN);

    auto const outer = indev_;
    open_dev(loc);

    if (check(token::DEVEND))
    {
        advance();
        indev_ = outer;
        return stmt_dev::make(loc, stmt_list::make(loc));
    }

    auto list = parse_stmt_list();
    expect(token::DEVEND);
    indev_ = outer;
    return stmt_dev::make(loc, std::move(list));
}

auto parser::parse_stmt_expr() -> stmt_expr::ptr
{
    auto loc = tok_.pos;

    // empty expression (used in for-loop init/iter)
    if (check(token::SEMICOLON) || check(token::RPAREN))
    {
        return stmt_expr::make(loc, expr_empty::make(loc));
    }

    // prefix increment
    if (check(token::INC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), true));
    }

    // prefix decrement
    if (check(token::DEC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), true));
    }

    // tuple assign
    if ((env_->syntax & syntax::tuple_assign) && check(token::LBRACKET) && peek().type != token::LBRACKET)
    {
        auto tup = parse_expr_tuple();
        expect(token::ASSIGN);
        auto rhs = parse_expr();
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(tup), std::move(rhs), expr_assign::op::eq));
    }

    // parse object expression then check for assign/increment/decrement
    auto obj = parse_expr_object();

    if (is_assign_op())
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for assignment");
        auto op = parse_assign_op();
        auto rhs = parse_expr();
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(obj), std::move(rhs), op));
    }

    if (check(token::INC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        advance();
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), false));
    }

    if (check(token::DEC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        advance();
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), false));
    }

    // plain call/method expression
    return stmt_expr::make(loc, std::move(obj));
}

auto parser::parse_stmt_for_expr() -> stmt::ptr
{
    auto loc = tok_.pos;

    // empty expression
    if (check(token::SEMICOLON) || check(token::RPAREN))
    {
        return stmt_expr::make(loc, expr_empty::make(loc));
    }

    // 'wait' and 'waitframe' are statements, not expressions, so they need their own
    // arms here: 'for ( ;; wait 0.05 )' and 'for ( ; cond; waitframe() )' are both
    // idiomatic in original source.
    if (check(token::WAIT))
    {
        advance();
        return stmt_wait::make(loc, parse_expr());
    }

    if (check(token::WAITFRAME))
    {
        advance();

        if (match(token::LPAREN))
            expect(token::RPAREN);

        return stmt_waitframe::make(loc);
    }

    // prefix increment
    if (check(token::INC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), true));
    }

    // prefix decrement
    if (check(token::DEC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), true));
    }

    // tuple assign
    if ((env_->syntax & syntax::tuple_assign) && check(token::LBRACKET) && peek().type != token::LBRACKET)
    {
        auto tup = parse_expr_tuple();
        expect(token::ASSIGN);
        auto rhs = parse_expr();
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(tup), std::move(rhs), expr_assign::op::eq));
    }

    auto obj = parse_expr_object();

    if (is_assign_op())
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for assignment");
        auto op = parse_assign_op();
        auto rhs = parse_expr();
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(obj), std::move(rhs), op));
    }

    if (check(token::INC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        advance();
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), false));
    }

    if (check(token::DEC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        advance();
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), false));
    }

    // A bare call. Engines without syntax::waitframe reach 'waitframe()' this way, since
    // there it is an ordinary function rather than a keyword.
    if (obj->is<expr_call>() || obj->is<expr_method>())
    {
        return stmt_expr::make(loc, std::move(obj));
    }

    error("expected assignment, increment/decrement, call or wait in for-loop");
}

auto parser::parse_stmt_call_or_assign() -> stmt::ptr
{
    auto loc = tok_.pos;

    // empty statement
    if (check(token::SEMICOLON))
    {
        advance();
        return stmt_expr::make(loc, expr_empty::make(loc));
    }

    // prefix increment
    if (check(token::INC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), true));
    }

    // prefix decrement
    if (check(token::DEC))
    {
        advance();
        auto obj = parse_expr_object();
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), true));
    }

    // tuple assign
    if ((env_->syntax & syntax::tuple_assign) && check(token::LBRACKET) && peek().type != token::LBRACKET)
    {
        auto tup = parse_expr_tuple();
        expect(token::ASSIGN);
        auto rhs = parse_expr();
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(tup), std::move(rhs), expr_assign::op::eq));
    }

    // parse object expression
    auto obj = parse_expr_object();

    // event statements
    if (check(token::ENDON))
        return parse_stmt_endon(std::move(obj));
    if (check(token::NOTIFY))
        return parse_stmt_notify(std::move(obj));
    if (check(token::WAITTILL))
        return parse_stmt_waittill(std::move(obj));
    if (check(token::WAITTILLMATCH))
        return parse_stmt_waittillmatch(std::move(obj));

    // assignment
    if (is_assign_op())
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for assignment");
        auto op = parse_assign_op();
        auto rhs = parse_expr();
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_assign::make(loc, std::move(obj), std::move(rhs), op));
    }

    // postfix increment
    if (check(token::INC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for increment");
        advance();
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_increment::make(loc, std::move(obj), false));
    }

    // postfix decrement
    if (check(token::DEC))
    {
        if (!is_lvalue(*obj))
            error(obj->loc(), "expected lvalue for decrement");
        advance();
        expect(token::SEMICOLON);
        return stmt_expr::make(loc, expr_decrement::make(loc, std::move(obj), false));
    }

    // call/method expression statement (Fix 7)
    if (!is_call_or_method(*obj))
        error(obj->loc(), "expected call, method, or assignment");
    expect(token::SEMICOLON);
    return stmt_expr::make(loc, std::move(obj));
}

auto parser::parse_stmt_const() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::CONST);
    auto name = parse_expr_identifier();
    expect(token::ASSIGN);
    auto value = parse_expr();
    expect(token::SEMICOLON);
    return stmt_expr::make(loc, expr_const::make(loc, std::move(name), std::move(value)));
}

auto parser::parse_stmt_endon(expr::ptr obj) -> stmt::ptr
{
    auto loc = obj->loc();
    expect(token::ENDON);
    expect(token::LPAREN);
    auto event = parse_expr();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_endon::make(loc, std::move(obj), std::move(event));
}

auto parser::parse_stmt_notify(expr::ptr obj) -> stmt::ptr
{
    auto loc = obj->loc();
    expect(token::NOTIFY);
    expect(token::LPAREN);
    auto event = parse_expr();

    if (match(token::COMMA))
    {
        auto args = parse_expr_arguments_no_empty();
        expect(token::RPAREN);
        expect(token::SEMICOLON);
        return stmt_notify::make(loc, std::move(obj), std::move(event), std::move(args));
    }

    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_notify::make(loc, std::move(obj), std::move(event), expr_arguments::make(loc));
}

auto parser::parse_stmt_wait() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::WAIT);
    auto time = parse_expr();
    expect(token::SEMICOLON);
    return stmt_wait::make(loc, std::move(time));
}

auto parser::parse_stmt_waitrealtime() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::WAITREALTIME);
    auto time = parse_expr();
    expect(token::SEMICOLON);
    return stmt_waitrealtime::make(loc, std::move(time));
}

auto parser::parse_stmt_waittill(expr::ptr obj) -> stmt::ptr
{
    auto loc = obj->loc();
    expect(token::WAITTILL);
    expect(token::LPAREN);
    auto event = parse_expr();

    if (match(token::COMMA))
    {
        auto args = arc_ ? parse_expr_arguments_no_empty() : parse_expr_arguments_waittill();
        expect(token::RPAREN);
        expect(token::SEMICOLON);
        return stmt_waittill::make(loc, std::move(obj), std::move(event), std::move(args));
    }

    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_waittill::make(loc, std::move(obj), std::move(event), expr_arguments::make(loc));
}

auto parser::parse_stmt_waittillmatch(expr::ptr obj) -> stmt::ptr
{
    auto loc = obj->loc();
    expect(token::WAITTILLMATCH);
    expect(token::LPAREN);
    auto event = parse_expr();

    if (match(token::COMMA))
    {
        auto args = parse_expr_arguments_no_empty();
        expect(token::RPAREN);
        expect(token::SEMICOLON);
        return stmt_waittillmatch::make(loc, std::move(obj), std::move(event), std::move(args));
    }

    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_waittillmatch::make(loc, std::move(obj), std::move(event), expr_arguments::make(loc));
}

auto parser::parse_stmt_waittillframeend() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::WAITTILLFRAMEEND);

    if (!arc_ && match(token::LPAREN))
        expect(token::RPAREN);

    expect(token::SEMICOLON);
    return stmt_waittillframeend::make(loc);
}

auto parser::parse_stmt_waitframe() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::WAITFRAME);

    if (match(token::LPAREN))
        expect(token::RPAREN);

    expect(token::SEMICOLON);
    return stmt_waitframe::make(loc);
}

auto parser::parse_stmt_if() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::IF);
    expect(token::LPAREN);
    auto test = parse_expr();
    expect(token::RPAREN);
    // Treyarch source hangs a dev block straight off the test: 'if ( false ) /# line( a, b ); #/'
    auto body = (env_->syntax & syntax::dev_body) ? parse_stmt_or_dev() : parse_stmt();

    if (match(token::ELSE))
    {
        auto els = (env_->syntax & syntax::dev_body) ? parse_stmt_or_dev() : parse_stmt();
        return stmt_ifelse::make(loc, std::move(test), std::move(body), std::move(els));
    }

    return stmt_if::make(loc, std::move(test), std::move(body));
}

auto parser::parse_stmt_while() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::WHILE);
    expect(token::LPAREN);
    auto test = parse_expr();
    expect(token::RPAREN);
    auto body = parse_stmt();
    return stmt_while::make(loc, std::move(test), std::move(body));
}

auto parser::parse_stmt_dowhile() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::DO);
    auto body = parse_stmt();
    expect(token::WHILE);
    expect(token::LPAREN);
    auto test = parse_expr();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_dowhile::make(loc, std::move(test), std::move(body));
}

auto parser::parse_stmt_for() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::FOR);
    expect(token::LPAREN);
    auto init = parse_stmt_for_expr();
    expect(token::SEMICOLON);

    auto test = check(token::SEMICOLON) ? expr_empty::make(tok_.pos) : parse_expr();
    expect(token::SEMICOLON);

    auto iter = parse_stmt_for_expr();
    expect(token::RPAREN);
    auto body = parse_stmt();
    return stmt_for::make(loc, std::move(init), std::move(test), std::move(iter), std::move(body));
}

auto parser::parse_stmt_foreach() -> stmt::ptr
{
    auto loc = tok_.pos;

    // The hidden array and key locals. Stock t7 names them after the line the statement
    // is on, '__a40' and '__k40', where t6 numbers them through the script. The Infinity
    // Ward ones are numbered too, all under one name.
    auto temp = [&](char const* kind) {
        if (!arc_)
            return std::format("_temp_{}", ++index_);

        if (env_->syntax & syntax::foreach_line)
            return std::format("__{}{}", kind, loc.begin.line);

        return std::format("_{}{}", kind, ++index_);
    };

    expect(token::FOREACH);
    expect(token::LPAREN);
    auto ident1 = parse_expr_identifier();

    if (match(token::COMMA))
    {
        auto ident2 = parse_expr_identifier();
        expect(token::IN);
        auto container = parse_expr();
        expect(token::RPAREN);
        auto body = parse_stmt();
        auto array = expr_identifier::make(loc, temp("a"));

        // 'index, value': the first name is an index, and the key is one more hidden local
        if (env_->syntax & syntax::foreach_index)
        {
            auto key = expr_identifier::make(loc, temp("k"));
            return stmt_foreach::make(loc, std::move(container), std::move(ident2), std::move(ident1), std::move(array), std::move(key), std::move(body), true);
        }

        return stmt_foreach::make(loc, std::move(container), std::move(ident2), expr_empty::make(loc), std::move(array), std::move(ident1), std::move(body), true);
    }

    expect(token::IN);
    auto container = parse_expr();
    expect(token::RPAREN);
    auto body = parse_stmt();
    auto array = expr_identifier::make(loc, temp("a"));
    auto key = expr_identifier::make(loc, temp("k"));
    return stmt_foreach::make(loc, std::move(container), std::move(ident1), expr_empty::make(loc), std::move(array), std::move(key), std::move(body), false);
}

auto parser::parse_stmt_switch() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::SWITCH);
    expect(token::LPAREN);
    auto test = parse_expr();
    expect(token::RPAREN);
    auto body = parse_stmt_comp();
    auto stm = stmt_switch::make(loc, std::move(test), std::move(body));
    parse_switch(*stm);
    return stm;
}

auto parser::parse_stmt_case() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::CASE);

    expr::ptr value;

    if (check(token::INT))
    {
        value = expr_integer::make(tok_.pos, tok_.data);
        advance();
    }
    else if (check(token::STRING))
    {
        value = expr_string::make(tok_.pos, tok_.data);
        advance();
    }
    else if (check(token::MINUS))
    {
        advance();
        value = expr_integer::make(tok_.pos, "-" + tok_.data);
        expect(token::INT);
    }
    else
    {
        error("expected integer or string for case label");
    }

    expect(token::COLON);
    return stmt_case::make(loc, std::move(value), stmt_list::make(loc));
}

auto parser::parse_stmt_default() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::DEFAULT);
    expect(token::COLON);
    return stmt_default::make(loc, stmt_list::make(loc));
}

auto parser::parse_stmt_break() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::BREAK);
    expect(token::SEMICOLON);
    return stmt_break::make(loc);
}

auto parser::parse_stmt_continue() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::CONTINUE);
    expect(token::SEMICOLON);
    return stmt_continue::make(loc);
}

auto parser::parse_stmt_return() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::RETURN);

    if (check(token::SEMICOLON))
    {
        advance();
        return stmt_return::make(loc, expr_empty::make(loc));
    }

    auto value = parse_expr();
    expect(token::SEMICOLON);
    return stmt_return::make(loc, std::move(value));
}

auto parser::parse_stmt_breakpoint() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::BREAKPOINT);
    expect(token::SEMICOLON);
    return stmt_breakpoint::make(loc);
}

auto parser::parse_stmt_prof_begin() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::PROFBEGIN);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_prof_begin::make(loc, std::move(args));
}

auto parser::parse_stmt_prof_end() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::PROFEND);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_prof_end::make(loc, std::move(args));
}

auto parser::parse_stmt_assert() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::ASSERT);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_assert::make(loc, std::move(args));
}

auto parser::parse_stmt_assertex() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::ASSERTEX);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_assertex::make(loc, std::move(args));
}

auto parser::parse_stmt_assertmsg() -> stmt::ptr
{
    auto loc = tok_.pos;
    expect(token::ASSERTMSG);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    expect(token::SEMICOLON);
    return stmt_assertmsg::make(loc, std::move(args));
}

auto parser::parse_expr() -> expr::ptr
{
    return parse_expr_ternary();
}

auto parser::parse_expr_ternary() -> expr::ptr
{
    auto loc = tok_.pos;
    auto lhs = parse_expr_or();

    if ((env_->syntax & syntax::ternary) && match(token::QMARK))
    {
        auto true_expr = parse_expr();
        expect(token::COLON);
        auto false_expr = parse_expr_ternary();
        return expr_ternary::make(loc, std::move(lhs), std::move(true_expr), std::move(false_expr));
    }

    return lhs;
}

auto parser::parse_expr_or() -> expr::ptr
{
    auto lhs = parse_expr_and();

    while (check(token::OR))
    {
        auto loc = tok_.pos;
        advance();
        auto rhs = parse_expr_and();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), expr_binary::op::bool_or);
    }

    return lhs;
}

auto parser::parse_expr_and() -> expr::ptr
{
    auto lhs = parse_expr_bw_or();

    while (check(token::AND))
    {
        auto loc = tok_.pos;
        advance();
        auto rhs = parse_expr_bw_or();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), expr_binary::op::bool_and);
    }

    return lhs;
}

auto parser::parse_expr_bw_or() -> expr::ptr
{
    auto lhs = parse_expr_bw_xor();

    while (check(token::BITOR))
    {
        auto loc = tok_.pos;
        advance();
        auto rhs = parse_expr_bw_xor();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), expr_binary::op::bwor);
    }

    return lhs;
}

auto parser::parse_expr_bw_xor() -> expr::ptr
{
    auto lhs = parse_expr_bw_and();

    while (check(token::BITEXOR))
    {
        auto loc = tok_.pos;
        advance();
        auto rhs = parse_expr_bw_and();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), expr_binary::op::bwexor);
    }

    return lhs;
}

auto parser::parse_expr_bw_and() -> expr::ptr
{
    auto lhs = parse_expr_equality();

    while (check(token::BITAND))
    {
        auto loc = tok_.pos;
        advance();
        auto rhs = parse_expr_equality();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), expr_binary::op::bwand);
    }

    return lhs;
}

auto parser::parse_expr_equality() -> expr::ptr
{
    auto lhs = parse_expr_relational();

    while (check(token::EQ) || check(token::NE) || check(token::SEQ) || check(token::SNE))
    {
        auto loc = tok_.pos;
        auto op = expr_binary::op::eq;

        if (check(token::EQ))
            op = expr_binary::op::eq;
        else if (check(token::NE))
            op = expr_binary::op::ne;
        else if (check(token::SEQ))
            op = expr_binary::op::seq;
        else if (check(token::SNE))
            op = expr_binary::op::sne;

        advance();
        auto rhs = parse_expr_relational();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), op);
    }

    return lhs;
}

auto parser::parse_expr_relational() -> expr::ptr
{
    auto lhs = parse_expr_shift();

    while (check(token::LT) || check(token::LE) || check(token::GT) || check(token::GE))
    {
        auto loc = tok_.pos;
        auto op = expr_binary::op{};

        switch (tok_.type)
        {
            case token::LT: op = expr_binary::op::lt; break;
            case token::LE: op = expr_binary::op::le; break;
            case token::GT: op = expr_binary::op::gt; break;
            case token::GE: op = expr_binary::op::ge; break;
            default: break;
        }

        advance();
        auto rhs = parse_expr_shift();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), op);
    }

    return lhs;
}

auto parser::parse_expr_shift() -> expr::ptr
{
    auto lhs = parse_expr_additive();

    while (check(token::SHL) || check(token::SHR))
    {
        auto loc = tok_.pos;
        auto op = check(token::SHL) ? expr_binary::op::shl : expr_binary::op::shr;
        advance();
        auto rhs = parse_expr_additive();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), op);
    }

    return lhs;
}

auto parser::parse_expr_additive() -> expr::ptr
{
    auto lhs = parse_expr_multiplicative();

    while (check(token::PLUS) || check(token::MINUS))
    {
        auto loc = tok_.pos;
        auto op = check(token::PLUS) ? expr_binary::op::add : expr_binary::op::sub;
        advance();
        auto rhs = parse_expr_multiplicative();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), op);
    }

    return lhs;
}

auto parser::parse_expr_multiplicative() -> expr::ptr
{
    auto lhs = parse_expr_unary();

    while (check(token::STAR) || check(token::DIV) || check(token::MOD))
    {
        auto loc = tok_.pos;
        auto op = expr_binary::op{};

        switch (tok_.type)
        {
            case token::STAR: op = expr_binary::op::mul; break;
            case token::DIV: op = expr_binary::op::div; break;
            case token::MOD: op = expr_binary::op::mod; break;
            default: break;
        }

        advance();
        auto rhs = parse_expr_unary();
        lhs = expr_binary::make(loc, std::move(lhs), std::move(rhs), op);
    }

    return lhs;
}

auto parser::parse_expr_unary() -> expr::ptr
{
    auto loc = tok_.pos;

    if (check(token::TILDE))
    {
        advance();
        return expr_complement::make(loc, parse_expr_unary());
    }

    if (check(token::BANG))
    {
        advance();
        return expr_not::make(loc, parse_expr_unary());
    }

    if (check(token::MINUS))
    {
        advance();

        if (check(token::FLT))
        {
            auto val = "-" + tok_.data;
            auto floc = tok_.pos;
            advance();
            return expr_float::make(floc, val);
        }

        if (check(token::INT))
        {
            auto val = "-" + tok_.data;
            auto iloc = tok_.pos;
            advance();
            return expr_integer::make(iloc, val);
        }

        // negate restricted to identifier, paren, array, field per ANTLR4
        if (check(token::NAME))
        {
            auto rhs = parse_expr_object();
            return expr_negate::make(loc, std::move(rhs));
        }

        if (check(token::GAME) || check(token::SELF) || check(token::ANIM) || check(token::LEVEL))
        {
            auto rhs = parse_expr_object();
            return expr_negate::make(loc, std::move(rhs));
        }

        if (check(token::LPAREN))
        {
            auto rhs = parse_expr_paren_or_vector();
            return expr_negate::make(loc, std::move(rhs));
        }

        if (!arc_)
            error("expected expression after '-'");

        // Treyarch source also negates keyword operands: '-vectorscale( a, b )', '( -size, 0, 0 )'
        return expr_negate::make(loc, parse_expr_unary());
    }

    if (check(token::MOD))
    {
        return parse_expr_animation();
    }

    if (check(token::BITAND) && env_->syntax & syntax::t7)
    {
        advance();
        auto name_tok = expect(token::NAME);

        if (check(token::DOUBLECOLON))
        {
            advance();
            auto func_tok = expect(token::NAME);
            return expr_reference::make(loc, expr_path::make(name_tok.pos, name_tok.data), expr_identifier::make(func_tok.pos, func_tok.data));
        }

        return expr_reference::make(loc, expr_path::make(loc), expr_identifier::make(name_tok.pos, name_tok.data));
    }

    return parse_expr_primary();
}

auto parser::parse_expr_primary() -> expr::ptr
{
    auto loc = tok_.pos;

    switch (tok_.type)
    {
        case token::THREAD:
        case token::CHILDTHREAD:
        case token::CALL:
        {
            auto mode = call::mode::normal;

            switch (tok_.type)
            {
                case token::THREAD: mode = call::mode::thread; break;
                case token::CHILDTHREAD: mode = call::mode::childthread; break;
                case token::CALL: mode = call::mode::builtin; break;
                default: break;
            }

            advance();
            auto c = parse_expr_call(mode);
            return parse_expr_postfix(expr_call::make(loc, std::move(c)));
        }

        case token::DOUBLECOLON:
        {
            // ::name or ::name(args) — reference or unqualified call with path
            advance();
            auto name_tok = expect(token::NAME);
            auto name = expr_identifier::make(name_tok.pos, name_tok.data);
            auto path = expr_path::make(loc);

            if (check(token::LPAREN))
            {
                advance();
                auto args = parse_expr_arguments();
                expect(token::RPAREN);
                auto func = expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal);
                return parse_expr_postfix(expr_call::make(loc, std::move(func)));
            }

            if (env_->syntax & syntax::t7)
                error(loc, "use '&' for function references");

            return expr_reference::make(loc, std::move(path), std::move(name));
        }

        case token::ISDEFINED:
            return parse_expr_isdefined();

        case token::ISTRUE:
            return parse_expr_istrue();

        // keywords that read like calls, opcodes of their own on t6
        case token::ABS: return parse_expr_abs();
        case token::GETTIME: return parse_expr_gettime();
        case token::GETDVAR: return parse_expr_getdvar();
        case token::GETDVARINT: return parse_expr_getdvarint();
        case token::GETDVARFLOAT: return parse_expr_getdvarfloat();
        case token::GETDVARVECTOR: return parse_expr_getdvarvector();
        case token::GETDVARCOLORRED: return parse_expr_getdvarcolorred();
        case token::GETDVARCOLORGREEN: return parse_expr_getdvarcolorgreen();
        case token::GETDVARCOLORBLUE: return parse_expr_getdvarcolorblue();
        case token::GETDVARCOLORALPHA: return parse_expr_getdvarcoloralpha();
        case token::GETFIRSTARRAYKEY: return parse_expr_getfirstarraykey();
        case token::GETNEXTARRAYKEY: return parse_expr_getnextarraykey();
        case token::VECTORSCALE: return parse_expr_vectorscale();
        case token::ANGLESTOUP: return parse_expr_anglestoup();
        case token::ANGLESTORIGHT: return parse_expr_anglestoright();
        case token::ANGLESTOFORWARD: return parse_expr_anglestoforward();
        case token::ANGLECLAMP180: return parse_expr_angleclamp180();
        case token::VECTORTOANGLES: return parse_expr_vectortoangles();

        case token::LBRACKET:
        {
            // [] empty array
            if (peek().type == token::RBRACKET)
            {
                advance();
                advance();
                return expr_empty_array::make(loc);
            }

            // without the '[ a, b ]' literal, a second bracket can only open a pointer call
            if (!(env_->syntax & syntax::array_literal))
            {
                if (peek().type == token::LBRACKET)
                {
                    auto c = parse_expr_pointer(call::mode::normal);
                    return parse_expr_postfix(expr_call::make(loc, std::move(c)));
                }

                error("unexpected '['");
            }

            // always parse as add_array: [expr, expr, ...]
            auto node = parse_expr_add_array();

            // reinterpret [ [expr] ] followed by ( as [[expr]](args) pointer call
            if (check(token::LPAREN) && node->is<expr_add_array>())
            {
                if (auto& outer = node->as<expr_add_array>(); outer.args->list.size() == 1 && outer.args->list[0]->is<expr_add_array>())
                {
                    if (auto& inner = outer.args->list[0]->as<expr_add_array>(); inner.args->list.size() == 1)
                    {
                        auto func = std::move(inner.args->list[0]);
                        advance(); // consume (
                        auto args = parse_expr_arguments();
                        expect(token::RPAREN);
                        auto ptr = expr_pointer::make(loc, std::move(func), std::move(args), call::mode::normal);
                        return parse_expr_postfix(expr_call::make(loc, std::move(ptr)));
                    }
                }
            }

            return node;
        }

        case token::LPAREN:
            return parse_expr_paren_or_vector();

        case token::THISTHREAD:
            advance();
            return expr_thisthread::make(loc);

        case token::HASHSTR:
        {
            auto val = tok_.data;
            advance();
            return expr_hash::make(loc, val);
        }

        case token::WORLD:
        {
            advance();
            auto base = expr_world::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::CLASSES:
        {
            advance();
            auto base = expr_classes::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::NEW:
        {
            advance();
            auto nname = parse_expr_identifier();
            expect(token::LPAREN);
            auto args = parse_expr_arguments();
            expect(token::RPAREN);
            return expr_new::make(loc, std::move(nname));
        }

        case token::UNDEFINED:
            advance();
            return expr_undefined::make(loc);

        case token::ANIMTREE:
            advance();
            return expr_animtree::make(loc);

        case token::TRUE:
            advance();
            return expr_true::make(loc);

        case token::FALSE:
            advance();
            return expr_false::make(loc);

        case token::INT:
        {
            auto val = tok_.data;
            advance();
            return expr_integer::make(loc, val);
        }

        case token::FLT:
        {
            auto val = tok_.data;
            advance();
            return expr_float::make(loc, val);
        }

        case token::STRING:
        {
            auto val = tok_.data;
            advance();
            auto node = expr_string::make(loc, val);
            if (check(token::DOT) && peek().type == token::SIZE)
            {
                auto dloc = tok_.pos;
                advance();
                advance();
                return expr_size::make(dloc, std::move(node));
            }
            return node;
        }

        case token::ISTRING:
        {
            auto val = tok_.data;
            advance();
            auto node = expr_istring::make(loc, val);
            if (!arc_ && check(token::DOT) && peek().type == token::SIZE)
            {
                auto dloc = tok_.pos;
                advance();
                advance();
                return expr_size::make(dloc, std::move(node));
            }
            return node;
        }

        case token::NAME:
        case token::PATH:
        {
            return parse_expr_object();
        }

        case token::GAME:
        {
            advance();
            auto base = expr_game::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::SELF:
        {
            advance();
            auto base = expr_self::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::ANIM:
        {
            advance();
            auto base = expr_anim::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::LEVEL:
        {
            advance();
            auto base = expr_level::make(loc);
            return parse_expr_postfix(std::move(base));
        }

        case token::SIZE:
        case token::PROFBEGIN:
        case token::PROFEND:
        case token::ASSERT:
        case token::ASSERTEX:
        case token::ASSERTMSG:
        {
            // Not a call here, so it is a plain identifier. tok_.data still holds the
            // spelling the lexer lowercased before turning it into a keyword.
            auto name = tok_.data;
            advance();
            return parse_expr_postfix(expr_identifier::make(loc, std::move(name)));
        }

        default:
            error(std::format("unexpected token '{}'", tok_.to_string()));
    }
}

auto parser::parse_expr_object() -> expr::ptr
{
    auto loc = tok_.pos;

    // NAME or PATH — could be identifier, function call, or qualified reference/call
    if (check(token::NAME))
    {
        if (peek().type == token::DOUBLECOLON)
        {
            // path::name or path::name(args)
            auto path_tok = advance();
            advance(); // consume ::
            auto name_tok = expect(token::NAME);
            auto path = expr_path::make(path_tok.pos, path_tok.data);
            auto name = expr_identifier::make(name_tok.pos, name_tok.data);

            if (check(token::LPAREN))
            {
                advance();
                auto args = parse_expr_arguments();
                expect(token::RPAREN);
                auto func = expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal);
                return parse_expr_postfix(expr_call::make(loc, std::move(func)));
            }

            if (env_->syntax & syntax::t7)
                error(loc, "use '&' for function references");

            return expr_reference::make(loc, std::move(path), std::move(name));
        }

        if (peek().type == token::LPAREN)
        {
            // unqualified function call: name(args)
            auto name_tok = advance();
            advance(); // consume (
            auto args = parse_expr_arguments();
            expect(token::RPAREN);
            auto path = expr_path::make(loc);
            auto name = expr_identifier::make(name_tok.pos, name_tok.data);
            auto func = expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal);
            return parse_expr_postfix(expr_call::make(loc, std::move(func)));
        }

        // just an identifier
        auto name_tok = advance();
        auto base = expr_identifier::make(name_tok.pos, name_tok.data);
        return parse_expr_postfix(std::move(base));
    }

    if (check(token::PATH))
    {
        if (peek().type == token::DOUBLECOLON)
        {
            // path::name or path::name(args)
            auto path_tok = advance();
            advance(); // consume ::
            auto name_tok = expect(token::NAME);
            auto path = expr_path::make(path_tok.pos, path_tok.data);
            auto name = expr_identifier::make(name_tok.pos, name_tok.data);

            if (check(token::LPAREN))
            {
                advance();
                auto args = parse_expr_arguments();
                expect(token::RPAREN);
                auto func = expr_function::make(loc, std::move(path), std::move(name), std::move(args), call::mode::normal);
                return parse_expr_postfix(expr_call::make(loc, std::move(func)));
            }

            if (env_->syntax & syntax::t7)
                error(loc, "use '&' for function references");

            return expr_reference::make(loc, std::move(path), std::move(name));
        }

        // standalone PATH as identifier
        auto path_tok = advance();
        auto base = expr_identifier::make(path_tok.pos, path_tok.data);
        return parse_expr_postfix(std::move(base));
    }

    // keywords that can start object chains
    if (check(token::GAME))
    {
        advance();
        return parse_expr_postfix(expr_game::make(loc));
    }

    if (check(token::SELF))
    {
        advance();
        return parse_expr_postfix(expr_self::make(loc));
    }

    if (check(token::ANIM))
    {
        advance();
        return parse_expr_postfix(expr_anim::make(loc));
    }

    if (check(token::LEVEL))
    {
        advance();
        return parse_expr_postfix(expr_level::make(loc));
    }

    // thread/childthread/call as method prefix on currently parsed object
    if (check(token::THREAD) || check(token::CHILDTHREAD) || check(token::CALL))
    {
        auto mode = call::mode::normal;

        switch (tok_.type)
        {
            case token::THREAD: mode = call::mode::thread; break;
            case token::CHILDTHREAD: mode = call::mode::childthread; break;
            case token::CALL: mode = call::mode::builtin; break;
            default: break;
        }

        advance();
        auto c = parse_expr_call(mode);
        return parse_expr_postfix(expr_call::make(loc, std::move(c)));
    }

    // [[ptr]](args) at object level
    if (check(token::LBRACKET) && peek().type == token::LBRACKET)
    {
        auto c = parse_expr_pointer(call::mode::normal);
        return parse_expr_postfix(expr_call::make(loc, std::move(c)));
    }

    // all other cases delegate to primary
    return parse_expr_primary();
}

auto parser::parse_expr_postfix(expr::ptr base) -> expr::ptr
{
    auto first = true;

    while (true)
    {
        if (check(token::LBRACKET))
        {
            if (peek().type == token::LBRACKET && tok_.pos.begin.line == base->loc().begin.line)
            {
                // pointer method call: obj [[func]](args)
                auto loc = tok_.pos;
                auto c = parse_expr_pointer(call::mode::normal);
                base = expr_method::make(loc, std::move(base), std::move(c));
            }
            else
            {
                // array access: obj[key]
                if (first && (base->is<expr_anim>() || base->is<expr_level>()))
                    error(tok_.pos, std::format("expected '.' after '{}'", base->is<expr_anim>() ? "anim" : "level"));

                auto loc = tok_.pos;
                advance();
                auto key = parse_expr();
                expect(token::RBRACKET);
                base = expr_array::make(loc, std::move(base), std::move(key));
            }
        }
        else if (check(token::DOT))
        {
            if (first && base->is<expr_game>())
                error(tok_.pos, "expected '[' after 'game'");

            auto loc = tok_.pos;
            advance();

            if (check(token::SIZE))
            {
                advance();
                base = expr_size::make(loc, std::move(base));
            }
            else
            {
                auto field = parse_expr_identifier_nosize();
                base = expr_field::make(loc, std::move(base), std::move(field));
            }
        }
        else if (is_call_start())
        {
            // method call: obj function(args), the name on the object's line or a later
            // one, as shipped scripts write it: 'level.player' then 'allowStand(false);'
            auto loc = tok_.pos;
            auto mode = call::mode::normal;

            if (check(token::THREAD))
            {
                mode = call::mode::thread;
                advance();
            }
            else if (check(token::CHILDTHREAD))
            {
                mode = call::mode::childthread;
                advance();
            }
            else if (check(token::CALL))
            {
                mode = call::mode::builtin;
                advance();
            }

            auto c = parse_expr_call(mode);
            base = expr_method::make(loc, std::move(base), std::move(c));
        }
        else
        {
            break;
        }

        first = false;
    }

    return base;
}

auto parser::parse_expr_call(call::mode mode) -> call::ptr
{
    if (check(token::LBRACKET) && peek().type == token::LBRACKET)
    {
        return parse_expr_pointer(mode);
    }

    return parse_expr_function(mode);
}

auto parser::parse_expr_function(call::mode mode) -> call::ptr
{
    auto loc = tok_.pos;

    if (check(token::NAME) && peek().type == token::DOUBLECOLON)
    {
        // path::name(args)
        auto path_tok = advance();
        advance(); // consume ::
        auto name_tok = expect(token::NAME);
        expect(token::LPAREN);
        auto args = parse_expr_arguments();
        expect(token::RPAREN);
        return expr_function::make(loc, expr_path::make(path_tok.pos, path_tok.data), expr_identifier::make(name_tok.pos, name_tok.data), std::move(args), mode);
    }

    if (check(token::PATH) && peek().type == token::DOUBLECOLON)
    {
        // path::name(args)
        auto path_tok = advance();
        advance(); // consume ::
        auto name_tok = expect(token::NAME);
        expect(token::LPAREN);
        auto args = parse_expr_arguments();
        expect(token::RPAREN);
        return expr_function::make(loc, expr_path::make(path_tok.pos, path_tok.data), expr_identifier::make(name_tok.pos, name_tok.data), std::move(args), mode);
    }

    // name(args) — unqualified
    auto name_tok = expect(token::NAME);
    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    return expr_function::make(loc, expr_path::make(loc), expr_identifier::make(name_tok.pos, name_tok.data), std::move(args), mode);
}

auto parser::parse_expr_pointer(call::mode mode) -> call::ptr
{
    auto loc = tok_.pos;
    expect(token::LBRACKET);
    expect(token::LBRACKET);
    auto func = parse_expr();
    expect(token::RBRACKET);
    expect(token::RBRACKET);

    if (check(token::ARROW))
    {
        advance();
        auto name = parse_expr_identifier_nosize();
        expect(token::LPAREN);
        auto args = parse_expr_arguments();
        expect(token::RPAREN);
        return expr_member::make(loc, std::move(func), std::move(name), std::move(args), mode);
    }

    expect(token::LPAREN);
    auto args = parse_expr_arguments();
    expect(token::RPAREN);
    return expr_pointer::make(loc, std::move(func), std::move(args), mode);
}

auto parser::parse_expr_arguments() -> expr_arguments::ptr
{
    auto loc = tok_.pos;
    auto args = expr_arguments::make(loc);

    if (check(token::RPAREN))
        return args;

    // a slot left out, where the dialect allows it, is an empty expression
    auto slot = [&]() -> expr::ptr {
        if ((env_->syntax & syntax::empty_args) && (check(token::COMMA) || check(token::RPAREN)))
            return expr_empty::make(tok_.pos);

        return parse_expr();
    };

    args->list.push_back(slot());

    while (match(token::COMMA))
    {
        args->list.push_back(slot());
    }

    return args;
}

auto parser::parse_expr_arguments_no_empty() -> expr_arguments::ptr
{
    auto loc = tok_.pos;
    auto args = expr_arguments::make(loc);

    args->list.push_back(parse_expr());

    while (match(token::COMMA))
    {
        args->list.push_back(parse_expr());
    }

    return args;
}

auto parser::parse_expr_arguments_waittill() -> expr_arguments::ptr
{
    auto loc = tok_.pos;
    auto args = expr_arguments::make(loc);

    auto parse_waittill_arg = [&]() -> expr::ptr {
        if (check(token::NAME) || check(token::SIZE))
            return parse_expr_identifier();
        if (check(token::UNDEFINED))
        {
            auto uloc = tok_.pos;
            advance();
            return expr_undefined::make(uloc);
        }
        error("expected identifier or 'undefined' in waittill arguments");
    };

    args->list.push_back(parse_waittill_arg());

    while (match(token::COMMA))
    {
        args->list.push_back(parse_waittill_arg());
    }

    return args;
}

auto parser::parse_expr_parameters() -> expr_parameters::ptr
{
    auto loc = tok_.pos;
    auto params = expr_parameters::make(loc);

    if (check(token::RPAREN))
        return params;

    auto parse_param = [&]() -> expr::ptr {
        // the list was never closed and the next function has begun
        if (at_function())
            error(tok_.pos, "expected ')' before a function declaration");

        // &name
        if (check(token::BITAND) && env_->syntax & syntax::t7)
        {
            auto rloc = tok_.pos;
            advance();
            auto name = parse_expr_identifier();
            return expr_reference::make(rloc, expr_path::make(rloc), std::move(name));
        }

        // ...
        if (check(token::ELLIPSIS) && env_->syntax & syntax::t7)
        {
            auto tok = expect(token::ELLIPSIS);
            return expr_ellipsis::make(tok.pos);
        }

        // name | name = expr
        auto id = parse_expr_identifier();

        // a default value, which only the Treyarch dialects have
        if (arc_ && match(token::ASSIGN))
        {
            auto val = parse_expr();
            return expr_assign::make(id->loc(), std::move(id), std::move(val), expr_assign::op::eq);
        }

        return id;
    };

    params->list.push_back(parse_param());

    while (match(token::COMMA))
    {
        params->list.push_back(parse_param());
    }

    // if 64size, ensure ... at end of parameter list
    if (env_->syntax & syntax::t7)
    {
        for (const auto& param : params->list)
        {
            if (param->is<expr_ellipsis>() && param != params->list.back())
            {
                error(param->loc(), "'...' must be the last parameter");
            }
        }
    }

    return params;
}

auto parser::parse_expr_add_array() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::LBRACKET);
    auto args = parse_expr_arguments_no_empty();
    expect(token::RBRACKET);
    return expr_add_array::make(loc, std::move(args));
}

auto parser::parse_expr_isdefined() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ISDEFINED);
    expect(token::LPAREN);
    auto value = parse_expr();
    expect(token::RPAREN);
    return expr_isdefined::make(loc, std::move(value));
}

auto parser::parse_expr_abs() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ABS);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_abs::make(loc, std::move(arg));
}

auto parser::parse_expr_gettime() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETTIME);
    expect(token::LPAREN);
    expect(token::RPAREN);
    return expr_gettime::make(loc);
}

auto parser::parse_expr_getdvar() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVAR);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvar::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarint() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARINT);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarint::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarfloat() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARFLOAT);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarfloat::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarvector() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARVECTOR);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    auto node = expr_getdvarvector::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_getdvarcolorred() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARCOLORRED);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarcolorred::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarcolorgreen() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARCOLORGREEN);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarcolorgreen::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarcolorblue() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARCOLORBLUE);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarcolorblue::make(loc, std::move(arg));
}

auto parser::parse_expr_getdvarcoloralpha() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETDVARCOLORALPHA);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getdvarcoloralpha::make(loc, std::move(arg));
}

auto parser::parse_expr_getfirstarraykey() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETFIRSTARRAYKEY);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);
    return expr_getfirstarraykey::make(loc, std::move(arg));
}

auto parser::parse_expr_getnextarraykey() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::GETNEXTARRAYKEY);
    expect(token::LPAREN);
    auto arg1 = parse_expr();
    expect(token::COMMA);
    auto arg2 = parse_expr();
    expect(token::RPAREN);
    return expr_getnextarraykey::make(loc, std::move(arg1), std::move(arg2));
}

auto parser::parse_expr_vectorscale() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::VECTORSCALE);
    expect(token::LPAREN);
    auto arg1 = parse_expr();
    expect(token::COMMA);
    auto arg2 = parse_expr();
    expect(token::RPAREN);

    auto node = expr_vectorscale::make(loc, std::move(arg1), std::move(arg2));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_anglestoup() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ANGLESTOUP);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);

    auto node = expr_anglestoup::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_anglestoright() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ANGLESTORIGHT);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);

    auto node = expr_anglestoright::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_anglestoforward() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ANGLESTOFORWARD);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);

    auto node = expr_anglestoforward::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_angleclamp180() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ANGLECLAMP180);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);

    auto node = expr_angleclamp180::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_vectortoangles() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::VECTORTOANGLES);
    expect(token::LPAREN);
    auto arg = parse_expr();
    expect(token::RPAREN);

    auto node = expr_vectortoangles::make(loc, std::move(arg));

    if (check(token::LBRACKET))
    {
        auto aloc = tok_.pos;
        advance();
        auto key = parse_expr();
        expect(token::RBRACKET);
        return expr_array::make(aloc, std::move(node), std::move(key));
    }

    return node;
}

auto parser::parse_expr_paren_or_vector() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::LPAREN);
    auto first = parse_expr();

    if (match(token::COMMA))
    {
        // vector: (x, y, z)
        auto second = parse_expr();
        expect(token::COMMA);
        auto third = parse_expr();
        expect(token::RPAREN);
        return parse_expr_postfix(expr_vector::make(loc, std::move(first), std::move(second), std::move(third)));
    }

    expect(token::RPAREN);

    // '(int) x' and '(float) x'. As in C, the parenthesised type name makes it a cast
    // whatever follows, '(int) -x' included.
    if ((env_->syntax & syntax::casts) && first->is<expr_identifier>() && (first->as<expr_identifier>().value == "int" || first->as<expr_identifier>().value == "float") && starts_operand())
        return expr_cast::make(loc, std::move(first->as<expr_identifier>().value), parse_expr_unary());

    // A parenthesised expression can be the base of a field, array or method access:
    // '( GetAIArray() ).size', '( self GetPlayerAngles() )[ 1 ]', '( a b() ) c()'. The
    // parens are only grouping there, so the chain is built on the inner expression and
    // '(X).f' compiles exactly like 'X.f' — no wrapper for the compiler to see through.
    // If nothing follows, parse_expr_postfix hands the same node straight back and the
    // parens are kept so the printer can put them where the source had them.
    auto const* inner = first.get();
    auto node = parse_expr_postfix(std::move(first));

    return node.get() == inner ? expr_paren::make(loc, std::move(node)) : std::move(node);
}

// what can open the operand of a cast
auto parser::starts_operand() const -> bool
{
    switch (tok_.type)
    {
        case token::NAME:
        case token::PATH:
        case token::INT:
        case token::FLT:
        case token::LPAREN:
        case token::LBRACKET:
        case token::MINUS:
        case token::BANG:
        case token::TILDE:
        case token::DOUBLECOLON:
        case token::SELF:
        case token::LEVEL:
        case token::GAME:
        case token::ANIM:
        case token::TRUE:
        case token::FALSE:
        case token::UNDEFINED:
            return true;
        default:
            return false;
    }
}

auto parser::parse_expr_reference() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::DOUBLECOLON);
    auto name = parse_expr_identifier();
    return expr_reference::make(loc, expr_path::make(loc), std::move(name));
}

auto parser::parse_expr_istrue() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::ISTRUE);
    expect(token::LPAREN);
    auto value = parse_expr();
    expect(token::RPAREN);
    return expr_istrue::make(loc, std::move(value));
}

auto parser::parse_expr_tuple() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::LBRACKET);
    auto tup = expr_tuple::make(loc);

    // first element
    tup->list.push_back(parse_expr_object());
    if (!is_lvalue(*tup->list.back()))
        error(tup->list.back()->loc(), "expected lvalue in tuple");

    while (match(token::COMMA))
    {
        tup->list.push_back(parse_expr_object());
        if (!is_lvalue(*tup->list.back()))
            error(tup->list.back()->loc(), "expected lvalue in tuple");
    }

    expect(token::RBRACKET);
    tup->temp = expr_identifier::make(loc, std::format("_temp_{}", ++index_));
    return tup;
}

auto parser::parse_expr_identifier() -> expr_identifier::ptr
{
    auto loc = tok_.pos;

    if (check(token::NAME))
    {
        auto val = tok_.data;
        advance();
        return expr_identifier::make(loc, val);
    }

    if (check(token::SIZE))
    {
        advance();
        return expr_identifier::make(loc, "size");
    }

    error(std::format("expected identifier, got '{}'", tok_.to_string()));
}

auto parser::parse_expr_identifier_nosize() -> expr_identifier::ptr
{
    auto loc = tok_.pos;

    if (check(token::NAME))
    {
        auto val = tok_.data;
        advance();
        return expr_identifier::make(loc, val);
    }

    if (check(token::WAIT))
    {
        advance();
        return expr_identifier::make(loc, "wait");
    }

    error(std::format("expected identifier, got '{}'", tok_.to_string()));
}

auto parser::parse_expr_path() -> expr_path::ptr
{
    auto loc = tok_.pos;

    if (check(token::NAME))
    {
        auto val = tok_.data;
        advance();
        return expr_path::make(loc, val);
    }

    if (check(token::PATH))
    {
        auto val = tok_.data;
        advance();
        return expr_path::make(loc, val);
    }

    error(std::format("expected path, got '{}'", tok_.to_string()));
}

auto parser::parse_expr_string() -> expr_string::ptr
{
    auto loc = tok_.pos;
    auto val = tok_.data;
    expect(token::STRING);
    return expr_string::make(loc, val);
}

auto parser::parse_expr_animation() -> expr::ptr
{
    auto loc = tok_.pos;
    expect(token::MOD);

    if (!check(token::NAME))
        error(std::format("expected animation identifier, got '{}'", tok_.to_string()));

    auto val = tok_.data;
    advance();

    // %tree::name
    if (arc_ && match(token::DOUBLECOLON))
    {
        if (!check(token::NAME))
            error(std::format("expected animation identifier, got '{}'", tok_.to_string()));

        auto val2 = tok_.data;
        advance();
        return expr_animation::make(loc, val, val2);
    }

    return expr_animation::make(loc, "", val);
}

auto parser::parse_switch(stmt_switch const& stm) const -> void
{
    auto body = stmt_list::make(stm.body->block->loc());
    auto curr = stmt::ptr{ nullptr };
    auto const num = stm.body->block->list.size();

    for (auto i = 0u; i < num; i++)
    {
        if (auto& entry = stm.body->block->list[0]; entry->is<stmt_case>() || entry->is<stmt_default>())
        {
            if (curr != nullptr)
            {
                body->list.push_back(std::move(curr));
            }

            curr = std::move(stm.body->block->list[0]);
            stm.body->block->list.erase(stm.body->block->list.begin());
        }
        else
        {
            if (curr != nullptr)
            {
                if (curr->is<stmt_case>())
                {
                    curr->as<stmt_case>().body->list.push_back(std::move(entry));
                    stm.body->block->list.erase(stm.body->block->list.begin());
                }
                else
                {
                    curr->as<stmt_default>().body->list.push_back(std::move(entry));
                    stm.body->block->list.erase(stm.body->block->list.begin());
                }
            }
            else
            {
                error(entry->loc(), "missing case statement");
            }
        }
    }

    if (curr != nullptr)
    {
        body->list.push_back(std::move(curr));
    }

    stm.body->block = std::move(body);
}

auto parser::parse_assign_op() -> expr_assign::op
{
    auto const kind = tok_.type;
    advance();

    switch (kind)
    {
        case token::ASSIGN: return expr_assign::op::eq;
        case token::BITOREQ: return expr_assign::op::bwor;
        case token::BITANDEQ: return expr_assign::op::bwand;
        case token::BITEXOREQ: return expr_assign::op::bwexor;
        case token::SHLEQ: return expr_assign::op::shl;
        case token::SHREQ: return expr_assign::op::shr;
        case token::PLUSEQ: return expr_assign::op::add;
        case token::MINUSEQ: return expr_assign::op::sub;
        case token::STAREQ: return expr_assign::op::mul;
        case token::DIVEQ: return expr_assign::op::div;
        case token::MODEQ: return expr_assign::op::mod;
        default:
            error("expected assignment operator");
    }
}

auto parser::is_assign_op() const -> bool
{
    switch (tok_.type)
    {
        case token::ASSIGN:
        case token::BITOREQ:
        case token::BITANDEQ:
        case token::BITEXOREQ:
        case token::SHLEQ:
        case token::SHREQ:
        case token::PLUSEQ:
        case token::MINUSEQ:
        case token::STAREQ:
        case token::DIVEQ:
        case token::MODEQ:
            return true;
        default:
            return false;
    }
}

auto parser::is_call_start() -> bool
{
    switch (tok_.type)
    {
        case token::THREAD:
        case token::CHILDTHREAD:
        case token::CALL:
            return true;
        case token::NAME:
            return peek().type == token::LPAREN || peek().type == token::DOUBLECOLON;
        case token::PATH:
            return peek().type == token::DOUBLECOLON;
        case token::LBRACKET:
            return peek().type == token::LBRACKET;
        default:
            return false;
    }
}

auto parser::is_lvalue(expr const& exp) const -> bool
{
    if (exp.is<expr_identifier>())
        return true;

    if (exp.is<expr_field>())
        return true;

    if (exp.is<expr_array>())
        return is_no_call_chain(exp);

    return false;
}

auto parser::is_no_call_chain(expr const& exp) const -> bool
{
    if (exp.is<expr_call>() || exp.is<expr_method>())
        return false;

    if (exp.is<expr_array>())
        return is_no_call_chain(*exp.as<expr_array>().obj);

    if (exp.is<expr_field>())
        return is_no_call_chain(*exp.as<expr_field>().obj);

    return true;
}

auto parser::is_call_or_method(expr const& exp) const -> bool
{
    return exp.is<expr_call>() || exp.is<expr_method>();
}

auto parser::check(const token::kind kind) const -> bool
{
    return tok_.type == kind;
}

auto parser::match(const token::kind kind) -> bool
{
    if (tok_.type == kind)
    {
        advance();
        return true;
    }

    return false;
}

auto parser::expect(const token::kind kind) -> token
{
    if (tok_.type != kind)
    {
        error(tok_.pos, std::format("expected '{}', got '{}'", token::name(kind), tok_.to_string()));
    }

    return advance();
}

auto parser::peek(usize n) -> token&
{
    while (ahead_.size() <= n)
        ahead_.push_back(read_token());

    return ahead_[n];
}

auto parser::advance() -> token
{
    auto prev = std::move(tok_);

    if (ahead_.empty())
    {
        tok_ = read_token();
    }
    else
    {
        tok_ = std::move(ahead_.front());
        ahead_.pop_front();
    }

    return prev;
}

auto parser::read_token() -> token
{
    auto tok = ppr_.process();

    if (tok.type != token::NAME)
        return tok;

    tok.data = make_token(tok.data);
    tok.type = keyword_of(env_->syntax, tok.data);

    return tok;
}

auto parser::report(location const& loc, std::string const& msg) const -> void
{
    auto const* site = ppr_.expansion();
    diag_->error(loc, msg, site != nullptr ? *site : location{});
}

auto parser::error(location const& loc, std::string const& msg) const -> void
{
    report(loc, msg);
    throw bail{};
}

auto parser::error(std::string const& msg) const -> void
{
    error(tok_.pos, msg);
}

auto parser::ban_header(location const& loc) const -> void
{
    if (ppr_.in_header())
        report(loc, "not allowed inside a gsh file");
}

// The old Infinity Ward lexer refused a block opened inside another. A header spliced
// into a block has a lexer of its own, so only here can that be told. The Treyarch
// lexer never checked, and neither does this.
auto parser::open_dev(location const& loc) -> void
{
    if (indev_ && !arc_)
        report(loc, "cannot recurse devblock ('/#')");

    indev_ = true;
}

// 'name( ... ) {' at the start of a line, or one of the words only a declaration
// starts with. Statements never look like this, so wherever it shows up a function
// begins, whatever the braces left open above it say.
auto parser::at_function() -> bool
{
    switch (tok_.type)
    {
        case token::FUNCTION:
        case token::AUTOEXEC:
        case token::CODECALL:
        case token::PRIVATE:
            return true;
        case token::NAME:
            break;
        default:
            return false;
    }

    if (tok_.space != spacing::null || peek().type != token::LPAREN)
        return false;

    // ponytail: a parameter list longer than this is not recognised, and recovery
    // falls back to skipping. Nothing in the corpus comes close.
    auto depth = 1u;

    for (auto i = 1u; i < 64; i++)
    {
        switch (peek(i).type)
        {
            case token::LPAREN:
                depth++;
                break;
            case token::RPAREN:
                if (--depth == 0)
                    return peek(i + 1).type == token::LBRACE;
                break;
            case token::EOS:
            case token::LBRACE:
            case token::RBRACE:
            case token::SEMICOLON:
                return false;
            default:
                break;
        }
    }

    return false;
}

// where parsing can pick up again after an error outside any function
auto parser::at_decl_start() -> bool
{
    switch (tok_.type)
    {
        case token::INCLUDE:
        case token::USING:
        case token::INLINE:
        case token::INSERT:
        case token::USINGTREE:
        case token::NAMESPACE:
        case token::PRECACHE:
        case token::CLASS:
            return true;
        default:
            return at_function();
    }
}

// After an error in a statement: skips to where the next one can start. False when
// that is not in this list any more, and the error has to go on to whoever holds
// the block: a new declaration began, or a dev block met the '}' of the function.
auto parser::sync_stmt(token::kind close) -> bool
{
    auto depth = 0u;

    while (!check(token::EOS))
    {
        if (at_decl_start())
            return false;

        if (depth == 0)
        {
            if (check(close))
                return true;

            if (check(token::RBRACE))
                return false;

            if (check(token::SEMICOLON))
            {
                advance();
                return true;
            }
        }

        if (check(token::LBRACE))
        {
            depth++;
        }
        else if (check(token::RBRACE) && --depth == 0)
        {
            advance();
            return true;
        }

        advance();
    }

    return true;
}

} // namespace xsk::gsc
