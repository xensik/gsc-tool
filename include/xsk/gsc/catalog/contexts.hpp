// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/arc/context.hpp"
#include "xsk/gsc/isa/iw/context.hpp"

namespace xsk::gsc::catalog
{

// Every engine there is, by the names the tool takes on its command line. This is
// for the programs that serve them all: it links the tables of every game. A
// program for one game names that game's context instead, see xsk/gsc/engine/.

// Nothing for a game that is not an Infinity Ward one. 'system' is "pc32", "pc64",
// "ps3" or "xb2".
auto iw_context(std::string_view game, std::string_view system, bool client) -> std::unique_ptr<iw::context>;

// Nothing for a game that is not a Treyarch one. 'system' is "pc32", "pc64", "ps3",
// "xb2" or "wiiu". 'version' is the bytecode version byte of a script to read, and
// 0 stands for the one the game writes.
auto arc_context(std::string_view game, std::string_view system, bool client, u8 version = 0) -> std::unique_ptr<arc::context>;

} // namespace xsk::gsc::catalog
