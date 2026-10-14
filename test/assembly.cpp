// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/container/gscbin.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/gsc/isa/iw/assembler.hpp"
#include "xsk/gsc/isa/iw/disassembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"
#include "xsk/gsc/catalog/contexts.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

namespace
{

// ponytail: deliberate leak. Loading an engine fills its tables, and a static with
// a destructor would trip -Wexit-time-destructors, which debug builds warn about.
auto engine_of(std::string_view game, std::string_view system) -> iw::engine const*
{
    static auto* loaded = new std::map<std::string, std::unique_ptr<iw::context>>{};

    auto& slot = (*loaded)[std::format("{}/{}", game, system)];

    if (slot == nullptr)
        slot = catalog::iw_context(game, system, false);

    return &slot->engine();
}

auto bytes_of(std::string_view text) -> std::span<u8 const>
{
    return { reinterpret_cast<u8 const*>(text.data()), text.size() };
}

auto assemble(iw::engine const* eng, std::string_view text) -> iw::image
{
    auto script = parse_assembly(bytes_of(text), iw::layouts);

    return iw::assembler{ eng }.assemble(script);
}

// text to bytecode and back to text, without the two comment lines on top
auto roundtrip(iw::engine const* eng, std::string_view text) -> std::string
{
    auto const image = assemble(eng, text);
    auto const script = iw::disassembler{ eng }.disassemble(image.script, image.stack);
    auto const out = print_assembly(script, iw::layouts, "TEST");

    return out.substr(out.find('\n', out.find('\n') + 1) + 1);
}

// one instruction of every kind the old engines have
constexpr auto sample = R"(
sub:main
		get_byte 5
		get_neg_byte 1
		get_unsigned_short 300
		get_integer -123456
		get_float 1.5
		get_vector 1 2.5 -3
		get_string "hello world"
		get_istring "LOC"
		get_anim_tree "tree"
		get_animation "tree" "anim"
		eval_local_variable_cached 3
		create_local_variable 1
		eval_field_variable "not a token"
		call_builtin1 isdefined
		call_builtin print 7
		call_builtin_method0 setmodel
		script_local_function_call helper
		script_local_thread_call helper 2
		script_far_function_call maps/_utility func
		script_far_thread_call maps/_utility func 1
	loc_a
		jump_on_false loc_b
		jump_back loc_a
		jump loc_b
	loc_b
		begin_switch loc_t
	loc_c
		get_zero
	loc_t
		end_switch 3
			case 1 loc_c
			case "str" loc_c
			default loc_c
		end
end:main

sub:helper
		end
end:helper
)";

} // namespace

TEST_CASE("opcode: every opcode has a name that leads back to it", "[ir]")
{
    for (auto i = usize{ 0 }; i < opcode_count; i++)
    {
        auto const op = static_cast<opcode>(i);

        REQUIRE_FALSE(opcode_name(op).empty());
        REQUIRE(opcode_from_name(opcode_name(op)) == op);
    }

    REQUIRE(opcode_from_name("OP_GetByte") == opcode::count);
    REQUIRE(opcode_from_name("") == opcode::count);
}

TEST_CASE("assembly: text goes to bytecode and comes back the same", "[ir][assembler]")
{
    struct target
    {
        char const* game;
        char const* system;
    };

    auto const [game, system] = GENERATE(target{ "iw5", "pc32" }, target{ "iw5", "ps3" }, target{ "iw6", "pc64" }, target{ "iw7", "pc64" }, target{ "h2", "pc64" });
    auto const* eng = engine_of(game, system);

    // the first trip names the labels after their offsets, the second has to agree
    auto const once = roundtrip(eng, sample);
    auto const twice = roundtrip(eng, once);

    REQUIRE(once == twice);

    auto const a = assemble(eng, sample);
    auto const b = assemble(eng, once);

    REQUIRE(a.script == b.script);
    REQUIRE(a.stack == b.stack);

    SECTION("every operand survives, spelled the way its layout says")
    {
        for (auto const* line : { "get_byte 5", "get_integer -123456", "get_float 1.5", "get_vector 1 2.5 -3", "get_string \"hello world\"", "get_animation \"tree\" \"anim\"", "eval_field_variable \"not a token\"", "call_builtin print 7", "script_local_thread_call helper 2", "script_far_thread_call maps/_utility func 1", "case \"str\" loc_", "default loc_", "end_switch 3" })
        {
            INFO(line);
            REQUIRE(once.find(line) != std::string::npos);
        }
    }
}

TEST_CASE("assembly: the hashed engine keeps names where the others keep ids", "[ir][assembler][feature]")
{
    auto const* eng = engine_of("iw9", "pc64");

    auto const text = R"(
sub:main
		formal_params _id_00000000000000A1 _id_00000000000000A2
		create_local_variable _id_00000000000000A3
		eval_field_variable some_field
		call_builtin print 1
		script_far_function_call "" _id_00000000000000B1
		script_far_function_call scripts/common/utility func
	loc_t
		end_switch 2
			case 4 loc_t
			case "str" loc_t
		end
end:main

sub:_id_00000000000000B1
		end
end:_id_00000000000000B1
)";

    auto const once = roundtrip(eng, text);

    REQUIRE(once == roundtrip(eng, once));
    // a name the tables do not know comes back as its hash, so that is how these are spelled
    REQUIRE(once.find("formal_params _id_00000000000000A1 _id_00000000000000A2") != std::string::npos);
    REQUIRE(once.find("create_local_variable _id_00000000000000A3") != std::string::npos);
    REQUIRE(once.find("script_far_function_call \"\" _id_00000000000000B1") != std::string::npos);
}

TEST_CASE("assembly: bytes on the wire", "[ir][assembler]")
{
    SECTION("an instruction is its opcode id and its operands")
    {
        auto const* eng = engine_of("iw5", "pc32");
        auto const image = assemble(eng, "sub:main\n\t\tget_byte 5\n\t\tend\nend:main\n");

        // one byte before the first function, then the two instructions
        REQUIRE(image.script.size() == 4);
        REQUIRE(image.script[1] == eng->opcode_id(opcode::get_byte));
        REQUIRE(image.script[2] == 5);
        REQUIRE(image.script[3] == eng->opcode_id(opcode::end));
    }

    SECTION("a string leaves room in the bytecode and goes to the stack")
    {
        auto const* eng = engine_of("iw5", "pc32");
        auto const image = assemble(eng, "sub:main\n\t\tget_string \"hi\"\nend:main\n");

        REQUIRE(image.script.size() == 4);
        REQUIRE(std::string{ image.stack.end() - 3, image.stack.end() } == std::string{ "hi\0", 3 });
    }

    SECTION("a big endian vector sits on a four byte boundary, behind its opcode repeated")
    {
        auto const* eng = engine_of("iw5", "ps3");
        auto const image = assemble(eng, "sub:main\n\t\tget_zero\n\t\tget_vector 1 0 0\nend:main\n");
        auto const id = eng->opcode_id(opcode::get_vector);

        // offset 2 holds the opcode, 3 the padding that repeats it, 4 the first float
        REQUIRE(image.script.size() == 16);
        REQUIRE(image.script[2] == id);
        REQUIRE(image.script[3] == id);
        REQUIRE(image.script[4] == 0x3F);
        REQUIRE(image.script[5] == 0x80);
    }

    SECTION("a jump is patched once its target is known, and nothing around it moves")
    {
        auto const* eng = engine_of("iw5", "pc32");
        auto const image = assemble(eng, "sub:main\n\t\tjump loc_end\n\t\tget_byte 7\n\tloc_end\n\t\tend\nend:main\n");

        // jump: opcode at 1, a 32 bit offset from 6 to 8
        REQUIRE(image.script[2] == 2);
        REQUIRE(image.script[6] == eng->opcode_id(opcode::get_byte));
        REQUIRE(image.script[7] == 7);
    }
}

TEST_CASE("assembly: a developer map says where each instruction came from", "[ir][assembler]")
{
    auto const* eng = engine_of("iw5", "pc32");
    auto script = parse_assembly(bytes_of("sub:main\n\t\tget_byte 5\n\t\tend\nend:main\n"), iw::layouts);
    auto map = devmap{};

    script.functions[0].instructions[0].pos = { .line = 3, .column = 9 };
    script.functions[0].instructions[1].pos = { .line = 4, .column = 1 };
    iw::assembler{ eng }.assemble(script, &map);

    // the count, then per instruction the offset behind its opcode, the line and the column
    REQUIRE(map.data == std::vector<u8>{ 2, 0, 0, 0, 2, 0, 0, 0, 3, 0, 9, 0, 4, 0, 0, 0, 4, 0, 1, 0 });
}

TEST_CASE("assembly: what cannot be assembled says why", "[ir][assembler]")
{
    auto const* eng = engine_of("iw5", "pc32");

    for (auto const* text : {
             "sub:main\n\t\tno_such_opcode\nend:main\n",
             "sub:main\n\t\tget_byte\nend:main\n",
             "sub:main\n\t\tget_byte 1 2\nend:main\n",
             "sub:main\n\t\tget_byte five\nend:main\n",
             "sub:main\n\t\tjump loc_nowhere\nend:main\n",
             "sub:main\n\t\tscript_local_function_call missing\nend:main\n",
             "sub:main\n\t\tcall_builtin1 not_a_builtin\nend:main\n",
             "sub:main\n\t\tend\n",
             "\t\tend\n",
             "sub:main\n\t\tend_switch 2\n\t\t\tdefault loc_a\nend:main\n",
             "sub:main\n\t\tget_integer64 1\nend:main\n",
         })
    {
        INFO(text);
        REQUIRE_THROWS_AS(assemble(eng, text), gsc::error);
    }
}

TEST_CASE("gscbin: the file is its two streams", "[container]")
{
    auto const image = iw::image{ .script = { 0x00, 0x01, 0x02, 0x03 }, .stack = { 'a', 'b', 'c', 0 } };
    auto const file = gscbin::write(image);

    SECTION("written and read back")
    {
        auto const back = gscbin::read(file);

        REQUIRE(back.script == image.script);
        REQUIRE(back.stack == image.stack);
    }

    SECTION("it opens with the name and three little endian lengths")
    {
        REQUIRE(std::string{ file.begin(), file.begin() + 4 } == std::string{ "GSC\0", 4 });
        REQUIRE(file[8] == 4);
        REQUIRE(file[12] == 4);
        REQUIRE(file.size() == 16 + file[4] + 4);
    }

    SECTION("a file cut short is refused")
    {
        auto cut = file;
        cut.pop_back();

        REQUIRE_THROWS(gscbin::read(cut));
    }
}

} // namespace xsk::test
