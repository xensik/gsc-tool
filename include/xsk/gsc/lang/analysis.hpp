// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/ast.hpp"
#include "xsk/gsc/lang/binding.hpp"

namespace xsk::gsc
{

// What the checker worked out about a program, kept beside the tree and not in it:
// a tree depends on the text of one file, this also depends on the scripts it
// includes and on the engine, so it goes stale when the tree does not.
struct analysis
{
    // by the expr_function or expr_reference node the name belongs to
    std::unordered_map<node const*, binding> bindings;

    auto find(node const& name) const -> binding const*
    {
        auto const itr = bindings.find(&name);

        return itr != bindings.end() ? &itr->second : nullptr;
    }
};

} // namespace xsk::gsc
