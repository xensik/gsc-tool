// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/uri.hpp"

namespace xsk::lsp
{

namespace
{

auto hex(char c) -> int
{
    if (c >= '0' && c <= '9')
        return c - '0';

    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;

    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;

    return -1;
}

// 'c:' or 'C:', the drive of a Windows path
auto has_drive(std::string_view path) -> bool
{
    return path.size() >= 2 && path[1] == ':' && ((path[0] >= 'a' && path[0] <= 'z') || (path[0] >= 'A' && path[0] <= 'Z'));
}

} // namespace

auto uri_to_path(std::string_view uri) -> std::string
{
    if (uri.starts_with("file://"))
        uri.remove_prefix(7);

    auto out = std::string{};

    for (auto i = usize{ 0 }; i < uri.size(); i++)
    {
        if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0)
        {
            out += static_cast<char>(hex(uri[i + 1]) * 16 + hex(uri[i + 2]));
            i += 2;
        }
        else
        {
            out += uri[i] == '\\' ? '/' : uri[i];
        }
    }

    // 'file:///c:/dir' is the path 'c:/dir'
    if (out.size() >= 3 && out[0] == '/' && has_drive(std::string_view{ out }.substr(1)))
        out.erase(0, 1);

    return out;
}

auto path_to_uri(std::string_view path) -> std::string
{
    auto out = std::string{ "file://" };

    if (has_drive(path))
        out += '/';

    for (auto const c : path)
    {
        auto const plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' || c == '.' || c == '~';

        if (c == '\\')
            out += '/';
        else if (plain)
            out += c;
        else
            out += std::format("%{:02X}", static_cast<u8>(c));
    }

    return out;
}

} // namespace xsk::lsp
