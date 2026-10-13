// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/ir/assembly.hpp"
#include "xsk/gsc/ir/layout.hpp"

namespace xsk::gsc
{

// Text assembly: an assembly written out to be read, edited and assembled again.
// One format for every instruction set. The layout of an opcode says how each of
// its operands is spelled, so nothing here knows any opcode by name.
//
//   sub:name
//       loc_1A
//           opcode operand operand
//           end_switch 2
//               case 1 loc_30
//               default loc_38
//   end:name
//
// 'title' goes in the comment the text opens with.
auto print_assembly(assembly const& data, layout_table const& layouts, std::string_view title) -> std::string;
auto parse_assembly(std::span<u8 const> text, layout_table const& layouts) -> assembly;

} // namespace xsk::gsc
