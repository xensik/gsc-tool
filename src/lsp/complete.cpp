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

auto make(std::string_view label, item kind, std::string detail) -> json::object
{
    return json::object{ { "label", label }, { "kind", static_cast<i32>(kind) }, { "detail", std::move(detail) } };
}

// A function written as a call when the item is taken, with its parameters to fill
// in, or the engine's, whose parameters nothing records, with the cursor between the
// parentheses. Without 'parens' only the name: the text says it is no call.
auto make_call(std::string_view label, item kind, std::string detail, std::vector<std::string> const* params, bool parens) -> json::object
{
    auto out = make(label, kind, std::move(detail));

    if (!parens)
        return out;

    auto text = std::format("{}(", label);

    if (params == nullptr)
        text += " $0 )";
    else if (params->empty())
        text += ")";
    else
    {
        for (auto i = usize{ 0 }; i < params->size(); i++)
            text += std::format("{}${{{}:{}}}", i == 0 ? " " : ", ", i + 1, (*params)[i]);

        text += " )";
    }

    out.emplace_back("insertText", std::move(text));
    out.emplace_back("insertTextFormat", 2);
    return out;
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

auto is_word(char c) -> bool
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// A directive written up to the cursor, '#include maps\mp\_': its name, and what
// follows the name once the name is done. A '#' that starts no directive, as in
// '#/' or '#"hash"', is nothing.
auto directive_of(std::string_view text) -> std::optional<std::pair<std::string_view, std::optional<std::string_view>>>
{
    auto at = text.find_first_not_of(" \t");

    if (at == std::string_view::npos || text[at] != '#')
        return std::nullopt;

    at = std::min(text.find_first_not_of(" \t", at + 1), text.size());

    auto end = at;

    while (end < text.size() && is_word(text[end]))
        end++;

    auto const name = text.substr(at, end - at);

    if (end == text.size())
        return std::pair{ name, std::nullopt };

    if (text[end] != ' ' && text[end] != '\t')
        return std::nullopt;

    auto const rest = text.substr(end);

    return std::pair{ name, rest.substr(std::min(rest.find_first_not_of(" \t"), rest.size())) };
}

// the directives the preprocessor knows, see its constructor
auto directives(gsc::syntax flags) -> json::array
{
    auto out = json::array{};

    for (auto const* name : { "if", "ifdef", "ifndef", "elif", "elifdef", "elifndef", "else", "endif", "define", "undef", "pragma", "warning", "error", "line", "using_animtree" })
        out.push_back(make(name, keyword, "directive"));

    if (flags & gsc::syntax::include)
        out.push_back(make("include", keyword, "directive"));

    if (flags & gsc::syntax::inline_file)
        out.push_back(make("inline", keyword, "directive"));

    if (flags & gsc::syntax::t7)
    {
        for (auto const* name : { "using", "insert", "precache", "namespace" })
            out.push_back(make(name, keyword, "directive"));
    }

    return out;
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

auto complete(document const& doc, unit& world, gsc::builtins const* natives, gsc::meta::library const* library, settings const& cfg, bool snippets, usize line, usize column) -> json::array
{
    auto const written = doc.line(line).substr(0, column);

    if (auto const directive = directive_of(written); directive.has_value())
    {
        auto const& [name, rest] = *directive;

        if (!rest.has_value())
            return directives(world.env.syntax);

        // what an include names is a file, found where includes are looked for first
        if (name == "include" || name == "using" || name == "inline" || name == "insert")
        {
            if (!std::ranges::all_of(*rest, [](char c) { return is_word(c) || c == '\\' || c == '/'; }))
                return {};

            auto const header = name == "inline" || name == "insert";
            auto roots = std::vector<fs::path>{ cfg.dumps.begin(), cfg.dumps.end() };

            roots.insert(roots.begin(), cfg.workdir.empty() ? fs::path{ doc.path }.parent_path() : fs::path{ cfg.workdir });

            if (header)
                return paths(roots, *rest, ".gsh");

            return paths(roots, *rest, doc.path.ends_with(".csc") ? ".csc" : ".gsc");
        }

        // a condition asks about macros, the engine's name among them
        if (name == "ifdef" || name == "ifndef" || name == "elifdef" || name == "elifndef" || name == "undef" || name == "if" || name == "elif")
        {
            auto out = json::array{};

            for (auto const& macro : doc.info.macros)
                out.push_back(make(macro, constant, "macro"));

            if (!world.env.engine.empty())
                out.push_back(make(world.env.engine, constant, "predefined macro"));

            if (name == "if" || name == "elif")
                out.push_back(make("defined", keyword, "operator"));

            return out;
        }

        // what a macro expands to is code like any other
        if (name != "define")
            return {};
    }

    // a '#' that starts no directive starts nothing to offer: '/#', '#"hash"'
    if (written.ends_with('#'))
        return {};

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
    auto const* last = toks.empty() ? nullptr : &toks.back();
    auto const* path = toks.size() >= 2 ? &toks[toks.size() - 2] : nullptr;
    auto const qualified = last != nullptr && last->type == token::DOUBLECOLON && path != nullptr && (path->type == token::PATH || path->type == token::NAME);

    // A name is written as a call unless the text already says what it is: '::name'
    // and '&name' take a function, and a '(' after the word is already there.
    auto rest = doc.line(line).substr(column);

    while (!rest.empty() && is_word(rest.front()))
        rest.remove_prefix(1);

    rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));

    auto const reference = last != nullptr && (last->type == token::BITAND || (last->type == token::DOUBLECOLON && !qualified));
    auto const parens = snippets && !reference && !rest.starts_with('(');

    // behind '::' only the functions of the script named in front of it
    if (last != nullptr && last->type == token::DOUBLECOLON)
    {
        if (qualified)
        {
            auto const script = gsc::make_token(path->data);

            for (auto const& func : world.scripts.script(script).functions)
                out.push_back(make_call(func.name, function, signature(func, script), &func.params, parens));

            return out;
        }

        for (auto const& func : doc.info.functions)
            out.push_back(make_call(func.name, function, signature(func, {}), &func.params, parens));

        return out;
    }

    // 'ent |' is where a method goes: the engine's come first there, and last elsewhere
    auto const object = [&]() {
        if (last == nullptr || last->pos.end.line != cursor.line)
            return false;

        if (last->type == token::RBRACKET)
            return true;

        auto const kind = last->type == token::NAME ? gsc::keyword_of(world.env.syntax, gsc::make_token(last->data)) : token::EOS;

        return kind == token::NAME || kind == token::SELF || kind == token::LEVEL || kind == token::GAME || kind == token::ANIM || kind == token::WORLD;
    }();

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
        out.push_back(make_call(func.name, function, signature(func, {}), &func.params, parens));

    for (auto const& script : doc.info.includes)
    {
        for (auto const& func : world.scripts.script(script).functions)
            out.push_back(make_call(func.name, function, signature(func, script), &func.params, parens));
    }

    if (natives != nullptr)
    {
        // a builtin the tables only know by its id is nothing anyone would type
        // a builtin the database knows is written with the parameters a call must give
        auto const required = [library](std::string const& name, bool method) -> std::optional<std::vector<std::string>> {
            auto const* info = library != nullptr ? library->find(name, method) : nullptr;

            if (info == nullptr)
                return std::nullopt;

            auto out = std::vector<std::string>{};

            for (auto i = usize{ 0 }; i < info->required; i++)
                out.push_back(info->params[i].name.empty() ? std::format("arg{}", i + 1) : std::string{ info->params[i].name });

            return out;
        };

        for (auto const& name : natives->functions)
        {
            if (name.starts_with("_func_"))
                continue;

            auto const params = required(name, false);

            out.push_back(make_call(name, function, "builtin function", params.has_value() ? &*params : nullptr, parens));
        }

        for (auto const& name : natives->methods)
        {
            if (name.starts_with("_meth_"))
                continue;

            auto const params = required(name, true);
            auto item = make_call(name, method, "builtin method", params.has_value() ? &*params : nullptr, parens);

            item.emplace_back("sortText", std::format("{}{}", object ? "0" : "~", name));
            out.push_back(std::move(item));
        }
    }

    for (auto const& name : doc.info.macros)
        out.push_back(make(name, constant, "macro"));

    for (auto const name : gsc::keywords_of(world.env.syntax))
        out.push_back(make(name, keyword, "keyword"));

    return out;
}

} // namespace xsk::lsp
