// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// What separates one dialect of the language from another. The front end reads these
// and nothing else about the engine it is working for. Call of Duty (iw1) is the
// baseline: it has none of them, and whatever a later game added to the language is
// a flag here, set by the games that have it.
struct syntax
{
    enum values : u32
    {
        none = 0,
        arc = 1 << 0,                   // a Treyarch dialect: its keyword set and the rules that go with it
        hashstr = 1 << 1,               // #"name" hashed string literals
        t7 = 1 << 2,                    // the T7 language revision: === !== -> & references, classes, #using #insert #precache #namespace
        namespaces = 1 << 3,            // functions are written with 'function' and belong to a namespace
        refvarg = 1 << 4,               // a function reference is written '&name'
        foreach_line = 1 << 5,          // the hidden locals of a foreach are named after its line
        foreach_index = 1 << 6,         // a two name foreach reads 'index, value' and its key is a hidden local
        waitframe = 1 << 7,             // the 'waitframe' statement
        boolfuncs = 1 << 8,             // 'isdefined' and 'istrue' are keywords, not calls
        include = 1 << 9,               // the #include directive
        inline_file = 1 << 10,          // the #inline directive
        ternary = 1 << 11,              // the 'a ? b : c' expression
        dev_body = 1 << 12,             // a /# #/ block can be the body of a brace-less if or else
        foreach = 1 << 13,              // the 'foreach ( value in array )' loop
        waittillframeend = 1 << 14,     // the 'waittillframeend' statement
        breakpoint = 1 << 15,           // the 'breakpoint' statement
        childthread = 1 << 16,          // 'childthread' calls
        thisthread = 1 << 17,           // 'thisthread', the running thread as a value
        builtin_call = 1 << 18,         // 'call' calls, made to a builtin
        asserts = 1 << 19,              // 'assert', 'assertex' and 'assertmsg' are statements, not calls to builtins
        profile = 1 << 20,              // 'prof_begin' and 'prof_end' are statements, not calls to builtins
        array_literal = 1 << 21,        // the '[ a, b ]' array; '[]' is the baseline's
        tuple_assign = 1 << 22,         // '[ a, b ] = value'
        constants = 1 << 23,            // 'name = value;' constants at file scope
        casts = 1 << 24,                // '(int) x' and '(float) x': Call of Duty's, gone in Call of Duty 4
        block_scope = 1 << 25,          // a local belongs to the block that assigns it and is read only where every path has; without it a function's locals are one frame, undefined until assigned
        known_locals = 1 << 26,         // reading a local the function never assigns is an error; without it a warning, since it reads undefined
        reserved_builtins = 1 << 27,    // a builtin's name is the engine's: a script function cannot take it, and a call naming one is the builtin, on an object or not; without it a script's own functions come first, and a plain call names a builtin function, a call on an object a method
        empty_args = 1 << 28,           // an argument can be left out, 'f( , a )', and passes nothing: Call of Duty's
        dowhile = 1 << 29,              // the 'do ... while' loop: Call of Duty's, gone in Call of Duty 4
        deprecated_constants = 1 << 30, // a file constant draws a warning to use #define instead; Modern Warfare 2's compiler has no #define, so its constants are plain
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
