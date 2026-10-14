// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/text.hpp"

namespace xsk::lsp
{

namespace
{

// The bytes of the character that starts at a byte, 1 for one that starts none: a
// text that is not UTF-8 still has to come out with every byte accounted for.
auto char_size(std::string_view text, usize at) -> usize
{
    auto const lead = static_cast<u8>(text[at]);
    auto const size = lead < 0x80 ? 1u : (lead >> 5) == 0x6 ? 2u
                                     : (lead >> 4) == 0xE   ? 3u
                                     : (lead >> 3) == 0x1E  ? 4u
                                                            : 1u;

    return at + size <= text.size() ? size : 1;
}

} // namespace

auto line_starts(std::string_view text) -> std::vector<usize>
{
    auto out = std::vector<usize>{ 0 };

    for (auto i = usize{ 0 }; i < text.size(); i++)
    {
        if (text[i] == '\n')
            out.push_back(i + 1);
    }

    return out;
}

auto utf16_length(std::string_view text) -> u32
{
    auto out = u32{ 0 };

    for (auto i = usize{ 0 }; i < text.size();)
    {
        auto const size = char_size(text, i);

        // what takes four bytes here takes a surrogate pair there
        out += size == 4 ? 2 : 1;
        i += size;
    }

    return out;
}

auto compiled(std::string_view text) -> bool
{
    return text.substr(0, 4096).find('\0') != std::string_view::npos;
}

auto utf8_offset(std::string_view line, u32 units) -> usize
{
    auto at = usize{ 0 };

    while (at < line.size() && units > 0)
    {
        auto const size = char_size(line, at);
        auto const taken = size == 4 ? 2u : 1u;

        if (taken > units)
            break;

        units -= taken;
        at += size;
    }

    return at;
}

} // namespace xsk::lsp
