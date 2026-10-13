// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/define.hpp"
#include "xsk/gsc/lang/directive.hpp"
#include "xsk/gsc/lang/lexer.hpp"

namespace xsk::gsc
{

// A C style preprocessor over a stack of lexers, one per header being read. Like the
// lexer it never throws: an error is reported, the offending line or expansion is
// dropped and the token stream goes on.
struct preprocessor
{
private:
    // Unwinds to the nearest recovery point once an error has been reported. It never
    // leaves this class.
    struct bail
    {
    };

    source_env const* env_;
    diagnostics* diag_;
    std::stack<lexer> lexer_;
    std::vector<u32> includes_;
    std::stack<std::stack<directive>> indents_;
    std::unordered_map<std::string_view, directive::kind> directives_;
    std::unordered_map<std::string, define> defines_;
    std::set<std::string> reject_;
    std::deque<token> tokens_;
    std::vector<token> expr_;
    std::vector<location> inactive_;
    location site_;
    std::string date_;
    std::string time_;
    usize curr_expr_{ 0 };
    u32 expand_{ 0 };
    u32 skip_{ 0 };
    token::kind last_{ token::NEWLINE };
    bool directive_{ false };

public:
    preprocessor(source_env const* env, diagnostics* diag, u32 file);
    auto process() -> token;

    // Starts reading '<file>.gsh' in place. False, with the reason reported at 'loc',
    // when the header cannot be opened or is already being read.
    auto push_header(location const& loc, std::string const& file) -> bool;
    auto in_header() const -> bool { return lexer_.size() > 1; }

    // Where the macro being expanded was used, null outside an expansion. Tokens that
    // come out of an expansion carry the position of the macro body instead.
    auto expansion() const -> location const* { return expand_ ? &site_ : nullptr; }

    // The ranges conditional directives left out, from the directive that opened each
    // one to the directive that closed it.
    auto inactive() const -> std::vector<location> const& { return inactive_; }
    auto macros() const -> std::unordered_map<std::string, define> const& { return defines_; }

private:
    [[noreturn]] auto fail(location const& loc, std::string message) const -> void;
    auto recover() -> void;
    auto skip_enter(bool skip, location const& loc) -> void;
    auto skip_leave(bool skip, location const& loc) -> void;
    auto pop_header() -> void;
    auto skip_line() -> void;
    auto finish_line() -> void;
    auto next_token() -> token;
    auto read_token() -> token;
    auto read_newline() -> void;
    auto read_name() -> std::optional<std::string>;
    auto read_directive(token const& tok) -> void;
    auto read_directive_if(token const& tok) -> void;
    auto read_directive_ifdef(token const& tok, bool negate) -> void;
    auto read_directive_elif(token const& tok) -> void;
    auto read_directive_elifdef(token const& tok, bool negate) -> void;
    auto read_directive_else(token const& tok) -> void;
    auto read_directive_endif(token const& tok) -> void;
    auto read_directive_define(token const& tok) -> void;
    auto read_directive_undef(token const& tok) -> void;
    auto read_directive_unsupported(token const& tok) -> void;
    auto read_directive_token(token::kind type, token const& hash, token& name) -> void;
    auto read_hashtoken(token const& hash) -> void;
    auto read_hashtoken_glued(token::kind type, token const& hash, token& name) -> void;
    auto expandable(token& tok) -> define*;
    auto paste(token const& lhs, token const& rhs) -> token;
    auto expand(token& tok, define& def) -> void;
    auto expand_arg(std::vector<token> const& arg) -> std::vector<token>;
    auto expand_params(token const& tok, define const& def) -> std::vector<std::vector<token>>;
    auto expect(token const& tok, token::kind expected) const -> void;
    auto evaluate() -> bool;
    auto evaluate_line() -> bool;
    auto eval_next() -> token&;
    auto eval_peek() -> token&;
    auto eval_prev() -> token&;
    auto eval_atend() -> bool;
    auto eval_check(token::kind type) -> bool;
    auto eval_match(token::kind type) -> bool;
    auto eval_consume(token::kind type, std::string_view msg) -> token&;
    auto eval_expr() -> i64;
    auto eval_expr_or() -> i64;
    auto eval_expr_and() -> i64;
    auto eval_expr_bwor() -> i64;
    auto eval_expr_bwexor() -> i64;
    auto eval_expr_bwand() -> i64;
    auto eval_expr_eq() -> i64;
    auto eval_expr_lge() -> i64;
    auto eval_expr_shift() -> i64;
    auto eval_expr_add() -> i64;
    auto eval_expr_factor() -> i64;
    auto eval_expr_unary() -> i64;
    auto eval_expr_primary() -> i64;
    auto get_local_time(std::tm& l_time) const -> void;
    auto get_date_define(std::tm const* time_p) -> void;
    auto get_time_define(std::tm const* time_p) -> void;
};

} // namespace xsk::gsc
