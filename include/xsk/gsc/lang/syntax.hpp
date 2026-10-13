// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// What separates one dialect of the language from another. The front end reads these
// and nothing else about the engine it is working for.
struct syntax
{
    enum values : u16
    {
        none = 0,
        arc = 1 << 0,           // a Treyarch dialect: its keyword set and the rules that go with it
        hashstr = 1 << 1,       // #"name" hashed string literals
        t7 = 1 << 2,            // the T7 language revision: === !== -> & references, classes, #using #insert #precache #namespace
        namespaces = 1 << 3,    // functions are written with 'function' and belong to a namespace
        refvarg = 1 << 4,       // a function reference is written '&name'
        foreach_line = 1 << 5,  // the hidden locals of a foreach are named after its line
        foreach_index = 1 << 6, // a two name foreach reads 'index, value' and its key is a hidden local
        waitframe = 1 << 7,     // the 'waitframe' statement
        boolfuncs = 1 << 8,     // 'isdefined' and 'istrue' are keywords, not calls
    };

    syntax() = default;
    constexpr syntax(const values v) : value_(v) {}
    constexpr operator values() const { return value_; }
    constexpr auto operator&(const values rhs) const -> values { return static_cast<values>(value_ & rhs); }

    friend constexpr auto operator|(const values lhs, const values rhs) -> values
    {
        return static_cast<values>(static_cast<std::underlying_type_t<values>>(lhs) | static_cast<std::underlying_type_t<values>>(rhs));
    }

private:
    values value_{ none };
};

} // namespace xsk::gsc
