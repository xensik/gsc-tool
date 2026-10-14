// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/symbol.hpp"

namespace xsk::gsc
{

// What the index knows about one script.
struct script_symbols
{
    std::vector<symbol> functions;
    std::vector<std::string> includes; // the scripts it includes, by path, in the order it does
    bool found{ false };               // false when there is no such script
    usize errors{ 0 };                 // what parsing it reported, the functions that could be read are still listed

    auto find(std::string_view name) const -> symbol const*
    {
        auto const it = std::ranges::find(functions, name, &symbol::name);

        return it != functions.end() ? &*it : nullptr;
    }
};

} // namespace xsk::gsc
