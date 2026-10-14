// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/iw9.hpp"
#include "xsk/gsc/lang/builtins.hpp"

namespace xsk::gsc::iw9
{

// a name is known by its hash, the table only has the names of some of them
auto builtins() -> gsc::builtins
{
    auto out = gsc::builtins{};

    for (auto const& entry : func_list)
    {
        out.functions.insert(entry.second);
        out.function_ids.insert(entry.first);
    }

    for (auto const& entry : meth_list)
    {
        out.methods.insert(entry.second);
        out.method_ids.insert(entry.first);
    }

    out.hash = iw9::hash;
    return out;
}

} // namespace xsk::gsc::iw9
