// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/position.hpp"

namespace xsk::gsc
{

// A range inside one source file. The file is an id handed out by the source table
// (0 is no file), not a pointer to its name: a table entry can be replaced while
// locations that refer to it are still alive.
struct location
{
    u32 file{ 0 };
    position begin;
    position end;

    auto step() -> void
    {
        begin = end;
    }

    auto columns(i32 count = 1) -> void
    {
        end.column = std::max(1, end.column + count);
    }

    auto lines(i32 count = 1) -> void
    {
        if (count)
        {
            end.column = 1;
            end.line = std::max(1, end.line + count);
        }
    }
};

} // namespace xsk::gsc
