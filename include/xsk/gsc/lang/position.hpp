// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// Lines and columns count from 1, columns in bytes.
struct position
{
    i32 line{ 1 };
    i32 column{ 1 };
};

} // namespace xsk::gsc
