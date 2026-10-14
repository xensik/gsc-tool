// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/lang/index.hpp"
#include "xsk/gsc/lang/parser.hpp"

namespace xsk::gsc
{

namespace
{

// the name a parameter goes by, whatever it is written as: a, &a, a = 1
auto param_name(expr const& exp) -> std::string
{
    if (exp.is<expr_identifier>())
        return exp.as<expr_identifier>().value;

    if (exp.is<expr_reference>())
        return exp.as<expr_reference>().name->value;

    if (exp.is<expr_assign>())
        return param_name(*exp.as<expr_assign>().lvalue);

    return "...";
}

auto list(program const& prog) -> std::vector<symbol>
{
    auto out = std::vector<symbol>{};

    for (auto const& dec : prog.declarations)
    {
        if (!dec->is<decl_function>())
            continue;

        auto const& func = dec->as<decl_function>();
        auto sym = symbol{ .name = func.name->value, .params = {}, .loc = func.name->loc() };

        for (auto const& param : func.params->list)
            sym.params.push_back(param_name(*param));

        out.push_back(std::move(sym));
    }

    return out;
}

} // namespace

index::index(source_env const* env, std::string extension, provider compiled) : env_{ env }, extension_{ std::move(extension) }, compiled_{ std::move(compiled) }
{
}

auto index::script(std::string const& path) -> script_symbols const&
{
    if (auto const itr = scripts_.find(path); itr != scripts_.end())
        return itr->second;

    if (auto const file = env_->files->load(path + extension_); file != 0)
    {
        // what is wrong with the script is its own business, reported when it is the
        // one being checked; here only the count is kept
        auto diag = diagnostics{};
        auto const prog = parser{ env_, &diag, file }.parse();
        auto const& out = add(path, *prog, diag.errors);

        // its functions are all that is wanted of it from here on
        env_->files->drop(file);
        return out;
    }

    auto entry = script_symbols{};

    if (compiled_)
    {
        if (auto functions = compiled_(path); functions.has_value())
        {
            entry.functions = std::move(*functions);
            entry.found = true;
        }
    }

    return scripts_.insert_or_assign(path, std::move(entry)).first->second;
}

auto index::add(std::string const& path, program const& prog, usize errors) -> script_symbols const&
{
    auto includes = std::vector<std::string>{};

    for (auto const& inc : prog.includes)
        includes.push_back(inc->path->value);

    return scripts_.insert_or_assign(path, script_symbols{ .functions = list(prog), .includes = std::move(includes), .found = true, .errors = errors }).first->second;
}

auto index::forget(std::string const& path) -> void
{
    scripts_.erase(path);
}

} // namespace xsk::gsc
