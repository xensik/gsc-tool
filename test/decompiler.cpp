// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

namespace
{

// A script with one function made of a single instruction, which is all it takes to
// ask the decompiler for more than the stack holds.
template <typename Ctx>
auto one_instruction(typename fam<Ctx>::opcode opcode, std::vector<std::string> data)
{
    using fam_t = fam<Ctx>;

    auto inst = fam_t::instruction::make();
    inst->opcode = opcode;
    inst->data = std::move(data);

    auto func = fam_t::function::make();
    func->name = "test";
    func->instructions.push_back(std::move(inst));

    auto out = fam_t::assembly::make();
    out->functions.push_back(std::move(func));
    return out;
}

} // anonymous namespace

// Bytecode that pops or looks at more values than it pushed is malformed, and the
// decompiler says so with an error of its own instead of reading past the stack.

TEST_CASE("decompiler gsc: stack underflow is an error", "[decompiler][gsc]")
{
    using ctx_t = gsc::iw5_pc::context;

    SECTION("a call with more arguments than values")
    {
        auto const data = one_instruction<ctx_t>(gsc::opcode::OP_ScriptFarThreadCall, { "script", "function", "1" });
        REQUIRE_THROWS_AS(ctx<ctx_t>()->decompiler().decompile(*data), gsc::decomp_error);
    }

    SECTION("an instruction that looks at the top first")
    {
        auto const data = one_instruction<ctx_t>(gsc::opcode::OP_SafeSetWaittillVariableFieldCached, { "0" });
        REQUIRE_THROWS_AS(ctx<ctx_t>()->decompiler().decompile(*data), gsc::decomp_error);
    }
}

TEST_CASE("decompiler arc: stack underflow is an error", "[decompiler][arc]")
{
    using ctx_t = arc::t6::pc::context;

    SECTION("a return with no value")
    {
        auto const data = one_instruction<ctx_t>(arc::opcode::OP_Return, {});
        REQUIRE_THROWS_AS(ctx<ctx_t>()->decompiler().decompile(*data), arc::decomp_error);
    }

    SECTION("instructions that look at the top first")
    {
        for (auto const opcode : { arc::opcode::OP_DecTop, arc::opcode::OP_ScriptFunctionCallClass, arc::opcode::OP_ScriptThreadCallClass })
        {
            CAPTURE(ctx<ctx_t>()->opcode_name(opcode));

            auto const data = one_instruction<ctx_t>(opcode, { "function" });
            REQUIRE_THROWS_AS(ctx<ctx_t>()->decompiler().decompile(*data), arc::decomp_error);
        }
    }
}

} // namespace xsk::test
