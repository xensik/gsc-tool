// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// The functions and methods an engine implements natively. A script cannot declare a
// function under one of these names, and a call to one needs no include. The names
// point into the engine tables, which live for the whole program.
struct builtins
{
    std::unordered_set<std::string_view> functions;
    std::unordered_set<std::string_view> methods;

    // An engine that keeps its builtins by hash knows more of them than it has names
    // for: there a name is one when its hash is in the table.
    std::unordered_set<u64> function_ids;
    std::unordered_set<u64> method_ids;
    u64 (*hash)(std::string_view){ nullptr };

    // a name that stands for an id is always one: _func_1A2B, _meth_1A2B
    auto is_function(std::string_view name) const -> bool
    {
        return name.starts_with("_func_") || functions.contains(name) || (hash != nullptr && function_ids.contains(hash(name)));
    }

    auto is_method(std::string_view name) const -> bool
    {
        return name.starts_with("_meth_") || methods.contains(name) || (hash != nullptr && method_ids.contains(hash(name)));
    }

    // The table of a game on a system ("pc32", "pc64", "ps3", "xb2"). Nothing for a
    // game that has none: the Treyarch engines resolve every name by hash at load time.
    static auto load(std::string_view game, std::string_view system) -> std::optional<builtins>;
};

} // namespace xsk::gsc
