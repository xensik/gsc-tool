// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/file.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
#include "xsk/gsc/catalog/contexts.hpp"
#include "xsk/gsc/container/gscbin.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/ir/text.hpp"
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
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/gsc/lang/printer.hpp"
#include "xsk/version.hpp"
#include "cxxopts.hpp"

namespace fs = std::filesystem;

namespace xsk
{

enum class result : i32
{
    success = 0,
    failure = 1
};

enum class fenc
{
    _,
    source,
    assembly,
    binary,
    src_bin
};

enum class mode
{
    _,
    assemble,
    disassemble,
    compile,
    decompile,
    parse,
    check,
    rename
};

enum class game
{
    _,
    iw5,
    iw6,
    iw7,
    iw8,
    iw9,
    s1,
    s2,
    s4,
    h1,
    h2,
    t6,
    t7,
    t8,
    t9,
    jup
};

enum class mach
{
    _,
    pc,
    pc32,
    pc64,
    ps3,
    ps4,
    ps5,
    xb2,
    xb3,
    xb4,
    wiiu
};

enum class inst
{
    _,
    server,
    client
};

// what the command line asks for besides the mode, the game and the path
struct options
{
    fs::path workdir;
    std::string system;
    bool client{ false };
    bool dev{ false };
    bool dry_run{ false };
    bool zonetool{ false };
    bool t6fixup{ false };
};

template <typename T>
using table_entry = std::pair<std::string_view, T>;

// The tables are arrays searched in order: they are a handful of rows, and unlike a
// map they need no constructor before main nor a destructor after it.
template <typename T, usize N>
auto lookup(std::array<table_entry<T>, N> const& table, std::string_view name) -> std::optional<T>
{
    auto const it = std::ranges::find(table, name, &table_entry<T>::first);

    return it != table.end() ? std::optional{ it->second } : std::nullopt;
}

// the name a value goes by on the command line
template <typename T, usize N>
auto name_of(std::array<table_entry<T>, N> const& table, T value) -> std::string_view
{
    auto const it = std::ranges::find(table, value, &table_entry<T>::second);

    return it != table.end() ? it->first : std::string_view{};
}

constexpr auto gsc_exts = std::to_array<table_entry<fenc>>({
    { ".gsc", fenc::source },
    { ".csc", fenc::source },
    { ".cgsc", fenc::binary },
    { ".ccsc", fenc::binary },
    { ".gscbin", fenc::binary },
    { ".cscbin", fenc::binary },
    { ".gscasm", fenc::assembly },
    { ".cscasm", fenc::assembly },
});

constexpr auto arc_exts = std::to_array<table_entry<fenc>>({
    { ".gsc", fenc::src_bin },
    { ".csc", fenc::src_bin },
    { ".gscc", fenc::binary },
    { ".cscc", fenc::binary },
    { ".gscasm", fenc::assembly },
    { ".cscasm", fenc::assembly },
});

constexpr auto modes = std::to_array<table_entry<mode>>({
    { "asm", mode::assemble },
    { "disasm", mode::disassemble },
    { "comp", mode::compile },
    { "decomp", mode::decompile },
    { "parse", mode::parse },
    { "check", mode::check },
    { "rename", mode::rename },
});

constexpr auto games = std::to_array<table_entry<game>>({
    { "iw5", game::iw5 },
    { "iw6", game::iw6 },
    { "iw7", game::iw7 },
    { "iw8", game::iw8 },
    { "iw9", game::iw9 },
    { "s1", game::s1 },
    { "s2", game::s2 },
    { "s4", game::s4 },
    { "h1", game::h1 },
    { "h2", game::h2 },
    { "t6", game::t6 },
    { "t7", game::t7 },
    { "t8", game::t8 },
    { "t9", game::t9 },
    { "jup", game::jup },
});

constexpr auto machs = std::to_array<table_entry<mach>>({
    { "pc", mach::pc },
    { "pc32", mach::pc32 },
    { "pc64", mach::pc64 },
    { "ps3", mach::ps3 },
    { "ps4", mach::ps4 },
    { "ps5", mach::ps5 },
    { "xb2", mach::xb2 },
    { "xb3", mach::xb3 },
    { "xb4", mach::xb4 },
    { "wiiu", mach::wiiu },
});

constexpr auto insts = std::to_array<table_entry<inst>>({
    { "server", inst::server },
    { "client", inst::client },
});

auto operator|=(result& lhs, result rhs) -> void
{
    lhs = static_cast<result>(static_cast<i32>(lhs) | static_cast<i32>(rhs));
}

// Headers and includes are looked up below the working directory. Nothing when
// there is no such file.
auto read_text(fs::path const& workdir, std::string const& name) -> std::optional<std::string>
{
    auto const path = workdir / fs::path{ name };

    if (!utils::file::exists(path))
        return std::nullopt;

    auto const data = utils::file::read(path);

    return std::string{ data.begin(), data.end() };
}

// What the front end keeps for a whole run: the texts it has read, the functions of
// the scripts that were included, and the names the engine implements.
// ponytail: every text read stays in the table until the run ends. Drop a script's
// text once it is done with if a directory ever gets too big for that.
struct frontend
{
    gsc::dialect const* lang;
    gsc::sources files;
    gsc::source_env env;
    gsc::index scripts;
    std::optional<gsc::builtins> natives;

    // 'compiled' lists the functions of a script there is no source for
    frontend(options const& opts, gsc::dialect const& lang, gsc::index::provider compiled = nullptr) : lang{ &lang }, files{ [workdir = opts.workdir](std::string const& name) { return read_text(workdir, name); } }, env{ .syntax = lang.syntax, .engine = std::string{ lang.engine }, .files = &files }, scripts{ &env, opts.client ? ".csc" : ".gsc", std::move(compiled) }, natives{ gsc::catalog::builtins_of(lang.game, opts.system) }
    {
    }

    // env points at files, and the index at env
    frontend(frontend const&) = delete;
    auto operator=(frontend const&) -> frontend& = delete;
};

// One line per diagnostic on stderr, 'path:line:column: error: message', with the
// place a macro was used on a line of its own when the error came out of one.
auto print_diagnostics(gsc::sources const& files, gsc::diagnostics const& diag) -> void
{
    for (auto const& entry : diag.list)
    {
        auto const* level = entry.severity == gsc::diagnostic::level::error ? "error" : "warning";

        std::cerr << std::format("{}: {}: {}\n", files.describe(entry.loc), level, entry.message);

        if (entry.expanded_from.file != 0)
            std::cerr << std::format("{}: note: in the expansion of the macro used here\n", files.describe(entry.expanded_from));
    }
}

// Drops a script's text from the table once the script is done with, however that
// goes: a run over a directory would keep every text to the end otherwise.
struct release
{
    gsc::sources& files;
    u32 file;

    release(gsc::sources& files, u32 file) : files{ files }, file{ file } {}
    ~release() { files.drop(file); }

    release(release const&) = delete;
    auto operator=(release const&) -> release& = delete;
};

// Reads a source file into the table. 0 for a file that is compiled already, which
// a Treyarch directory mixes in under the same extension.
auto read_source(frontend& fe, fs::path const& file) -> u32
{
    auto const data = utils::file::read(file);

    if (data.size() >= 4 && !std::memcmp(data.data(), "\x80GSC", 4))
    {
        std::cerr << std::format("{} at {}\n", "already compiled", file.generic_string());
        return 0;
    }

    return fe.files.add(file.string(), std::string{ data.begin(), data.end() });
}

auto parse_file(options const& opts, frontend& fe, fs::path const& file, fs::path rel) -> result
{
    rel = fs::path{ fe.lang->game } / rel / file.filename();

    auto const id = read_source(fe, file);

    if (id == 0)
        return result::success;

    auto const done = release{ fe.files, id };

    auto diag = gsc::diagnostics{};
    auto const prog = gsc::parser{ &fe.env, &diag, id }.parse();

    print_diagnostics(fe.files, diag);

    if (diag.errors != 0)
        return result::failure;

    if (!opts.dry_run)
        utils::file::save(fs::path{ "parsed" } / rel, gsc::printer{ &fe.env }.print(*prog));

    std::cout << std::format("parsed {}\n", rel.generic_string());
    return result::success;
}

// Parses and checks, and writes nothing: what a compile would reject, without compiling.
auto check_file(options const& opts, frontend& fe, fs::path const& file, fs::path rel) -> result
{
    rel = fs::path{ fe.lang->game } / rel / file.filename();

    auto const id = read_source(fe, file);

    if (id == 0)
        return result::success;

    auto const done = release{ fe.files, id };

    auto diag = gsc::diagnostics{};
    auto const prog = gsc::parser{ &fe.env, &diag, id }.parse();

    // a tree with holes in it would only add reports about what is missing
    if (diag.errors == 0)
        gsc::checker{ &fe.env, &diag, &fe.scripts, fe.natives.has_value() ? &*fe.natives : nullptr, opts.dev }.check(*prog);

    print_diagnostics(fe.files, diag);

    if (diag.errors != 0)
        return result::failure;

    std::cout << std::format("checked {}\n", rel.generic_string());
    return result::success;
}

// What the back end keeps for a whole run: the engine, with its tables loaded. A game
// has one instruction set, so one of the two is there.
struct backend
{
    std::string_view game;
    std::string_view title;
    std::unique_ptr<gsc::iw::context> iw;
    std::unique_ptr<gsc::arc::context> arc;
    std::unique_ptr<gsc::arc::context> arc_1b; // t7 scripts of the older bytecode version
    gsc::source_env env;                       // what the printer needs to write a decompiled script
};

// t7 scripts come in two bytecode versions and a directory can mix them: the version
// byte of the header picks the engine that reads a file. Everything written is 0x1C.
auto reader_of(options const& opts, backend& be, std::vector<u8> const& data) -> gsc::arc::engine const*
{
    if (be.game != "t7" || data.size() < 8 || data[7] != 0x1B)
        return &be.arc->engine();

    if (be.arc_1b == nullptr)
        be.arc_1b = gsc::catalog::arc_context(be.game, opts.system, opts.client, 0x1B);

    return &be.arc_1b->engine();
}

// The two streams of an Infinity Ward script come in one .gscbin, or for zonetool in
// a .cgsc with its .cgsc.stack beside it. The Treyarch games have no such mode.
auto read_image(options const& opts, fs::path const& file) -> gsc::iw::image
{
    if (!opts.zonetool)
        return gsc::gscbin::read(utils::file::read(file));

    if (file.extension() != ".cgsc")
        throw std::runtime_error("expected .cgsc file");

    auto stack = file;

    return { utils::file::read(file), utils::file::read(stack.replace_extension(".cgsc.stack")) };
}

auto save_image(options const& opts, fs::path const& path, gsc::iw::image const& image) -> void
{
    if (opts.dry_run)
        return;

    if (!opts.zonetool)
        return utils::file::save(path, gsc::gscbin::write(image));

    auto stack = path;

    utils::file::save(path, image.script);
    utils::file::save(stack.replace_extension(".cgsc.stack"), image.stack);
}

// client scripts keep a 'c' where server ones have a 'g': .csc, .cscc and .cscbin
auto is_client(fs::path const& file) -> bool
{
    return file.extension().string().starts_with(".csc");
}

auto disassemble_file(options const& opts, backend& be, fs::path const& file, fs::path rel) -> result
{
    rel = fs::path{ be.game } / rel / file.filename().replace_extension(is_client(file) ? ".cscasm" : ".gscasm");

    auto text = std::string{};

    if (be.arc != nullptr)
    {
        auto const data = utils::file::read(file);

        text = gsc::print_assembly(gsc::arc::disassembler{ reader_of(opts, be, data) }.disassemble(data), gsc::arc::layouts, be.title);
    }
    else
    {
        auto const image = read_image(opts, file);

        text = gsc::print_assembly(gsc::iw::disassembler{ &be.iw->engine() }.disassemble(image.script, image.stack), gsc::iw::layouts, be.title);
    }

    if (!opts.dry_run)
        utils::file::save(fs::path{ "disassembled" } / rel, std::vector<u8>{ text.begin(), text.end() });

    std::cout << std::format("disassembled {}\n", rel.generic_string());
    return result::success;
}

auto decompile_file(options const& opts, backend& be, fs::path const& file, fs::path rel) -> result
{
    // '.gscc' and '.cscc' are compiled only, the source they came from is '.gsc' and '.csc'
    rel = fs::path{ be.game } / rel / file.filename().replace_extension(is_client(file) ? ".csc" : ".gsc");

    auto prog = gsc::program::ptr{};

    if (be.arc != nullptr)
    {
        auto const data = utils::file::read(file);
        auto const* eng = reader_of(opts, be, data);

        prog = gsc::arc::decompiler{ eng, be.env.syntax }.decompile(gsc::arc::disassembler{ eng }.disassemble(data));
    }
    else
    {
        auto const image = read_image(opts, file);

        prog = gsc::iw::decompiler{ &be.iw->engine(), be.env.syntax }.decompile(gsc::iw::disassembler{ &be.iw->engine() }.disassemble(image.script, image.stack));
    }

    if (!opts.dry_run)
        utils::file::save(fs::path{ "decompiled" } / rel, gsc::printer{ &be.env }.print(*prog));

    std::cout << std::format("decompiled {}\n", rel.generic_string());
    return result::success;
}

auto assemble_file(options const& opts, backend& be, fs::path const& file, fs::path rel) -> result
{
    auto const server = file.extension() == ".gscasm";
    auto const data = utils::file::read(file);

    if (be.arc != nullptr)
    {
        rel = fs::path{ be.game } / rel / file.filename().replace_extension(server ? ".gsc" : ".csc");

        auto script = gsc::parse_assembly(data, gsc::arc::layouts);
        auto const output = gsc::arc::assembler{ &be.arc->engine() }.assemble(script);

        if (!opts.dry_run)
            utils::file::save(fs::path{ "assembled" } / rel, output);
    }
    else
    {
        rel = fs::path{ be.game } / rel / file.filename().replace_extension(opts.zonetool ? ".cgsc" : (server ? ".gscbin" : ".cscbin"));

        auto script = gsc::parse_assembly(data, gsc::iw::layouts);

        save_image(opts, fs::path{ "assembled" } / rel, gsc::iw::assembler{ &be.iw->engine() }.assemble(script));
    }

    std::cout << std::format("assembled {}\n", rel.generic_string());
    return result::success;
}

// The functions of a script that is only there compiled, for another one that
// includes it. Such a file goes by the path of the script, or by the id the engine
// knows that path by. Nothing when there is none, or it cannot be read.
// ponytail: Infinity Ward .gscbin only. Zonetool pairs and the Treyarch games, whose
// compiler resolves nothing through its includes, are left out.
auto compiled_functions(options const& opts, backend& be, std::string const& script) -> std::optional<std::vector<gsc::symbol>>
{
    if (be.iw == nullptr)
        return std::nullopt;

    auto const* ext = opts.client ? ".cscbin" : ".gscbin";
    auto file = opts.workdir / fs::path{ script + ext };

    if (auto const id = be.iw->engine().token_id(script); !utils::file::exists(file) && id != 0)
        file = opts.workdir / fs::path{ std::to_string(id) + ext };

    if (!utils::file::exists(file))
        return std::nullopt;

    try
    {
        auto const image = gsc::gscbin::read(utils::file::read(file));
        auto out = std::vector<gsc::symbol>{};

        for (auto const& func : gsc::iw::disassembler{ &be.iw->engine() }.disassemble(image.script, image.stack).functions)
            out.push_back({ func.name, {}, {} });

        return out;
    }
    catch (std::exception const&)
    {
        return std::nullopt;
    }
}

// A script named after the id the engine knows it by gets its name back: 1234.gscbin
// becomes maps/mp/_utility.gscbin. The file itself is copied as it is, and so is one
// that has its name already.
auto rename_file(options const& opts, backend& be, fs::path const& file, fs::path rel) -> result
{
    auto const ext = file.extension();
    auto name = file.filename().replace_extension().string();

    if (ext != ".cgsc" && ext != ".gsc" && ext != ".csc" && ext != ".gscbin" && ext != ".cscbin")
        return result::success;

    if (utils::string::is_number(name))
        name = be.iw->engine().token_name(static_cast<u32>(std::stoul(name)));
    else if (utils::string::is_hex_number(name))
        name = be.iw->engine().token_name(static_cast<u32>(std::stoul(name, nullptr, 16)));

    // an id the engine has no name for stays as it is
    rel = fs::path{ be.game } / rel / (name.starts_with("_id_") ? file.filename() : fs::path{ name + ext.string() });

    if (!opts.dry_run)
        utils::file::save(fs::path{ "renamed" } / rel, utils::file::read(file));

    std::cout << std::format("renamed {} -> {}\n", file.filename().generic_string(), rel.generic_string());

    if (ext == ".cgsc")
    {
        auto stack = file;

        if (!opts.dry_run)
            utils::file::save(fs::path{ "renamed" } / rel.replace_extension(".cgsc.stack"), utils::file::read(stack.replace_extension(".cgsc.stack")));

        std::cout << std::format("renamed {} -> {}\n", stack.filename().generic_string(), rel.generic_string());
    }

    return result::success;
}

// What a run works with. Only what its mode needs is there.
struct session
{
    std::unique_ptr<frontend> front;
    std::unique_ptr<backend> back;
};

// With 'dev' on, a developer map is saved next to what was compiled: where in the
// source each instruction came from. Zonetool has no use for one.
auto compile_file(options const& opts, frontend& fe, backend& be, fs::path const& file, fs::path rel) -> result
{
    // the name a Treyarch script carries in its header is its path below the input directory
    auto const name = (rel / file.filename()).generic_string();

    rel = fs::path{ be.game } / rel / (be.arc != nullptr ? file.filename() : file.filename().replace_extension(opts.zonetool ? ".cgsc" : ".gscbin"));

    auto const id = read_source(fe, file);

    if (id == 0)
        return result::success;

    auto const done = release{ fe.files, id };

    auto diag = gsc::diagnostics{};
    auto const prog = gsc::parser{ &fe.env, &diag, id }.parse();
    auto names = gsc::analysis{};
    auto output = std::vector<u8>{};
    auto image = gsc::iw::image{};
    auto map = gsc::devmap{};
    auto const mapped = opts.dev && (be.arc != nullptr || !opts.zonetool);

    // a tree with holes in it would only add reports about what is missing
    if (diag.errors == 0)
        names = gsc::checker{ &fe.env, &diag, &fe.scripts, fe.natives.has_value() ? &*fe.natives : nullptr, opts.dev }.check(*prog);

    try
    {
        if (diag.errors != 0)
        {
            // nothing to compile
        }
        else if (be.arc != nullptr)
        {
            auto script = gsc::arc::compiler{ &be.arc->engine(), &fe.env, &diag }.compile(*prog, file.string());

            script.name = name;
            output = gsc::arc::assembler{ &be.arc->engine() }.assemble(script, mapped ? &map : nullptr);
        }
        else
        {
            auto script = gsc::iw::compiler{ &be.iw->engine(), &fe.env, &names, &diag, opts.dev }.compile(*prog);

            image = gsc::iw::assembler{ &be.iw->engine() }.assemble(script, mapped ? &map : nullptr);
        }
    }
    catch (std::exception const& e)
    {
        // what the compiler gave up on is in the list already, with its place
        if (diag.errors == 0)
            throw;
    }

    print_diagnostics(fe.files, diag);

    if (diag.errors != 0)
        return result::failure;

    if (be.arc == nullptr)
        save_image(opts, fs::path{ "compiled" } / rel, image);
    else if (!opts.dry_run)
        utils::file::save(fs::path{ "compiled" } / rel, output);

    std::cout << std::format("compiled {}\n", rel.generic_string());

    if (mapped)
    {
        rel.replace_extension(is_client(file) && be.arc != nullptr ? ".cscmap" : ".gscmap");

        if (!opts.dry_run)
            utils::file::save(fs::path{ "compiled" } / "developer_maps" / rel, map.data);

        std::cout << std::format("saved developer map {}\n", rel.generic_string());
    }

    return result::success;
}

auto run_file(options const& opts, session& ses, mode mode, fs::path const& file, fs::path const& rel) -> result
{
    try
    {
        switch (mode)
        {
            case mode::parse:
                return parse_file(opts, *ses.front, file, rel);
            case mode::check:
                return check_file(opts, *ses.front, file, rel);
            case mode::disassemble:
                return disassemble_file(opts, *ses.back, file, rel);
            case mode::assemble:
                return assemble_file(opts, *ses.back, file, rel);
            case mode::decompile:
                return decompile_file(opts, *ses.back, file, rel);
            case mode::compile:
                return compile_file(opts, *ses.front, *ses.back, file, rel);
            case mode::rename:
                return rename_file(opts, *ses.back, file, rel);
            default:
                std::cerr << std::format("mode not implemented in this build at {}\n", file.generic_string());
                return result::failure;
        }
    }
    catch (std::exception const& e)
    {
        std::cerr << std::format("{} at {}\n", e.what(), file.generic_string());
        return result::failure;
    }
}

auto extension_match(fs::path const& ext, mode mode, game game) -> bool
{
    // the Infinity Ward games come first in the enum, and have extensions of their own
    auto const enc = (game < game::t6 ? lookup(gsc_exts, ext.string()) : lookup(arc_exts, ext.string())).value_or(fenc::_);

    switch (mode)
    {
        case mode::assemble:
            return enc == fenc::assembly;
        case mode::disassemble:
        case mode::decompile:
            return enc == fenc::binary || enc == fenc::src_bin;
        case mode::compile:
        case mode::parse:
        case mode::check:
            return enc == fenc::source || enc == fenc::src_bin;
        case mode::rename:
            return enc != fenc::_;
        default:
            return false;
    }
}

auto execute(options const& opts, mode mode, game game, fs::path const& path) -> result
{
    // ponytail: t8, t9 and jup have no dialect, nothing was checked against their source
    auto const* lang = gsc::dialect::find(name_of(games, game));

    if (lang == nullptr)
    {
        std::cerr << std::format("game '{}' not implemented in this build\n", name_of(games, game));
        return result::failure;
    }

    auto ses = session{};

    if (mode == mode::assemble || mode == mode::disassemble || mode == mode::decompile || mode == mode::compile || mode == mode::rename)
    {
        ses.back = std::make_unique<backend>(lang->game, lang->engine, gsc::catalog::iw_context(lang->game, opts.system, opts.client), gsc::catalog::arc_context(lang->game, opts.system, opts.client), nullptr, gsc::source_env{ .syntax = lang->syntax, .engine = std::string{ lang->engine }, .files = nullptr });

        if (ses.back->iw == nullptr && ses.back->arc == nullptr)
        {
            std::cerr << std::format("mode not implemented for game '{}' in this build\n", lang->game);
            return result::failure;
        }

        if (ses.back->arc != nullptr)
            ses.back->arc->engine().fixup = opts.t6fixup;

        // ponytail: the Treyarch games and iw9 know their scripts by hash, and there
        // is no table from hash to path to rename them by
        if (mode == mode::rename && (ses.back->iw == nullptr || (ses.back->iw->engine().features & gsc::iw::feature::hash)))
        {
            std::cerr << std::format("rename not implemented for game '{}'\n", lang->game);
            return result::failure;
        }
    }

    if (mode == mode::parse || mode == mode::check)
    {
        ses.front = std::make_unique<frontend>(opts, *lang);
    }
    else if (mode == mode::compile)
    {
        // an include can be a script that only exists compiled, the back end reads those
        ses.front = std::make_unique<frontend>(opts, *lang, [&opts, be = ses.back.get()](std::string const& script) { return compiled_functions(opts, *be, script); });
    }

    if (fs::is_directory(path))
    {
        auto exit_code = result::success;

        for (auto const& entry : fs::recursive_directory_iterator(path))
        {
            if (entry.is_regular_file() && extension_match(entry.path().extension(), mode, game))
            {
                auto const rel = fs::relative(entry, path).remove_filename();

                exit_code |= run_file(opts, ses, mode, fs::path{ entry.path().generic_string(), fs::path::format::generic_format }, rel);
            }
        }

        return exit_code;
    }

    if (fs::is_regular_file(path))
    {
        if (!extension_match(path.extension(), mode, game))
        {
            std::cerr << std::format("bad extension '{}'\n", path.extension().string());
            return result::failure;
        }

        return run_file(opts, ses, mode, fs::path{ path, fs::path::format::generic_format }, fs::path{});
    }

    std::cerr << std::format("bad path '{}'\n", path.generic_string());
    return result::failure;
}

// 'pc' means whatever the game originally shipped as, and the consoles after the
// seventh generation run the pc64 bytecode
auto resolve_system(mach mach, game game) -> xsk::mach
{
    if (mach == mach::ps4 || mach == mach::ps5 || mach == mach::xb3 || mach == mach::xb4)
        return mach::pc64;

    if (mach == mach::pc)
        return (game == game::iw5 || game == game::t6) ? mach::pc32 : mach::pc64;

    return mach;
}

auto branding() -> std::string
{
    return std::format("GSC Tool {} created by xensik\n", XSK_VERSION_STR);
}

auto main(u32 argc, char** argv) -> result
{
    cxxopts::Options options("gsc-tool", branding());
    options.custom_help("[OPTIONS...]");
    options.positional_help("<path>");
    options.set_width(120);

    auto add = options.add_options();
    add("m,mode", "[REQUIRED] one of: asm, disasm, comp, decomp, parse, check, rename", cxxopts::value<std::string>(), "<mode>");
    add("g,game", "[REQUIRED] one of: iw5, iw6, iw7, iw8, iw9, s1, s2, s4, h1, h2, t6, t7, t8, t9, jup", cxxopts::value<std::string>(), "<game>");
    add("s,system", "[REQUIRED] one of: pc, pc32, pc64, ps3, ps4, ps5, xb2 (360), xb3 (One), xb4 (Series X|S), wiiu", cxxopts::value<std::string>(), "<system>");
    add("i,instance", "Instance to use (server, client).", cxxopts::value<std::string>()->default_value("server"), "<instance>");
    add("p,path", "File or directory to process.", cxxopts::value<std::string>());
    add("w,workdir", "Working directory for includes or headers.", cxxopts::value<std::string>()->default_value("."), "<path>");
    add("y,dry", "Dry run (do not write files).", cxxopts::value<bool>()->implicit_value("true"));
    add("d,dev", "Enable developer mode (dev blocks & generate bytecode map).", cxxopts::value<bool>()->implicit_value("true"));
    add("z,zonetool", "Enable zonetool mode (use .cgsc files).", cxxopts::value<bool>()->implicit_value("true"));
    add("t6fixup", "Decompile t6 files from broken compilers.", cxxopts::value<bool>()->implicit_value("true"));
    add("h,help", "Display help.");
    add("v,version", "Display version.");

    options.parse_positional({ "path" });

    try
    {
        auto result = options.parse(argc, argv);

        if (argc == 1 || result.count("help"))
        {
            std::cout << options.help() << '\n';
            return result::success;
        }

        if (result.count("version"))
        {
            std::cout << branding();
            return result::success;
        }

        for (auto const* required : { "mode", "game", "system", "path" })
        {
            if (!result.count(required))
            {
                std::cerr << "[ERROR] missing required argument <" << required << ">\n";
                return result::failure;
            }
        }

        auto const mode_arg = utils::string::to_lower(result["mode"].as<std::string>());
        auto const game_arg = utils::string::to_lower(result["game"].as<std::string>());
        auto const mach_arg = utils::string::to_lower(result["system"].as<std::string>());
        auto const inst_arg = utils::string::to_lower(result["instance"].as<std::string>());
        auto const path_arg = result["path"].as<std::string>();
        auto const wdir_arg = result["workdir"].as<std::string>();

        auto const mode = lookup(modes, mode_arg);

        if (!mode.has_value())
        {
            std::cerr << "[ERROR] unknown mode '" << mode_arg << "'\n";
            return result::failure;
        }

        auto const game = lookup(games, game_arg);

        if (!game.has_value())
        {
            std::cerr << "[ERROR] unknown game '" << game_arg << "'\n";
            return result::failure;
        }

        auto const mach = lookup(machs, mach_arg);

        if (!mach.has_value())
        {
            std::cerr << "[ERROR] unknown system '" << mach_arg << "'\n";
            return result::failure;
        }

        auto const inst = lookup(insts, inst_arg);

        if (!inst.has_value())
        {
            std::cerr << "[ERROR] unknown instance '" << inst_arg << "'\n";
            return result::failure;
        }

        auto opts = xsk::options{};
        opts.t6fixup = result["t6fixup"].as<bool>();
        opts.system = std::string{ name_of(machs, resolve_system(*mach, *game)) };
        opts.client = *inst == inst::client;
        opts.dev = result["dev"].as<bool>();
        opts.dry_run = result["dry"].as<bool>();
        opts.zonetool = result["zonetool"].as<bool>();
        opts.workdir = fs::path{ utils::string::fordslash(wdir_arg), fs::path::format::generic_format };

        if (!opts.workdir.is_absolute())
        {
            opts.workdir = fs::absolute(opts.workdir);
        }

        auto const path = fs::path{ utils::string::fordslash(path_arg), fs::path::format::generic_format };

        std::cout << branding();
        return execute(opts, *mode, *game, path);
    }
    catch (std::exception const& e)
    {
        std::cerr << "[ERROR] " << e.what() << '\n';
        return result::failure;
    }
}

} // namespace xsk

auto main(int argc, char** argv) -> int
{
    try
    {
        return static_cast<int>(xsk::main(argc, argv));
    }
    catch (...)
    {
        std::cerr << "[ERROR] unhandled exception\n";
        return 1;
    }
}
