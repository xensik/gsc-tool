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

// ponytail: every Infinity Ward game from iw5 on gets the whole set it was parsed with
// before the baseline was Call of Duty. Split it by the game that brought each in when
// a game between them gets a dialect.
// Call of Duty and United Offensive: the baseline, with what iw5 no longer has
constexpr auto cod_syntax = syntax::casts | syntax::dev_body | syntax::empty_args | syntax::dowhile;

// Call of Duty 2 and Call of Duty 4, read off their compilers in CoD2rev and KisakCOD, one
// grammar: the parse tree kinds they build, the errors they raise, a /# #/ block that is a
// statement of the grammar, and Scr_GetBuiltin, which takes a function of the script over a builtin
constexpr auto iw3_syntax = syntax::include | syntax::waittillframeend | syntax::breakpoint | syntax::profile | syntax::dev_body | syntax::block_scope | syntax::known_locals;

// Modern Warfare 2, read off its compiler in mw2-decomp: iw3's set with foreach, childthread,
// thisthread, call and file constants, and builtin names a script cannot
// define ("Trying to override builtin function"). Still no do, #inline, ?:, casts or [ a, b ].
// ponytail: its 'call' takes only a pointer, 'call [[ f ]]()'; the flag lets 'call f()' through too
constexpr auto iw4_syntax = iw3_syntax | syntax::foreach | syntax::childthread | syntax::thisthread | syntax::builtin_call | syntax::constants | syntax::reserved_builtins;

constexpr auto iw_syntax = syntax::dowhile | syntax::include | syntax::inline_file | syntax::ternary | syntax::foreach | syntax::waittillframeend | syntax::breakpoint | syntax::childthread | syntax::thisthread | syntax::builtin_call | syntax::asserts | syntax::profile | syntax::array_literal | syntax::tuple_assign | syntax::constants | syntax::deprecated_constants | syntax::block_scope | syntax::known_locals | syntax::reserved_builtins;
constexpr auto arc_syntax = syntax::dowhile | syntax::arc | syntax::hashstr | syntax::dev_body | syntax::known_locals | syntax::reserved_builtins | syntax::include | syntax::inline_file | syntax::ternary | syntax::foreach | syntax::waittillframeend | syntax::profile;
constexpr auto t7_syntax = arc_syntax | syntax::t7 | syntax::namespaces | syntax::refvarg | syntax::foreach_line;

// t8, t9 and jup are missing on purpose: nothing has been checked against their source
constexpr auto dialects = std::to_array<dialect>({
    { "iw1", "IW1", cod_syntax },
    { "uo", "UO", cod_syntax },
    { "iw2", "IW2", iw3_syntax },
    { "iw3", "IW3", iw3_syntax },
    { "iw4", "IW4", iw4_syntax },
    { "iw5", "IW5", iw_syntax },
    { "iw6", "IW6", iw_syntax },
    { "iw7", "IW7", iw_syntax },
    { "iw8", "IW8", iw_syntax | syntax::waitframe | syntax::boolfuncs },
    { "iw9", "IW9", iw_syntax | syntax::waitframe | syntax::boolfuncs | syntax::foreach_index },
    { "s1", "S1", iw_syntax | syntax::waitframe },
    { "s2", "S2", iw_syntax | syntax::waitframe },
    { "s4", "S4", iw_syntax | syntax::waitframe | syntax::boolfuncs },
    { "h1", "H1", iw_syntax | syntax::waitframe },
    { "h2", "H2", iw_syntax | syntax::waitframe },
    { "t6", "T6", arc_syntax },
    { "t7", "T7", t7_syntax },
});

} // namespace

auto dialect::find(std::string_view game) -> dialect const*
{
    auto const it = std::ranges::find(dialects, game, &dialect::game);

    return it != dialects.end() ? &*it : nullptr;
}

} // namespace xsk::gsc
