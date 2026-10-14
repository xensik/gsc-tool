// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/mute.hpp"

namespace xsk::lsp
{

namespace
{

// the codes listed after a marker on a line, nothing when the marker is not in a '//' comment there
auto codes_after(std::string_view line, std::string_view marker) -> std::optional<std::vector<std::string>>
{
    auto const comment = line.find("//");

    if (comment == std::string_view::npos)
        return std::nullopt;

    auto rest = line.substr(comment + 2);

    rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));

    if (!rest.starts_with(marker))
        return std::nullopt;

    rest.remove_prefix(marker.size());

    auto out = std::vector<std::string>{};

    while (!rest.empty())
    {
        auto const begin = rest.find_first_not_of(" \t,");

        if (begin == std::string_view::npos)
            break;

        rest.remove_prefix(begin);

        auto const end = std::min(rest.find_first_of(" \t,"), rest.size());

        out.emplace_back(rest.substr(0, end));
        rest.remove_prefix(end);
    }

    return out;
}

auto lists(std::vector<std::string> const& codes, std::string_view code) -> bool
{
    return std::ranges::any_of(codes, [code](std::string const& entry) { return entry == code || entry == "all"; });
}

} // namespace

auto unmuted(document const& doc, std::vector<gsc::diagnostic> reports) -> std::vector<gsc::diagnostic>
{
    auto file = std::vector<std::string>{};
    auto lines = std::unordered_map<usize, std::vector<std::string>>{}; // from 0

    for (auto i = usize{ 0 }; i < doc.lines.size(); i++)
    {
        auto const text = doc.line(i);

        if (auto codes = codes_after(text, "gsc-ignore-file:"); codes.has_value())
        {
            file.insert(file.end(), codes->begin(), codes->end());
        }
        else if (auto list = codes_after(text, "gsc-ignore:"); list.has_value())
        {
            // alone on its line it speaks for the next one
            auto const alone = text.substr(0, text.find("//")).find_first_not_of(" \t") == std::string_view::npos;
            auto& into = lines[alone ? i + 1 : i];

            into.insert(into.end(), list->begin(), list->end());
        }
    }

    std::erase_if(reports, [&](gsc::diagnostic const& report) {
        if (report.code.empty())
            return false;

        auto const line = static_cast<usize>(std::max(report.loc.begin.line, 1) - 1);
        auto const itr = lines.find(line);

        return lists(file, report.code) || (itr != lines.end() && lists(itr->second, report.code));
    });

    return reports;
}

} // namespace xsk::lsp
