// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/devmap.hpp"
#include "xsk/gsc/isa/arc/engine.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/source.hpp"

namespace xsk::gsc::arc
{

// Everything a program working with one Treyarch engine needs: the engine's tables,
// the language of its game, and every stage between source and bytecode.
//
// Each game has its own context under xsk/gsc/engine/, t6::context and t7::context,
// which fills this one with that game's tables and nothing else's. A program built
// for one game names that one, and links no other game's tables.
struct context
{
private:
    std::unique_ptr<arc::engine> engine_;
    gsc::dialect const* lang_;
    sources::loader read_;
    sources files_;
    gsc::diagnostics diag_;
    bool dev_{ false };

public:
    context(std::unique_ptr<arc::engine> engine, gsc::dialect const& lang);

    // 'read' gives the text of a script or a header by its path below the scripts
    // ('scripts/shared/util_shared.gsc'), nothing when there is none. With 'dev' on,
    // what sits in dev blocks is checked.
    auto init(bool dev, sources::loader read) -> void;

    // Source to assembly. 'path' is what the script is called in its header, and on
    // a game with namespaces its file name is the default one. Everything the front
    // end reports is in diagnostics(); the first error is thrown as a gsc::error that
    // names its place.
    auto compile(std::string const& path, std::string_view text) -> assembly;
    auto assemble(assembly& data, devmap* map = nullptr) -> std::vector<u8>;
    auto disassemble(std::span<u8 const> data) -> assembly;
    auto decompile(assembly const& data) -> program::ptr;

    // a program as source, and an assembly as text and back
    auto print(program const& prog) const -> std::string;
    auto print(assembly const& data) const -> std::string;
    auto parse_assembly(std::string_view text) const -> assembly;

    auto engine() const -> arc::engine const& { return *engine_; }
    auto engine() -> arc::engine& { return *engine_; }
    auto lang() const -> gsc::dialect const& { return *lang_; }
    auto diagnostics() const -> gsc::diagnostics const& { return diag_; }

    // 'path:line:column' of a place the last compile reported
    auto describe(location const& loc) const -> std::string { return files_.describe(loc); }

    context(context const&) = delete;
    auto operator=(context const&) -> context& = delete;
};

} // namespace xsk::gsc::arc
