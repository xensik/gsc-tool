// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/syntax.hpp"
#include "xsk/gsc/lang/token.hpp"

namespace xsk::gsc
{

// What a lower case word is in a dialect: the kind of its keyword, or NAME. A word
// some games keep for themselves is an ordinary name in the others.
auto keyword_of(syntax flags, std::string_view name) -> token::kind;

// every word that is a keyword in the dialect, in alphabetical order
auto keywords_of(syntax flags) -> std::vector<std::string_view>;

} // namespace xsk::gsc
