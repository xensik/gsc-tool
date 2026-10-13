// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

struct directive
{
    enum kind : u8
    {
        IF,
        IFDEF,
        IFNDEF,
        ELIF,
        ELIFDEF,
        ELIFNDEF,
        ELSE,
        ENDIF,
        DEFINE,
        UNDEF,
        PRAGMA,
        WARNING,
        ERROR,
        LINE,
        INCLUDE,
        INLINE,
        INSERT,
        USING,
        PRECACHE,
        USINGTREE,
        NAMESPACE
    };

    kind type;
    bool skip;
    bool exec;
};

} // namespace xsk::gsc
