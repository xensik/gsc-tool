// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/crypt.hpp"
#include "xsk/gsc/ir/opcode.hpp"

namespace xsk::gsc
{
struct builtins;
}

namespace xsk::gsc::iw8
{

constexpr usize code_count = 190;
constexpr usize func_count = 1065;
constexpr usize meth_count = 2032;
constexpr usize token_count = 72014;
constexpr u32 max_string_id = 0x1472F;
constexpr usize crypt_count = 2752;
constexpr usize crypt_rots_count = 123444;

// the engine's tables, each in a file of its own
extern std::array<std::pair<u8, opcode>, code_count> const code_list;
extern std::array<std::pair<u16, char const*>, func_count> const func_list;
extern std::array<std::pair<u16, char const*>, meth_count> const meth_list;
extern std::array<std::pair<u32, char const*>, token_count> const token_list;
extern std::array<std::pair<crypt, i32>, crypt_count> const crypt_list;
extern std::array<u8, crypt_rots_count> const crypt_rots;

// the names of the engine's builtins, which is all the front end needs of it
auto builtins() -> gsc::builtins;

} // namespace xsk::gsc::iw8
