// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/lsp/resolve.hpp"
#include "xsk/lsp/scan.hpp"
#include "xsk/lsp/text.hpp"

namespace xsk::lsp
{

namespace
{

using gsc::token;
using namespace std::string_view_literals;

// true when 'a' comes before 'b' in the text
auto before(gsc::position const& a, gsc::position const& b) -> bool
{
    return a.line < b.line || (a.line == b.line && a.column < b.column);
}

auto trim(std::string_view text) -> std::string_view
{
    auto const begin = text.find_first_not_of(" \t");

    if (begin == std::string_view::npos)
        return {};

    return text.substr(begin, text.find_last_not_of(" \t") - begin + 1);
}

// the lines of a text, without their line breaks
auto rows_of(std::string_view text) -> std::vector<std::string_view>
{
    auto const starts = line_starts(text);
    auto out = std::vector<std::string_view>{};

    for (auto i = usize{ 0 }; i < starts.size(); i++)
    {
        auto end = i + 1 < starts.size() ? starts[i + 1] - 1 : text.size();

        if (end > starts[i] && text[end - 1] == '\r')
            end--;

        out.push_back(text.substr(starts[i], end - starts[i]));
    }

    return out;
}

// The comment right above a line: a run of '//' lines, or a '/* */' or '/@ @/'
// block that closes on the line above. Without its markers, a line per line.
auto comment_above(std::vector<std::string_view> const& rows, usize line) -> std::string
{
    if (line == 0 || line > rows.size())
        return {};

    auto const last = trim(rows[line - 1]);
    auto parts = std::vector<std::string_view>{};

    if (last.starts_with("//"))
    {
        for (auto i = line; i > 0 && trim(rows[i - 1]).starts_with("//"); i--)
            parts.push_back(trim(trim(rows[i - 1]).substr(2)));
    }
    else if (last.ends_with("*/") || last.ends_with("@/"))
    {
        auto const open = last.ends_with("*/") ? "/*"sv : "/@"sv;
        auto closed = false;

        for (auto i = line; i > 0 && !closed; i--)
        {
            auto row = trim(rows[i - 1]);

            if (i == line)
                row.remove_suffix(2);

            if (row.starts_with(open))
            {
                row.remove_prefix(2);
                closed = true;
            }
            else if (row.starts_with('*'))
            {
                // the star some put in front of every line of a block is not said
                row.remove_prefix(1);
            }

            parts.push_back(trim(row));
        }

        if (!closed)
            return {};
    }

    auto out = std::string{};

    for (auto const part : std::vector<std::string_view>{ parts.rbegin(), parts.rend() })
    {
        if (out.empty() && part.empty())
            continue;

        out += out.empty() ? "" : "\n";
        out += part;
    }

    while (out.ends_with('\n'))
        out.pop_back();

    return out;
}

// a '#define' as written, with the lines it runs over
auto definition(std::vector<std::string_view> const& rows, usize line) -> std::string
{
    auto out = std::string{};

    for (auto i = line; i < rows.size(); i++)
    {
        out += trim(rows[i]);

        if (!trim(rows[i]).ends_with('\\'))
            break;

        out += '\n';
    }

    return out;
}

// 'name( a, b )'
auto signature(gsc::symbol const& func) -> std::string
{
    auto out = func.name + "(";

    for (auto i = usize{ 0 }; i < func.params.size(); i++)
        out += (i == 0 ? " " : ", ") + func.params[i];

    return out + (func.params.empty() ? ")" : " )");
}

struct resolver
{
    document const& doc;
    unit& world;
    gsc::builtins const* natives;
    gsc::program const& prog;
    gsc::script_symbols const& own;
    bool arc;

    // something declared in one of the files of the unit
    auto make(target::kind type, u32 file, gsc::location const& loc, std::string detail) -> target
    {
        auto out = target{ .type = type, .detail = std::move(detail), .about = {}, .script = {}, .path = doc.path };
        auto text = std::string_view{ doc.text };

        if (file != world.file)
        {
            // an included script lets go of its text once its functions are listed
            out.script = world.files.path(file);
            out.path = world.located[out.script];
            auto const id = world.files.load(out.script);

            text = id != 0 ? world.files.text(id) : std::string_view{};
        }

        auto const rows = rows_of(text);
        auto const line = static_cast<usize>(std::max(loc.begin.line, 1) - 1);

        if (line >= rows.size())
            return out;

        auto const row = rows[line];
        auto const column = [row](i32 at) { return utf16_length(row.substr(0, std::min(static_cast<usize>(std::max(at, 1) - 1), row.size()))); };

        out.line = static_cast<u32>(line);
        out.begin = column(loc.begin.column);
        out.end = loc.end.line == loc.begin.line ? column(loc.end.column) : utf16_length(row);
        if (type == target::kind::function || type == target::kind::macro)
            out.about = comment_above(rows, line);

        if (type == target::kind::macro)
            out.detail = definition(rows, line);

        return out;
    }

    // a file named by an include, 'name.gsc' or 'name.gsh'
    auto script(std::string const& name) -> std::optional<target>
    {
        if (world.files.load(name) == 0)
            return std::nullopt;

        return target{ .type = target::kind::script, .detail = name, .about = {}, .script = name, .path = world.located[name] };
    }

    auto builtin(std::string const& name) const -> std::optional<target>
    {
        if (natives != nullptr && natives->is_function(name))
            return target{ .type = target::kind::builtin_function, .detail = name, .about = {}, .script = {}, .path = {} };

        if (natives != nullptr && natives->is_method(name))
            return target{ .type = target::kind::builtin_method, .detail = name, .about = {}, .script = {}, .path = {} };

        return std::nullopt;
    }

    auto function(gsc::symbol const& func) -> target
    {
        return make(target::kind::function, func.loc.file, func.loc, signature(func));
    }

    auto call(std::string const& name, std::string const& qualifier) -> std::optional<target>
    {
        if (!qualifier.empty())
        {
            if (auto const* func = world.scripts.script(qualifier).find(name); func != nullptr)
                return function(*func);

            // a Treyarch qualifier is a namespace, which any script can declare
            if (!arc)
                return std::nullopt;
        }

        if (!arc)
        {
            if (auto found = builtin(name); found.has_value())
                return found;
        }

        if (auto const* func = own.find(name); func != nullptr)
            return function(*func);

        for (auto const& inc : prog.includes)
        {
            if (auto const* func = world.scripts.script(inc->path->value).find(name); func != nullptr)
                return function(*func);
        }

        return builtin(name);
    }
};

} // namespace

auto resolve(document const& doc, unit& world, gsc::builtins const* natives, usize line, usize column) -> std::optional<target>
{
    auto const flags = world.env.syntax;
    auto const toks = scan(doc, flags);
    auto const cursor = gsc::position{ static_cast<i32>(line + 1), static_cast<i32>(column + 1) };
    auto at = toks.size();

    // the name the cursor is in, or right behind
    for (auto i = usize{ 0 }; i < toks.size(); i++)
    {
        auto const& tok = toks[i];

        if (tok.type != token::NAME && tok.type != token::PATH)
            continue;

        if (before(cursor, tok.pos.begin))
            break;

        if (!before(tok.pos.end, cursor))
        {
            at = i;
            break;
        }
    }

    if (at == toks.size())
        return std::nullopt;

    auto const& tok = toks[at];
    auto const* prev = near(toks, at, -1);
    auto const* next = near(toks, at, 1);
    auto const word = gsc::make_token(tok.data);
    auto const extension = doc.path.ends_with(".csc") ? ".csc"sv : ".gsc"sv;
    auto diag = gsc::diagnostics{};
    auto reader = gsc::parser{ &world.env, &diag, world.file };
    auto const prog = reader.parse();
    auto const arc = static_cast<bool>(flags & gsc::syntax::arc);
    auto look = resolver{ doc, world, natives, *prog, world.scripts.add(doc.path, *prog, diag.errors), arc };

    // '#include maps\mp\_utility;' names a script, '#inline' a header
    if (prev != nullptr && prev->type == token::NAME && prev->pos.begin.line == tok.pos.begin.line)
    {
        auto const* sharp = near(toks, static_cast<usize>(prev - toks.data()), -1);

        if (sharp != nullptr && sharp->type == token::SHARP)
        {
            auto const directive = gsc::make_token(prev->data);

            if (directive == "include" || directive == "using")
                return look.script(word + std::string{ extension });

            if (directive == "inline" || directive == "insert")
                return look.script(word + ".gsh");
        }
    }

    // 'maps\mp\_utility::name' names the script before it names the function
    if (next != nullptr && next->type == token::DOUBLECOLON)
        return look.script(word + std::string{ extension });

    // a field or a method of a class has nothing that declares it
    if (prev != nullptr && (prev->type == token::DOT || prev->type == token::ARROW))
        return std::nullopt;

    if (auto const& macros = reader.ppr().macros(); prev == nullptr || prev->type != token::DOUBLECOLON)
    {
        if (auto const itr = macros.find(tok.data); itr != macros.end())
        {
            if (itr->second.pos.file == 0)
                return target{ .type = target::kind::macro, .detail = tok.data, .about = {}, .script = {}, .path = {} };

            return look.make(target::kind::macro, itr->second.pos.file, itr->second.pos, {});
        }
    }

    if (gsc::keyword_of(flags, word) != token::NAME)
        return std::nullopt;

    if (prev != nullptr && prev->type == token::DOUBLECOLON)
    {
        auto const* path = near(toks, static_cast<usize>(prev - toks.data()), -1);
        auto const qualified = path != nullptr && (path->type == token::PATH || path->type == token::NAME) && path->pos.end.line == prev->pos.begin.line && path->pos.end.column == prev->pos.begin.column;

        return look.call(word, qualified ? gsc::make_token(path->data) : std::string{});
    }

    // '&name' is how a Treyarch script takes a function
    if ((next != nullptr && next->type == token::LPAREN) || (prev != nullptr && prev->type == token::BITAND))
        return look.call(word, {});

    // a local is where the function around it first writes it, which counts from the
    // name of the function: Treyarch declares one inside a class too
    auto const nested = arc ? 1u : 0u;
    auto start = toks.size();
    auto depth = 0u;
    auto outer = 0u;

    for (auto i = usize{ 0 }; i < at; i++)
    {
        if (toks[i].type == token::LBRACE)
        {
            depth++;
        }
        else if (toks[i].type == token::RBRACE)
        {
            depth = depth > 0 ? depth - 1 : 0;

            if (depth == outer)
                start = toks.size();
        }
        else if (toks[i].type == token::NAME && depth <= nested && declares(toks, i).has_value())
        {
            start = i;
            outer = depth;
        }
    }

    if (start == toks.size())
        return std::nullopt;

    auto body = toks.size();

    for (auto i = start + 1; i <= at; i++)
    {
        auto const& use = toks[i];

        if (use.type == token::LBRACE && body == toks.size())
            body = i;

        if (use.type != token::NAME || gsc::make_token(use.data) != word)
            continue;

        auto const* left = near(toks, i, -1);
        auto const* right = near(toks, i, 1);

        if (left != nullptr && (left->type == token::DOT || left->type == token::ARROW || left->type == token::DOUBLECOLON))
            continue;

        if (right != nullptr && (right->type == token::LPAREN || right->type == token::DOUBLECOLON))
            continue;

        return look.make(i < body ? target::kind::parameter : target::kind::local, world.file, use.pos, word);
    }

    return std::nullopt;
}

} // namespace xsk::lsp
