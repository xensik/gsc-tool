// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/value_type.hpp"

namespace xsk::gsc::meta
{

// One parameter of a builtin. A source that only knows how many there are leaves
// the name empty, and one that knows no types leaves the type unknown.
struct param
{
    std::string_view name;
    value_type type;
    std::string_view kind; // the kind of entity it takes, when it takes one: 'player', 'vehicle'
    std::string_view doc;
};

} // namespace xsk::gsc::meta
