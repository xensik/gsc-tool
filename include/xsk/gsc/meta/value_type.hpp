// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::meta
{

// What a value can be at run time, one bit each: a parameter that takes an int or a
// float has both. No bit set is what no source says, which is not 'none': 'none' is
// what a builtin that returns nothing returns.
enum class value_type : u16
{
    unknown = 0,
    none = 1 << 0,
    undefined = 1 << 1,
    boolean = 1 << 2,
    integer = 1 << 3,
    floating = 1 << 4,
    string = 1 << 5,
    istring = 1 << 6, // localized: &"MENU_X"
    hash = 1 << 7,    // #"name"
    vector = 1 << 8,
    array = 1 << 9,
    structure = 1 << 10,
    entity = 1 << 11,
    function = 1 << 12,  // ::name, &name
    animation = 1 << 13, // %name
    animtree = 1 << 14,  // #animtree
    any = 0x7FFE,        // all a value can be, not none
};

constexpr auto operator|(value_type a, value_type b) -> value_type
{
    return static_cast<value_type>(static_cast<u16>(a) | static_cast<u16>(b));
}

constexpr auto operator&(value_type a, value_type b) -> value_type
{
    return static_cast<value_type>(static_cast<u16>(a) & static_cast<u16>(b));
}

// the way the database spells it, 'int|float', 'any', 'void'; empty for unknown
auto to_string(value_type type) -> std::string;

} // namespace xsk::gsc::meta
