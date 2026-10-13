// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/lsp/analysis.hpp"

namespace xsk::lsp
{

// a file the editor has open, with the text it holds there and not the one on disk
struct document
{
    std::string uri;
    std::string path;
    std::string text;
    i64 version{ 0 };
    std::vector<usize> lines; // the offset each line starts at
    analysis info;

    // a line by its number from 0, without its line break, empty when there is none
    auto line(usize index) const -> std::string_view
    {
        if (index >= lines.size())
            return {};

        auto const begin = lines[index];
        auto end = index + 1 < lines.size() ? lines[index + 1] - 1 : text.size();

        if (end > begin && text[end - 1] == '\r')
            end--;

        return std::string_view{ text }.substr(begin, end - begin);
    }
};

} // namespace xsk::lsp
