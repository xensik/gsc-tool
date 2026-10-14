// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/syntax.hpp"
#include "xsk/gsc/lang/token.hpp"
#include "xsk/lsp/document.hpp"

namespace xsk::lsp
{

// A document read token by token as it is written: comments and line breaks
// included, no macro expanded, no header spliced in. What the editor points at is
// in here, and nowhere else is it where the editor sees it.
auto scan(document const& doc, gsc::syntax flags) -> std::vector<gsc::token>;

// The name or path a place is in, or right behind, the size of the list when there
// is none. The place is a line from 0 and a byte into it.
auto name_at(std::vector<gsc::token> const& toks, usize line, usize column) -> usize;

// the token before or after one that is not a line break nor a comment, null at either end
auto near(std::vector<gsc::token> const& toks, usize at, int step) -> gsc::token const*;

// The parameters of the function a name declares, when it reads 'name ( ... ) {'.
// Whether a function can be declared where the name is, the caller knows.
auto declares(std::vector<gsc::token> const& toks, usize at) -> std::optional<std::vector<std::string>>;

// The name of the function a token is inside, the size of the list when it is in
// none. A Treyarch function can sit in a class.
auto enclosing(std::vector<gsc::token> const& toks, usize at, gsc::syntax flags) -> usize;

// true for a name that reads as a variable: not a keyword, a field, a call nor what qualifies one
auto is_variable(std::vector<gsc::token> const& toks, usize at, gsc::syntax flags) -> bool;

} // namespace xsk::lsp
