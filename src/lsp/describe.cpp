// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/lsp/describe.hpp"

namespace xsk::lsp
{

auto describe(target const& found) -> std::string
{
    auto text = std::format("```gsc\n{}\n```", found.detail);

    if (!found.about.empty())
    {
        // a line break of the comment is one in the hover too, not a space
        text += "\n\n";

        for (auto const c : found.about)
            text += c == '\n' ? std::string{ "  \n" } : std::string{ c };
    }

    // what the builtin database knows past the doc: each parameter, what comes back, a use
    if (auto const* info = found.info; info != nullptr)
    {
        for (auto i = usize{ 0 }; i < info->params.size(); i++)
        {
            auto const& param = info->params[i];
            auto const type = gsc::meta::to_string(param.type);
            auto line = std::format("\n{}- `{}`", i == 0 ? "\n" : "", found.params[i]);

            if (!type.empty())
                line += std::format(" {}{}", type, param.kind.empty() ? "" : std::format(" ({})", param.kind));

            if (i >= info->required)
                line += ", optional";

            if (!param.doc.empty())
                line += std::format(": {}", param.doc);

            text += line;
        }

        if (auto const type = gsc::meta::to_string(info->returns); !type.empty() && info->returns != gsc::meta::value_type::none)
            text += std::format("\n\nReturns `{}`.", type);

        if (!info->example.empty())
            text += std::format("\n\n```gsc\n{}\n```", info->example);
    }

    auto label = std::string{};

    switch (found.type)
    {
        case target::kind::script: label = found.path; break;
        case target::kind::function: label = found.script; break;
        case target::kind::builtin_function:
        case target::kind::builtin_method:
        {
            auto const* info = found.info;

            label = found.type == target::kind::builtin_method ? "builtin method" : "builtin function";

            if (info != nullptr && !info->on.empty())
                label += std::format(", called on {}", info->on);

            if (info != nullptr && info->dev)
                label += ", developer builds only";

            if (info != nullptr && info->client && !info->server)
                label += ", client scripts only";

            break;
        }
        case target::kind::macro:
            if (found.path.empty())
                label = "predefined macro";
            else
                label = found.script.empty() ? "macro" : std::format("macro in {}", found.script);
            break;
        case target::kind::parameter: label = "parameter"; break;
        case target::kind::local: label = "local variable"; break;
    }

    if (!label.empty())
        text += std::format("\n\n*{}*", label);

    return text;
}

} // namespace xsk::lsp
