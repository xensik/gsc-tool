// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include <charconv>

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"

namespace xsk::utils
{

namespace
{

struct parser
{
    std::string_view text;
    usize pos{ 0 };
    u32 depth{ 0 };

    [[noreturn]] auto fail(std::string_view what) const -> void
    {
        throw json::error(std::format("json: {} at offset {}", what, pos));
    }

    auto skip() -> void
    {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r'))
            pos++;
    }

    auto peek() const -> char
    {
        return pos < text.size() ? text[pos] : '\0';
    }

    auto expect(char c) -> void
    {
        if (peek() != c)
            fail(std::format("expected '{}'", c));

        pos++;
    }

    auto word(std::string_view name) -> bool
    {
        if (text.substr(pos, name.size()) != name)
            return false;

        pos += name.size();
        return true;
    }

    auto hex4() -> u32
    {
        if (pos + 4 > text.size())
            fail("bad escape");

        auto out = u32{ 0 };

        for (auto i = 0; i < 4; i++)
        {
            auto const c = text[pos++];

            if (c >= '0' && c <= '9')
                out = out * 16 + static_cast<u32>(c - '0');
            else if (c >= 'a' && c <= 'f')
                out = out * 16 + static_cast<u32>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                out = out * 16 + static_cast<u32>(c - 'A' + 10);
            else
                fail("bad escape");
        }

        return out;
    }

    static auto utf8(std::string& out, u32 code) -> void
    {
        if (code < 0x80)
        {
            out += static_cast<char>(code);
        }
        else if (code < 0x800)
        {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
        else if (code < 0x10000)
        {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    auto string() -> std::string
    {
        auto out = std::string{};

        expect('"');

        while (true)
        {
            if (pos >= text.size())
                fail("unterminated string");

            auto const c = text[pos++];

            if (c == '"')
                return out;

            if (c != '\\')
            {
                out += c;
                continue;
            }

            if (pos >= text.size())
                fail("bad escape");

            switch (text[pos++])
            {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u':
                {
                    auto code = hex4();

                    // a character outside the basic plane comes as two halves
                    if (code >= 0xD800 && code < 0xDC00 && word("\\u"))
                    {
                        auto const low = hex4();

                        if (low < 0xDC00 || low > 0xDFFF)
                            fail("bad surrogate pair");

                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    }

                    utf8(out, code);
                    break;
                }
                default:
                    fail("bad escape");
            }
        }
    }

    auto number() -> json
    {
        auto const start = pos;
        auto whole = true;

        if (peek() == '-')
            pos++;

        while (pos < text.size() && ((text[pos] >= '0' && text[pos] <= '9') || text[pos] == '.' || text[pos] == 'e' || text[pos] == 'E' || text[pos] == '+' || text[pos] == '-'))
        {
            whole = whole && text[pos] >= '0' && text[pos] <= '9';
            pos++;
        }

        auto const part = text.substr(start, pos - start);

        if (whole)
        {
            auto out = i64{ 0 };

            if (std::from_chars(part.data(), part.data() + part.size(), out).ec == std::errc{})
                return out;
        }

        // ponytail: strtod for the floats, from_chars for them is not there on every
        // standard library this builds with
        auto const copy = std::string{ part };
        char* end = nullptr;
        auto const out = std::strtod(copy.c_str(), &end);

        if (copy.empty() || end != copy.c_str() + copy.size())
            fail("bad number");

        return out;
    }

    auto parse_value() -> json
    {
        // a message is a few levels deep, anything that is not is not a message
        if (++depth > 256)
            fail("nested too deep");

        skip();

        auto out = json{};

        if (peek() == '{')
        {
            auto members = json::object{};

            pos++;
            skip();

            while (peek() != '}')
            {
                skip();

                auto key = string();

                skip();
                expect(':');
                members.emplace_back(std::move(key), parse_value());
                skip();

                if (peek() != '}')
                    expect(',');
            }

            pos++;
            out = std::move(members);
        }
        else if (peek() == '[')
        {
            auto elements = json::array{};

            pos++;
            skip();

            while (peek() != ']')
            {
                elements.push_back(parse_value());
                skip();

                if (peek() != ']')
                    expect(',');
            }

            pos++;
            out = std::move(elements);
        }
        else if (peek() == '"')
        {
            out = string();
        }
        else if (word("true"))
        {
            out = true;
        }
        else if (word("false"))
        {
            out = false;
        }
        else if (word("null"))
        {
            out = nullptr;
        }
        else if (peek() == '-' || (peek() >= '0' && peek() <= '9'))
        {
            out = number();
        }
        else
        {
            fail("unexpected character");
        }

        depth--;
        return out;
    }
};

// The bytes of the UTF-8 character that starts at a byte, 0 when none does: a lone
// continuation byte, a sequence cut short, or one that says more than it has to.
auto utf8_size(std::string const& str, usize at) -> usize
{
    auto const lead = static_cast<u8>(str[at]);
    auto const size = lead < 0x80 ? 1u : (lead >= 0xC2 && lead < 0xE0) ? 2u
                                     : (lead >> 4) == 0xE              ? 3u
                                     : (lead >= 0xF0 && lead < 0xF5)   ? 4u
                                                                       : 0u;

    if (size == 0 || at + size > str.size())
        return 0;

    for (auto i = usize{ 1 }; i < size; i++)
    {
        if ((static_cast<u8>(str[at + i]) & 0xC0) != 0x80)
            return 0;
    }

    return size;
}

// What is written has to be UTF-8 whatever the text was: a byte that is not part of
// a character goes out as the replacement character.
auto write_string(std::string& out, std::string const& str) -> void
{
    out += '"';

    for (auto i = usize{ 0 }; i < str.size();)
    {
        auto const c = str[i];
        auto const size = utf8_size(str, i);

        if (size != 1)
        {
            if (size == 0)
                out += "\\ufffd";
            else
                out.append(str, i, size);

            i += std::max<usize>(size, 1);
            continue;
        }

        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<u8>(c) < 0x20)
                    out += std::format("\\u{:04x}", static_cast<u8>(c));
                else
                    out += c;
                break;
        }

        i++;
    }

    out += '"';
}

auto write(std::string& out, json const& data) -> void
{
    if (auto const* b = std::get_if<bool>(&data.value); b != nullptr)
    {
        out += *b ? "true" : "false";
    }
    else if (auto const* i = std::get_if<i64>(&data.value); i != nullptr)
    {
        out += std::format("{}", *i);
    }
    else if (auto const* f = std::get_if<f64>(&data.value); f != nullptr)
    {
        // there is no way to write one that is not a number
        out += std::isfinite(*f) ? std::format("{}", *f) : "null";
    }
    else if (auto const* s = std::get_if<std::string>(&data.value); s != nullptr)
    {
        write_string(out, *s);
    }
    else if (auto const* a = std::get_if<json::array>(&data.value); a != nullptr)
    {
        out += '[';

        for (auto n = usize{ 0 }; n < a->size(); n++)
        {
            if (n != 0)
                out += ',';

            write(out, (*a)[n]);
        }

        out += ']';
    }
    else if (auto const* o = std::get_if<json::object>(&data.value); o != nullptr)
    {
        out += '{';

        for (auto n = usize{ 0 }; n < o->size(); n++)
        {
            if (n != 0)
                out += ',';

            write_string(out, (*o)[n].first);
            out += ':';
            write(out, (*o)[n].second);
        }

        out += '}';
    }
    else
    {
        out += "null";
    }
}

// What reading something that is not there gives.
// ponytail: leaked on purpose, a static with a destructor would trip the debug
// build's -Wexit-time-destructors
auto missing() -> json const&
{
    static auto const* none = new json{};

    return *none;
}

auto no_items() -> json::array const&
{
    static auto const* none = new json::array{};

    return *none;
}

} // namespace

auto json::parse(std::string_view text) -> json
{
    auto reader = parser{ text };
    auto out = reader.parse_value();

    reader.skip();

    if (reader.pos != text.size())
        reader.fail("trailing characters");

    return out;
}

auto json::dump() const -> std::string
{
    auto out = std::string{};

    write(out, *this);
    return out;
}

auto json::operator[](std::string_view key) const -> json const&
{
    if (auto const* members = std::get_if<object>(&value); members != nullptr)
    {
        for (auto const& entry : *members)
        {
            if (entry.first == key)
                return entry.second;
        }
    }

    return missing();
}

auto json::operator[](usize index) const -> json const&
{
    if (auto const* elements = std::get_if<array>(&value); elements != nullptr && index < elements->size())
        return (*elements)[index];

    return missing();
}

auto json::str(std::string_view fallback) const -> std::string
{
    if (auto const* s = std::get_if<std::string>(&value); s != nullptr)
        return *s;

    return std::string{ fallback };
}

auto json::num(i64 fallback) const -> i64
{
    if (auto const* i = std::get_if<i64>(&value); i != nullptr)
        return *i;

    if (auto const* f = std::get_if<f64>(&value); f != nullptr)
        return static_cast<i64>(*f);

    return fallback;
}

auto json::flag(bool fallback) const -> bool
{
    if (auto const* b = std::get_if<bool>(&value); b != nullptr)
        return *b;

    return fallback;
}

auto json::items() const -> array const&
{
    if (auto const* elements = std::get_if<array>(&value); elements != nullptr)
        return *elements;

    return no_items();
}

} // namespace xsk::utils
