// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/arc/context.hpp"

namespace xsk::gsc::t6
{

// t6. 'client' is for the scripts of the client, which are .csc. 'console' is for
// the PlayStation 3, the Xbox 360 and the Wii U, which share the tables of the pc
// and read them big endian.
struct context final : public arc::context
{
public:
    explicit context(bool client = false, bool console = false);
};

} // namespace xsk::gsc::t6
