// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/t7.hpp"
#include "xsk/gsc/engine/t7_context.hpp"

namespace xsk::gsc::t7
{

namespace
{

auto make(bool client, u8 version) -> std::unique_ptr<arc::engine>
{
    auto out = std::make_unique<arc::engine>();
    auto const old = version == 0x1B;

    out->features = arc::feature::header72 | arc::feature::size64 | arc::feature::hashids | arc::feature::devstr | (old ? arc::feature::none : arc::feature::code16);
    out->client = client;
    out->magic = old ? header_magic_1b : header_magic;

    if (old)
        out->add_codes(code_list_1b);
    else
        out->add_codes(code_list);

    out->add_hashes(hash_list);

    // ponytail: msvc (19.44) emits "spinpropkey" as "ghostindemo" when both literals
    // share a translation unit (#260), so this one lives outside t7_hash.cpp. Upgrade
    // path if more collisions turn up: store the names as one blob plus offsets.
    out->add_hash(0xA5236ECF, "spinpropkey");

    return out;
}

} // namespace

context::context(bool client, u8 version) : arc::context{ make(client, version), *dialect::find("t7") }
{
}

} // namespace xsk::gsc::t7
