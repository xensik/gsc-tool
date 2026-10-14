// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::lsp
{

// The front end counts a position in bytes from 1, the protocol in UTF-16 code units
// from 0. These go from one to the other, a line at a time.

// the offset each line of a text starts at
auto line_starts(std::string_view text) -> std::vector<usize>;

// how many UTF-16 code units a piece of UTF-8 text takes
auto utf16_length(std::string_view text) -> u32;

// the byte a number of UTF-16 code units into a line falls on, its length when past the end
auto utf8_offset(std::string_view line, u32 units) -> usize;

// true for bytecode under a source extension, as a t7 '.gsc' fresh out of a fastfile:
// no source text has a NUL byte, and every compiled format has one in its header
auto compiled(std::string_view text) -> bool;

} // namespace xsk::lsp
