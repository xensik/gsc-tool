// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// the routines iw8 obfuscates its strings with
enum class crypt : u8
{
    none,
    mul,
    add,
    sub,
    rot,
};

} // namespace xsk::gsc
