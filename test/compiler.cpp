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

// The T7 rules below were read off shipped bytecode next to its original source, one
// pattern at a time. Each case pins one of them on the compiler's own output, where
// names are still text: hashing only happens in the assembler.

using lines = std::vector<std::string>;

// one function as 'OP_Name operand operand', labels left as the compiler numbers them
auto listing(arc::function const& func) -> lines
{
    auto out = lines{};

    for (auto const& inst : func.instructions)
    {
        auto line = ctx<arc::t7::context>()->opcode_name(inst->opcode);

        for (auto const& entry : inst->data)
            line += " " + entry;

        out.push_back(std::move(line));
    }

    return out;
}

auto compile(std::string_view src, arc::t7::context* c = ctx<arc::t7::context>()) -> arc::assembly::ptr
{
    auto data = std::vector<u8>{ src.begin(), src.end() };
    return c->compiler().compile("scripts/shared/demo.gsc", data);
}

auto find(arc::assembly const& data, std::string_view space, std::string_view name) -> arc::function const&
{
    for (auto const& func : data.functions)
    {
        if (func->space == space && func->name == name)
            return *func;
    }

    FAIL("no function " << space << "::" << name);
    return *data.functions.front();
}

} // anonymous namespace

// Stock bytecode of every IW engine has no operator left between two constants and no
// vector built from three of them. Original source keeps its numbers in named constants,
// so folding has to see through those and through parentheses.

TEST_CASE("compiler: gsc folds constant arithmetic", "[compiler][gsc]")
{
    auto* c = ctx<gsc::iw5_pc::context>();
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

    auto data = std::vector<u8>{ src.begin(), src.end() };
    auto const out = c->compiler().compile("maps/demo", data);
    auto code = lines{};

    for (auto const& inst : out->functions.at(0)->instructions)
    {
        auto line = c->opcode_name(inst->opcode);

        for (auto const& entry : inst->data)
            line += " " + entry;

        code.push_back(std::move(line));
    }

    auto const has = [&](std::string_view line) { return std::find(code.begin(), code.end(), line) != code.end(); };

    REQUIRE(has("OP_GetInteger 1000000"));
    REQUIRE(has("OP_GetByte 64"));
    // dividing two integers gives a float, also when it divides evenly
    REQUIRE(has("OP_GetFloat 0.46153846"));
    REQUIRE(has("OP_GetFloat 360.0"));
    REQUIRE(has("OP_GetVector 30 15 12000"));
    REQUIRE(has("OP_GetVector 64 0 0"));
    REQUIRE(has("OP_GetNegByte 20"));
    // the one operator that has a variable on a side is the one that is left
    REQUIRE(std::count(code.begin(), code.end(), "OP_multiply") == 1);
    REQUIRE(std::count(code.begin(), code.end(), "OP_divide") == 0);
    REQUIRE(std::count(code.begin(), code.end(), "OP_vector") == 0);
}

// A local lives in a stack slot that later code addresses by its distance from the top, so
// every way into an instruction has to arrive with the same locals in the same order.
// 'break' and 'continue' leave more than one block at a time and must drop what all of them
// made, not only what the innermost one did.

TEST_CASE("compiler: gsc jumps leave the same locals behind", "[compiler][gsc]")
{
    auto const walk = [](gsc::context* c, gsc::function const& func) {
        auto labels = std::unordered_map<std::string, usize>{};

        for (auto i = usize{ 0 }; i < func.instructions.size(); i++)
        {
            if (auto const it = func.labels.find(func.instructions[i]->index); it != func.labels.end())
                labels[it->second] = i;
        }

        auto seen = std::map<usize, lines>{};
        auto todo = std::vector<std::pair<usize, lines>>{ { 0, {} } };

        while (!todo.empty())
        {
            auto [i, locals] = std::move(todo.back());
            todo.pop_back();

            while (i < func.instructions.size())
            {
                auto const& inst = *func.instructions[i];
                auto const name = c->opcode_name(inst.opcode);
                CAPTURE(func.name, i, name);

                if (auto const [it, added] = seen.emplace(i, locals); !added)
                {
                    REQUIRE(it->second == locals);
                    break;
                }

                if (name == "OP_CreateLocalVariable" || name == "OP_SafeCreateVariableFieldCached" || name == "OP_SetNewLocalVariableFieldCached0" || name == "OP_EvalNewLocalArrayRefCached0")
                {
                    locals.push_back(inst.data[0]);
                }
                else if (name == "OP_RemoveLocalVariables")
                {
                    auto const count = std::stoul(inst.data[0]);
                    REQUIRE(count <= locals.size());
                    locals.resize(locals.size() - count);
                }

                if (name == "OP_End" || name == "OP_Return")
                    break;

                if (name == "OP_jump" || name == "OP_jumpback")
                {
                    i = labels.at(inst.data[0]);
                    continue;
                }

                // reads the table and jumps, only the last case runs into 'OP_endswitch' itself
                if (name == "OP_switch")
                {
                    auto const table = labels.at(inst.data[0]);
                    auto const& cases = func.instructions[table]->data;

                    for (auto const& entry : cases)
                    {
                        if (labels.contains(entry))
                            todo.emplace_back(labels.at(entry), locals);
                    }

                    if (std::find(cases.begin(), cases.end(), "default") != cases.end())
                        break;

                    i = table + 1;
                    continue;
                }

                if (name.starts_with("OP_JumpOn"))
                    todo.emplace_back(labels.at(inst.data[0]), locals);

                i++;
            }
        }
    };

    auto const src = std::string_view{ GENERATE(
        // loops: the block around the jump made locals of its own
        "main( a, c ) { for ( i = 0; i < 4; i++ ) { if ( a ) { y = i; if ( c == y ) { break; } } } print( i ); }",
        "main( a, c ) { while ( a ) { if ( a ) { y = c; if ( c == y ) { z = y; continue; } } a = c; } print( a ); }",
        "main( a, c ) { while ( true ) { x = a; if ( c ) { w = x; if ( w ) { break; } } } print( x ); }",
        "main( a, c ) { do { if ( a ) { y = c; if ( y ) { break; } } } while ( c ); print( a ); }",
        "main( a, c ) { foreach ( v in a ) { if ( v ) { y = v; if ( c == y ) { break; } } } print( a ); }",
        // a case that breaks early and then returns
        "main( a, c ) { switch ( a ) { case 1: x = 1; if ( c ) { break; } return; default: x = 2; break; } print( x ); }",
        "main( a, c ) { switch ( a ) { case 1: y = 5; x = y; if ( c ) { break; } return; default: x = 2; if ( c ) { break; } return; } print( x ); }",
        // or falls into the next one
        "main( a, c ) { switch ( a ) { case 1: y = 5; x = y; if ( c ) { break; } case 2: x = 3; break; default: x = 2; break; } print( x ); }",
        "main( a, c ) { switch ( a ) { default: x = 2; case 2: x = 3; break; } print( x ); }",
        // the local that outlives the switch is made after one that does not
        "main( a, c ) { switch ( a ) { case 1: if ( a ) { z = 1; if ( c ) { y = z; x = y; break; } } x = 4; break; default: x = 2; break; } print( x ); }",
        // a 'default' that is not the last entry and falls into the next one is no way out
        "main( a, c ) { switch ( a ) { default: x = 1; case 2: y = 2; } if ( a ) { print( a ); } else { print( c ); } }",
        // but the last entry is one, also when it runs off the end without a 'break'
        "main( a, c ) { switch ( a ) { default: x = 1; break; case 2: y = 2; x = y; } z = 3; print( x ); print( z ); }",
        // a local that is shared by both branches and one that an outer block already made
        "main( a, c ) { while ( a ) { t = c; if ( a ) { if ( t ) { p = 2; } else { p = 4; s = a; } } s = 1; } }",
        // a switch inside of a loop, with jumps out of both
        "main( a, c ) { foreach ( v in a ) { switch ( v ) { case 1: y = v; if ( c ) { q = y; continue; } x = y; if ( x == c ) { break; } continue; default: x = c; break; } print( x ); } }") };

    CAPTURE(src);

    auto const run = [&](auto* c) {
        auto data = std::vector<u8>{ src.begin(), src.end() };
        walk(c, *c->compiler().compile("maps/demo", data)->functions.at(0));
    };

    run(ctx<gsc::iw5_pc::context>());
    run(ctx<gsc::h1::context>());
}

// '/#' blocks belong to developer_script 1 and '/$' blocks to developer_script 2, which
// runs both. Each build level keeps what that value of the dvar would run.

TEST_CASE("compiler: gsc dev block levels", "[compiler][gsc][feature]")
{
    using h1_ctx = gsc::h1::context;

    auto const src = std::string_view{ R"(
main()
{
    a = 11;
/#
    b = 12;
#/
/$
    c = 13;
$/
}

/$
dev2()
{
}
$/
)" };

    auto const build = [&](gsc::build level) {
        auto c = std::make_unique<h1_ctx>(gsc::instance::server);
        c->init(level, nullptr);
        auto data = std::vector<u8>{ src.begin(), src.end() };
        auto const out = c->compiler().compile("maps/demo", data);
        auto code = lines{};

        for (auto const& func : out->functions)
        {
            code.push_back(func->name);

            for (auto const& inst : func->instructions)
            {
                auto line = c->opcode_name(inst->opcode);

                for (auto const& entry : inst->data)
                    line += " " + entry;

                code.push_back(std::move(line));
            }
        }

        return code;
    };

    auto const has = [](lines const& code, std::string_view line) { return std::find(code.begin(), code.end(), line) != code.end(); };

    SECTION("prod drops both")
    {
        auto const code = build(gsc::build::prod);
        REQUIRE(has(code, "OP_GetByte 11"));
        REQUIRE_FALSE(has(code, "OP_GetByte 12"));
        REQUIRE_FALSE(has(code, "OP_GetByte 13"));
        REQUIRE_FALSE(has(code, "dev2"));
    }

    SECTION("level 1 keeps '/#' only")
    {
        auto const code = build(gsc::build::dev);
        REQUIRE(has(code, "OP_GetByte 12"));
        REQUIRE_FALSE(has(code, "OP_GetByte 13"));
        REQUIRE_FALSE(has(code, "dev2"));
    }

    SECTION("level 2 keeps both")
    {
        auto const code = build(gsc::build::dev2);
        REQUIRE(has(code, "OP_GetByte 12"));
        REQUIRE(has(code, "OP_GetByte 13"));
        REQUIRE(has(code, "dev2"));
    }
}

// T6 has an opcode for each of these where later engines make an ordinary call, so each
// one takes exactly one expression and leaves its own opcode behind it.

TEST_CASE("compiler: t6 builtin opcodes", "[compiler][arc]")
{
    auto* c = ctx<arc::t6::pc::context>();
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

    auto data = std::vector<u8>{ src.begin(), src.end() };
    auto const out = c->compiler().compile("maps/demo.gsc", data);
    auto code = lines{};

    for (auto const& inst : out->functions.at(0)->instructions)
        code.push_back(c->opcode_name(inst->opcode));

    for (auto const* name : { "OP_GetDvar", "OP_GetDvarInt", "OP_GetDvarFloat", "OP_GetDvarVector", "OP_GetDvarColorRed", "OP_GetDvarColorGreen", "OP_GetDvarColorBlue", "OP_GetDvarColorAlpha", "OP_Abs", "OP_AnglesToUp", "OP_AnglesToRight", "OP_AnglesToForward", "OP_AngleClamp180", "OP_VectorToAngles" })
    {
        CAPTURE(name);
        REQUIRE(std::count(code.begin(), code.end(), name) == 1);
    }

    auto const two = std::string_view{ "main() { a = getdvarint( \"d\", 1 ); }" };
    data.assign(two.begin(), two.end());
    REQUIRE_THROWS_AS(c->compiler().compile("maps/demo.gsc", data), arc::comp_error);
}

TEST_CASE("compiler: t7 namespaces and imports", "[compiler][arc]")
{
    SECTION("a script without '#namespace' is named after its file")
    {
        auto const out = compile("function main() { }");

        REQUIRE(out->functions.at(0)->space == "demo");
    }

    SECTION("an unqualified call imports under the script's namespace with the unscoped flag")
    {
        auto const out = compile("#namespace foo;\nfunction main() { bar(); other::baz( 1 ); self thread bar(); x = &bar; }");

        REQUIRE(listing(find(*out, "foo", "main")) == lines{
            "OP_SafeCreateLocalVariables x 0",
            "OP_PreScriptCall",
            "OP_ScriptFunctionCall foo bar 0 34",
            "OP_DecTop",
            "OP_PreScriptCall",
            "OP_GetByte 1",
            "OP_ScriptFunctionCall other baz 1 2",
            "OP_DecTop",
            "OP_PreScriptCall",
            "OP_GetSelf",
            "OP_ScriptMethodThreadCall foo bar 0 37",
            "OP_DecTop",
            "OP_GetFunction foo bar 0 33",
            "OP_EvalLocalVariableRefCached 0",
            "OP_SetVariableField",
            "OP_End",
        });
    }

    SECTION("assert gets a devblock of its own and no namespace")
    {
        auto const out = compile("#namespace foo;\nfunction main() { assert( 1 ); }");

        REQUIRE(listing(find(*out, "foo", "main")) == lines{
            "OP_CheckClearParams",
            "OP_DevblockBegin loc_1",
            "OP_PreScriptCall",
            "OP_GetByte 1",
            "OP_ScriptFunctionCall  assert 1 50",
            "OP_DecTop",
            "OP_End",
        });
    }

    SECTION("parameter kinds and export flags")
    {
        auto const out = compile("#namespace foo;\nfunction private main( a, &b, ... ) { }\nfunction autoexec init() { }");
        auto const& main = find(*out, "foo", "main");

        REQUIRE(main.params == 3);
        REQUIRE(main.flags == 0x24);
        REQUIRE(listing(main).at(0) == "OP_SafeCreateLocalVariables a 0 b 1 vararg 2");
        REQUIRE(find(*out, "foo", "init").flags == 0x02);
    }
}

TEST_CASE("compiler: t7 expressions", "[compiler][arc]")
{
    SECTION("self and level fields have opcodes of their own")
    {
        auto const out = compile("function main() { self.a = level.b; }");

        REQUIRE(listing(*out->functions.at(0)) == lines{
            "OP_CheckClearParams",
            "OP_LevelEvalFieldVariable b",
            "OP_SelfEvalFieldVariableRef a",
            "OP_SetVariableField",
            "OP_End",
        });
    }

    SECTION("an event name is a name hash, a hash literal is djb2")
    {
        auto const out = compile("function main() { self endon( \"death\" ); x = #\"on_player_spawned\"; }");
        auto const code = listing(*out->functions.at(0));

        REQUIRE(code.at(1) == "OP_GetHash death");
        REQUIRE(code.at(4) == "OP_GetHash _id_BC12B61F");
    }

    SECTION("arithmetic on literals is folded, parenthesised literals are not")
    {
        auto const out = compile("function main( x ) { a = 15 * 1000; b = ( 240 ) * ( 240 ); c = 4000 / 1000; d = 1 << 13; e = 40000; f = -x; }");
        auto const code = listing(*out->functions.at(0));

        REQUIRE(code.at(1) == "OP_GetUnsignedShort 15000");
        REQUIRE(code.at(4) == "OP_GetByte 240");
        REQUIRE(code.at(5) == "OP_GetByte 240");
        REQUIRE(code.at(6) == "OP_Multiply");
        REQUIRE(code.at(9) == "OP_GetFloat 4.0");
        REQUIRE(code.at(12) == "OP_GetUnsignedShort 8192");
        REQUIRE(code.at(15) == "OP_GetInteger 40000");
        REQUIRE(code.at(19) == "OP_GetNegByte 1");
        REQUIRE(code.at(20) == "OP_Multiply");
    }

    SECTION("a constant vector is a unit vector, scaled when it has to be")
    {
        auto const out = compile("function main() { a = ( 0, 0, 1 ); b = ( 0, 0, 72 / 2 ); c = ( 0, 1, 1 ); d = ( 1, 2, 3 ); }");
        auto const code = listing(*out->functions.at(0));

        REQUIRE(code.at(1) == "OP_VectorConstant 2");
        REQUIRE(code.at(4) == "OP_GetFloat 36.0");
        REQUIRE(code.at(5) == "OP_VectorConstant 2");
        REQUIRE(code.at(6) == "OP_VectorScale");
        // ( 0, y, z ) is never folded by the stock compiler
        REQUIRE(code.at(12) == "OP_Vector");
        REQUIRE(code.at(18) == "OP_Vector");
    }
}

TEST_CASE("compiler: t7 statements", "[compiler][arc]")
{
    SECTION("foreach names its hidden locals after the line and reads the next key early")
    {
        auto const out = compile("function main( arr )\n{\n    foreach ( v in arr )\n    {\n    }\n}");

        REQUIRE(listing(*out->functions.at(0)) == lines{
            "OP_SafeCreateLocalVariables arr 0 v 0 __k3 0 __a3 0 __new___k3 0",
            "OP_EvalLocalVariableCached 4",
            "OP_EvalLocalVariableRefCached 1",
            "OP_SetVariableField",
            "OP_EvalLocalVariableCached 1",
            "OP_FirstArrayKey",
            "OP_EvalLocalVariableRefCached 2",
            "OP_SetVariableField",
            "OP_EvalLocalVariableCached 2",
            "OP_IsDefined",
            "OP_JumpOnFalse loc_1",
            "OP_EvalLocalVariableCached 2",
            "OP_EvalLocalVariableCached 1",
            "OP_EvalArray",
            "OP_EvalLocalVariableRefCached 3",
            "OP_SetVariableField",
            "OP_EvalLocalVariableCached 2",
            "OP_EvalLocalVariableCached 1",
            "OP_NextArrayKey",
            "OP_EvalLocalVariableRefCached 0",
            "OP_SetVariableField",
            "OP_EvalLocalVariableCached 0",
            "OP_EvalLocalVariableRefCached 2",
            "OP_SetVariableField",
            "OP_Jump loc_3",
            "OP_End",
        });
    }

    SECTION("a keyed foreach orders its frame 'key, value, next, array'")
    {
        auto const out = compile("function main( arr )\n{\n    foreach ( k, v in arr )\n    {\n    }\n}");

        REQUIRE(listing(*out->functions.at(0)).at(0) == "OP_SafeCreateLocalVariables arr 0 k 0 v 0 __new_k 0 __a3 0");
    }

    SECTION("a constant takes a frame slot and is inlined")
    {
        auto const out = compile("function main() { const limit = 6; return limit; }");

        REQUIRE(listing(*out->functions.at(0)) == lines{
            "OP_SafeCreateLocalVariables limit 0",
            "OP_GetByte 6",
            "OP_Return",
        });
    }

    SECTION("a function declared in a dev block runs as one")
    {
        auto const out = compile("/#\nfunction main( a = 1 ) { }\n#/", ctx_dev<arc::t7::context>());
        auto const code = listing(*out->functions.at(0));

        REQUIRE(code.at(0) == "OP_SafeCreateLocalVariables a 0");
        REQUIRE(code.at(1).starts_with("OP_DevblockBegin "));
        REQUIRE(code.back() == "OP_End");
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
        REQUIRE(listing(find(*out, "cbase", "__constructor")) == lines{
            "OP_CheckClearParams",
            "OP_GetZero",
            "OP_SelfEvalFieldVariableRef count",
            "OP_SetVariableField",
            "OP_End",
        });

        REQUIRE(listing(find(*out, "cbase", "bump")).at(1) == "OP_SelfEvalFieldVariableRef count");
    }

    SECTION("the missing constructor and destructor are generated and call the base")
    {
        REQUIRE(listing(find(*out, "cbase", "__destructor")) == lines{ "OP_CheckClearParams", "OP_End" });

        REQUIRE(listing(find(*out, "cchild", "__constructor")) == lines{
            "OP_CheckClearParams",
            "OP_PreScriptCall",
            "OP_ScriptFunctionCall cbase __constructor 0 2",
            "OP_DecTop",
            "OP_End",
        });
    }

    SECTION("an inherited method is called through the class that declares it")
    {
        REQUIRE(listing(find(*out, "cchild", "twice")).at(2) == "OP_ScriptFunctionCall cbase bump 0 2");
    }

    SECTION("each class gets a private autoexec function that fills its vtable, base first")
    {
        auto const& init = find(*out, "demo", "cchild");
        auto bound = lines{};

        for (auto const& line : listing(init))
        {
            if (line.starts_with("OP_GetFunction "))
                bound.push_back(line);
        }

        REQUIRE(init.flags == 0x06);
        REQUIRE(bound == lines{
            "OP_GetFunction cbase __destructor 0 1",
            "OP_GetFunction cbase bump 0 1",
            "OP_GetFunction cbase __constructor 0 1",
            "OP_GetFunction cchild __destructor 0 1",
            "OP_GetFunction cchild __constructor 0 1",
            "OP_GetFunction cchild twice 0 1",
        });
    }

    SECTION("new builds the object and runs its constructor, '->' calls through the vtable")
    {
        REQUIRE(listing(find(*out, "demo", "make")) == lines{
            "OP_SafeCreateLocalVariables o 0",
            "OP_New cchild",
            "OP_ScriptFunctionCallClass __constructor 0",
            "OP_DecTop",
            "OP_EvalLocalVariableRefCached 0",
            "OP_SetVariableField",
            "OP_PreScriptCall",
            "OP_EvalLocalVariableCached 0",
            "OP_ScriptFunctionCallClass twice 0",
            "OP_DecTop",
            "OP_End",
        });
    }

    SECTION("the whole script assembles and disassembles")
    {
        auto* c = ctx<arc::t7::context>();
        auto const bin = c->assembler().assemble(*out, "scripts/shared/demo.gsc").first;
        auto const back = c->disassembler().disassemble(std::vector<u8>{ bin.data, bin.data + bin.size });

        REQUIRE(back->functions.size() == out->functions.size());
        REQUIRE(back->name == "scripts/shared/demo.gsc");
    }
}

// What the decompiler rebuilds has to compile back into the bytecode it came from. Each
// construct here is one the bytecode does not spell out: classes and their members, a
// constant's frame slot, a function declared in a dev block, an assert in a block of its
// own, and literals the compiler would fold if their parentheses were lost.

TEST_CASE("decompiler: t7 source compiles back to the same bytecode", "[decompiler][compiler][arc]")
{
    auto* c = ctx_dev<arc::t7::context>();
    auto const name = std::string{ "scripts/shared/demo.gsc" };

    auto const build = [&](std::string_view src) {
        auto const out = compile(src, c);
        auto const bin = c->assembler().assemble(*out, name).first;
        return std::vector<u8>{ bin.data, bin.data + bin.size };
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

    auto const source = c->printer().print(*c->decompiler().decompile(*c->disassembler().disassemble(first)));
    auto const text = std::string_view{ reinterpret_cast<char const*>(source.data()), source.size() };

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

// A constant only leaves its slot in the frame, which says it came after one local and
// before the next. Source puts it ahead of the block that uses it, so that is where it
// goes back: in front of the switch or loop the next local sits in, not inside (#306).
// It never leaves a dev block though, a prod build would drop the slot with the block.

TEST_CASE("decompiler: t7 constants go back in front of the block", "[decompiler][compiler][arc]")
{
    auto* c = ctx_dev<arc::t7::context>();
    auto const name = std::string{ "scripts/shared/demo.gsc" };

    auto const build = [&](std::string_view src) {
        auto const out = compile(src, c);
        auto const bin = c->assembler().assemble(*out, name).first;
        return std::vector<u8>{ bin.data, bin.data + bin.size };
    };

    auto const first = build(R"(
function pick( n )
{
    a = n;
    const lo = 40;
    const hi = 100;

    switch ( n )
    {
        case 4:
            dist = 600;
            break;
        default:
            dist = 1200;
            break;
    }

    return randomintrange( lo, hi ) + dist;
}

function spin()
{
    const step = 5;

    while ( true )
    {
        speed = step;
        wait speed;
    }
}

function debug()
{
    /#
    level endon( "stop" );
    const limit = 3;
    timer = limit;
    #/
}
)");

    auto const source = c->printer().print(*c->decompiler().decompile(*c->disassembler().disassemble(first)));
    auto const text = std::string_view{ reinterpret_cast<char const*>(source.data()), source.size() };

    INFO(text);

    SECTION("before the switch, not in its first case")
    {
        REQUIRE(text.find("    const lo = undefined;\n    const hi = undefined;\n\n    switch ( n )\n") != std::string_view::npos);
    }

    SECTION("before the loop, not in its body")
    {
        REQUIRE(text.find("    const step = undefined;\n\n    while ( true )\n") != std::string_view::npos);
    }

    SECTION("inside the dev block it was in")
    {
        REQUIRE(text.find("/#\n    level endon( #\"stop\" );\n    const limit = undefined;\n") != std::string_view::npos);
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
    auto* c = ctx<arc::t7::context>();
    auto const name = std::string{ "scripts/shared/demo.gsc" };

    auto const decompile = [&](std::string_view text) {
        auto const data = std::vector<u8>{ text.begin(), text.end() };
        auto const out = c->parser().parse_assembly(data);
        auto const bin = c->assembler().assemble(*out, name).first;
        auto const src = c->printer().print(*c->decompiler().decompile(*c->disassembler().disassemble(bin.data, bin.size)));
        return std::string{ reinterpret_cast<char const*>(src.data()), src.size() };
    };

    SECTION("a stray break under nested ifs is not an else")
    {
        auto const text = decompile(R"(
sub:demo think 2 0
		OP_SafeCreateLocalVariables a 0 b 0
		OP_EvalLocalVariableCached 1
		OP_JumpOnFalse loc_1
		OP_EvalLocalVariableCached 0
		OP_JumpOnFalse loc_1
		OP_GetByte 1
		OP_SelfEvalFieldVariableRef done
		OP_SetVariableField
		OP_Jump loc_2
	loc_1
		OP_GetZero
		OP_SelfEvalFieldVariableRef done
		OP_SetVariableField
	loc_2
		OP_End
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
		OP_SafeCreateLocalVariables a 0 b 0
		OP_EvalLocalVariableCached 1
		OP_Switch loc_5
	loc_0
		OP_Jump loc_3
	loc_1
		OP_EvalLocalVariableCached 0
		OP_IsDefined
		OP_JumpOnFalse loc_4
		OP_EvalLocalVariableCached 0
		OP_Switch loc_22
	loc_21
		OP_Jump loc_3
	loc_22
		OP_EndSwitch 1
			case 3 loc_21
	loc_3
		OP_Jump loc_41
	loc_4
		OP_GetZero
		OP_SelfEvalFieldVariableRef done
		OP_SetVariableField
	loc_41
		OP_Jump loc_6
	loc_5
		OP_EndSwitch 2
			case 1 loc_0
			case 2 loc_1
	loc_6
		OP_End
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
		OP_SafeCreateLocalVariables a 0 b 0 c 0
	loc_0
		OP_GetByte 1
		OP_JumpOnFalse loc_6
		OP_EvalLocalVariableCached 2
		OP_JumpOnFalse loc_4
		OP_EvalLocalVariableCached 1
		OP_JumpOnFalse loc_1
		OP_Jump loc_3
		OP_Jump loc_3
	loc_1
		OP_EvalLocalVariableCached 0
		OP_Switch loc_22
	loc_21
		OP_Jump loc_3
	loc_22
		OP_EndSwitch 1
			case 3 loc_21
	loc_3
		OP_Jump loc_5
	loc_4
		OP_GetZero
		OP_SelfEvalFieldVariableRef done
		OP_SetVariableField
	loc_5
		OP_Jump loc_0
	loc_6
		OP_End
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
    auto* c = ctx<gsc::iw5_pc::context>();

    auto const build = [&](std::string_view src) {
        auto data = std::vector<u8>{ src.begin(), src.end() };
        auto const out = c->compiler().compile("maps/demo", data);
        auto const [script, stack, devmap] = c->assembler().assemble(*out);
        return std::pair{ std::vector<u8>{ script.data, script.data + script.size }, std::vector<u8>{ stack.data, stack.data + stack.size } };
    };

    auto const decompile = [&](std::pair<std::vector<u8>, std::vector<u8>> const& bin) {
        auto const src = c->printer().print(*c->decompiler().decompile(*c->disassembler().disassemble(bin.first, bin.second)));
        return std::string{ reinterpret_cast<char const*>(src.data()), src.size() };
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
