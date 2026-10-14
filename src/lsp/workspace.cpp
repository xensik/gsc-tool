// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/file.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/scan.hpp"
#include "xsk/lsp/text.hpp"
#include "xsk/lsp/workspace.hpp"

namespace xsk::lsp
{

namespace
{

namespace fs = std::filesystem;

using gsc::token;

// ponytail: a workdir pointed at a home directory would be walked whole; this is
// where the walk gives up. A list of folders to skip is the next step.
constexpr auto max_files = usize{ 200'000 };

auto is_script(fs::path const& path) -> bool
{
    auto const ext = gsc::make_token(path.extension().string());

    return ext == ".gsc" || ext == ".csc";
}

// the path of a file from a root, nothing when it is not under it
auto under(fs::path const& path, fs::path const& root) -> std::optional<std::string>
{
    auto const rel = path.lexically_relative(root);

    if (rel.empty() || *rel.begin() == "..")
        return std::nullopt;

    return rel.generic_string();
}

} // namespace

workspace::workspace(settings const& cfg, gsc::dialect const& lang, gsc::builtins const* natives, unit::documents const* open)
    : cfg_{ cfg }, open_{ open }, natives_{ natives }, arc_{ static_cast<bool>(lang.syntax & gsc::syntax::arc) },
      files_{ [this](std::string const& name) { return read(name); } },
      env_{ .syntax = lang.syntax, .engine = std::string{ lang.engine }, .files = &files_ },
      gsc_{ &env_, ".gsc" },
      csc_{ &env_, ".csc" }
{
    if (!cfg.workdir.empty())
        roots_.emplace_back(cfg.workdir);

    roots_.insert(roots_.end(), cfg.dumps.begin(), cfg.dumps.end());
}

auto workspace::read(std::string const& name) -> std::optional<std::string>
{
    // a script under no root goes by its own path
    auto candidates = std::vector<std::string>{};

    if (fs::path{ name }.is_absolute())
        candidates.push_back(fs::path{ name }.lexically_normal().generic_string());
    else
    {
        for (auto const& root : roots_)
            candidates.push_back((root / name).lexically_normal().generic_string());
    }

    for (auto const& path : candidates)
    {
        for (auto const& [uri, doc] : *open_)
        {
            if (doc.path == path)
            {
                located_[name] = path;
                return doc.text;
            }
        }

        auto ec = std::error_code{};

        if (!fs::is_regular_file(path, ec))
            continue;

        try
        {
            auto const data = utils::file::read(path);

            located_[name] = path;
            return std::string{ data.begin(), data.end() };
        }
        catch (std::exception const&)
        {
            // a file that cannot be read is a file that is not there
        }
    }

    return std::nullopt;
}

auto workspace::text(std::string const& name) -> std::string
{
    auto const id = files_.load(name);

    if (id == 0)
        return {};

    auto out = std::string{ files_.text(id) };

    // read again next time: it may have changed by then
    files_.drop(id);
    return out;
}

auto workspace::scripts() -> std::vector<std::string>
{
    if (!disk_.has_value())
    {
        auto found = std::vector<std::string>{};
        auto seen = std::unordered_set<std::string>{};

        for (auto const& root : roots_)
        {
            auto ec = std::error_code{};

            for (auto itr = fs::recursive_directory_iterator{ root, fs::directory_options::skip_permission_denied, ec }; !ec && itr != fs::recursive_directory_iterator{} && found.size() < max_files; itr.increment(ec))
            {
                auto const& path = itr->path();

                // '.git' and the like hold no script anyone wants to see
                if (path.filename().string().starts_with('.'))
                {
                    if (itr->is_directory(ec))
                        itr.disable_recursion_pending();

                    continue;
                }

                // the same script in the workdir and a dump is the workdir's
                if (auto const name = under(path, root); name.has_value() && is_script(path) && itr->is_regular_file(ec) && seen.insert(*name).second)
                    found.push_back(*name);
            }
        }

        disk_ = std::move(found);
    }

    auto out = *disk_;
    auto const known = std::unordered_set<std::string>{ out.begin(), out.end() };

    for (auto const& [uri, doc] : *open_)
    {
        if (auto name = name_of(doc.path); is_script(doc.path) && !known.contains(name))
            out.push_back(std::move(name));
    }

    return out;
}

auto workspace::name_of(std::string const& path) const -> std::string
{
    for (auto const& root : roots_)
    {
        if (auto name = under(fs::path{ path }, root); name.has_value())
            return *name;
    }

    return path;
}

auto workspace::path_of(std::string const& name) -> std::string
{
    if (!located_.contains(name))
        files_.load(name);

    auto const itr = located_.find(name);

    return itr != located_.end() ? itr->second : std::string{};
}

auto workspace::symbols(std::string const& name) -> gsc::script_symbols const&
{
    auto const csc = name.ends_with(".csc");
    auto const stem = name.substr(0, name.size() - 4);

    return csc ? csc_.script(stem) : gsc_.script(stem);
}

auto workspace::editable(std::string const& path) const -> bool
{
    return std::ranges::none_of(cfg_.dumps, [&path](std::string const& dump) { return under(fs::path{ path }, fs::path{ dump }).has_value(); });
}

auto workspace::forget(std::string const& name) -> void
{
    auto const stem = name.substr(0, name.size() - 4);

    gsc_.forget(stem);
    csc_.forget(stem);
    located_.erase(name);
}

// The file a call to a name from a script binds to, the way the checker binds it:
// what a qualifier names, the engine where builtin names are reserved, the script
// itself, then its includes in the order they are written. Empty for the engine's and
// for what nothing declares.
auto workspace::bind(std::string const& script, std::string const& name, std::string const& qualifier) -> std::string
{
    auto const ext = script.ends_with(".csc") ? std::string{ ".csc" } : std::string{ ".gsc" };

    if (!qualifier.empty())
    {
        if (symbols(qualifier + ext).find(name) != nullptr)
            return path_of(qualifier + ext);

        // a Treyarch qualifier is a namespace, which any script can declare
        if (!arc_)
            return {};
    }

    if (!arc_ && (env_.syntax & gsc::syntax::reserved_builtins) && natives_ != nullptr && (natives_->is_function(name) || natives_->is_method(name)))
        return {};

    if (symbols(script).find(name) != nullptr)
        return path_of(script);

    for (auto const& inc : symbols(script).includes)
    {
        if (symbols(inc + ext).find(name) != nullptr)
            return path_of(inc + ext);
    }

    return {};
}

auto workspace::calls(std::string const& path, std::string const& name, std::string const& only) -> std::vector<occurrence>
{
    auto const word = gsc::make_token(name);
    auto out = std::vector<occurrence>{};

    for (auto const& script : only.empty() ? scripts() : std::vector<std::string>{ only })
    {
        auto doc = document{};

        doc.text = text(script);

        // most scripts never write the name, and lexing them would only say so;
        // nor does bytecode, whatever strings it holds
        if (compiled(doc.text) || gsc::make_token(doc.text).find(word) == std::string::npos)
            continue;

        doc.path = path_of(script);
        doc.lines = line_starts(doc.text);

        auto const toks = scan(doc, env_.syntax);

        for (auto i = usize{ 0 }; i < toks.size(); i++)
        {
            if (toks[i].type != token::NAME || gsc::make_token(toks[i].data) != word)
                continue;

            auto const* prev = near(toks, i, -1);
            auto const* next = near(toks, i, 1);

            if (prev != nullptr && (prev->type == token::DOT || prev->type == token::ARROW))
                continue;

            auto const after_colons = prev != nullptr && prev->type == token::DOUBLECOLON;

            // a name that is not called nor taken is a variable that happens to share it
            if (!after_colons && (prev == nullptr || prev->type != token::BITAND) && (next == nullptr || next->type != token::LPAREN))
                continue;

            auto qualifier = std::string{};

            if (after_colons)
            {
                auto const* qual = near(toks, static_cast<usize>(prev - toks.data()), -1);

                if (qual != nullptr && (qual->type == token::PATH || qual->type == token::NAME) && qual->pos.end.line == prev->pos.begin.line && qual->pos.end.column == prev->pos.begin.column)
                    qualifier = gsc::make_token(qual->data);
            }

            auto const declared = !after_colons && enclosing(toks, i, env_.syntax) == toks.size() && declares(toks, i).has_value();
            auto const bound = declared ? doc.path : bind(script, word, qualifier);

            if (!bound.empty() && bound == path)
                out.push_back(occurrence{ .path = doc.path, .range = range(doc, toks[i].pos), .declaration = declared });
        }
    }

    return out;
}

} // namespace xsk::lsp
