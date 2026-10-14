// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"

namespace xsk::gsc
{

namespace
{

using keyword = std::pair<std::string_view, token::kind>;

// sorted at compile time, so the tables can be written in any order and still be
// searched without building a map before main
template <usize N>
constexpr auto sorted(std::array<keyword, N> list) -> std::array<keyword, N>
{
    std::ranges::sort(list, {}, &keyword::first);
    return list;
}

constexpr auto iw_keywords = sorted(std::to_array<keyword>({
    { "endon", token::ENDON },
    { "notify", token::NOTIFY },
    { "wait", token::WAIT },
    { "waittill", token::WAITTILL },
    { "waittillmatch", token::WAITTILLMATCH },
    { "waittillframeend", token::WAITTILLFRAMEEND },
    { "waitframe", token::WAITFRAME },
    { "if", token::IF },
    { "else", token::ELSE },
    { "do", token::DO },
    { "while", token::WHILE },
    { "for", token::FOR },
    { "foreach", token::FOREACH },
    { "in", token::IN },
    { "switch", token::SWITCH },
    { "case", token::CASE },
    { "default", token::DEFAULT },
    { "break", token::BREAK },
    { "continue", token::CONTINUE },
    { "return", token::RETURN },
    { "breakpoint", token::BREAKPOINT },
    { "prof_begin", token::PROFBEGIN },
    { "prof_end", token::PROFEND },
    { "assert", token::ASSERT },
    { "assertex", token::ASSERTEX },
    { "assertmsg", token::ASSERTMSG },
    { "thread", token::THREAD },
    { "childthread", token::CHILDTHREAD },
    { "thisthread", token::THISTHREAD },
    { "call", token::CALL },
    { "true", token::TRUE },
    { "false", token::FALSE },
    { "undefined", token::UNDEFINED },
    { "size", token::SIZE },
    { "game", token::GAME },
    { "self", token::SELF },
    { "anim", token::ANIM },
    { "level", token::LEVEL },
    { "isdefined", token::ISDEFINED },
    { "istrue", token::ISTRUE },
}));

constexpr auto arc_keywords = sorted(std::to_array<keyword>({
    { "endon", token::ENDON },
    { "notify", token::NOTIFY },
    { "wait", token::WAIT },
    { "waitrealtime", token::WAITREALTIME },
    { "waittill", token::WAITTILL },
    { "waittillmatch", token::WAITTILLMATCH },
    { "waittillframeend", token::WAITTILLFRAMEEND },
    { "if", token::IF },
    { "else", token::ELSE },
    { "do", token::DO },
    { "while", token::WHILE },
    { "for", token::FOR },
    { "foreach", token::FOREACH },
    { "in", token::IN },
    { "switch", token::SWITCH },
    { "case", token::CASE },
    { "default", token::DEFAULT },
    { "break", token::BREAK },
    { "continue", token::CONTINUE },
    { "return", token::RETURN },
    { "autoexec", token::AUTOEXEC },
    { "codecall", token::CODECALL },
    { "private", token::PRIVATE },
    { "prof_begin", token::PROFBEGIN },
    { "prof_end", token::PROFEND },
    { "thread", token::THREAD },
    { "const", token::CONST },
    { "true", token::TRUE },
    { "false", token::FALSE },
    { "undefined", token::UNDEFINED },
    { "size", token::SIZE },
    { "game", token::GAME },
    { "self", token::SELF },
    { "anim", token::ANIM },
    { "level", token::LEVEL },
    { "isdefined", token::ISDEFINED },
    { "vectorscale", token::VECTORSCALE },
    { "anglestoup", token::ANGLESTOUP },
    { "anglestoright", token::ANGLESTORIGHT },
    { "anglestoforward", token::ANGLESTOFORWARD },
    { "angleclamp180", token::ANGLECLAMP180 },
    { "vectortoangles", token::VECTORTOANGLES },
    { "abs", token::ABS },
    { "gettime", token::GETTIME },
    { "getdvar", token::GETDVAR },
    { "getdvarint", token::GETDVARINT },
    { "getdvarfloat", token::GETDVARFLOAT },
    { "getdvarvector", token::GETDVARVECTOR },
    { "getdvarcolorred", token::GETDVARCOLORRED },
    { "getdvarcolorgreen", token::GETDVARCOLORGREEN },
    { "getdvarcolorblue", token::GETDVARCOLORBLUE },
    { "getdvarcoloralpha", token::GETDVARCOLORALPHA },
    { "getfirstarraykey", token::GETFIRSTARRAYKEY },
    { "getnextarraykey", token::GETNEXTARRAYKEY },
    { "var", token::VAR },
    { "class", token::CLASS },
    { "constructor", token::CONSTRUCTOR },
    { "destructor", token::DESTRUCTOR },
    { "function", token::FUNCTION },
    { "world", token::WORLD },
    { "classes", token::CLASSES },
    { "new", token::NEW },
}));

// the flag a keyword needs, or none when every dialect whose table has it keeps it
constexpr auto needs(token::kind kind) -> syntax::values
{
    switch (kind)
    {
        case token::DO: return syntax::dowhile;
        case token::FOREACH:
        case token::IN: return syntax::foreach;
        case token::WAITTILLFRAMEEND: return syntax::waittillframeend;
        case token::BREAKPOINT: return syntax::breakpoint;
        case token::CHILDTHREAD: return syntax::childthread;
        case token::THISTHREAD: return syntax::thisthread;
        case token::CALL: return syntax::builtin_call;
        case token::ASSERT:
        case token::ASSERTEX:
        case token::ASSERTMSG: return syntax::asserts;
        case token::PROFBEGIN:
        case token::PROFEND: return syntax::profile;
        default: return syntax::none;
    }
}

auto table_of(syntax flags) -> std::span<keyword const>
{
    if (flags & syntax::arc)
        return arc_keywords;

    return iw_keywords;
}

} // namespace

auto keyword_of(syntax flags, std::string_view name) -> token::kind
{
    auto const list = table_of(flags);
    auto const it = std::ranges::lower_bound(list, name, {}, &keyword::first);
    auto const kind = (it != list.end() && it->first == name) ? it->second : token::NAME;

    if (auto const flag = needs(kind); flag != syntax::none && !(flags & flag))
        return token::NAME;

    if (!(flags & syntax::arc))
    {
        if (kind == token::WAITFRAME && !(flags & syntax::waitframe))
            return token::NAME;

        if ((kind == token::ISDEFINED || kind == token::ISTRUE) && !(flags & syntax::boolfuncs))
            return token::NAME;

        return kind;
    }

    if (flags & syntax::t7)
    {
        // opcodes on t6, ordinary function calls from t7 on
        switch (kind)
        {
            case token::ABS:
            case token::GETDVAR:
            case token::GETDVARINT:
            case token::GETDVARFLOAT:
            case token::GETDVARVECTOR:
            case token::GETDVARCOLORRED:
            case token::GETDVARCOLORGREEN:
            case token::GETDVARCOLORBLUE:
            case token::GETDVARCOLORALPHA:
            case token::ANGLESTOUP:
            case token::ANGLESTORIGHT:
            case token::ANGLESTOFORWARD:
            case token::ANGLECLAMP180:
            case token::VECTORTOANGLES:
                return token::NAME;
            default:
                return kind;
        }
    }

    // what the T7 revision added to the language
    switch (kind)
    {
        case token::VAR:
        case token::CLASS:
        case token::CONSTRUCTOR:
        case token::DESTRUCTOR:
        case token::FUNCTION:
        case token::WORLD:
        case token::CLASSES:
        case token::NEW:
            return token::NAME;
        default:
            return kind;
    }
}

auto keywords_of(syntax flags) -> std::vector<std::string_view>
{
    auto out = std::vector<std::string_view>{};

    for (auto const& entry : table_of(flags))
    {
        if (keyword_of(flags, entry.first) != token::NAME)
            out.push_back(entry.first);
    }

    return out;
}

} // namespace xsk::gsc
