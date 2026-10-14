// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/iw9.hpp"
#include "xsk/gsc/engine/iw9_context.hpp"

namespace xsk::gsc::iw9
{

namespace
{

auto make(bool client) -> std::unique_ptr<iw::engine>
{
    auto out = std::make_unique<iw::engine>();

    out->features = iw::feature::str4 | iw::feature::params | iw::feature::hash | iw::feature::farcall | iw::feature::switch8;
    out->client = client;
    out->add_codes(code_list);
    out->add_func_hashes(func_list);
    out->add_meth_hashes(meth_list);
    out->add_path_hashes(path_list);
    out->add_name_hashes(hash_list);

    return out;
}

} // namespace

context::context(bool client) : iw::context{ make(client), *dialect::find("iw9"), builtins() }
{
}

} // namespace xsk::gsc::iw9
