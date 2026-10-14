// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/isa/iw/engine.hpp"
#include "xsk/gsc/isa/iw/image.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/source.hpp"

namespace xsk::gsc::iw
{

// Everything a program working with one Infinity Ward engine needs: the engine's
// tables, the language of its game, the names of its builtins, and every stage
// between source and bytecode.
//
// Each game has its own context under xsk/gsc/engine/, iw5_pc::context and the
// rest, which fills this one with that game's tables and nothing else's. A program
// built for one game names that one, and links no other game's tables.
struct context
{
private:
    std::unique_ptr<iw::engine> engine_;
    gsc::dialect const* lang_;
    gsc::builtins natives_;
    sources::loader read_;
    sources files_;
    gsc::diagnostics diag_;
    bool dev_{ false };

public:
    context(std::unique_ptr<iw::engine> engine, gsc::dialect const& lang, gsc::builtins natives);

    // 'read' gives the text of an included script or a header by its path below the
    // scripts ('maps/mp/_utility.gsc'), nothing when there is none. With 'dev' on,
    // what sits in dev blocks is compiled.
    auto init(bool dev, sources::loader read) -> void;

    // Source to assembly. Everything the front end reports is in diagnostics(); the
    // first error is thrown as a gsc::error that names its place.
    auto compile(std::string const& path, std::string_view text) -> assembly;
    auto assemble(assembly& data, devmap* map = nullptr) -> image;
    auto disassemble(std::span<u8 const> script, std::span<u8 const> stack) -> assembly;
    auto decompile(assembly const& data) -> program::ptr;

    // a program as source, and an assembly as text and back
    auto print(program const& prog) const -> std::string;
    auto print(assembly const& data) const -> std::string;
    auto parse_assembly(std::string_view text) const -> assembly;

    // A builtin the program running the engine adds of its own, for scripts to call.
    // Throws when the name or the id is taken.
    auto add_function(std::string const& name, u16 id) -> void;
    auto add_method(std::string const& name, u16 id) -> void;

    auto engine() const -> iw::engine const& { return *engine_; }
    auto lang() const -> gsc::dialect const& { return *lang_; }
    auto natives() const -> gsc::builtins const& { return natives_; }
    auto diagnostics() const -> gsc::diagnostics const& { return diag_; }

    // 'path:line:column' of a place the last compile reported
    auto describe(location const& loc) const -> std::string { return files_.describe(loc); }

    context(context const&) = delete;
    auto operator=(context const&) -> context& = delete;
};

} // namespace xsk::gsc::iw
