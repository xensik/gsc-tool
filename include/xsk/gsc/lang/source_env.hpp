// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/source.hpp"
#include "xsk/gsc/lang/syntax.hpp"

namespace xsk::gsc
{

// The front end's view of the world: the dialect, the files, and the name the
// preprocessor predefines for the engine ("IW5", "T7"). Shared by every parse.
struct source_env
{
    gsc::syntax syntax;
    std::string engine;
    sources* files{ nullptr };
};

} // namespace xsk::gsc
