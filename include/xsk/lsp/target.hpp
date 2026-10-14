// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/builtin.hpp"

namespace xsk::lsp
{

// What a name in a document stands for, and where that is declared. Lines and
// columns count the way the protocol does, from 0 and in UTF-16 code units.
struct target
{
    enum class kind : u8
    {
        script,           // a script or a header, named by an include or in front of '::'
        function,         // declared by a script
        builtin_function, // implemented by the engine
        builtin_method,
        macro,
        parameter,
        local,
    };

    kind type;
    std::string name;                // as declared
    std::string detail;              // how it is declared: 'name( a, b )', '#define NAME 1'
    std::vector<std::string> params; // of a function a script declares, in the order 'detail' lists them
    std::string about;               // the comment written right above the declaration
    std::string script;              // the script or header it is in, the way an include names it; empty for the document itself
    std::string path;                // the file it is declared in, empty for what the engine or the preprocessor gives
    u32 line{ 0 };
    u32 begin{ 0 };
    u32 end{ 0 };
    gsc::meta::builtin const* info{ nullptr }; // what the database knows of a builtin, when it knows it
};

} // namespace xsk::lsp
