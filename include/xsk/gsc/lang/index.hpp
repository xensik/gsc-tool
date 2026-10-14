// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/script_symbols.hpp"
#include "xsk/gsc/lang/source_env.hpp"

namespace xsk::gsc
{

// The functions of every script a run has asked about, by script path with no
// extension ("maps/mp/_utility"). A script is read once, the first time it is asked
// for, and the answer is kept: this is what an #include resolves against.
struct index
{
public:
    // The functions of a script there is no source for, or nothing. This is how a
    // script that only exists compiled gets listed without the front end knowing
    // what bytecode is.
    using provider = std::function<std::optional<std::vector<symbol>>(std::string const& path)>;

    // 'extension' is what a script path gets to become a file name: ".gsc" or ".csc"
    index(source_env const* env, std::string extension, provider compiled = nullptr);

    auto script(std::string const& path) -> script_symbols const&;

    // lists a program that is already parsed, replacing what was known of that script
    auto add(std::string const& path, program const& prog, usize errors = 0) -> script_symbols const&;

    // drops what is known of a script whose text changed, so the next ask reads it again
    auto forget(std::string const& path) -> void;

private:
    source_env const* env_;
    std::string extension_;
    provider compiled_;
    std::unordered_map<std::string, script_symbols> scripts_;
};

} // namespace xsk::gsc
