// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc::arc
{

// what an import is used for, and how its name is looked up
enum class import_flags : u8
{
    none = 0,
    func_reference = 1,
    func_call = 2,
    func_call_thread = 3,
    meth_call = 4,
    meth_call_thread = 5,
    developer = 0x10,
    unscoped = 0x20,
};

} // namespace xsk::gsc::arc
