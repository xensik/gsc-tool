// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::arc
{

// how a hashed engine says a parameter is passed
enum class param_type : u8
{
    value = 0,
    reference = 1,
    vararg = 2,
};

} // namespace xsk::gsc::arc
