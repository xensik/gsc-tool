// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/gsc/isa/arc/assembler.hpp"
#include "xsk/gsc/isa/arc/decompiler.hpp"
#include "xsk/gsc/isa/arc/disassembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"
#include "xsk/gsc/isa/iw/assembler.hpp"
#include "xsk/gsc/isa/iw/decompiler.hpp"
#include "xsk/gsc/isa/iw/disassembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/printer.hpp"
#include "xsk/gsc/catalog/contexts.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

namespace
{

auto bytes_of(std::string_view text) -> std::span<u8 const>
{
    return { reinterpret_cast<u8 const*>(text.data()), text.size() };
}

// the source a program prints as, without the two comment lines on top
auto source_of(std::string_view game, program const& prog) -> std::string
{
    auto const* lang = dialect::find(game);
    auto const env = source_env{ .syntax = lang->syntax, .engine = std::string{ lang->engine }, .files = nullptr };
    auto const out = printer{ &env }.print(prog);
    auto const text = std::string{ out.begin(), out.end() };

    return text.substr(text.find('\n', text.find('\n') + 1) + 1);
}

// Assembly text to bytecode, and the bytecode back to source. The decompiler sees
// what it would see of a shipped script: offsets, and labels named after them.
auto decompile_iw(std::string_view game, std::string_view system, std::string_view text) -> std::string
{
    auto const ctx = catalog::iw_context(game, system, false);
    auto const* eng = &ctx->engine();
    auto script = parse_assembly(bytes_of(text), iw::layouts);
    auto const image = iw::assembler{ eng }.assemble(script);
    auto const prog = iw::decompiler{ eng, dialect::find(game)->syntax }.decompile(iw::disassembler{ eng }.disassemble(image.script, image.stack));

    return source_of(game, *prog);
}

auto decompile_arc(std::string_view game, std::string_view system, std::string_view text) -> std::string
{
    auto const ctx = catalog::arc_context(game, system, false);
    auto const* eng = &ctx->engine();
    auto script = parse_assembly(bytes_of(text), arc::layouts);
    auto const file = arc::assembler{ eng }.assemble(script);
    auto const prog = arc::decompiler{ eng, dialect::find(game)->syntax }.decompile(arc::disassembler{ eng }.disassemble(file));

    return source_of(game, *prog);
}

} // namespace

TEST_CASE("decompiler: Infinity Ward bytecode comes back as source", "[decompiler]")
{
    SECTION("a call, a field and a string")
    {
        auto const out = decompile_iw("iw5", "pc32", R"(
sub:setup
		check_clear_params
		get_string "kind"
		get_string "door"
		call_builtin2 getentarray
		set_level_field_variable_field doors
		end
end:setup
)");

        REQUIRE(out == R"(
setup()
{
    level.doors = getentarray( "door", "kind" );
}
)");
    }

    SECTION("a parameter is a local that is there from the start")
    {
        auto const out = decompile_iw("iw5", "pc32", R"(
sub:remember
		safe_create_variable_field_cached 0
		check_clear_params
		eval_local_variable_cached0
		set_self_field_variable_field owner
		end
end:remember
)");

        REQUIRE(out == R"(
remember( var_0 )
{
    self.owner = var_0;
}
)");
    }

    SECTION("a jump back to the top with no way out is a for with no condition")
    {
        auto const out = decompile_iw("iw5", "pc32", R"(
sub:watch
		check_clear_params
		get_string "gone"
		get_self
		endon
		create_local_variable 0
	loc_a
		get_string "opened"
		get_level
		waittill
		safe_set_waittill_variable_field_cached 0
		clear_params
		eval_local_variable_object_cached 0
		clear_field_variable owner
		jump_back loc_a
		end
end:watch
)");

        REQUIRE(out == R"(
watch()
{
    self endon( "gone" );

    for (;;)
    {
        level waittill( "opened", var_0 );
        var_0.owner = undefined;
    }
}
)");
    }

    SECTION("a jump over a statement is an if")
    {
        auto const out = decompile_iw("iw5", "pc32", R"(
sub:check
		safe_create_variable_field_cached 0
		check_clear_params
		eval_local_variable_cached0
		call_builtin1 isdefined
		jump_on_false loc_a
		eval_local_variable_cached0
		set_self_field_variable_field owner
	loc_a
		end
end:check
)");

        REQUIRE(out == R"(
check( var_0 )
{
    if ( isdefined( var_0 ) )
        self.owner = var_0;
}
)");
    }
}

TEST_CASE("decompiler: Treyarch bytecode comes back as source", "[decompiler]")
{
    SECTION("t7 names its namespace, its includes and its parameters")
    {
        auto const out = decompile_arc("t7", "pc64", R"(
name scripts/test.gsc
include scripts/shared/util_shared

sub:math clamp 2 0
		safe_create_local_variables val 0 val_max 0
		eval_local_variable_cached 1
		eval_local_variable_cached 0
		greater
		jump_on_false loc_a
		eval_local_variable_cached 0
		eval_local_variable_ref_cached 1
		set_variable_field
	loc_a
		eval_local_variable_cached 1
		ret
end:math clamp 2 0
)");

        REQUIRE(out == R"(#using scripts\shared\util_shared;

#namespace math;

function clamp( val, val_max )
{
    if ( val > val_max )
        val = val_max;

    return val;
}
)");
    }

    SECTION("t6 keeps its names in the script")
    {
        auto const out = decompile_arc("t6", "pc32", R"(
name maps/mp/test.gsc
include maps/mp/_utility

sub:limit 2 0
		safe_create_local_variables value most
		eval_local_variable_cached 1
		eval_local_variable_cached 0
		greater
		jump_on_false loc_a
		eval_local_variable_cached 0
		eval_local_variable_ref_cached 1
		set_variable_field
	loc_a
		eval_local_variable_cached 1
		ret
end:limit 2 0
)");

        REQUIRE(out == R"(#include maps\mp\_utility;

limit( value, most )
{
    if ( value > most )
        value = most;

    return value;
}
)");
    }
}

} // namespace xsk::test
