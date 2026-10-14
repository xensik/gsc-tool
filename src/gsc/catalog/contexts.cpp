// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/catalog/contexts.hpp"
#include "xsk/gsc/engine/h1_context.hpp"
#include "xsk/gsc/engine/h2_context.hpp"
#include "xsk/gsc/engine/iw5_pc_context.hpp"
#include "xsk/gsc/engine/iw5_ps_context.hpp"
#include "xsk/gsc/engine/iw5_xb_context.hpp"
#include "xsk/gsc/engine/iw6_pc_context.hpp"
#include "xsk/gsc/engine/iw6_ps_context.hpp"
#include "xsk/gsc/engine/iw6_xb_context.hpp"
#include "xsk/gsc/engine/iw7_context.hpp"
#include "xsk/gsc/engine/iw8_context.hpp"
#include "xsk/gsc/engine/iw9_context.hpp"
#include "xsk/gsc/engine/s1_pc_context.hpp"
#include "xsk/gsc/engine/s1_ps_context.hpp"
#include "xsk/gsc/engine/s1_xb_context.hpp"
#include "xsk/gsc/engine/s2_context.hpp"
#include "xsk/gsc/engine/s4_context.hpp"
#include "xsk/gsc/engine/t6_context.hpp"
#include "xsk/gsc/engine/t7_context.hpp"

namespace xsk::gsc::catalog
{

// One engine per game and system. The consoles of the seventh generation are big
// endian and have tables of their own.
auto iw_context(std::string_view game, std::string_view system, bool client) -> std::unique_ptr<iw::context>
{
    auto const ps = system == "ps3";
    auto const xb = system == "xb2";

    if (game == "iw5")
    {
        if (ps)
            return std::make_unique<iw5_ps::context>(client);

        if (xb)
            return std::make_unique<iw5_xb::context>(client);

        return std::make_unique<iw5_pc::context>(client, system == "pc64");
    }

    if (game == "iw6")
    {
        if (ps)
            return std::make_unique<iw6_ps::context>(client);

        if (xb)
            return std::make_unique<iw6_xb::context>(client);

        return std::make_unique<iw6_pc::context>(client);
    }

    if (game == "s1")
    {
        if (ps)
            return std::make_unique<s1_ps::context>(client);

        if (xb)
            return std::make_unique<s1_xb::context>(client);

        return std::make_unique<s1_pc::context>(client);
    }

    if (game == "iw7")
        return std::make_unique<iw7::context>(client);

    if (game == "iw8")
        return std::make_unique<iw8::context>(client);

    if (game == "iw9")
        return std::make_unique<iw9::context>(client);

    if (game == "s2")
        return std::make_unique<s2::context>(client);

    if (game == "s4")
        return std::make_unique<s4::context>(client);

    if (game == "h1")
        return std::make_unique<h1::context>(client);

    if (game == "h2")
        return std::make_unique<h2::context>(client);

    return nullptr;
}

auto arc_context(std::string_view game, std::string_view system, bool client, u8 version) -> std::unique_ptr<arc::context>
{
    if (game == "t6")
        return std::make_unique<t6::context>(client, system != "pc32");

    if (game == "t7")
        return std::make_unique<t7::context>(client, version == 0 ? u8{ 0x1C } : version);

    return nullptr;
}

} // namespace xsk::gsc::catalog
