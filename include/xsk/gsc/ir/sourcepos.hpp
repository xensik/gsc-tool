// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// the source line and column an instruction was compiled from, 0 when unknown
struct sourcepos
{
    i32 line{ 0 };
    i32 column{ 0 };
};

} // namespace xsk::gsc
