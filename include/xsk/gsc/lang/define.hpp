// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/token.hpp"

namespace xsk::gsc
{

struct define
{
    enum kind : u8
    {
        PLAIN,
        BUILTIN,
        OBJECT,
        FUNCTION
    };

    kind type;
    bool vararg;
    std::vector<token> args;
    std::vector<token> exp;
    location pos; // where it was defined, file 0 for the predefined ones
};

} // namespace xsk::gsc
