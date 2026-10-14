// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/gsc/isa/arc/assembler.hpp"
#include "xsk/gsc/isa/arc/disassembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"
#include "xsk/gsc/catalog/contexts.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using namespace gsc;

namespace
{

// ponytail: deliberate leak. Loading an engine fills its tables, and a static with
// a destructor would trip -Wexit-time-destructors, which debug builds warn about.
auto engine_of(std::string_view game, std::string_view system, u8 version = 0) -> arc::engine const*
{
    static auto* loaded = new std::map<std::string, std::unique_ptr<arc::context>>{};

    auto& slot = (*loaded)[std::format("{}/{}/{}", game, system, version)];

    if (slot == nullptr)
        slot = catalog::arc_context(game, system, false, version);

    return &slot->engine();
}

auto assemble(arc::engine const* eng, std::string_view text) -> std::vector<u8>
{
    auto script = parse_assembly({ reinterpret_cast<u8 const*>(text.data()), text.size() }, arc::layouts);

    return arc::assembler{ eng }.assemble(script);
}

// text to a script file and back to text, without the two comment lines on top
auto roundtrip(arc::engine const* eng, std::string_view text) -> std::string
{
    auto const file = assemble(eng, text);
    auto const script = arc::disassembler{ eng }.disassemble(file);
    auto const out = print_assembly(script, arc::layouts, "TEST");

    return out.substr(out.find('\n', out.find('\n') + 1) + 1);
}

// a little endian number out of a file
auto word(std::vector<u8> const& file, usize pos, usize bytes = 4) -> u32
{
    auto out = u32{ 0 };

    for (auto i = usize{ 0 }; i < bytes; i++)
        out |= u32{ file[pos + i] } << (8 * i);

    return out;
}

// one instruction of every kind the engine that keeps its names in the pool has
constexpr auto sample_t6 = R"(
name maps/mp/test.gsc
include maps/mp/_utility
include common_scripts/utility

sub:main 2 0
		safe_create_local_variables a b
		get_byte 5
		get_neg_byte 1
		get_unsigned_short 300
		get_integer -123456
		get_integer "tree" -1
		get_float 1.5
		get_vector 1 2.5 -3
		get_string "hello world"
		get_istring "LOC"
		get_animation "tree" "anim"
		get_hash _id_0BADF00D
		eval_local_variable_cached 1
		eval_field_variable some_field
		get_function "" helper 0 0
		script_function_call "" helper 0 0
		call_builtin "" print 1 0
		script_method_thread_call maps/mp/_utility func 2 0
		script_function_call_pointer 1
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
end:main 2 0

sub:helper
		end
end:helper
)";

// and of every kind the engine that hashes them has
constexpr auto sample_t7 = R"(
name scripts/test.gsc
include scripts/shared/util_shared

sub:_id_000000A1 _id_000000B1 1 0
		safe_create_local_variables _id_000000C1 0 _id_000000C2 1
		get_byte 5
		get_unsigned_short 300
		get_integer -123456
		get_integer "tree" -1
		get_float 1.5
		get_vector 1 2.5 -3
		get_string "hello world"
		get_string "__devstr__"
		get_animation "tree" "anim"
		get_hash _id_0BADF00D
		eval_local_variable_cached 1
		eval_field_variable _id_000000D1
		eval_level_field_variable _id_000000D2
		get_function _id_000000A1 _id_000000B2 0 0
		script_function_call _id_000000A1 _id_000000B2 0 0
		call_builtin_method _id_000000A2 _id_000000B3 2 4
		script_function_call_class _id_000000E1 2
		script_thread_call_pointer 1
	loc_a
		jump_on_false loc_b
		jump loc_a
	loc_b
		devblock_begin loc_c
		begin_switch loc_t
	loc_c
		get_zero
	loc_t
		end_switch 3
			case 7 loc_c
			case "str" loc_c
			default loc_c
		end
end:_id_000000A1 _id_000000B1 1 0

sub:_id_000000A1 _id_000000B2 0 2
		end
end:_id_000000A1 _id_000000B2 0 2
)";

} // namespace

TEST_CASE("arc assembly: text goes to a script file and comes back the same", "[ir][assembler]")
{
    struct target
    {
        char const* game;
        char const* system;
        u8 version;
        char const* text;
    };

    auto const [game, system, version, text] = GENERATE(target{ "t6", "pc32", 0, sample_t6 }, target{ "t6", "ps3", 0, sample_t6 }, target{ "t7", "pc64", 0, sample_t7 });
    auto const* eng = engine_of(game, system, version);

    CAPTURE(game, system);

    // the first trip names the labels after their offsets, the second has to agree
    auto const once = roundtrip(eng, text);
    auto const twice = roundtrip(eng, once);

    REQUIRE(once == twice);
    REQUIRE(assemble(eng, text) == assemble(eng, once));

    SECTION("every line survives, the labels aside")
    {
        auto const lines = utils::string::clean_buffer_lines(reinterpret_cast<u8 const*>(text), std::strlen(text));

        for (auto line : lines)
        {
            line.erase(0, line.find_first_not_of(" \t"));

            if (line.empty() || line.find("loc_") != std::string::npos)
                continue;

            INFO(line);
            REQUIRE(once.find(line) != std::string::npos);
        }
    }
}

TEST_CASE("arc assembly: the older t7 bytecode has one byte opcodes", "[ir][assembler][feature]")
{
    auto const text = "name a\n\nsub:_id_000000A1 _id_000000B1 0 0\n\t\tget_byte 5\n\t\tend\nend:_id_000000A1 _id_000000B1 0 0\n";
    auto const old = assemble(engine_of("t7", "pc64", 0x1B), text);
    auto const now = assemble(engine_of("t7", "pc64"), text);

    REQUIRE(old[7] == 0x1B);
    REQUIRE(now[7] == 0x1C);

    // the code starts at the same place, on an 8 byte boundary behind a word of
    // padding, and takes a byte less per opcode
    auto const at = ((word(old, 20) + 7) & ~7u) + 8;

    REQUIRE(word(now, 20) == word(old, 20));
    REQUIRE(old[at] == engine_of("t7", "pc64", 0x1B)->opcode_id(opcode::get_byte));
    REQUIRE(old[at + 1] == 5);
    REQUIRE(word(now, at, 2) == engine_of("t7", "pc64")->opcode_id(opcode::get_byte));
    REQUIRE(now[at + 2] == 5);

    // an engine reads its own version and refuses the other
    REQUIRE(roundtrip(engine_of("t7", "pc64", 0x1B), text).find("get_byte 5") != std::string::npos);
    REQUIRE_THROWS_AS(arc::disassembler{ engine_of("t7", "pc64") }.disassemble(old), gsc::error);
}

TEST_CASE("arc assembly: bytes on the wire", "[ir][assembler]")
{
    auto const* eng = engine_of("t6", "pc32");

    SECTION("the file opens with its header, then the strings, then the code")
    {
        auto const file = assemble(eng, "name a\n\nsub:main\n\t\tget_byte 5\n\t\tend\nend:main\n");

        REQUIRE(std::string{ file.begin(), file.begin() + 8 } == std::string{ "\x80GSC\r\n\x00\x06", 8 });
        // the name of the script and of its function, behind the 64 bytes of header
        REQUIRE(std::string{ file.begin() + 64, file.begin() + 71 } == std::string{ "a\0main\0", 7 });
        // no includes, so their table and the code start where the strings end
        REQUIRE(word(file, 12) == 71);
        REQUIRE(word(file, 20) == 71);
        // a function sits on a 4 byte boundary, behind a word of padding
        REQUIRE(file[76] == eng->opcode_id(opcode::get_byte));
        REQUIRE(file[77] == 5);
        REQUIRE(file[78] == eng->opcode_id(opcode::end));
        // its export: checksum, offset, name
        REQUIRE(word(file, 24 + 4) == 79);
        REQUIRE(word(file, 79 + 4) == 76);
        REQUIRE(word(file, 79 + 8, 2) == 66);
    }

    SECTION("an operand sits on a multiple of its size, counted from the start of the file")
    {
        auto const file = assemble(eng, "name a\n\nsub:main\n\t\tget_zero\n\t\tget_integer 7\n\t\tend\nend:main\n");

        // get_zero at 76, the opcode of get_integer at 77, its operand at 80
        REQUIRE(file[77] == eng->opcode_id(opcode::get_integer));
        REQUIRE(word(file, 80) == 7);
        REQUIRE(file[84] == eng->opcode_id(opcode::end));
    }

    SECTION("a string leaves its operand empty, and a table says where it goes")
    {
        auto const file = assemble(eng, "name a\n\nsub:main\n\t\tget_string \"hi\"\n\t\tend\nend:main\n");
        auto const table = word(file, 24);

        // "a", "main", "hi": the function moves down to 80, and the operand is at 82
        REQUIRE(file[80] == eng->opcode_id(opcode::get_string));
        REQUIRE(word(file, 82, 2) == 0);
        // one entry: the offset of the text, how many operands, and where they are
        REQUIRE(word(file, 50, 2) == 1);
        REQUIRE(word(file, table, 2) == 71);
        REQUIRE(file[table + 2] == 1);
        REQUIRE(word(file, table + 4) == 82);
    }

    SECTION("a developer map is little endian and counts from the start of the file")
    {
        auto const text = std::string_view{ "name a\n\nsub:main\n\t\tend\nend:main\n" };
        auto script = parse_assembly({ reinterpret_cast<u8 const*>(text.data()), text.size() }, arc::layouts);
        auto map = devmap{};

        script.functions[0].instructions[0].pos = { .line = 7, .column = 2 };
        arc::assembler{ engine_of("t6", "ps3") }.assemble(script, &map);

        // the function is at 76, so its one opcode ends at 77
        REQUIRE(map.data == std::vector<u8>{ 1, 0, 0, 0, 77, 0, 0, 0, 7, 0, 2, 0 });
    }

    SECTION("a jump is patched once its target is known")
    {
        auto const file = assemble(eng, "name a\n\nsub:main\n\t\tjump loc_end\n\t\tget_byte 7\n\tloc_end\n\t\tend\nend:main\n");

        // jump at 76, its offset at 78, counted from 80 to 82
        REQUIRE(word(file, 78, 2) == 2);
        REQUIRE(file[80] == eng->opcode_id(opcode::get_byte));
        REQUIRE(file[82] == eng->opcode_id(opcode::end));
    }
}

TEST_CASE("arc assembly: what cannot be read or written says why", "[ir][assembler]")
{
    auto const* eng = engine_of("t6", "pc32");

    for (auto const* text : {
             "name a\n\nsub:main\n\t\tno_such_opcode\nend:main\n",
             "name a\n\nsub:main\n\t\tget_byte\nend:main\n",
             "name a\n\nsub:main\n\t\tjump loc_nowhere\nend:main\n",
             "name a\n\nsub:main\n\t\tget_function helper\nend:main\n",
             "name a\n\nsub:main 1\n\t\tend\nend:main\n",
             "name a b\n",
             // t7 only
             "name a\n\nsub:main\n\t\tnew_object thing\nend:main\n",
         })
    {
        INFO(text);
        REQUIRE_THROWS_AS(assemble(eng, text), gsc::error);
    }

    auto file = assemble(eng, "name a\n\nsub:main\n\t\tend\nend:main\n");

    file[7] = 0x07;
    REQUIRE_THROWS_AS(arc::disassembler{ eng }.disassemble(file), gsc::error);
}

} // namespace xsk::test
