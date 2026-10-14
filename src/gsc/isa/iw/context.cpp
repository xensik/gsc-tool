// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/gsc/isa/iw/assembler.hpp"
#include "xsk/gsc/isa/iw/compiler.hpp"
#include "xsk/gsc/isa/iw/context.hpp"
#include "xsk/gsc/isa/iw/decompiler.hpp"
#include "xsk/gsc/isa/iw/disassembler.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/gsc/lang/printer.hpp"

namespace xsk::gsc::iw
{

context::context(std::unique_ptr<iw::engine> engine, gsc::dialect const& lang, gsc::builtins natives) : engine_{ std::move(engine) }, lang_{ &lang }, natives_{ std::move(natives) }
{
}

auto context::init(bool dev, sources::loader read) -> void
{
    dev_ = dev;
    read_ = std::move(read);
}

auto context::compile(std::string const& path, std::string_view text) -> assembly
{
    files_ = sources{ read_ };
    diag_ = gsc::diagnostics{};

    auto const env = source_env{ .syntax = lang_->syntax, .engine = std::string{ lang_->engine }, .files = &files_ };
    auto const file = files_.add(path, std::string{ text });
    auto scripts = gsc::index{ &env, engine_->client ? ".csc" : ".gsc" };
    auto const prog = parser{ &env, &diag_, file }.parse();
    auto names = analysis{};

    // a tree with holes in it would only add reports about what is missing
    if (diag_.errors == 0)
        names = checker{ &env, &diag_, &scripts, &natives_, dev_ }.check(*prog);

    try
    {
        if (diag_.errors == 0)
            return compiler{ engine_.get(), &env, &names, &diag_, dev_ }.compile(*prog);
    }
    catch (std::exception const&)
    {
        // what the compiler gave up on is in the list already, with its place
        if (diag_.errors == 0)
            throw;
    }

    auto const& first = *std::ranges::find(diag_.list, diagnostic::level::error, &diagnostic::severity);

    throw error(std::format("{}: {}", files_.describe(first.loc), first.message));
}

auto context::assemble(assembly& data, devmap* map) -> image
{
    return assembler{ engine_.get() }.assemble(data, map);
}

auto context::disassemble(std::span<u8 const> script, std::span<u8 const> stack) -> assembly
{
    return disassembler{ engine_.get() }.disassemble(script, stack);
}

auto context::decompile(assembly const& data) -> program::ptr
{
    return decompiler{ engine_.get(), lang_->syntax }.decompile(data);
}

auto context::print(program const& prog) const -> std::string
{
    auto const env = source_env{ .syntax = lang_->syntax, .engine = std::string{ lang_->engine }, .files = nullptr };
    auto const out = printer{ &env }.print(prog);

    return std::string{ out.begin(), out.end() };
}

auto context::print(assembly const& data) const -> std::string
{
    return print_assembly(data, layouts, lang_->engine);
}

auto context::parse_assembly(std::string_view text) const -> assembly
{
    return gsc::parse_assembly({ reinterpret_cast<u8 const*>(text.data()), text.size() }, layouts);
}

auto context::add_function(std::string const& name, u16 id) -> void
{
    engine_->add_func(name, id);
    natives_.functions.insert(name);
}

auto context::add_method(std::string const& name, u16 id) -> void
{
    engine_->add_meth(name, id);
    natives_.methods.insert(name);
}

} // namespace xsk::gsc::iw
