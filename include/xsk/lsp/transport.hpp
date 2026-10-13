// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::lsp
{

// A message on the wire is a 'Content-Length' header, an empty line, and that many
// bytes of JSON.

// the body of the next message, nothing when the stream ends or stops making sense
auto read_message(std::istream& in) -> std::optional<std::string>;
auto write_message(std::ostream& out, std::string_view body) -> void;

} // namespace xsk::lsp
