// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/location.hpp"

namespace xsk::gsc
{

struct diagnostic
{
    enum class level : u8
    {
        error,
        warning,
    };

    level severity;
    location loc;
    location expanded_from; // macro use site, file 0 outside an expansion
    std::string message;
};

} // namespace xsk::gsc
