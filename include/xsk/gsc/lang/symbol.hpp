// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/location.hpp"

namespace xsk::gsc
{

// A function a script declares, as seen from outside the script.
struct symbol
{
    std::string name;
    std::vector<std::string> params;
    location loc;
};

} // namespace xsk::gsc
