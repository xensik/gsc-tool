// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/iw/context.hpp"

namespace xsk::gsc::iw9
{

// iw9, which knows every name by its hash. 'client' is for the scripts of the client, which are .csc.
struct context final : public iw::context
{
public:
    explicit context(bool client = false);
};

} // namespace xsk::gsc::iw9
