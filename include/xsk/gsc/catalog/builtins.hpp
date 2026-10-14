// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"

namespace xsk::gsc::catalog
{

// The builtins of a game on a system ("pc32", "pc64", "ps3", "xb2"), for a program
// that only needs the front end. Nothing for a game that has no table of them: the
// Treyarch engines resolve every name by hash when they load a script. This links
// the names of every game, see contexts.hpp for why that is fine here.
auto builtins_of(std::string_view game, std::string_view system) -> std::optional<gsc::builtins>;

} // namespace xsk::gsc::catalog
