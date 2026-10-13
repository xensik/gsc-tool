// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// A place in a function that an instruction jumps to: an index into the function's
// table of labels, which says where that place is.
struct label
{
    u32 id{ 0 };

    friend auto operator==(label const&, label const&) -> bool = default;
};

} // namespace xsk::gsc
