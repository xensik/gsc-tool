// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/builtin.hpp"

namespace xsk::gsc::meta
{

// Every builtin of one engine the database knows about, sorted by name, a function
// before a method of the same name. A table lives for the whole program.
struct library
{
    std::string_view engine;
    std::span<builtin const> builtins;

    auto find(std::string_view name, bool method) const -> builtin const*;
};

} // namespace xsk::gsc::meta
