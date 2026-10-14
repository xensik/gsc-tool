// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "common.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/isa/arc/assembler.hpp"
#include "xsk/gsc/isa/arc/compiler.hpp"
#include "xsk/gsc/isa/arc/decompiler.hpp"
#include "xsk/gsc/isa/arc/disassembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"
#include "xsk/gsc/isa/iw/assembler.hpp"
#include "xsk/gsc/isa/iw/compiler.hpp"
#include "xsk/gsc/isa/iw/decompiler.hpp"
#include "xsk/gsc/isa/iw/disassembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"
#include "xsk/gsc/engine/iw5_pc_context.hpp"
#include "xsk/gsc/engine/t6_context.hpp"
#include "xsk/gsc/engine/t7_context.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

namespace
{

// The T7 rules below were read off shipped bytecode next to its original source, one
// pattern at a time. Each case pins one of them on the compiler's own output, where
// names are still text: hashing only happens in the assembler.

using lines = std::vector<std::string>;

constexpr auto script_name = "scripts/shared/demo.gsc";

// Each game's own context, the way a program for that game takes it.
// ponytail: deliberate leaks. Loading an engine fills its tables, and a static with
// a destructor would trip -Wexit-time-destructors, which debug builds warn about.
auto arc_engine(dialect d) -> arc::engine const*
{
    static auto const* t6 = new t6::context{};
    static auto const* t7 = new t7::context{};

    return d == dialect::t6 ? &t6->engine() : &t7->engine();
}

auto iw5() -> iw5_pc::context const&
{
    static auto const* ctx = new iw5_pc::context{};

    return *ctx;
}

auto iw_engine() -> iw::engine const*
{
    return &iw5().engine();
}

auto iw_natives() -> builtins const*
{
    return &iw5().natives();
}

// One function as 'name operand operand'. Nothing has an offset before it is
// assembled, so a label reads 'loc_' and the place of the instruction it stands before.
// 'whole_vectors' writes the parts of a vector with no fraction as integers.
auto listing(function const& func, bool whole_vectors = false) -> lines
{
    auto out = lines{};

    for (auto const& inst : func.instructions)
    {
        auto line = std::string{ opcode_name(inst.opcode) };

        for (auto const& op : func.operands_of(inst))
        {
            if (auto const* num = std::get_if<i64>(&op); num != nullptr)
                line += std::format(" {}", *num);
            else if (auto const* flt = std::get_if<f32>(&op); flt != nullptr)
                line += " " + utils::string::float_string(*flt, whole_vectors && inst.opcode == opcode::get_vector);
            else if (auto const* str = std::get_if<std::string>(&op); str != nullptr)
                line += " " + *str;
            else if (auto const* lab = std::get_if<label>(&op); lab != nullptr)
                line += std::format(" loc_{:X}", func.labels.at(lab->id));
        }

        out.push_back(std::move(line));
    }

    return out;
}

// Parsed, checked and compiled as a Treyarch script. What any of the three reports
// comes out as an error, with the first message.
auto compile(std::string_view src, dialect d = dialect::t7) -> assembly
{
    auto u = unit{ src, d };
    auto scripts = gsc::index{ &u.env, ".gsc" };
    auto const prog = parser{ &u.env, &u.diag, u.file }.parse();

    if (u.diag.errors == 0)
        checker{ &u.env, &u.diag, &scripts, nullptr, true }.check(*prog);

    if (u.diag.errors != 0)
        throw gsc::error(u.diag.list.front().message);

    auto out = arc::compiler{ arc_engine(d), &u.env, &u.diag }.compile(*prog, script_name);

    out.name = script_name;
    return out;
}

// and as an Infinity Ward one, which has the engine's builtins to tell names apart
auto compile_iw(std::string_view src) -> assembly
{
    auto u = unit{ src, dialect::iw5 };
    auto scripts = gsc::index{ &u.env, ".gsc" };
    auto const prog = parser{ &u.env, &u.diag, u.file }.parse();
    auto names = analysis{};

    if (u.diag.errors == 0)
        names = checker{ &u.env, &u.diag, &scripts, iw_natives(), true }.check(*prog);

    if (u.diag.errors != 0)
        throw gsc::error(u.diag.list.front().message);

    return iw::compiler{ iw_engine(), &u.env, &names, &u.diag, true }.compile(*prog);
}

auto find(assembly const& data, std::string_view space, std::string_view name) -> function const&
{
    for (auto const& func : data.functions)
    {
        if (func.space == space && func.name == name)
            return func;
    }

    FAIL("no function " << space << "::" << name);
    return data.functions.front();
}

// the source a program prints as
auto source_of(dialect d, program const& prog) -> std::string
{
    auto const env = source_env{ .syntax = dialect_syntax(d), .engine = dialect_engine(d), .files = nullptr };
    auto const out = printer{ &env }.print(prog);

    return std::string{ out.begin(), out.end() };
}

} // namespace

// Stock bytecode of every IW engine has no operator left between two constants and no
// vector built from three of them. Original source keeps its numbers in named constants,
// so folding has to see through those and through parentheses.

TEST_CASE("compiler: gsc folds constant arithmetic", "[compiler][gsc]")
{
    auto const src = std::string_view{ R"(
sqr8 = 8 * 8;
ratio = 60 / 130;

main( x )
{
    a = 1000 * 1000;
    b = sqr8;
    c = ratio;
    d = 360 / 1;
    e = ( 30, 15, 1000 * 12 );
    f = ( sqr8, 0, -0 );
    g = ( 2 + 3 ) * -4;
    h = x * 2;
}
)" };

    auto const out = compile_iw(src);
    auto const code = listing(out.functions.at(0), true);

    auto const has = [&](std::string_view line) { return std::find(code.begin(), code.end(), line) != code.end(); };

    REQUIRE(has("get_integer 1000000"));
    REQUIRE(has("get_byte 64"));
    // dividing two integers gives a float, also when it divides evenly
    REQUIRE(has("get_float 0.46153846"));
    REQUIRE(has("get_float 360.0"));
    REQUIRE(has("get_vector 30 15 12000"));
    REQUIRE(has("get_vector 64 0 0"));
    REQUIRE(has("get_neg_byte 20"));
    // the one operator that has a variable on a side is the one that is left
    REQUIRE(std::count(code.begin(), code.end(), "multiply") == 1);
    REQUIRE(std::count(code.begin(), code.end(), "divide") == 0);
    REQUIRE(std::count(code.begin(), code.end(), "vector") == 0);
}

// T6 has an opcode for each of these where later engines make an ordinary call, so each
// one takes exactly one expression and leaves its own opcode behind it.

TEST_CASE("compiler: t6 builtin opcodes", "[compiler][arc]")
{
    auto const src = std::string_view{ R"(
main( x )
{
    a = getdvar( "d" );
    b = getdvarint( "d" );
    c = getdvarfloat( #"d" );
    d = getdvarvector( "d" );
    e = getdvarcolorred( "d" );
    f = getdvarcolorgreen( "d" );
    g = getdvarcolorblue( "d" );
    h = getdvarcoloralpha( "d" );
    i = abs( x );
    j = anglestoup( x );
    k = anglestoright( x );
    l = anglestoforward( x );
    m = angleclamp180( x );
    n = vectortoangles( x );
}
)" };

    auto const out = compile(src, dialect::t6);
    auto const code = listing(out.functions.at(0));

    for (auto const* name : { "get_dvar", "get_dvar_int", "get_dvar_float", "get_dvar_vector", "get_dvar_color_red", "get_dvar_color_green", "get_dvar_color_blue", "get_dvar_color_alpha", "abs", "angles_to_up", "angles_to_right", "angles_to_forward", "angle_clamp180", "vector_to_angles" })
    {
        CAPTURE(name);
        REQUIRE(std::count(code.begin(), code.end(), name) == 1);
    }

    REQUIRE_THROWS_AS(compile("main() { a = getdvarint( \"d\", 1 ); }", dialect::t6), gsc::error);
}

TEST_CASE("compiler: t7 namespaces and imports", "[compiler][arc]")
{
    SECTION("a script without '#namespace' is named after its file")
    {
        auto const out = compile("function main() { }");

        REQUIRE(out.functions.at(0).space == "demo");
    }

    SECTION("an unqualified call imports under the script's namespace with the unscoped flag")
    {
        auto const out = compile("#namespace foo;\nfunction main() { bar(); other::baz( 1 ); self thread bar(); x = &bar; }");

        REQUIRE(listing(find(out, "foo", "main")) == lines{
                                                         "safe_create_local_variables x 0",
                                                         "pre_script_call",
                                                         "script_function_call foo bar 0 34",
                                                         "dec_top",
                                                         "pre_script_call",
                                                         "get_byte 1",
                                                         "script_function_call other baz 1 2",
                                                         "dec_top",
                                                         "pre_script_call",
                                                         "get_self",
                                                         "script_method_thread_call foo bar 0 37",
                                                         "dec_top",
                                                         "get_function foo bar 0 33",
                                                         "eval_local_variable_ref_cached 0",
                                                         "set_variable_field",
                                                         "end",
                                                     });
    }

    SECTION("assert gets a devblock of its own and no namespace")
    {
        auto const out = compile("#namespace foo;\nfunction main() { assert( 1 ); }");

        REQUIRE(listing(find(out, "foo", "main")) == lines{
                                                         "check_clear_params",
                                                         "devblock_begin loc_6",
                                                         "pre_script_call",
                                                         "get_byte 1",
                                                         "script_function_call  assert 1 50",
                                                         "dec_top",
                                                         "end",
                                                     });
    }

    SECTION("parameter kinds and export flags")
    {
        auto const out = compile("#namespace foo;\nfunction private main( a, &b, ... ) { }\nfunction autoexec init() { }");
        auto const& main = find(out, "foo", "main");

        REQUIRE(main.params == 3);
        REQUIRE(main.flags == 0x24);
        REQUIRE(listing(main).at(0) == "safe_create_local_variables a 0 b 1 vararg 2");
        REQUIRE(find(out, "foo", "init").flags == 0x02);
    }
}

TEST_CASE("compiler: t7 expressions", "[compiler][arc]")
{
    SECTION("self and level fields have opcodes of their own")
    {
        auto const out = compile("function main() { self.a = level.b; }");

        REQUIRE(listing(out.functions.at(0)) == lines{
                                                    "check_clear_params",
                                                    "eval_level_field_variable b",
                                                    "eval_self_field_variable_ref a",
                                                    "set_variable_field",
                                                    "end",
                                                });
    }

    SECTION("an event name is a name hash, a hash literal is djb2")
    {
        auto const out = compile("function main() { self endon( \"death\" ); x = #\"on_player_spawned\"; }");
        auto const code = listing(out.functions.at(0));

        REQUIRE(code.at(1) == "get_hash death");
        REQUIRE(code.at(4) == "get_hash _id_BC12B61F");
    }

    SECTION("arithmetic on literals is folded, parenthesised literals are not")
    {
        auto const out = compile("function main( x ) { a = 15 * 1000; b = ( 240 ) * ( 240 ); c = 4000 / 1000; d = 1 << 13; e = 40000; f = -x; }");
        auto const code = listing(out.functions.at(0));

        REQUIRE(code.at(1) == "get_unsigned_short 15000");
        REQUIRE(code.at(4) == "get_byte 240");
        REQUIRE(code.at(5) == "get_byte 240");
        REQUIRE(code.at(6) == "multiply");
        REQUIRE(code.at(9) == "get_float 4.0");
        REQUIRE(code.at(12) == "get_unsigned_short 8192");
        REQUIRE(code.at(15) == "get_integer 40000");
        REQUIRE(code.at(19) == "get_neg_byte 1");
        REQUIRE(code.at(20) == "multiply");
    }

    SECTION("a constant vector is a unit vector, scaled when it has to be")
    {
        auto const out = compile("function main() { a = ( 0, 0, 1 ); b = ( 0, 0, 72 / 2 ); c = ( 0, 1, 1 ); d = ( 1, 2, 3 ); }");
        auto const code = listing(out.functions.at(0));

        REQUIRE(code.at(1) == "vector_constant 2");
        REQUIRE(code.at(4) == "get_float 36.0");
        REQUIRE(code.at(5) == "vector_constant 2");
        REQUIRE(code.at(6) == "vector_scale");
        // ( 0, y, z ) is never folded by the stock compiler
        REQUIRE(code.at(12) == "vector");
        REQUIRE(code.at(18) == "vector");
    }
}

TEST_CASE("compiler: t7 statements", "[compiler][arc]")
{
    SECTION("foreach names its hidden locals after the line and reads the next key early")
    {
        auto const out = compile("function main( arr )\n{\n    foreach ( v in arr )\n    {\n    }\n}");

        REQUIRE(listing(out.functions.at(0)) == lines{
                                                    "safe_create_local_variables arr 0 v 0 __k3 0 __a3 0 __new___k3 0",
                                                    "eval_local_variable_cached 4",
                                                    "eval_local_variable_ref_cached 1",
                                                    "set_variable_field",
                                                    "eval_local_variable_cached 1",
                                                    "first_array_key",
                                                    "eval_local_variable_ref_cached 2",
                                                    "set_variable_field",
                                                    "eval_local_variable_cached 2",
                                                    "is_defined",
                                                    "jump_on_false loc_19",
                                                    "eval_local_variable_cached 2",
                                                    "eval_local_variable_cached 1",
                                                    "eval_array",
                                                    "eval_local_variable_ref_cached 3",
                                                    "set_variable_field",
                                                    "eval_local_variable_cached 2",
                                                    "eval_local_variable_cached 1",
                                                    "next_array_key",
                                                    "eval_local_variable_ref_cached 0",
                                                    "set_variable_field",
                                                    "eval_local_variable_cached 0",
                                                    "eval_local_variable_ref_cached 2",
                                                    "set_variable_field",
                                                    "jump loc_8",
                                                    "end",
                                                });
    }

    SECTION("a keyed foreach orders its frame 'key, value, next, array'")
    {
        auto const out = compile("function main( arr )\n{\n    foreach ( k, v in arr )\n    {\n    }\n}");

        REQUIRE(listing(out.functions.at(0)).at(0) == "safe_create_local_variables arr 0 k 0 v 0 __new_k 0 __a3 0");
    }

    SECTION("a constant takes a frame slot and is inlined")
    {
        auto const out = compile("function main() { const limit = 6; return limit; }");

        REQUIRE(listing(out.functions.at(0)) == lines{
                                                    "safe_create_local_variables limit 0",
                                                    "get_byte 6",
                                                    "ret",
                                                });
    }

    SECTION("a function declared in a dev block runs as one")
    {
        auto const out = compile("/#\nfunction main( a = 1 ) { }\n#/");
        auto const code = listing(out.functions.at(0));

        REQUIRE(code.at(0) == "safe_create_local_variables a 0");
        REQUIRE(code.at(1).starts_with("devblock_begin "));
        REQUIRE(code.back() == "end");
    }
}

TEST_CASE("compiler: t7 classes", "[compiler][arc]")
{
    auto const out = compile(R"(
#namespace demo;

class cbase
{
    var count;

    constructor()
    {
        count = 0;
    }

    function bump()
    {
        count++;
    }
}

class cchild : cbase
{
    function twice()
    {
        bump();
        bump();
    }
}

function make()
{
    o = new cchild();
    [[ o ]]->twice();
}
)");

    SECTION("methods are exported under the class name, a member is a field of self")
    {
        REQUIRE(listing(find(out, "cbase", "__constructor")) == lines{
                                                                    "check_clear_params",
                                                                    "get_zero",
                                                                    "eval_self_field_variable_ref count",
                                                                    "set_variable_field",
                                                                    "end",
                                                                });

        REQUIRE(listing(find(out, "cbase", "bump")).at(1) == "eval_self_field_variable_ref count");
    }

    SECTION("the missing constructor and destructor are generated and call the base")
    {
        REQUIRE(listing(find(out, "cbase", "__destructor")) == lines{ "check_clear_params", "end" });

        REQUIRE(listing(find(out, "cchild", "__constructor")) == lines{
                                                                     "check_clear_params",
                                                                     "pre_script_call",
                                                                     "script_function_call cbase __constructor 0 2",
                                                                     "dec_top",
                                                                     "end",
                                                                 });
    }

    SECTION("an inherited method is called through the class that declares it")
    {
        REQUIRE(listing(find(out, "cchild", "twice")).at(2) == "script_function_call cbase bump 0 2");
    }

    SECTION("each class gets a private autoexec function that fills its vtable, base first")
    {
        auto const& init = find(out, "demo", "cchild");
        auto bound = lines{};

        for (auto const& line : listing(init))
        {
            if (line.starts_with("get_function "))
                bound.push_back(line);
        }

        REQUIRE(init.flags == 0x06);
        REQUIRE(bound == lines{
                             "get_function cbase __destructor 0 1",
                             "get_function cbase bump 0 1",
                             "get_function cbase __constructor 0 1",
                             "get_function cchild __destructor 0 1",
                             "get_function cchild __constructor 0 1",
                             "get_function cchild twice 0 1",
                         });
    }

    SECTION("new builds the object and runs its constructor, '->' calls through the vtable")
    {
        REQUIRE(listing(find(out, "demo", "make")) == lines{
                                                          "safe_create_local_variables o 0",
                                                          "new_object cchild",
                                                          "script_function_call_class __constructor 0",
                                                          "dec_top",
                                                          "eval_local_variable_ref_cached 0",
                                                          "set_variable_field",
                                                          "pre_script_call",
                                                          "eval_local_variable_cached 0",
                                                          "script_function_call_class twice 0",
                                                          "dec_top",
                                                          "end",
                                                      });
    }

    SECTION("the whole script assembles and disassembles")
    {
        auto const* eng = arc_engine(dialect::t7);
        auto script = out;
        auto const back = arc::disassembler{ eng }.disassemble(arc::assembler{ eng }.assemble(script));

        REQUIRE(back.functions.size() == out.functions.size());
        REQUIRE(back.name == script_name);
    }
}

// What the decompiler rebuilds has to compile back into the bytecode it came from. Each
// construct here is one the bytecode does not spell out: classes and their members, a
// constant's frame slot, a function declared in a dev block, an assert in a block of its
// own, and literals the compiler would fold if their parentheses were lost.

TEST_CASE("decompiler: t7 source compiles back to the same bytecode", "[decompiler][compiler][arc]")
{
    auto const* eng = arc_engine(dialect::t7);

    auto const build = [&](std::string_view src) {
        auto out = compile(src);

        return arc::assembler{ eng }.assemble(out);
    };

    auto const first = build(R"(
#namespace demo;

class cobjective
{
    var count;
    var owner;

    constructor()
    {
        count = 0;
    }

    function bump( owner )
    {
        count++;
        self.owner = owner;
        count = undefined;
    }
}

class cbreadcrumbobjective : cobjective
{
    function twice()
    {
        bump( 1 );
    }
}

function make( a, b )
{
    const limit = 6;
    o = new cbreadcrumbobjective();
    [[ o ]]->twice();
    c = "a" + ( isdefined( b ) ? b : "" );
    d = ( 240 ) * ( 240 );
    e = ( 0, 0, ( 44 ) );
    f = ~( 256 );
    /# assert( a ); #/

    for ( i = 0; 1; i++ )
    {
        if ( i > limit )
            break;
    }

    return c;
}

/#
function debug( a )
{
    /#
    if ( a )
        make( a, a );
    #/
}
#/
)");

    auto const source = source_of(dialect::t7, *arc::decompiler{ eng, dialect_syntax(dialect::t7) }.decompile(arc::disassembler{ eng }.disassemble(first)));
    auto const text = std::string_view{ source };

    INFO(text);

    SECTION("the class comes back as a class")
    {
        REQUIRE(text.find("class cobjective\n") != std::string_view::npos);
        REQUIRE(text.find("class cbreadcrumbobjective : cobjective\n") != std::string_view::npos);
        REQUIRE(text.find("    var count;\n") != std::string_view::npos);
        REQUIRE(text.find("    constructor()\n") != std::string_view::npos);
        REQUIRE(text.find("        count++;\n") != std::string_view::npos);
        // the parameter hides the member of that name, so the field keeps its 'self'
        REQUIRE(text.find("        self.owner = owner;\n") != std::string_view::npos);
        // nothing of what the compiler generates is printed
        REQUIRE(text.find("__vtable") == std::string_view::npos);
        REQUIRE(text.find("destructor") == std::string_view::npos);
        REQUIRE(text.find("cobjective::__constructor") == std::string_view::npos);
    }

    SECTION("the constant gets its declaration back")
    {
        REQUIRE(text.find("    const limit = undefined;\n") != std::string_view::npos);
    }

    SECTION("and it all compiles to the same bytes")
    {
        REQUIRE(build(text) == first);
    }
}

// Treyarch's compiler loses a break in two ways, and shipped scripts carry both (#259).
// Outside a loop or switch a break is a jump to the function end. Inside one, it lands on
// the end of a switch nested further down instead of the end of its own. Our compiler does
// not make the second mistake, so the shapes are spelled out as assembly.

TEST_CASE("decompiler: t7 breaks the original compiler misplaced", "[decompiler][arc]")
{
    auto const* eng = arc_engine(dialect::t7);

    auto const decompile = [&](std::string_view text) {
        auto out = parse_assembly({ reinterpret_cast<u8 const*>(text.data()), text.size() }, arc::layouts);

        out.name = script_name;

        auto const bin = arc::assembler{ eng }.assemble(out);

        return source_of(dialect::t7, *arc::decompiler{ eng, dialect_syntax(dialect::t7) }.decompile(arc::disassembler{ eng }.disassemble(bin)));
    };

    SECTION("a stray break under nested ifs is not an else")
    {
        auto const text = decompile(R"(
sub:demo think 2 0
		safe_create_local_variables a 0 b 0
		eval_local_variable_cached 1
		jump_on_false loc_1
		eval_local_variable_cached 0
		jump_on_false loc_1
		get_byte 1
		eval_self_field_variable_ref done
		set_variable_field
		jump loc_2
	loc_1
		get_zero
		eval_self_field_variable_ref done
		set_variable_field
	loc_2
		end
end:think
)");

        INFO(text);
        REQUIRE(text.find(R"(
    if ( a )
    {
        if ( b )
        {
            self.done = 1;
            break;
        }
    }

    self.done = 0;
}
)") != std::string::npos);
    }

    SECTION("a case that breaks to the end of a switch nested in a later case")
    {
        // 'case 1' jumps to loc_3, where the inner switch ends, and not to loc_6
        auto const text = decompile(R"(
sub:demo think 2 0
		safe_create_local_variables a 0 b 0
		eval_local_variable_cached 1
		begin_switch loc_5
	loc_0
		jump loc_3
	loc_1
		eval_local_variable_cached 0
		is_defined
		jump_on_false loc_4
		eval_local_variable_cached 0
		begin_switch loc_22
	loc_21
		jump loc_3
	loc_22
		end_switch 1
			case 3 loc_21
	loc_3
		jump loc_41
	loc_4
		get_zero
		eval_self_field_variable_ref done
		set_variable_field
	loc_41
		jump loc_6
	loc_5
		end_switch 2
			case 1 loc_0
			case 2 loc_1
	loc_6
		end
end:think
)");

        INFO(text);
        REQUIRE(text.find(R"(
    switch ( a )
    {
        case 1:
            break;
        case 2:
            if ( isdefined( b ) )
            {
                switch ( b )
                {
                    case 3:
                        break;
                }
            }
            else
                self.done = 0;

            break;
    }
}
)") != std::string::npos);
    }

    SECTION("a loop break that lands on the end of a switch in the else beside it")
    {
        // the first jump is the break: it goes to loc_3 like the one that skips the else
        auto const text = decompile(R"(
sub:demo think 3 0
		safe_create_local_variables a 0 b 0 c 0
	loc_0
		get_byte 1
		jump_on_false loc_6
		eval_local_variable_cached 2
		jump_on_false loc_4
		eval_local_variable_cached 1
		jump_on_false loc_1
		jump loc_3
		jump loc_3
	loc_1
		eval_local_variable_cached 0
		begin_switch loc_22
	loc_21
		jump loc_3
	loc_22
		end_switch 1
			case 3 loc_21
	loc_3
		jump loc_5
	loc_4
		get_zero
		eval_self_field_variable_ref done
		set_variable_field
	loc_5
		jump loc_0
	loc_6
		end
end:think
)");

        INFO(text);
        REQUIRE(text.find(R"(
    while ( true )
    {
        if ( a )
        {
            if ( b )
                break;
            else
            {
                switch ( c )
                {
                    case 3:
                        break;
                }
            }
        }
        else
            self.done = 0;
    }
}
)") != std::string::npos);
    }
}

// Two shapes the bytecode leaves open, both settled by where a jump lands. An else is
// entered by its own test alone, so nested tests that skip to one place rule it out and
// the jump before it is a statement. And an endless loop that ends on a wait or a step is
// 'for ( ;; wait t )' only when a continue lands on that statement and not on the jump back.

TEST_CASE("decompiler: gsc jumps out of nested ifs", "[decompiler][gsc]")
{
    auto const* eng = iw_engine();

    auto const build = [&](std::string_view src) {
        auto out = compile_iw(src);
        auto image = iw::assembler{ eng }.assemble(out);

        return std::pair{ std::move(image.script), std::move(image.stack) };
    };

    auto const decompile = [&](std::pair<std::vector<u8>, std::vector<u8>> const& bin) {
        return source_of(dialect::iw5, *iw::decompiler{ eng, dialect_syntax(dialect::iw5) }.decompile(iw::disassembler{ eng }.disassemble(bin.first, bin.second)));
    };

    SECTION("a continue under nested ifs is not an else")
    {
        auto const first = build(R"(
main( a, b, c )
{
    for (;;)
    {
        wait 0.05;

        if ( a )
        {
            if ( b )
            {
                if ( c )
                    break;

                continue;
            }
        }

        a = undefined;
    }
}
)");

        auto const text = decompile(first);

        INFO(text);
        REQUIRE(text.find(R"(
        if ( var_0 )
        {
            if ( var_1 )
            {
                if ( var_2 )
                    break;

                continue;
            }
        }

        var_0 = undefined;
    }
}
)") != std::string::npos);
        REQUIRE(build(text) == first);
    }

    SECTION("a continue that lands on the last statement makes it the loop's clause")
    {
        auto const first = build(R"(
main( a, b, t )
{
    for ( ;; wait t )
    {
        if ( a )
        {
            if ( b )
                continue;
        }

        a = 1;
    }

    for ( ;; b++ )
    {
        if ( a )
        {
            if ( b > 3 )
                continue;
        }

        a = 1;
    }
}
)");

        auto const text = decompile(first);

        INFO(text);
        REQUIRE(text.find("    for (;; wait( var_2 ) )\n") != std::string::npos);
        REQUIRE(text.find("    for (;; var_1++ )\n") != std::string::npos);
        REQUIRE(text.find("                continue;\n") != std::string::npos);
        REQUIRE(text.find("__asm_jmp") == std::string::npos);
        REQUIRE(build(text) == first);
    }

    SECTION("without a continue the wait stays in the body")
    {
        auto const first = build(R"(
main( a, t )
{
    for (;;)
    {
        if ( a )
            a = 0;
        else
            a = 1;

        wait t;
    }
}
)");

        auto const text = decompile(first);

        INFO(text);
        REQUIRE(text.find("    for (;;)\n") != std::string::npos);
        REQUIRE(text.find("        else\n            var_0 = 1;\n\n        wait( var_1 );\n") != std::string::npos);
        REQUIRE(build(text) == first);
    }
}

} // namespace xsk::test
