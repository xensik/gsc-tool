// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include "xsk/gsc/lang/location.hpp"
#include "xsk/lsp/document.hpp"

namespace xsk::lsp
{

// a place in a document the way the protocol counts it: line and UTF-16 column from 0
auto position(document const& doc, gsc::position const& at) -> utils::json;

auto range(document const& doc, gsc::location const& loc) -> utils::json;

} // namespace xsk::lsp
