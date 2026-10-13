// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

TEST_CASE("ast: one node set for every dialect", "[ast]")
{
    auto const loc = location{};

    SECTION("a node only Infinity Ward scripts have")
    {
        auto const node = expr_istrue::make(loc, expr_true::make(loc));
        REQUIRE(node->kind() == node::expr_istrue);
        REQUIRE(node->value->is<expr_true>());
    }

    SECTION("a node only Treyarch scripts have")
    {
        auto const node = expr_vectorscale::make(loc, expr_self::make(loc), expr_integer::make(loc, "2"));
        REQUIRE(node->kind() == node::expr_vectorscale);
        REQUIRE(node->arg2->as<expr_integer>().value == "2");
    }

    SECTION("is and as go by the kind")
    {
        expr::ptr node = expr_integer::make(loc, "7");
        REQUIRE(node->is<expr_integer>());
        REQUIRE_FALSE(node->is<expr_float>());
        REQUIRE(node->as<expr_integer>().value == "7");
    }
}

TEST_CASE("ast: nodes the dialects shared under one name", "[ast]")
{
    auto const loc = location{};

    SECTION("a function carries a namespace and flags, both empty for Infinity Ward")
    {
        auto const func = decl_function::make(loc, nullptr, expr_identifier::make(loc, "main"), expr_parameters::make(loc), stmt_comp::make(loc, stmt_list::make(loc)), export_flags::export_none);
        REQUIRE(func->space == nullptr);
        REQUIRE(func->name->value == "main");
        REQUIRE(func->flags == export_flags::export_none);
    }

    SECTION("a parameter list holds expressions: a name, a reference, a default")
    {
        auto params = expr_parameters::make(loc);
        params->list.push_back(expr_identifier::make(loc, "a"));
        params->list.push_back(expr_ellipsis::make(loc));
        REQUIRE(params->list[0]->is<expr_identifier>());
        REQUIRE(params->list[1]->is<expr_ellipsis>());
    }

    SECTION("an animation compares by tree and name")
    {
        REQUIRE(*expr_animation::make(loc, "", "run") == *expr_animation::make(loc, "", "run"));
        REQUIRE_FALSE(*expr_animation::make(loc, "generic", "run") == *expr_animation::make(loc, "", "run"));
    }

    SECTION("the strict comparisons bind like the plain ones")
    {
        auto seq = expr_binary::make(loc, expr_true::make(loc), expr_true::make(loc), expr_binary::op::seq);
        auto eq = expr_binary::make(loc, expr_true::make(loc), expr_true::make(loc), expr_binary::op::eq);
        REQUIRE(seq->precedence() == eq->precedence());
    }
}

TEST_CASE("ast: equality of expressions", "[ast]")
{
    auto const loc = location{};

    expr::ptr a = expr_identifier::make(loc, "x");
    expr::ptr b = expr_identifier::make(loc, "x");
    expr::ptr c = expr_identifier::make(loc, "y");
    expr::ptr d = expr_string::make(loc, "x");

    REQUIRE(*a == *b);
    REQUIRE_FALSE(*a == *c);
    REQUIRE_FALSE(*a == *d);
}

TEST_CASE("ast: statements a printer sets apart", "[ast]")
{
    auto const loc = location{};

    stmt::ptr loop = stmt_while::make(loc, expr_true::make(loc), stmt_empty::make(loc));
    stmt::ptr dowhile = stmt_dowhile::make(loc, expr_true::make(loc), stmt_empty::make(loc));
    stmt::ptr plain = stmt_break::make(loc);

    REQUIRE(loop->is_special_stmt(false));
    REQUIRE_FALSE(plain->is_special_stmt(true));

    // the Treyarch printer sets a do-while apart, the Infinity Ward one does not
    REQUIRE(dowhile->is_special_stmt(true));
    REQUIRE_FALSE(dowhile->is_special_stmt(false));
}

} // namespace xsk::test
