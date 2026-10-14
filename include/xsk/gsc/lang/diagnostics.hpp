// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/diagnostic.hpp"

namespace xsk::gsc
{

// Where the front end reports instead of throwing. One per parse: the stages keep
// going after an error, so a single run collects every problem in the file.
struct diagnostics
{
    std::vector<diagnostic> list;
    usize errors{ 0 };

    auto error(location const& loc, std::string message, location const& expanded_from = {}, std::string_view code = {}) -> void
    {
        list.push_back({ diagnostic::level::error, loc, expanded_from, std::move(message), code });
        errors++;
    }

    auto warning(location const& loc, std::string message, location const& expanded_from = {}, std::string_view code = {}) -> void
    {
        list.push_back({ diagnostic::level::warning, loc, expanded_from, std::move(message), code });
    }
};

} // namespace xsk::gsc
