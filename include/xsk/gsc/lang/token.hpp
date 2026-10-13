// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/location.hpp"
#include "xsk/gsc/lang/space.hpp"

namespace xsk::gsc
{

// One token set for every dialect. A keyword a dialect does not have never comes out
// of its parser, which is the stage that turns a NAME into a keyword.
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
        SEQ,
        SNE,
        ARROW,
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
        HASHSTR,
        INT,
        FLT,

        DEVBEGIN,
        DEVEND,
        INLINE,
        INCLUDE,
        INSERT,
        USING,
        PRECACHE,
        USINGTREE,
        NAMESPACE,
        ANIMTREE,
        FUNCTION,
        AUTOEXEC,
        CODECALL,
        PRIVATE,
        ENDON,
        NOTIFY,
        WAIT,
        WAITREALTIME,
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
        WORLD,
        CLASSES,
        NEW,
        CONST,
        ISDEFINED,
        ISTRUE,
        VECTORSCALE,
        ANGLESTOUP,
        ANGLESTORIGHT,
        ANGLESTOFORWARD,
        ANGLECLAMP180,
        VECTORTOANGLES,
        ABS,
        GETTIME,
        GETDVAR,
        GETDVARINT,
        GETDVARFLOAT,
        GETDVARVECTOR,
        GETDVARCOLORRED,
        GETDVARCOLORGREEN,
        GETDVARCOLORBLUE,
        GETDVARCOLORALPHA,
        GETFIRSTARRAYKEY,
        GETNEXTARRAYKEY,
        CLASS,
        CONSTRUCTOR,
        DESTRUCTOR,
        VAR,

        HASH,
        NEWLINE,
        EOS,
        COMMENT,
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
    // C11 6.10.3.4p2: a macro name left unreplaced during a rescan stops being a
    // candidate for good, even if it later shows up in a context where it would
    // otherwise expand. Fits in the padding after type/space.
    bool no_expand{ false };
    location pos;
    std::string data;

    token(const kind type, const spacing space, location pos) : type{ type }, space{ space }, pos{ pos } {}
    token(const kind type, const spacing space, location pos, std::string data) : type{ type }, space{ space }, pos{ pos }, data{ std::move(data) } {}
    static auto name(kind k) -> std::string_view;
    auto to_string() const -> std::string;
    auto spelling() const -> std::string;
};

// The canonical spelling of an identifier or a path: lowercase, with forward
// slashes. Names that stand for an id (_id_1A2B, _func_..., _meth_...) keep theirs.
auto make_token(std::string_view str) -> std::string;

} // namespace xsk::gsc
