// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/ir/text.hpp"
#include "xsk/gsc/isa/arc/assembler.hpp"
#include "xsk/gsc/isa/arc/compiler.hpp"
#include "xsk/gsc/isa/arc/context.hpp"
#include "xsk/gsc/isa/arc/decompiler.hpp"
#include "xsk/gsc/isa/arc/disassembler.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/gsc/lang/printer.hpp"

namespace xsk::gsc::arc
{

context::context(std::unique_ptr<arc::engine> engine, gsc::dialect const& lang) : engine_{ std::move(engine) }, lang_{ &lang }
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

    // a tree with holes in it would only add reports about what is missing
    if (diag_.errors == 0)
        checker{ &env, &diag_, &scripts, nullptr, dev_ }.check(*prog);

    try
    {
        if (diag_.errors == 0)
        {
            auto out = compiler{ engine_.get(), &env, &diag_ }.compile(*prog, path);

            out.name = path;
            return out;
        }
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

auto context::assemble(assembly& data, devmap* map) -> std::vector<u8>
{
    return assembler{ engine_.get() }.assemble(data, map);
}

auto context::disassemble(std::span<u8 const> data) -> assembly
{
    return disassembler{ engine_.get() }.disassemble(data);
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

} // namespace xsk::gsc::arc
