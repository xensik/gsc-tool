// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/source.hpp"
#include "xsk/lsp/occurrence.hpp"
#include "xsk/lsp/settings.hpp"
#include "xsk/lsp/unit.hpp"

namespace xsk::lsp
{

// Every script under the working directory and the dumps, and the ones the editor
// has open: what a question about the whole workspace is answered from, as who
// calls a function or which script declares a name.
//
// A script goes by the name an include gives it, with its extension: its path from
// the root it is under, or its own path when it is under none. Each one is read the
// first time something asks about it and kept until it is said to have changed.
//
// ponytail: includes are looked up in the roots only, not in the directories above a
// script as a document's 'unit' also does. Add those when a tree that works without
// a workdir needs references to work too.
struct workspace
{
public:
    workspace(settings const& cfg, gsc::dialect const& lang, gsc::builtins const* natives, unit::documents const* open);

    // the env points at the files, the indexes at the env
    workspace(workspace const&) = delete;
    auto operator=(workspace const&) -> workspace& = delete;

    // the scripts on disk under the roots, and the open ones that are not
    auto scripts() -> std::vector<std::string>;

    auto name_of(std::string const& path) const -> std::string;

    // the file a script is read from, empty when there is none
    auto path_of(std::string const& name) -> std::string;

    auto symbols(std::string const& name) -> gsc::script_symbols const&;

    // false for a file in a dump: the game's own scripts are read, never written
    auto editable(std::string const& path) const -> bool;

    // a script changed, in the editor or on disk
    auto forget(std::string const& name) -> void;

    // Every call of, and reference to, the function a file declares under a name,
    // its declaration included. Only in one script when 'only' names it.
    auto calls(std::string const& path, std::string const& name, std::string const& only = {}) -> std::vector<occurrence>;

private:
    settings cfg_;
    std::vector<std::filesystem::path> roots_;
    unit::documents const* open_;
    gsc::builtins const* natives_;
    bool arc_;
    std::unordered_map<std::string, std::string> located_; // by name, the file it was read from
    std::optional<std::vector<std::string>> disk_;
    gsc::sources files_;
    gsc::source_env env_;
    gsc::index gsc_;
    gsc::index csc_;

    auto read(std::string const& name) -> std::optional<std::string>;
    auto text(std::string const& name) -> std::string;
    auto bind(std::string const& script, std::string const& name, std::string const& qualifier) -> std::string;
};

} // namespace xsk::lsp
