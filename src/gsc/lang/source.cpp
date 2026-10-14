// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/source.hpp"

namespace xsk::gsc
{

sources::sources(loader load) : load_{ std::move(load) }
{
    // slot 0 is the "no file" entry, so path(0) and text(0) are valid and empty
    files_.emplace_back();
}

auto sources::add(std::string const& path, std::string text) -> u32
{
    if (auto const itr = ids_.find(path); itr != ids_.end())
    {
        files_[itr->second].text = std::move(text);
        files_[itr->second].dropped = false;
        return itr->second;
    }

    auto const id = static_cast<u32>(files_.size());
    files_.push_back({ path, std::move(text) });
    ids_.insert({ path, id });

    return id;
}

auto sources::load(std::string const& path) -> u32
{
    if (auto const itr = ids_.find(path); itr != ids_.end() && !files_[itr->second].dropped)
        return itr->second;

    if (!load_)
        return 0;

    auto text = load_(path);

    return text.has_value() ? add(path, std::move(*text)) : 0;
}

auto sources::drop(u32 file) -> void
{
    if (file == 0 || file >= files_.size())
        return;

    files_[file].text = std::string{};
    files_[file].dropped = true;
}

auto sources::path(u32 file) const -> std::string const&
{
    return files_[file < files_.size() ? file : 0].path;
}

auto sources::text(u32 file) const -> std::string_view
{
    return files_[file < files_.size() ? file : 0].text;
}

auto sources::describe(location const& loc) const -> std::string
{
    return std::format("{}:{}:{}", path(loc.file), loc.begin.line, loc.begin.column);
}

} // namespace xsk::gsc
