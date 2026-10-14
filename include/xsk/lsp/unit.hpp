// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/source.hpp"
#include "xsk/lsp/document.hpp"
#include "xsk/lsp/settings.hpp"

namespace xsk::lsp
{

// Everything the front end needs to read one document: its text, a way to reach the
// headers and scripts it includes, and the functions of those scripts.
//
// An include is looked for in the working directory, then in the dumps of the game's
// own scripts, then in each directory above the document, so a script opened from anywhere inside a tree of scripts finds its
// neighbours with nothing configured. A file the editor has open is read from there.
//
// ponytail: built again for every edit, includes and all. Parsing is fast enough
// that it does not show; keep the index between edits when it does.
struct unit
{
    using documents = std::unordered_map<std::string, document>;

    std::unordered_map<std::string, std::string> located; // by the name asked for, the file it was found at
    gsc::sources files;
    gsc::source_env env;
    gsc::index scripts;
    u32 file;

    unit(settings const& cfg, gsc::dialect const& lang, document const& doc, documents const& open);

    // the files point back at this, env at the files, and the index at env
    unit(unit const&) = delete;
    auto operator=(unit const&) -> unit& = delete;
};

} // namespace xsk::lsp
