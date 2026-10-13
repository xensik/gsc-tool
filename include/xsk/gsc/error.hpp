// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// What the back end throws when a file cannot be read or written: a truncated
// binary, an opcode the engine does not have, a name with no id. The front end
// reports and carries on; here there is nothing to carry on with, and the driver
// catches this once per file.
struct error final : public std::runtime_error
{
    explicit error(std::string const& what) : std::runtime_error(what) {}
};

} // namespace xsk::gsc
