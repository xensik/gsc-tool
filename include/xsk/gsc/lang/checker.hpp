// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/analysis.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/frame_checker.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/scope_checker.hpp"
#include "xsk/gsc/meta/library.hpp"

namespace xsk::gsc
{

// The rules a grammar cannot express, checked on a parsed program before it is
// compiled: what a name refers to, where a statement may appear, what can be
// assigned to. It reports like the rest of the front end and never throws, so one
// run finds every problem, and it leaves the tree as it found it.
struct checker
{
private:
    source_env const* env_;
    diagnostics* diag_;
    index* scripts_;
    builtins const* natives_;
    meta::library const* library_;
    analysis result_;
    std::vector<std::string> includes_;
    std::unordered_set<std::string> functions_;
    std::unordered_set<std::string> constants_;
    scope_checker locals_;
    frame_checker frame_;
    u32 loops_{ 0 };
    u32 switches_{ 0 };
    bool arc_;
    bool dev_;
    bool indev_{ false };
    bool animtree_{ false };
    bool method_{ false }; // the call being checked is made on something

public:
    // 'scripts' resolves includes and 'natives' tells a builtin from a script
    // function. Either can be null: names that need the missing one are then left
    // unresolved without a report. With 'dev' off what sits in a dev block is not
    // looked at, the way a production build drops it. With a 'library' a call to a
    // builtin is checked against how many arguments the engine takes, when the
    // database got that from a source that can tell.
    checker(source_env const* env, diagnostics* diag, index* scripts, builtins const* natives, bool dev, meta::library const* library = nullptr);
    auto check(program const& prog) -> analysis;

private:
    auto error(location const& loc, std::string message, std::string_view code = {}) const -> void;
    auto check_include(include const& inc) -> void;
    auto declare(program const& prog) -> void;
    auto check_decl(decl const& dec) -> void;
    auto check_function(decl_function const& func, bool member) -> void;
    auto check_stmt(stmt const& stm) -> void;
    auto check_stmt_list(stmt_list const& stm) -> void;
    auto check_stmt_expr(expr const& exp) -> void;
    auto check_stmt_waittill(stmt_waittill const& stm) -> void;
    auto check_stmt_switch(stmt_switch const& stm) -> void;
    auto check_loop(stmt const& body) -> void;
    auto check_condition(expr const& test) -> void;
    auto check_expr(expr const& exp) -> void;
    auto check_arguments(expr_arguments const& args) -> void;
    auto check_call(call const& exp) -> void;
    auto check_function_call(expr_function const& exp) -> void;
    auto builtin_kind(std::string const& name, bool method) const -> std::optional<binding::kind>;
    auto check_builtin_call(expr_function const& exp, bool method) -> void;
    auto check_reference(expr_reference const& exp) -> void;
    auto check_lvalue(expr const& exp) -> void;
    auto check_object(expr const& exp) -> void;
    auto is_object(expr const& exp) const -> bool;
    auto find_include(std::string const& name) const -> std::string const*;
};

} // namespace xsk::gsc
