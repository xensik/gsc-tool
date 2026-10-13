// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/syntax.hpp"

namespace xsk::gsc
{

// The language half of an engine: what the front end has to know about a game, and
// nothing about its bytecode.
struct dialect
{
    std::string_view game;   // "iw5", the name the tool takes with -g
    std::string_view engine; // "IW5", the macro the preprocessor predefines
    gsc::syntax syntax;

    // null for a game the front end has no dialect for
    static auto find(std::string_view game) -> dialect const*;
};

} // namespace xsk::gsc
