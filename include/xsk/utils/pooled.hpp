// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/utils/pool.hpp"

namespace xsk::utils
{

// A type whose objects come from the pool: derive from this. The operators are
// inherited, and a type deleted through a base has to have a virtual destructor,
// which hands them the size of what is really deleted.
//
// Only the sized operator delete is declared, on purpose: a deletion that cannot
// supply the size fails to compile instead of handing a block to the wrong list.
struct pooled
{
    static auto operator new(usize size) -> void*
    {
        return pool::acquire(size);
    }

    static auto operator delete(void* mem, usize size) -> void
    {
        pool::release(mem, size);
    }
};

} // namespace xsk::utils
