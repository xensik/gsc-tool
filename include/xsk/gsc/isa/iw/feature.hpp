// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::iw
{

// What separates the bytecode of one Infinity Ward engine from another.
struct feature
{
    enum values : u16
    {
        none = 0,
        str4 = 1 << 0,      // a string reference takes 4 bytes
        tok4 = 1 << 1,      // a token id takes 4 bytes
        params = 1 << 2,    // parameters come packed in one instruction
        offs8 = 1 << 3,     // a 24 bit offset is shifted by 8
        offs9 = 1 << 4,     // or by 9, 10 when neither is set
        extension = 1 << 5, // a far call spells the script with its extension
        hash = 1 << 6,      // names are 64 bit hashes
        farcall = 1 << 7,   // local and far calls share one encoding
        anim8 = 1 << 8,     // an animation reference takes 8 bytes
        switch8 = 1 << 9,   // a switch entry takes 8 bytes and names its kind
        casestr0 = 1 << 10, // a string case can carry id 0, where the rest keep it for default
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

} // namespace xsk::gsc::iw
