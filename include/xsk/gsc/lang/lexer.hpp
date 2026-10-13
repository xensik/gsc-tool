// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/diagnostics.hpp"
#include "xsk/gsc/lang/lookahead.hpp"
#include "xsk/gsc/lang/source_env.hpp"
#include "xsk/gsc/lang/token.hpp"

namespace xsk::gsc
{

// Never throws. A malformed token is reported and the lexer carries on with the
// closest thing it can make of it, so one run finds every lexical error in the file.
struct lexer
{
private:
    source_env const* env_;
    diagnostics* diag_;
    lookahead reader_;
    location loc_;
    usize buflen_{ 0 };
    spacing spacing_{ spacing::null };
    bool comments_;
    bool overflow_{ false };
    std::array<char, 0x1000> buffer_{};

public:
    // The text must outlive the lexer. With 'comments' set each comment comes out as
    // a COMMENT token, which is what a syntax highlighter wants; the preprocessor
    // leaves it off.
    lexer(source_env const* env, diagnostics* diag, u32 file, std::string_view text, bool comments = false);
    auto lex() -> token;

private:
    auto push(char c) -> void;
    auto advance() -> void;
    auto linewrap() -> void;
    auto skip_comment(char close) -> bool;
    auto bad_number(std::string_view what) -> token;
};

} // namespace xsk::gsc
