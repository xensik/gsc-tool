// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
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

namespace xsk::gsc::catalog
{

auto builtins_of(std::string_view game, std::string_view system) -> std::optional<gsc::builtins>
{
    auto const ps = system == "ps3";
    auto const xb = system == "xb2";

    if (game == "iw5")
        return ps ? iw5_ps::builtins() : (xb ? iw5_xb::builtins() : iw5_pc::builtins());

    if (game == "iw6")
        return ps ? iw6_ps::builtins() : (xb ? iw6_xb::builtins() : iw6_pc::builtins());

    if (game == "s1")
        return ps ? s1_ps::builtins() : (xb ? s1_xb::builtins() : s1_pc::builtins());

    if (game == "iw7")
        return iw7::builtins();

    if (game == "iw8")
        return iw8::builtins();

    if (game == "iw9")
        return iw9::builtins();

    if (game == "s2")
        return s2::builtins();

    if (game == "s4")
        return s4::builtins();

    if (game == "h1")
        return h1::builtins();

    if (game == "h2")
        return h2::builtins();

    return std::nullopt;
}

} // namespace xsk::gsc::catalog
