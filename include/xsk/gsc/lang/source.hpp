// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/location.hpp"

namespace xsk::gsc
{

// Every source text a parse touches, addressed by a small id that locations carry.
// Ids start at 1 and stay valid for the life of the table.
struct sources
{
public:
    // Returns the text of a file the table does not hold yet, or nothing when there
    // is no such file. This is how headers reach the preprocessor.
    using loader = std::function<std::optional<std::string>(std::string const& path)>;

    explicit sources(loader load = nullptr);

    // Adds a file, or replaces the text of one already in the table and keeps its id.
    // ponytail: replacing a text invalidates the views handed out for it, so it must
    // not happen while a parse is reading that file. Version the entries if an LSP
    // ever needs to edit a buffer mid-parse.
    auto add(std::string const& path, std::string text) -> u32;

    // The id of a file, going through the loader the first time, and again after
    // the file was dropped. 0 when not found.
    auto load(std::string const& path) -> u32;

    // Lets go of the text of a file that is done with: its id and its path stay,
    // so a location in it can still be described. A run over a directory drops
    // each script once it is through with it, or every text would stay to the end.
    auto drop(u32 file) -> void;

    auto path(u32 file) const -> std::string const&;
    auto text(u32 file) const -> std::string_view;

    // "path:line:column", the way a diagnostic is printed
    auto describe(location const& loc) const -> std::string;

private:
    struct entry
    {
        std::string path;
        std::string text;
        bool dropped{ false };
    };

    loader load_;
    std::deque<entry> files_;
    std::unordered_map<std::string, u32> ids_;
};

} // namespace xsk::gsc
