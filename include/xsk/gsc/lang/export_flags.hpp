// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// What a function declaration says about itself besides its name. Only the Treyarch
// dialects have these; the values are the ones their file format stores.
enum class export_flags : u8
{
    export_none = 0x00,
    export_public = 0x01,
    export_autoexec = 0x02,
    export_private = 0x04,
    export_codecall = 0x08,
    export_private2 = 0x10,
    export_varargs = 0x20,
};

} // namespace xsk::gsc
