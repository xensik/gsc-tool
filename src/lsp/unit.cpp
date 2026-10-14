// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/file.hpp"
#include "xsk/lsp/unit.hpp"

namespace xsk::lsp
{

namespace
{

namespace fs = std::filesystem;

// how far above a document an include is looked for
constexpr auto max_levels = 16;

auto read(settings const& cfg, document const& doc, unit::documents const& open, std::string const& name, std::string& found) -> std::optional<std::string>
{
    auto roots = std::vector<fs::path>{};

    if (!cfg.workdir.empty())
        roots.emplace_back(cfg.workdir);

    roots.insert(roots.end(), cfg.dumps.begin(), cfg.dumps.end());

    auto dir = fs::path{ doc.path }.parent_path();

    for (auto i = 0; i < max_levels && !dir.empty(); i++)
    {
        roots.push_back(dir);

        if (dir == dir.parent_path())
            break;

        dir = dir.parent_path();
    }

    for (auto const& root : roots)
    {
        auto const path = (root / name).lexically_normal().generic_string();

        // what the editor shows wins over what is saved
        for (auto const& [uri, other] : open)
        {
            if (other.path == path)
            {
                found = path;
                return other.text;
            }
        }

        auto ec = std::error_code{};

        if (!fs::is_regular_file(path, ec))
            continue;

        try
        {
            auto const data = utils::file::read(path);

            found = path;
            return std::string{ data.begin(), data.end() };
        }
        catch (std::exception const&)
        {
            // a file that cannot be read is a file that is not there
        }
    }

    return std::nullopt;
}

} // namespace

unit::unit(settings const& cfg, gsc::dialect const& lang, document const& doc, documents const& open)
    : files{ [this, &cfg, &doc, &open](std::string const& name) { return read(cfg, doc, open, name, located[name]); } },
      env{ .syntax = lang.syntax, .engine = std::string{ lang.engine }, .files = &files },
      scripts{ &env, doc.path.ends_with(".csc") ? ".csc" : ".gsc" },
      file{ files.add(doc.path, doc.text) }
{
}

} // namespace xsk::lsp
