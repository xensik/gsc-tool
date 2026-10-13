// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/opcode.hpp"

namespace xsk::gsc::t6
{

constexpr usize code_count = 125;
constexpr usize hash_count = 3816;
constexpr u64 header_magic = 0x06000A0D43534780;
constexpr u64 header_magic_be = 0x804753430D0A0006; // the same bytes, read by a big endian console

extern std::array<std::pair<u8, opcode>, code_count> const code_list;
extern std::array<std::pair<u32, char const*>, hash_count> const hash_list;

} // namespace xsk::gsc::t6
