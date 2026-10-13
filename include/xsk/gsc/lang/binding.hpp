// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// What the name in a call or a function reference turned out to be.
struct binding
{
    enum class kind : u8
    {
        local,            // a function of the same script
        far,              // a function of another script, named in 'path'
        builtin_function, // implemented by the engine
        builtin_method,
    };

    kind type;
    std::string path; // the script a far function lives in, empty for the rest
};

} // namespace xsk::gsc
