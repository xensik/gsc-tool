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

namespace xsk::gsc::iw5_pc
{
// IW5 PC 1.9.388110 (pc32) & re-release (pc64)
constexpr usize code_count = 153;
constexpr usize func_count = 455;
constexpr usize meth_count = 781;
constexpr usize token_count = 31168;
constexpr u32 max_string_id = 33386;

// the engine's tables, each in a file of its own
extern std::array<std::pair<u8, opcode>, code_count> const code_list;
extern std::array<std::pair<u16, char const*>, func_count> const func_list;
extern std::array<std::pair<u16, char const*>, meth_count> const meth_list;
extern std::array<std::pair<u32, char const*>, token_count> const token_list;

// the names of the engine's builtins, which is all the front end needs of it
auto builtins() -> gsc::builtins;

} // namespace xsk::gsc::iw5_pc
