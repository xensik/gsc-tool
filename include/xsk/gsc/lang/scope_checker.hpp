// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/scope.hpp"
#include "xsk/gsc/lang/source_env.hpp"

namespace xsk::gsc
{

// The Infinity Ward rules for local variables, run over one function: which block a
// local lives in, and whether its slot exists where it is read. It takes the same
// steps the stock compiler takes, in the same order, and emits nothing.
//
// There are two walks, as in the compiler. The first, process_*, finds the locals
// of every block and what each block hands to the one around it. The second, walk_*,
// goes through the code in the order it would be emitted and tracks which slots
// exist at each point; this is the one that reports.
//
// ponytail: the compiler will need these same steps to number the slots. When it is
// ported they should become one piece of code, recording here what it emits there.
struct scope_checker
{
private:
    source_env const* env_;
    diagnostics* diag_;
    std::unordered_set<std::string> const* constants_;
    std::unordered_map<node const*, scope::ptr> scopes_;
    std::vector<std::string> stackframe_;
    std::vector<scope*> break_blks_;
    std::vector<scope*> continue_blks_;
    bool dev_;

public:
    // 'constants' are the names that stand for a value and not for a local. With
    // 'dev' off a dev block declares no locals, the way a production build drops it.
    scope_checker(source_env const* env, diagnostics* diag, std::unordered_set<std::string> const* constants, bool dev);
    auto check(decl_function const& func) -> void;

private:
    auto process_stmt(stmt const& stm, scope& scp) -> void;
    auto process_stmt_list(stmt_list const& stm, scope& scp) -> void;
    auto process_stmt_expr(stmt_expr const& stm, scope& scp) -> void;
    auto process_stmt_waittill(stmt_waittill const& stm, scope& scp) -> void;
    auto process_stmt_if(stmt_if const& stm, scope& scp) -> void;
    auto process_stmt_ifelse(stmt_ifelse const& stm, scope& scp) -> void;
    auto process_stmt_while(stmt const& body, scope& scp, bool const_cond) -> void;
    auto process_stmt_for(stmt_for const& stm, scope& scp) -> void;
    auto process_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void;
    auto process_stmt_switch(stmt_switch const& stm, scope& scp) -> void;
    auto process_expr(expr const& exp, scope& scp) -> void;
    auto walk_stmt(stmt const& stm, scope& scp) -> void;
    auto walk_stmt_list(stmt_list const& stm, scope& scp) -> void;
    auto walk_stmt_expr(expr const& exp, scope& scp) -> void;
    auto walk_stmt_ifelse(stmt_ifelse const& stm, scope& scp) -> void;
    auto walk_stmt_while(stmt_while const& stm, scope& scp) -> void;
    auto walk_stmt_dowhile(stmt_dowhile const& stm, scope& scp) -> void;
    auto walk_stmt_for(stmt_for const& stm, scope& scp) -> void;
    auto walk_stmt_foreach(stmt_foreach const& stm, scope& scp) -> void;
    auto walk_stmt_switch(stmt_switch const& stm, scope& scp) -> void;
    auto walk_assign(expr_assign const& exp, scope& scp) -> void;
    auto walk_ref(expr const& exp, scope& scp, bool set) -> void;
    auto walk_local_ref(expr_identifier const& exp, scope& scp, bool set) -> void;
    auto walk_arguments(expr_arguments const& args, scope& scp) -> void;
    auto walk_call(call const& exp, scope& scp) -> void;
    auto read(expr const& exp, scope& scp) -> void;
    auto create_local_vars(scope& scp) -> void;
    auto is_constant_condition(expr const& exp) const -> bool;
    auto variable_register(expr_identifier const& exp, scope& scp) -> void;
    auto variable_find(expr_identifier const& exp, scope& scp) -> scope::var*;
    auto variable_initialize(expr_identifier const& exp, scope& scp) -> void;
    auto variable_create(expr_identifier const& exp, scope& scp) -> void;
    auto variable_access(expr_identifier const& exp, scope& scp) -> void;
    auto block(node const* key) -> scope::ptr&;
};

} // namespace xsk::gsc
