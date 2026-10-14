// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/preprocessor.hpp"

namespace xsk::gsc
{

// Hand-written recursive descent over the preprocessed token stream, one parse_*
// method per grammar rule and one token of lookahead, more only to tell a function
// declaration from a statement after an error. One parser reads one file, for
// any dialect. It never throws: an error is reported, the statement or declaration
// it is in is dropped, and parsing goes on from the next one.
struct parser
{
private:
    // Unwinds to the nearest recovery point once an error has been reported. It never
    // leaves this class.
    struct bail
    {
    };

    source_env const* env_;
    diagnostics* diag_;
    preprocessor ppr_;
    token tok_;
    std::deque<token> ahead_;
    bool arc_;
    bool indev_{ false };
    u32 index_{ 0 };

public:
    parser(source_env const* env, diagnostics* diag, u32 file);

    // Never null. When errors were reported the program holds what could be read.
    auto parse() -> program::ptr;

    // what the preprocessor saw along the way: skipped ranges, macros
    auto ppr() const -> preprocessor const& { return ppr_; }

private:
    auto parse_program() -> program::ptr;
    auto parse_include_or_using() -> include::ptr;
    auto parse_inline_or_insert() -> void;
    auto parse_declaration() -> decl::ptr;
    auto parse_decl_namespace() -> decl::ptr;
    auto parse_decl_precache() -> decl::ptr;
    auto parse_decl_usingtree() -> decl::ptr;
    auto parse_decl_constant() -> decl::ptr;
    auto parse_decl_function() -> decl::ptr;
    auto parse_decl_variable() -> decl::ptr;
    auto parse_decl_class() -> decl::ptr;
    auto parse_stmt() -> stmt::ptr;
    auto parse_stmt_or_dev() -> stmt::ptr;
    auto parse_stmt_or_dev_list() -> stmt_list::ptr;
    auto parse_stmt_list() -> stmt_list::ptr;
    auto parse_stmt_comp() -> stmt_comp::ptr;
    auto parse_stmt_dev() -> stmt::ptr;
    auto parse_stmt_expr() -> stmt_expr::ptr;
    auto parse_stmt_for_expr() -> stmt::ptr;
    auto parse_stmt_call_or_assign() -> stmt::ptr;
    auto parse_stmt_const() -> stmt::ptr;
    auto parse_stmt_endon(expr::ptr obj) -> stmt::ptr;
    auto parse_stmt_notify(expr::ptr obj) -> stmt::ptr;
    auto parse_stmt_wait() -> stmt::ptr;
    auto parse_stmt_waitrealtime() -> stmt::ptr;
    auto parse_stmt_waittill(expr::ptr obj) -> stmt::ptr;
    auto parse_stmt_waittillmatch(expr::ptr obj) -> stmt::ptr;
    auto parse_stmt_waittillframeend() -> stmt::ptr;
    auto parse_stmt_waitframe() -> stmt::ptr;
    auto parse_stmt_if() -> stmt::ptr;
    auto parse_stmt_while() -> stmt::ptr;
    auto parse_stmt_dowhile() -> stmt::ptr;
    auto parse_stmt_for() -> stmt::ptr;
    auto parse_stmt_foreach() -> stmt::ptr;
    auto parse_stmt_switch() -> stmt::ptr;
    auto parse_stmt_case() -> stmt::ptr;
    auto parse_stmt_default() -> stmt::ptr;
    auto parse_stmt_break() -> stmt::ptr;
    auto parse_stmt_continue() -> stmt::ptr;
    auto parse_stmt_return() -> stmt::ptr;
    auto parse_stmt_breakpoint() -> stmt::ptr;
    auto parse_stmt_prof_begin() -> stmt::ptr;
    auto parse_stmt_prof_end() -> stmt::ptr;
    auto parse_stmt_assert() -> stmt::ptr;
    auto parse_stmt_assertex() -> stmt::ptr;
    auto parse_stmt_assertmsg() -> stmt::ptr;
    auto parse_expr() -> expr::ptr;
    auto parse_expr_ternary() -> expr::ptr;
    auto parse_expr_or() -> expr::ptr;
    auto parse_expr_and() -> expr::ptr;
    auto parse_expr_bw_or() -> expr::ptr;
    auto parse_expr_bw_xor() -> expr::ptr;
    auto parse_expr_bw_and() -> expr::ptr;
    auto parse_expr_equality() -> expr::ptr;
    auto parse_expr_relational() -> expr::ptr;
    auto parse_expr_shift() -> expr::ptr;
    auto parse_expr_additive() -> expr::ptr;
    auto parse_expr_multiplicative() -> expr::ptr;
    auto parse_expr_unary() -> expr::ptr;
    auto parse_expr_primary() -> expr::ptr;
    auto parse_expr_object() -> expr::ptr;
    auto parse_expr_postfix(expr::ptr base) -> expr::ptr;
    auto parse_expr_call(call::mode mode) -> call::ptr;
    auto parse_expr_function(call::mode mode) -> call::ptr;
    auto parse_expr_pointer(call::mode mode) -> call::ptr;
    auto parse_expr_arguments() -> expr_arguments::ptr;
    auto parse_expr_arguments_no_empty() -> expr_arguments::ptr;
    auto parse_expr_arguments_waittill() -> expr_arguments::ptr;
    auto parse_expr_parameters() -> expr_parameters::ptr;
    auto parse_expr_add_array() -> expr::ptr;
    auto parse_expr_reference() -> expr::ptr;
    auto parse_expr_isdefined() -> expr::ptr;
    auto parse_expr_istrue() -> expr::ptr;
    auto parse_expr_abs() -> expr::ptr;
    auto parse_expr_gettime() -> expr::ptr;
    auto parse_expr_getdvar() -> expr::ptr;
    auto parse_expr_getdvarint() -> expr::ptr;
    auto parse_expr_getdvarfloat() -> expr::ptr;
    auto parse_expr_getdvarvector() -> expr::ptr;
    auto parse_expr_getdvarcolorred() -> expr::ptr;
    auto parse_expr_getdvarcolorgreen() -> expr::ptr;
    auto parse_expr_getdvarcolorblue() -> expr::ptr;
    auto parse_expr_getdvarcoloralpha() -> expr::ptr;
    auto parse_expr_getfirstarraykey() -> expr::ptr;
    auto parse_expr_getnextarraykey() -> expr::ptr;
    auto parse_expr_vectorscale() -> expr::ptr;
    auto parse_expr_anglestoup() -> expr::ptr;
    auto parse_expr_anglestoright() -> expr::ptr;
    auto parse_expr_anglestoforward() -> expr::ptr;
    auto parse_expr_angleclamp180() -> expr::ptr;
    auto parse_expr_vectortoangles() -> expr::ptr;
    auto parse_expr_paren_or_vector() -> expr::ptr;
    auto starts_operand() const -> bool;
    auto parse_expr_tuple() -> expr::ptr;
    auto parse_expr_identifier() -> expr_identifier::ptr;
    auto parse_expr_identifier_nosize() -> expr_identifier::ptr;
    auto parse_expr_path() -> expr_path::ptr;
    auto parse_expr_string() -> expr_string::ptr;
    auto parse_expr_animation() -> expr::ptr;
    auto parse_switch(stmt_switch const& stm) const -> void;
    auto parse_assign_op() -> expr_assign::op;
    auto is_assign_op() const -> bool;
    auto is_call_start() -> bool;
    auto is_lvalue(expr const& exp) const -> bool;
    auto is_no_call_chain(expr const& exp) const -> bool;
    auto is_call_or_method(expr const& exp) const -> bool;
    auto check(token::kind kind) const -> bool;
    auto match(token::kind kind) -> bool;
    auto expect(token::kind kind) -> token;
    auto peek(usize n = 0) -> token&;
    auto advance() -> token;
    auto read_token() -> token;
    auto report(location const& loc, std::string const& msg) const -> void;
    [[noreturn]] auto error(location const& loc, std::string const& msg) const -> void;
    [[noreturn]] auto error(std::string const& msg) const -> void;
    auto ban_header(location const& loc) const -> void;
    auto open_dev(location const& loc) -> void;
    auto at_function() -> bool;
    auto at_decl_start() -> bool;
    auto sync_stmt(token::kind close) -> bool;
};

} // namespace xsk::gsc
