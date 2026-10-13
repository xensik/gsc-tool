// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/server.hpp"
#include "xsk/lsp/transport.hpp"
#include "xsk/version.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

// The language server on standard input and output, which is how an editor runs it.
auto main(int argc, char** argv) -> int
{
    using namespace xsk;

    if (argc > 1 && (std::string_view{ argv[1] } == "--version" || std::string_view{ argv[1] } == "-v"))
    {
        std::cout << std::format("GSC Language Server {} created by xensik\n", XSK_VERSION_STR);
        return 0;
    }

#ifdef _WIN32
    // a message is counted in bytes, and text mode would turn every line break into two
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    auto server = lsp::server{};

    while (!server.exited())
    {
        auto const body = lsp::read_message(std::cin);

        // the editor went away without saying so
        if (!body.has_value())
            return 1;

        auto msg = utils::json{};

        try
        {
            msg = utils::json::parse(*body);
        }
        catch (std::exception const& e)
        {
            std::cerr << std::format("gsc-lsp: {}\n", e.what());
            continue;
        }

        for (auto const& reply : server.handle(msg))
            lsp::write_message(std::cout, reply.dump());
    }

    return server.exit_code();
}
