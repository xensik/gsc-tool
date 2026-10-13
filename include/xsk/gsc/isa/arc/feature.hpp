// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::arc
{

struct feature
{
    enum values : u8
    {
        none = 0,
        header72 = 1 << 0, // the file header takes 72 bytes, 64 without
        size64 = 1 << 1,   // operands are laid out for a 64 bit engine
        code16 = 1 << 2,   // an opcode takes 2 bytes
        hashids = 1 << 3,  // names are 32 bit hashes, strings from the pool without
        devstr = 1 << 4,   // strings of dev blocks have a table of their own
    };

    constexpr feature() = default;
    constexpr feature(const values v) : value_(v) {}
    constexpr operator values() const { return value_; }
    constexpr auto operator&(const values rhs) const -> values { return static_cast<values>(value_ & rhs); }

    friend constexpr auto operator|(const values lhs, const values rhs) -> values
    {
        return static_cast<values>(static_cast<std::underlying_type_t<values>>(lhs) | static_cast<std::underlying_type_t<values>>(rhs));
    }

private:
    values value_{ none };
};

} // namespace xsk::gsc::arc
