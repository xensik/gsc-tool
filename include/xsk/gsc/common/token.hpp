// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

namespace xsk::gsc
{

struct token
{
    enum kind : u8
    {
        PLUS,
        MINUS,
        STAR,
        DIV,
        MOD,
        BITOR,
        BITAND,
        BITEXOR,
        SHL,
        SHR,
        ASSIGN,
        PLUSEQ,
        MINUSEQ,
        STAREQ,
        DIVEQ,
        MODEQ,
        BITOREQ,
        BITANDEQ,
        BITEXOREQ,
        SHLEQ,
        SHREQ,
        INC,
        DEC,
        GT,
        LT,
        GE,
        LE,
        NE,
        EQ,
        OR,
        AND,
        TILDE,
        BANG,
        QMARK,
        COLON,
        SHARP,
        COMMA,
        DOT,
        DOUBLEDOT,
        ELLIPSIS,
        SEMICOLON,
        DOUBLECOLON,
        LBRACKET,
        RBRACKET,
        LBRACE,
        RBRACE,
        LPAREN,
        RPAREN,

        NAME,
        PATH,
        STRING,
        ISTRING,
        INT,
        FLT,

        DEVBEGIN,
        DEVEND,
        DEVBEGIN2,
        DEVEND2,
        INLINE,
        INCLUDE,
        USINGTREE,
        ANIMTREE,
        ENDON,
        NOTIFY,
        WAIT,
        WAITTILL,
        WAITTILLMATCH,
        WAITTILLFRAMEEND,
        WAITFRAME,
        IF,
        ELSE,
        DO,
        WHILE,
        FOR,
        FOREACH,
        IN,
        SWITCH,
        CASE,
        DEFAULT,
        BREAK,
        CONTINUE,
        RETURN,
        BREAKPOINT,
        PROFBEGIN,
        PROFEND,
        ASSERT,
        ASSERTEX,
        ASSERTMSG,
        THREAD,
        CHILDTHREAD,
        THISTHREAD,
        CALL,
        TRUE,
        FALSE,
        UNDEFINED,
        SIZE,
        GAME,
        SELF,
        ANIM,
        LEVEL,
        ISDEFINED,
        ISTRUE,

        HASH,
        NEWLINE,
        EOS,
        DEFINED,
        MACROBEGIN,
        MACROEND,
        MACROARG,
        MACROVAOPT,
        MACROVAARGS,
        MACROVAOPTEND,
        STRINGIZE,
        PASTE
    };

    kind type;
    spacing space;
    location pos;
    // C11 6.10.3.4p2: a macro name left unreplaced during a rescan stops being a
    // candidate for good, even if it later shows up in a context where it would
    // otherwise expand. Fits in the padding after type/space.
    bool no_expand{ false };
    std::string data;

    token(const kind type, const spacing space, location pos) : type{ type }, space{ space }, pos{ pos } {}
    token(const kind type, const spacing space, location pos, std::string data) : type{ type }, space{ space }, pos{ pos }, data{ std::move(data) } {}
    static auto name(kind k) -> std::string_view;
    auto to_string() const -> std::string;
    auto spelling() const -> std::string;
};

} // namespace xsk::gsc
