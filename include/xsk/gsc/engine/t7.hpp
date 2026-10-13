// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/opcode.hpp"

namespace xsk::gsc::t7
{

constexpr usize code_count = 16384;
constexpr usize code_count_1b = 105;
constexpr usize hash_count = 197859;
constexpr u64 header_magic = 0x1C000A0D43534780;
constexpr u64 header_magic_1b = 0x1B000A0D43534780;

extern std::array<std::pair<u16, opcode>, code_count> const code_list;
extern std::array<std::pair<u16, opcode>, code_count_1b> const code_list_1b;
extern std::array<std::pair<u32, char const*>, hash_count> const hash_list;

} // namespace xsk::gsc::t7
