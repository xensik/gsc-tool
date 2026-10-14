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
    // looked up by a view, kept as a copy: a program can add names of its own
    struct name_hash
    {
        using is_transparent = void;

        auto operator()(std::string_view name) const noexcept -> usize
        {
            return std::hash<std::string_view>{}(name);
        }
    };

    using names = std::unordered_set<std::string, name_hash, std::equal_to<>>;

    names functions;
    names methods;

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

    // the names of an engine's tables, see the builtins() of each under xsk/gsc/engine/
    static auto of(std::span<std::pair<u16, char const*> const> funcs, std::span<std::pair<u16, char const*> const> meths) -> builtins;
};

} // namespace xsk::gsc
