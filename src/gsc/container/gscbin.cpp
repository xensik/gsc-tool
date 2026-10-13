// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/reader.hpp"
#include "xsk/utils/writer.hpp"
#include "xsk/utils/zlib.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/container/gscbin.hpp"

namespace xsk::gsc
{

auto gscbin::read(std::span<u8 const> data) -> iw::image
{
    auto in = utils::reader{ data.data(), data.size() };

    auto const name = in.read_cstr();
    auto const compressed = in.read<u32>();
    auto const length = in.read<u32>();
    auto const bytecode = in.read<u32>();

    if (in.pos() + compressed + bytecode != data.size())
        throw error("script file deserialize error");

    auto const body = data.subspan(in.pos());
    auto out = iw::image{};

    out.stack = utils::zlib::decompress({ body.begin(), body.begin() + compressed }, length);
    out.script.assign(body.begin() + compressed, body.end());

    return out;
}

auto gscbin::write(iw::image const& img) -> std::vector<u8>
{
    auto const packed = utils::zlib::compress(img.stack);
    auto out = utils::writer{ 16 + packed.size() + img.script.size() };

    out.write_cstr("GSC");
    out.write<u32>(static_cast<u32>(packed.size()));
    out.write<u32>(static_cast<u32>(img.stack.size()));
    out.write<u32>(static_cast<u32>(img.script.size()));

    auto data = std::vector<u8>{ out.data(), out.data() + out.pos() };

    data.insert(data.end(), packed.begin(), packed.end());
    data.insert(data.end(), img.script.begin(), img.script.end());

    return data;
}

} // namespace xsk::gsc
