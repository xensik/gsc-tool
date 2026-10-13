// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/dialect.hpp"

namespace xsk::gsc
{

namespace
{

constexpr auto t7_syntax = syntax::arc | syntax::hashstr | syntax::t7 | syntax::namespaces | syntax::refvarg | syntax::foreach_line;

// t8, t9 and jup are missing on purpose: nothing has been checked against their source
constexpr auto dialects = std::to_array<dialect>({
    { "iw5", "IW5", syntax::none },
    { "iw6", "IW6", syntax::none },
    { "iw7", "IW7", syntax::none },
    { "iw8", "IW8", syntax::waitframe | syntax::boolfuncs },
    { "iw9", "IW9", syntax::waitframe | syntax::boolfuncs | syntax::foreach_index },
    { "s1", "S1", syntax::waitframe },
    { "s2", "S2", syntax::waitframe },
    { "s4", "S4", syntax::waitframe | syntax::boolfuncs },
    { "h1", "H1", syntax::waitframe },
    { "h2", "H2", syntax::waitframe },
    { "t6", "T6", syntax::arc | syntax::hashstr },
    { "t7", "T7", t7_syntax },
});

} // namespace

auto dialect::find(std::string_view game) -> dialect const*
{
    auto const it = std::ranges::find(dialects, game, &dialect::game);

    return it != dialects.end() ? &*it : nullptr;
}

} // namespace xsk::gsc
