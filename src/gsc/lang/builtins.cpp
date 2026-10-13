// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/engine/h1.hpp"
#include "xsk/gsc/engine/h2.hpp"
#include "xsk/gsc/engine/iw5_pc.hpp"
#include "xsk/gsc/engine/iw5_ps.hpp"
#include "xsk/gsc/engine/iw5_xb.hpp"
#include "xsk/gsc/engine/iw6_pc.hpp"
#include "xsk/gsc/engine/iw6_ps.hpp"
#include "xsk/gsc/engine/iw6_xb.hpp"
#include "xsk/gsc/engine/iw7.hpp"
#include "xsk/gsc/engine/iw8.hpp"
#include "xsk/gsc/engine/iw9.hpp"
#include "xsk/gsc/engine/s1_pc.hpp"
#include "xsk/gsc/engine/s1_ps.hpp"
#include "xsk/gsc/engine/s1_xb.hpp"
#include "xsk/gsc/engine/s2.hpp"
#include "xsk/gsc/engine/s4.hpp"

namespace xsk::gsc
{

namespace
{

auto names(auto const& funcs, auto const& meths) -> builtins
{
    auto out = builtins{};
    out.functions.reserve(funcs.size());
    out.methods.reserve(meths.size());

    for (auto const& entry : funcs)
        out.functions.insert(entry.second);

    for (auto const& entry : meths)
        out.methods.insert(entry.second);

    return out;
}

} // namespace

auto builtins::load(std::string_view game, std::string_view system) -> std::optional<builtins>
{
    auto const ps = system == "ps3";
    auto const xb = system == "xb2";

    if (game == "iw5")
        return ps ? names(iw5_ps::func_list, iw5_ps::meth_list) : (xb ? names(iw5_xb::func_list, iw5_xb::meth_list) : names(iw5_pc::func_list, iw5_pc::meth_list));

    if (game == "iw6")
        return ps ? names(iw6_ps::func_list, iw6_ps::meth_list) : (xb ? names(iw6_xb::func_list, iw6_xb::meth_list) : names(iw6_pc::func_list, iw6_pc::meth_list));

    if (game == "s1")
        return ps ? names(s1_ps::func_list, s1_ps::meth_list) : (xb ? names(s1_xb::func_list, s1_xb::meth_list) : names(s1_pc::func_list, s1_pc::meth_list));

    if (game == "iw7")
        return names(iw7::func_list, iw7::meth_list);

    if (game == "iw8")
        return names(iw8::func_list, iw8::meth_list);

    if (game == "s2")
        return names(s2::func_list, s2::meth_list);

    if (game == "s4")
        return names(s4::func_list, s4::meth_list);

    if (game == "h1")
        return names(h1::func_list, h1::meth_list);

    if (game == "h2")
        return names(h2::func_list, h2::meth_list);

    if (game == "iw9")
    {
        auto out = names(iw9::func_list, iw9::meth_list);

        for (auto const& entry : iw9::func_list)
            out.function_ids.insert(entry.first);

        for (auto const& entry : iw9::meth_list)
            out.method_ids.insert(entry.first);

        out.hash = iw9::hash;
        return out;
    }

    return std::nullopt;
}

} // namespace xsk::gsc
