// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/sourcepos.hpp"

namespace xsk::gsc
{

// Where in the source each instruction of a compiled script came from: a count, then
// per instruction the offset behind its opcode, the line and the column. Little
// endian whatever the script is.
struct devmap
{
    std::vector<u8> data{ 0, 0, 0, 0 };

    auto add(u32 offset, sourcepos pos) -> void
    {
        put(offset, 4);
        put(static_cast<u16>(pos.line), 2);
        put(static_cast<u16>(pos.column), 2);

        auto const count = u32{ data[0] } | u32{ data[1] } << 8 | u32{ data[2] } << 16 | u32{ data[3] } << 24;

        for (auto i = 0u; i < 4; i++)
            data[i] = static_cast<u8>((count + 1) >> (8 * i));
    }

private:
    auto put(u32 value, u32 bytes) -> void
    {
        for (auto i = 0u; i < bytes; i++)
            data.push_back(static_cast<u8>(value >> (8 * i)));
    }
};

} // namespace xsk::gsc
