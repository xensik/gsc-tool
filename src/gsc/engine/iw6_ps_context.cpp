// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/engine/iw6_ps.hpp"
#include "xsk/gsc/engine/iw6_ps_context.hpp"

namespace xsk::gsc::iw6_ps
{

namespace
{

auto make(bool client) -> std::unique_ptr<iw::engine>
{
    auto out = std::make_unique<iw::engine>();

    out->features = iw::feature::none;
    out->big_endian = true;
    out->client = client;
    out->string_count = max_string_id;
    out->add_codes(code_list);
    out->add_funcs(func_list);
    out->add_meths(meth_list);
    out->add_tokens(token_list);

    return out;
}

} // namespace

context::context(bool client) : iw::context{ make(client), *dialect::find("iw6"), builtins() }
{
}

} // namespace xsk::gsc::iw6_ps
