// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/transport.hpp"

namespace xsk::lsp
{

namespace
{

// a body longer than this is not a message, it is a stream gone wrong
constexpr auto max_length = usize{ 1 } << 30;

} // namespace

auto read_message(std::istream& in) -> std::optional<std::string>
{
    auto length = usize{ 0 };
    auto known = false;
    auto line = std::string{};

    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        // the empty line ends the headers
        if (line.empty())
        {
            if (!known)
                return std::nullopt;

            auto body = std::string(length, '\0');

            in.read(body.data(), static_cast<std::streamsize>(length));

            if (static_cast<usize>(in.gcount()) != length)
                return std::nullopt;

            return body;
        }

        auto const colon = line.find(':');

        if (colon == std::string::npos)
            return std::nullopt;

        auto name = line.substr(0, colon);

        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (name != "content-length")
            continue;

        try
        {
            length = std::stoull(line.substr(colon + 1));
        }
        catch (std::exception const&)
        {
            return std::nullopt;
        }

        if (length > max_length)
            return std::nullopt;

        known = true;
    }

    return std::nullopt;
}

auto write_message(std::ostream& out, std::string_view body) -> void
{
    out << "Content-Length: " << body.size() << "\r\n\r\n"
        << body;
    out.flush();
}

} // namespace xsk::lsp
