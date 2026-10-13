// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/label.hpp"

namespace xsk::gsc
{

// What an instruction carries besides its opcode, already in the type it has: a
// number, a float, a piece of text or a jump target. What each operand of an
// instruction means, and how it is written in bytecode, is in the layout of its
// opcode. The empty alternative marks the default entry of a switch table.
using operand = std::variant<std::monostate, i64, f32, std::string, label>;

} // namespace xsk::gsc
