// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/t6.hpp"
#include "xsk/gsc/engine/t6_context.hpp"

namespace xsk::gsc::t6
{

namespace
{

auto make(bool client, bool console) -> std::unique_ptr<arc::engine>
{
    auto out = std::make_unique<arc::engine>();

    out->features = arc::feature::none;
    out->big_endian = console;
    out->client = client;
    out->magic = console ? header_magic_be : header_magic;
    out->add_codes(code_list);
    out->add_hashes(hash_list);

    return out;
}

} // namespace

context::context(bool client, bool console) : arc::context{ make(client, console), *dialect::find("t6") }
{
}

} // namespace xsk::gsc::t6
