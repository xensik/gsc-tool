// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/lang/syntax.hpp"
#include "xsk/lsp/document.hpp"

namespace xsk::lsp
{

// what a highlighted token can be, in the order the editor is told about them
constexpr auto token_types = std::to_array<std::string_view>({ "comment", "string", "number", "keyword", "function", "method", "macro", "variable", "parameter", "property", "namespace" });

// and what can be said about it on top, one bit each
constexpr auto token_modifiers = std::to_array<std::string_view>({ "declaration", "defaultLibrary" });

// The semantic tokens of a document, five numbers each the way the protocol packs
// them: lines and columns relative to the token before, the length, the type and
// the modifiers. The document is lexed as it is written, with no macro expanded and
// no header spliced in. 'natives' can be null.
auto highlight(document const& doc, gsc::syntax flags, gsc::builtins const* natives) -> std::vector<u32>;

} // namespace xsk::lsp
