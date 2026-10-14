// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/lexer.hpp"
#include "xsk/lsp/complete.hpp"
#include "xsk/lsp/scan.hpp"

namespace xsk::lsp
{

namespace
{

namespace fs = std::filesystem;

using gsc::token;
using utils::json;

// the kinds of item the protocol has numbers for
enum item : i32
{
    method = 2,
    function = 3,
    variable = 6,
    keyword = 14,
    file = 17,
    folder = 19,
    constant = 21,
};

// true when 'a' comes before 'b' in the text
auto before(gsc::position const& a, gsc::position const& b) -> bool
{
    return a.line < b.line || (a.line == b.line && a.column < b.column);
}

auto make(std::string_view label, item kind, std::string detail) -> json
{
    return json::object{ { "label", label }, { "kind", static_cast<i32>(kind) }, { "detail", std::move(detail) } };
}

// 'name( a, b )', and the script it is from when that is another one
auto signature(gsc::symbol const& func, std::string_view script) -> std::string
{
    auto out = func.name + "(";

    for (auto i = usize{ 0 }; i < func.params.size(); i++)
        out += (i == 0 ? " " : ", ") + func.params[i];

    out += func.params.empty() ? ")" : " )";

    if (!script.empty())
        out += std::format("  {}", script);

    return out;
}

// '#include maps\mp\_', written up to the cursor: the directive and the path so far
auto directive_path(std::string_view text) -> std::optional<std::pair<std::string_view, std::string_view>>
{
    auto at = text.find_first_not_of(" \t");

    if (at == std::string_view::npos || text[at] != '#')
        return std::nullopt;

    at = text.find_first_not_of(" \t", at + 1);

    auto const end = text.find_first_of(" \t", at);

    if (at == std::string_view::npos || end == std::string_view::npos)
        return std::nullopt;

    auto const name = text.substr(at, end - at);

    if (name != "include" && name != "using" && name != "inline" && name != "insert")
        return std::nullopt;

    auto const begin = text.find_first_not_of(" \t", end);
    auto const path = begin != std::string_view::npos ? text.substr(begin) : std::string_view{};
    auto const valid = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '\\' || c == '/'; };

    if (!std::ranges::all_of(path, valid))
        return std::nullopt;

    return std::pair{ name, path };
}

// the folders and the files with an extension in the folder a path written so far points into, under any of the roots
auto paths(std::vector<fs::path> const& roots, std::string_view written, std::string_view extension) -> json::array
{
    auto const cut = written.find_last_of("\\/");
    auto sub = std::string{ cut != std::string_view::npos ? written.substr(0, cut) : std::string_view{} };

    // a script writes a backslash, which only one system takes for a separator
    std::ranges::replace(sub, '\\', '/');

    auto found = std::vector<std::pair<std::string, item>>{};

    for (auto const& root : roots)
    {
        auto ec = std::error_code{};

        for (auto itr = fs::directory_iterator{ root / sub, ec }; !ec && itr != fs::directory_iterator{}; itr.increment(ec))
        {
            auto const& path = itr->path();
            auto const name = path.filename().string();

            if (name.starts_with('.'))
                continue;

            if (itr->is_directory(ec))
                found.emplace_back(name, folder);
            else if (gsc::make_token(path.extension().string()) == extension)
                found.emplace_back(path.stem().string(), file);
        }
    }

    // a folder the workdir and a dump both have is offered once
    std::ranges::sort(found);
    found.erase(std::ranges::unique(found).begin(), found.end());

    auto out = json::array{};

    for (auto const& [name, kind] : found)
        out.push_back(make(name, kind, kind == folder ? "folder" : std::format("{}{}", name, extension)));

    return out;
}

} // namespace

auto complete(document const& doc, unit& world, gsc::builtins const* natives, settings const& cfg, usize line, usize column) -> json::array
{
    // what an include names is a file, found where includes are looked for first
    if (auto const directive = directive_path(doc.line(line).substr(0, column)); directive.has_value())
    {
        auto const header = directive->first == "inline" || directive->first == "insert";
        auto roots = std::vector<fs::path>{ cfg.dumps.begin(), cfg.dumps.end() };

        roots.insert(roots.begin(), cfg.workdir.empty() ? fs::path{ doc.path }.parent_path() : fs::path{ cfg.workdir });

        return paths(roots, directive->second, header ? ".gsh" : doc.path.ends_with(".csc") ? ".csc"
                                                                                            : ".gsc");
    }

    auto const cursor = gsc::position{ static_cast<i32>(line + 1), static_cast<i32>(column + 1) };
    auto diag = gsc::diagnostics{};
    auto lexer = gsc::lexer{ &world.env, &diag, world.file, world.files.text(world.file), true };
    auto toks = std::vector<token>{};

    // what is written before the cursor, without the word it is in the middle of
    for (auto tok = lexer.lex(); tok.type != token::EOS; tok = lexer.lex())
    {
        if (tok.type == token::NEWLINE)
            continue;

        if (!before(tok.pos.begin, cursor))
            break;

        auto const inside = before(cursor, tok.pos.end);

        // nothing is offered inside a comment or a string
        if (tok.type == token::COMMENT)
        {
            // a line comment runs up to the end of its line, a cursor there is still in it
            auto const open = doc.line(static_cast<usize>(tok.pos.begin.line - 1)).substr(static_cast<usize>(tok.pos.begin.column - 1), 2) == "//";

            if (inside || (open && !before(tok.pos.end, cursor)))
                return {};

            continue;
        }

        if ((tok.type == token::STRING || tok.type == token::ISTRING || tok.type == token::HASHSTR) && inside)
            return {};

        toks.push_back(std::move(tok));
    }

    if (!toks.empty() && toks.back().type == token::NAME && !before(toks.back().pos.end, cursor))
        toks.pop_back();

    auto out = json::array{};

    // behind '::' only the functions of the script named in front of it
    if (!toks.empty() && toks.back().type == token::DOUBLECOLON)
    {
        auto const* path = toks.size() >= 2 ? &toks[toks.size() - 2] : nullptr;

        if (path != nullptr && (path->type == token::PATH || path->type == token::NAME))
        {
            auto const script = gsc::make_token(path->data);

            for (auto const& func : world.scripts.script(script).functions)
                out.push_back(make(func.name, function, signature(func, script)));

            return out;
        }

        for (auto const& func : doc.info.functions)
            out.push_back(make(func.name, function, signature(func, {})));

        return out;
    }

    // the parameters and the locals the function around the cursor has written so far
    if (auto const start = enclosing(toks, toks.size(), world.env.syntax); start < toks.size())
    {
        auto seen = std::unordered_set<std::string>{};
        auto body = false;

        for (auto i = start + 1; i < toks.size(); i++)
        {
            body = body || toks[i].type == token::LBRACE;

            if (!is_variable(toks, i, world.env.syntax) || std::ranges::binary_search(doc.info.macros, toks[i].data))
                continue;

            if (auto word = gsc::make_token(toks[i].data); seen.insert(word).second)
                out.push_back(make(word, variable, body ? "local variable" : "parameter"));
        }
    }

    for (auto const& func : doc.info.functions)
        out.push_back(make(func.name, function, signature(func, {})));

    for (auto const& script : doc.info.includes)
    {
        for (auto const& func : world.scripts.script(script).functions)
            out.push_back(make(func.name, function, signature(func, script)));
    }

    if (natives != nullptr)
    {
        // a builtin the tables only know by its id is nothing anyone would type
        for (auto const& name : natives->functions)
        {
            if (!name.starts_with("_func_"))
                out.push_back(make(name, function, "builtin function"));
        }

        for (auto const& name : natives->methods)
        {
            if (!name.starts_with("_meth_"))
                out.push_back(make(name, method, "builtin method"));
        }
    }

    for (auto const& name : doc.info.macros)
        out.push_back(make(name, constant, "macro"));

    for (auto const name : gsc::keywords_of(world.env.syntax))
        out.push_back(make(name, keyword, "keyword"));

    return out;
}

} // namespace xsk::lsp
