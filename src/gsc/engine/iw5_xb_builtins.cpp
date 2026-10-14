// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/iw5_xb.hpp"
#include "xsk/gsc/lang/builtins.hpp"

namespace xsk::gsc::iw5_xb
{

auto builtins() -> gsc::builtins
{
    return gsc::builtins::of(func_list, meth_list);
}

} // namespace xsk::gsc::iw5_xb
