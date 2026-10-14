// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/library.hpp"

namespace xsk::gsc::meta
{

auto library::find(std::string_view name, bool method) const -> builtin const*
{
    auto const key = [](builtin const& entry) { return std::pair{ entry.name, entry.method }; };
    auto const itr = std::ranges::lower_bound(builtins, std::pair{ name, method }, {}, key);

    return itr != builtins.end() && itr->name == name && itr->method == method ? &*itr : nullptr;
}

} // namespace xsk::gsc::meta
