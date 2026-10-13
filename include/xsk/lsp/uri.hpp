// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::lsp
{

// A document is named by a 'file:' URI on the wire and by its path everywhere else.
// The path uses forward slashes on every system.
auto uri_to_path(std::string_view uri) -> std::string;
auto path_to_uri(std::string_view path) -> std::string;

} // namespace xsk::lsp
