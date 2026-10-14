// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/opcode.hpp"

namespace xsk::gsc
{
struct builtins;
}

namespace xsk::gsc::iw9
{

constexpr usize code_count = 167;
constexpr usize func_count = 905;
constexpr usize meth_count = 1469;
constexpr usize path_count = 1467;
constexpr usize hash_count = 73500;

// the engine's tables, each in a file of its own
extern std::array<std::pair<u8, opcode>, code_count> const code_list;
extern std::array<std::pair<u64, char const*>, func_count> const func_list;
extern std::array<std::pair<u64, char const*>, meth_count> const meth_list;
extern std::array<std::pair<u64, char const*>, path_count> const path_list;
extern std::array<std::pair<u64, char const*>, hash_count> const hash_list;

// the 64 bit hash the engine knows a name by, lower case, builtins included
constexpr auto hash(std::string_view name) -> u64
{
    auto out = u64{ 0x79D6530B0BB9B5D1 };

    for (auto const c : name)
    {
        auto byte = static_cast<u8>(c);

        if (static_cast<u8>(byte - 65) <= 25)
            byte += 32;

        out = u64{ 0x10000000233 } * (u64{ byte } ^ out);
    }

    return out;
}

// the names of the engine's builtins, which is all the front end needs of it
auto builtins() -> gsc::builtins;

} // namespace xsk::gsc::iw9
