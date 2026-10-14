// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"

namespace xsk::gsc
{

auto builtins::of(std::span<std::pair<u16, char const*> const> funcs, std::span<std::pair<u16, char const*> const> meths) -> builtins
{
    auto out = builtins{};

    out.functions.reserve(funcs.size());
    out.methods.reserve(meths.size());

    for (auto const& entry : funcs)
        out.functions.insert(entry.second);

    for (auto const& entry : meths)
        out.methods.insert(entry.second);

    return out;
}

} // namespace xsk::gsc
