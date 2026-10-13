// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/iw/image.hpp"

namespace xsk::gsc
{

// The .gscbin file an Infinity Ward script ships as: "GSC\0", three lengths, the
// stack compressed with zlib, then the bytecode. The lengths are little endian
// on every platform, the big endian consoles included.
struct gscbin
{
    static auto read(std::span<u8 const> data) -> iw::image;
    static auto write(iw::image const& img) -> std::vector<u8>;
};

} // namespace xsk::gsc
