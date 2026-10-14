// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/arc/context.hpp"

namespace xsk::gsc::t7
{

// t7. 'client' is for the scripts of the client, which are .csc. t7 shipped two
// bytecode versions: 0x1C, two byte opcodes and what is written, and the older
// 0x1B, one byte opcodes, which a context of its own reads.
struct context final : public arc::context
{
public:
    explicit context(bool client = false, u8 version = 0x1C);
};

} // namespace xsk::gsc::t7
