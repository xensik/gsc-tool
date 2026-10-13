// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/source_env.hpp"

namespace xsk::gsc
{

// The Treyarch rules for local variables, run over one function. Every local of a
// function sits in one frame that the first instruction creates, so a name is a
// local when anything in the function assigns to it, wherever that is.
//
// Reading a name nothing assigns to is an error, as it is to the stock compiler.
// Reading one before the first assignment that could reach it is legal and gives
// undefined; it is reported as a warning, since it is rarely what was meant.
struct frame_checker
{
private:
    source_env const* env_;
    diagnostics* diag_;
    std::unordered_set<std::string> const* constants_;
    std::unordered_set<std::string> frame_;
    std::unordered_set<std::string> assigned_;

public:
    // 'constants' are the names that stand for a value and not for a local
    frame_checker(source_env const* env, diagnostics* diag, std::unordered_set<std::string> const* constants);
    auto check(decl_function const& func) -> void;

private:
    auto collect_stmt(stmt const& stm, std::unordered_set<std::string>& out) const -> void;
    auto collect_expr(expr const& exp, std::unordered_set<std::string>& out) const -> void;
    auto walk_stmt(stmt const& stm) -> void;
    auto walk_stmt_list(stmt_list const& stm) -> void;
    auto walk_stmt_expr(expr const& exp) -> void;
    auto walk_loop(stmt const& body, stmt const* iter) -> void;
    auto store(expr const& exp) -> void;
    auto read(expr const& exp) -> void;
    auto read_arguments(expr_arguments const& args) -> void;
    auto read_local(expr_identifier const& exp, bool warn) -> void;
};

} // namespace xsk::gsc
