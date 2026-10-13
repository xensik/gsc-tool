// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/string.hpp"
#include "xsk/gsc/lang/lexer.hpp"

namespace xsk::gsc
{

namespace
{

// a source file saved as UTF-8 with a byte order mark starts with EF BB BF
auto skip_bom(std::string_view text) -> std::string_view
{
    return text.starts_with("\xEF\xBB\xBF") ? text.substr(3) : text;
}

} // namespace

lexer::lexer(source_env const* env, diagnostics* diag, u32 file, std::string_view text, bool comments) : env_{ env }, diag_{ diag }, reader_{ skip_bom(text).data(), skip_bom(text).size() }, comments_{ comments }
{
    loc_.file = file;
}

auto lexer::lex() -> token
{
    buflen_ = 0;
    overflow_ = false;

    while (true)
    {
        auto& last = reader_.last_byte;
        auto& curr = reader_.curr_byte;
        auto path = false;
        auto localize = false;
        loc_.step();

        if (reader_.ended())
        {
            if (curr == 0 && last != '\n')
            {
                curr = -1;
                return token{ token::NEWLINE, spacing_, loc_ };
            }
            else
                return token{ token::EOS, spacing_, loc_ };
        }

        if (last == 0 || last == '\n')
            spacing_ = spacing::null;
        else if (last == ' ' || last == '\t')
            spacing_ = (spacing_ == spacing::null || spacing_ == spacing::empty) ? spacing::empty : spacing::back;
        else
            spacing_ = spacing::none;

        advance();

        switch (last)
        {
            case ' ':
            case '\t':
            case '\r':
                loc_.step();
                continue;
            case '\n':
                loc_.lines();
                loc_.step();
                return token{ token::NEWLINE, spacing_, loc_ };
            case '\\':
                diag_->error(loc_, "invalid token ('\\')");
                continue;
            case '/':
            {
                if (curr != '=' && curr != '#' && curr != '@' && curr != '*' && curr != '/')
                    return token{ token::DIV, spacing_, loc_ };

                // a comment steps the location as it crosses lines, this is where it began
                auto const start = loc_.begin;
                advance();

                if (last == '=')
                    return token{ token::DIVEQ, spacing_, loc_ };

                // Always a token, in every build. A prod build drops the block in the
                // compiler instead of skipping the text here, so what is inside still
                // goes through the lexer and a '#/' written inside a comment cannot end
                // the block early. Whether blocks are balanced is for the parser to say:
                // it sees headers spliced in, a lexer only sees its own file.
                if (last == '#')
                    return token{ token::DEVBEGIN, spacing_, loc_ };

                if (last == '@')
                {
                    if (!skip_comment('@'))
                        diag_->error(location{ loc_.file, start, loc_.end }, "unmatched script doc comment start ('/@')");
                }
                else if (last == '*')
                {
                    if (!skip_comment('*'))
                        diag_->error(location{ loc_.file, start, loc_.end }, "unmatched multiline comment start ('/*')");
                }
                else
                {
                    while (!reader_.ended() && curr != '\n')
                        advance();
                }

                if (comments_)
                    return token{ token::COMMENT, spacing_, location{ loc_.file, start, loc_.end } };

                continue;
            }
            case '#':
                if (curr == '/')
                {
                    advance();
                    return token{ token::DEVEND, spacing_, loc_ };
                }

                return token{ token::SHARP, spacing_, loc_ };
            case '*':
                if (curr != '=' && curr != '/')
                    return token{ token::STAR, spacing_, loc_ };

                advance();

                if (last == '=')
                    return token{ token::STAREQ, spacing_, loc_ };

                diag_->error(loc_, "unmatched multiline comment end ('*/')");
                continue;
            case '"':
                goto lex_string;
            case '.':
                if (curr == '.')
                {
                    advance();

                    if (curr != '.')
                        return token{ token::DOUBLEDOT, spacing_, loc_ };

                    advance();
                    return token{ token::ELLIPSIS, spacing_, loc_ };
                }

                if (curr < '0' || curr > '9')
                    return token{ token::DOT, spacing_, loc_ };
                goto lex_number;
            case '(':
                return token{ token::LPAREN, spacing_, loc_ };
            case ')':
                return token{ token::RPAREN, spacing_, loc_ };
            case '{':
                return token{ token::LBRACE, spacing_, loc_ };
            case '}':
                return token{ token::RBRACE, spacing_, loc_ };
            case '[':
                return token{ token::LBRACKET, spacing_, loc_ };
            case ']':
                return token{ token::RBRACKET, spacing_, loc_ };
            case ',':
                return token{ token::COMMA, spacing_, loc_ };
            case ';':
                return token{ token::SEMICOLON, spacing_, loc_ };
            case ':':
                if (curr != ':')
                    return token{ token::COLON, spacing_, loc_ };

                advance();
                return token{ token::DOUBLECOLON, spacing_, loc_ };
            case '?':
                return token{ token::QMARK, spacing_, loc_ };
            case '=':
                if (curr != '=')
                    return token{ token::ASSIGN, spacing_, loc_ };

                advance();

                if (curr != '=' || !(env_->syntax & syntax::t7))
                    return token{ token::EQ, spacing_, loc_ };

                advance();
                return token{ token::SEQ, spacing_, loc_ };
            case '+':
                if (curr != '+' && curr != '=')
                    return token{ token::PLUS, spacing_, loc_ };

                advance();

                if (last == '+')
                    return token{ token::INC, spacing_, loc_ };

                return token{ token::PLUSEQ, spacing_, loc_ };
            case '-':
                if (curr != '-' && curr != '=' && !(curr == '>' && (env_->syntax & syntax::t7)))
                    return token{ token::MINUS, spacing_, loc_ };

                advance();

                if (last == '-')
                    return token{ token::DEC, spacing_, loc_ };

                if (last == '>')
                    return token{ token::ARROW, spacing_, loc_ };

                return token{ token::MINUSEQ, spacing_, loc_ };
            case '%':
                if (curr != '=')
                    return token{ token::MOD, spacing_, loc_ };

                advance();

                return token{ token::MODEQ, spacing_, loc_ };
            case '|':
                if (curr != '|' && curr != '=')
                    return token{ token::BITOR, spacing_, loc_ };

                advance();

                if (last == '|')
                    return token{ token::OR, spacing_, loc_ };

                return token{ token::BITOREQ, spacing_, loc_ };
            case '&':
                if (curr != '&' && curr != '=' && curr != '"')
                    return token{ token::BITAND, spacing_, loc_ };

                advance();

                if (last == '&')
                    return token{ token::AND, spacing_, loc_ };

                if (last == '=')
                    return token{ token::BITANDEQ, spacing_, loc_ };

                localize = true;
                goto lex_string;
            case '^':
                if (curr != '=')
                    return token{ token::BITEXOR, spacing_, loc_ };

                advance();
                return token{ token::BITEXOREQ, spacing_, loc_ };
            case '!':
                if (curr != '=')
                    return token{ token::BANG, spacing_, loc_ };

                advance();

                if (curr != '=' || !(env_->syntax & syntax::t7))
                    return token{ token::NE, spacing_, loc_ };

                advance();
                return token{ token::SNE, spacing_, loc_ };
            case '~':
                return token{ token::TILDE, spacing_, loc_ };
            case '<':
                if (curr != '<' && curr != '=')
                    return token{ token::LT, spacing_, loc_ };

                advance();
                if (last == '=')
                    return token{ token::LE, spacing_, loc_ };

                if (curr != '=')
                    return token{ token::SHL, spacing_, loc_ };

                advance();
                return token{ token::SHLEQ, spacing_, loc_ };
            case '>':
                if (curr != '>' && curr != '=')
                    return token{ token::GT, spacing_, loc_ };

                advance();

                if (last == '=')
                    return token{ token::GE, spacing_, loc_ };

                if (curr != '=')
                    return token{ token::SHR, spacing_, loc_ };

                advance();
                return token{ token::SHREQ, spacing_, loc_ };
            default:
                if (last >= '0' && last <= '9')
                    goto lex_number;
                else if (last == '_' || (last >= 'A' && last <= 'Z') || (last >= 'a' && last <= 'z'))
                    goto lex_name;

                diag_->error(loc_, std::format("bad token: '{}'", last));
                continue;
        }

    lex_string:
        while (true)
        {
            if (reader_.ended())
            {
                diag_->error(loc_, "unmatched string start ('\"')");
                break;
            }

            if (curr == '"')
            {
                advance();
                break;
            }

            if (curr == '\n')
            {
                diag_->error(loc_, "unterminated string literal");
                break;
            }

            if (curr == '\\')
            {
                advance();

                if (reader_.ended())
                {
                    diag_->error(loc_, "invalid token ('\\')");
                    break;
                }

                char c = curr;
                switch (curr)
                {
                    case 't': c = '\t'; break;
                    case 'r': c = '\r'; break;
                    case 'n': c = '\n'; break;
                    case '"': c = '\"'; break;
                    case '\\': c = '\\'; break;
                    default: break;
                }

                push(c);
            }
            else
                push(curr);

            advance();
        }

        if (localize)
            return token{ token::ISTRING, spacing_, loc_, std::string{ buffer_.data(), buflen_ } };

        return token{ token::STRING, spacing_, loc_, std::string{ buffer_.data(), buflen_ } };

    lex_name:
        push(last);

        while (true)
        {
            if (reader_.ended())
                break;

            if (!(curr == '\\' || curr == '_' || (curr > 64 && curr < 91) || (curr > 96 && curr < 123) || (curr > 47 && curr < 58)))
                break;

            if (curr == '\\')
            {
                // the second of two backslashes is reported and left out
                if (last == '\\')
                {
                    diag_->error(loc_, "invalid path '\\\\'");
                }
                else
                {
                    path = true;
                    push('/');
                }
            }
            else
                push(curr);

            advance();
        }

        if (path)
        {
            if (buffer_[buflen_ - 1] == '/')
            {
                diag_->error(loc_, "invalid path end '\\'");
                buflen_--;
            }

            return token{ token::PATH, spacing_, loc_, make_token(std::string_view{ buffer_.data(), buflen_ }) };
        }

        return token{ token::NAME, spacing_, loc_, std::string{ buffer_.data(), buflen_ } };

    lex_number:
        if (last == '.' || last != '0' || (last == '0' && (curr != 'o' && curr != 'b' && curr != 'x')))
        {
            push(last);

            auto dot = last == '.' ? 1 : 0;
            auto flt = 0;
            auto exp = 0;

            while (true)
            {
                if (reader_.ended())
                    break;

                if (curr == '\'' && (last == '\'' || last == 'f' || last == '.' || last == 'e' || last == 'E'))
                    return bad_number("invalid number literal");

                if ((curr == '.' || curr == 'f' || curr == 'e' || curr == 'E') && last == '\'')
                    return bad_number("invalid number literal");

                if (curr == '\'')
                {
                    advance();
                    continue;
                }

                if (curr == 'f')
                    flt++;
                else if (curr == '.')
                    dot++;
                else if (curr == 'e' || curr == 'E')
                {
                    exp++;
                    if (exp > 1)
                        return bad_number("invalid number literal");
                    push(curr);
                    advance();

                    if (!reader_.ended() && (curr == '+' || curr == '-'))
                    {
                        push(curr);
                        advance();
                    }

                    if (reader_.ended() || !(curr > 47 && curr < 58))
                        return bad_number("invalid number literal");

                    continue;
                }
                else if (!(curr > 47 && curr < 58))
                    break;

                push(curr);
                advance();
            }

            if (last == '\'')
                return bad_number("invalid number literal");

            if (dot > 1 || flt > 1 || (flt && buffer_[buflen_ - 1] != 'f'))
                return bad_number("invalid number literal");

            // an exponent always yields a float, as in C: 1e5 is a floating literal
            // even though its value is integral
            if (dot || flt || exp)
                return token{ token::FLT, spacing_, loc_, std::string{ buffer_.data(), buflen_ } };

            return token{ token::INT, spacing_, loc_, std::string{ buffer_.data(), buflen_ } };
        }
        else if (curr == 'o')
        {
            advance();

            while (true)
            {
                if (reader_.ended())
                    break;

                if ((curr == '\'' && (last == '\'' || last == 'o')) || (curr == 'o' && last == '\''))
                    return bad_number("invalid octal literal");

                if (curr == '\'')
                {
                    advance();
                    continue;
                }

                if (!(curr > 47 && curr < 56))
                    break;

                push(curr);
                advance();
            }

            if (last == '\'' || buflen_ <= 0)
                return bad_number("invalid octal literal");

            buffer_[buflen_] = '\0';

            return token{ token::INT, spacing_, loc_, utils::string::oct_to_dec(buffer_.data()) };
        }
        else if (curr == 'b')
        {
            push(last);
            push(curr);
            advance();

            while (true)
            {
                if (reader_.ended())
                    break;

                if ((curr == '\'' && (last == '\'' || last == 'b')) || (curr == 'b' && last == '\''))
                    return bad_number("invalid binary literal");

                if (curr == '\'')
                {
                    advance();
                    continue;
                }

                if (curr != '0' && curr != '1')
                    break;

                push(curr);
                advance();
            }

            if (last == '\'' || buflen_ < 3)
                return bad_number("invalid binary literal");

            buffer_[buflen_] = '\0';

            return token{ token::INT, spacing_, loc_, utils::string::bin_to_dec(buffer_.data()) };
        }
        else // 'x', the only prefix left
        {
            push(last);
            push(curr);
            advance();

            while (true)
            {
                if (reader_.ended())
                    break;

                if ((curr == '\'' && (last == '\'' || last == 'x')) || (curr == 'x' && last == '\''))
                    return bad_number("invalid hexadecimal literal");

                if (curr == '\'')
                {
                    advance();
                    continue;
                }

                if (!((curr > 47 && curr < 58) || (curr > 64 && curr < 71) || (curr > 96 && curr < 103)))
                    break;

                push(curr);
                advance();
            }

            if (last == '\'' || buflen_ < 3)
                return bad_number("invalid hexadecimal literal");

            buffer_[buflen_] = '\0';

            return token{ token::INT, spacing_, loc_, utils::string::hex_to_dec(buffer_.data()) };
        }
    }
}

auto lexer::push(char c) -> void
{
    // one byte short of the buffer: the base conversions want a terminator after it
    if (buflen_ >= buffer_.size() - 1)
    {
        // reported once per token, what does not fit is dropped
        if (!overflow_)
            diag_->error(loc_, "max literal size exceeded");

        overflow_ = true;
        return;
    }

    buffer_[buflen_++] = c;
}

auto lexer::advance() -> void
{
    reader_.advance();
    loc_.end.column++;

    if (reader_.curr_byte == '\\') [[unlikely]]
        linewrap();
}

auto lexer::linewrap() -> void
{
    while (reader_.curr_byte == '\\')
    {
        // a backslash that does not open a continuation is left for lex() to report
        if (reader_.available == 1)
            break;

        auto const crlf = reader_.position[1] == '\r' && reader_.available > 2 && reader_.position[2] == '\n';

        if (!crlf && reader_.position[1] != '\n')
            break;

        auto const width = crlf ? usize{ 3 } : usize{ 2 };

        if (reader_.available == width)
        {
            // the file ends on the continuation, there is no line to join
            diag_->error(loc_, "invalid token ('\\')");
            reader_.position += width;
            reader_.available = 0;
            reader_.curr_byte = 0;
            break;
        }

        reader_.position += width;
        reader_.available -= width;
        reader_.curr_byte = *reader_.position;

        loc_.lines();
        loc_.step();
    }
}

// Skips to the end of a block comment whose closer is 'close' followed by '/'.
// False when the input ends first.
auto lexer::skip_comment(char close) -> bool
{
    auto const& last = reader_.last_byte;
    auto const& curr = reader_.curr_byte;
    auto first = true;

    while (true)
    {
        if (reader_.ended())
            return false;

        if (last == close && curr == '/' && !first)
        {
            advance();
            return true;
        }

        auto const newline = curr == '\n';

        advance();
        first = false;

        if (newline)
        {
            loc_.lines();
            loc_.step();
        }
    }
}

// Reports a malformed literal and eats what is left of it, so the tail does not come
// back as tokens of its own.
auto lexer::bad_number(std::string_view what) -> token
{
    auto const& curr = reader_.curr_byte;

    while (!reader_.ended() && (curr == '\'' || curr == '.' || curr == '_' || (curr >= '0' && curr <= '9') || (curr >= 'A' && curr <= 'Z') || (curr >= 'a' && curr <= 'z')))
        advance();

    diag_->error(loc_, std::string{ what });

    return token{ token::INT, spacing_, loc_, "0" };
}

} // namespace xsk::gsc
