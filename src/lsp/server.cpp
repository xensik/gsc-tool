// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/lsp/complete.hpp"
#include "xsk/lsp/highlight.hpp"
#include "xsk/lsp/outline.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/resolve.hpp"
#include "xsk/lsp/signature.hpp"
#include "xsk/lsp/server.hpp"
#include "xsk/lsp/text.hpp"
#include "xsk/lsp/unit.hpp"
#include "xsk/lsp/uri.hpp"
#include "xsk/version.hpp"

namespace xsk::lsp
{

namespace
{

using json = utils::json;

// the error codes of the protocol this server gives
constexpr auto method_not_found = -32601;
constexpr auto internal_error = -32603;

auto respond(json const& id, json result) -> json
{
    return json::object{ { "jsonrpc", "2.0" }, { "id", id }, { "result", std::move(result) } };
}

auto fail(json const& id, i32 code, std::string_view message) -> json
{
    return json::object{ { "jsonrpc", "2.0" }, { "id", id }, { "error", json::object{ { "code", code }, { "message", message } } } };
}

auto notify(std::string_view method, json params) -> json
{
    return json::object{ { "jsonrpc", "2.0" }, { "method", method }, { "params", std::move(params) } };
}

// 'pc' means whatever the game originally shipped as, and the consoles after the
// seventh generation run the pc64 bytecode
auto resolve_system(std::string_view game, std::string_view system) -> std::string
{
    if (system == "ps4" || system == "ps5" || system == "xb3" || system == "xb4")
        return "pc64";

    if (system == "pc")
        return (game == "iw5" || game == "t6") ? "pc32" : "pc64";

    return std::string{ system };
}

} // namespace

auto server::handle(json const& msg) -> std::vector<json>
{
    auto out = std::vector<json>{};
    auto const method = msg["method"].str();
    auto const& id = msg["id"];
    auto const& params = msg["params"];
    auto const request = !id.is_null();

    // an answer to something the server asked: it asks nothing that needs one
    if (method.empty())
        return out;

    try
    {
        if (method == "initialize")
        {
            out.push_back(respond(id, initialize(params)));

            if (lang_ == nullptr)
                out.push_back(notify("window/showMessage", json::object{ { "type", 1 }, { "message", std::format("gsc-lsp: no language support for game '{}'", cfg_.game) } }));
        }
        else if (method == "shutdown")
        {
            shutdown_ = true;
            out.push_back(respond(id, nullptr));
        }
        else if (method == "exit")
        {
            exited_ = true;
        }
        else if (method == "textDocument/didOpen")
        {
            open(params, out);
        }
        else if (method == "textDocument/didChange")
        {
            change(params, out);
        }
        else if (method == "textDocument/didClose")
        {
            close(params, out);
        }
        else if (method == "textDocument/didSave" || method == "workspace/didChangeWatchedFiles")
        {
            // a script that includes the one just saved, or changed behind the editor, reads differently now
            refresh(out);
        }
        else if (method == "workspace/didChangeConfiguration")
        {
            configure(params["settings"]["gsc"]);
            refresh(out);
        }
        else if (method == "textDocument/completion")
        {
            out.push_back(respond(id, completion(params)));
        }
        else if (method == "textDocument/semanticTokens/full")
        {
            out.push_back(respond(id, tokens(params)));
        }
        else if (method == "textDocument/hover")
        {
            out.push_back(respond(id, hover(params)));
        }
        else if (method == "textDocument/definition")
        {
            out.push_back(respond(id, definition(params)));
        }
        else if (method == "textDocument/signatureHelp")
        {
            out.push_back(respond(id, signature_help(params)));
        }
        else if (method == "textDocument/documentSymbol" || method == "textDocument/foldingRange")
        {
            auto const* doc = find(params);

            if (doc == nullptr || lang_ == nullptr)
                out.push_back(respond(id, json::array{}));
            else if (method == "textDocument/documentSymbol")
                out.push_back(respond(id, symbols(*doc, lang_->syntax)));
            else
                out.push_back(respond(id, folds(*doc, lang_->syntax)));
        }
        else if (request)
        {
            out.push_back(fail(id, method_not_found, std::format("method '{}' is not implemented", method)));
        }
    }
    catch (std::exception const& e)
    {
        // one request going wrong is no reason to stop answering the rest
        if (request)
            out.push_back(fail(id, internal_error, e.what()));
    }

    return out;
}

auto server::initialize(json const& params) -> json
{
    if (auto const& folder = params["workspaceFolders"][0]["uri"]; folder.is_string())
        root_ = uri_to_path(folder.str());
    else if (auto const& uri = params["rootUri"]; uri.is_string())
        root_ = uri_to_path(uri.str());
    else
        root_ = params["rootPath"].str();

    repaint_ = params["capabilities"]["workspace"]["semanticTokens"]["refreshSupport"].flag();
    snippets_ = params["capabilities"]["textDocument"]["completion"]["completionItem"]["snippetSupport"].flag();
    configure(params["initializationOptions"]);

    auto types = json::array{};
    auto modifiers = json::array{};

    for (auto const name : token_types)
        types.emplace_back(name);

    for (auto const name : token_modifiers)
        modifiers.emplace_back(name);

    return json::object{
        { "capabilities", json::object{
                              // 1: the whole text comes with every change
                              { "textDocumentSync", json::object{ { "openClose", true }, { "change", 1 }, { "save", true } } },
                              { "completionProvider", json::object{ { "triggerCharacters", json::array{ ":", "\\", "#" } } } },
                              { "hoverProvider", true },
                              { "definitionProvider", true },
                              { "signatureHelpProvider", json::object{ { "triggerCharacters", json::array{ "(", "," } } } },
                              { "documentSymbolProvider", true },
                              { "foldingRangeProvider", true },
                              { "semanticTokensProvider", json::object{ { "legend", json::object{ { "tokenTypes", std::move(types) }, { "tokenModifiers", std::move(modifiers) } } }, { "full", true } } },
                          } },
        { "serverInfo", json::object{ { "name", "gsc-lsp" }, { "version", XSK_VERSION_STR } } },
    };
}

// what is not said keeps the value it has
auto server::configure(json const& options) -> void
{
    cfg_.game = options["game"].str(cfg_.game);
    cfg_.system = options["system"].str(cfg_.system);

    // a relative directory is counted from the workspace
    auto const absolute = [this](std::string const& dir) {
        if (std::filesystem::path{ dir }.is_absolute() || root_.empty())
            return dir;

        return (std::filesystem::path{ root_ } / dir).lexically_normal().generic_string();
    };

    auto const workdir = options["workdir"].str();

    cfg_.workdir = workdir.empty() ? root_ : absolute(workdir);

    if (!options["dumps"].is_null())
    {
        cfg_.dumps.clear();

        for (auto const& dir : options["dumps"].items())
        {
            if (!dir.str().empty())
                cfg_.dumps.push_back(absolute(dir.str()));
        }
    }

    lang_ = gsc::dialect::find(cfg_.game);
    natives_ = lang_ != nullptr ? gsc::catalog::builtins_of(lang_->game, resolve_system(cfg_.game, cfg_.system)) : std::nullopt;
}

auto server::open(json const& params, std::vector<json>& out) -> void
{
    auto const& item = params["textDocument"];
    auto const uri = item["uri"].str();
    auto& doc = docs_[uri];

    doc.uri = uri;
    doc.path = std::filesystem::path{ uri_to_path(uri) }.lexically_normal().generic_string();
    doc.text = item["text"].str();
    doc.version = item["version"].num();

    analyze(doc);
    out.push_back(report(doc));
}

auto server::change(json const& params, std::vector<json>& out) -> void
{
    auto* doc = find(params);

    if (doc == nullptr)
        return;

    // the text comes whole, so only the last change counts
    if (auto const& changes = params["contentChanges"].items(); !changes.empty())
        doc->text = changes.back()["text"].str();

    doc->version = params["textDocument"]["version"].num(doc->version);

    analyze(*doc);
    out.push_back(report(*doc));
}

auto server::close(json const& params, std::vector<json>& out) -> void
{
    auto const uri = params["textDocument"]["uri"].str();

    if (docs_.erase(uri) != 0)
        out.push_back(notify("textDocument/publishDiagnostics", json::object{ { "uri", uri }, { "diagnostics", json::array{} } }));
}

auto server::refresh(std::vector<json>& out) -> void
{
    for (auto& [uri, doc] : docs_)
    {
        analyze(doc);
        out.push_back(report(doc));
    }

    // what a document is colored by can have changed with no edit to it
    if (repaint_ && !docs_.empty())
        out.push_back(json::object{ { "jsonrpc", "2.0" }, { "id", "gsc-lsp/repaint" }, { "method", "workspace/semanticTokens/refresh" } });
}

// Reads a document again: parses it, checks it when it parsed, and keeps what the
// editor will ask about until the next edit.
auto server::analyze(document& doc) -> void
{
    doc.lines = line_starts(doc.text);
    doc.info = analysis{};

    if (lang_ == nullptr)
        return;

    auto world = unit{ cfg_, *lang_, doc, docs_ };
    auto diag = gsc::diagnostics{};
    auto reader = gsc::parser{ &world.env, &diag, world.file };
    auto const prog = reader.parse();

    doc.info.functions = world.scripts.add(doc.path, *prog, diag.errors).functions;

    for (auto const& inc : prog->includes)
        doc.info.includes.push_back(inc->path->value);

    for (auto const& [name, macro] : reader.ppr().macros())
    {
        // the ones a script defines, not the ones every script is given
        if (macro.pos.file != 0)
            doc.info.macros.push_back(name);
    }

    std::ranges::sort(doc.info.macros);

    for (auto const& skipped : reader.ppr().inactive())
    {
        if (skipped.file == world.file)
            doc.info.inactive.push_back(skipped);
    }

    // a tree with holes in it would only add reports about what is missing
    if (diag.errors == 0)
        gsc::checker{ &world.env, &diag, &world.scripts, natives_.has_value() ? &*natives_ : nullptr, true }.check(*prog);

    for (auto& entry : diag.list)
    {
        if (entry.loc.file == world.file)
        {
            doc.info.reports.push_back(std::move(entry));
        }
        else if (entry.expanded_from.file == world.file)
        {
            // what came out of a macro of a header is shown where the macro was used
            entry.loc = entry.expanded_from;
            doc.info.reports.push_back(std::move(entry));
        }
        else
        {
            // and what is wrong inside a header is shown at the top, with its own place
            entry.message = std::format("{}: {}", world.files.describe(entry.loc), entry.message);
            entry.loc = gsc::location{};
            doc.info.reports.push_back(std::move(entry));
        }
    }
}

auto server::report(document const& doc) const -> json
{
    auto list = json::array{};

    for (auto const& entry : doc.info.reports)
    {
        list.push_back(json::object{
            { "range", range(doc, entry.loc) },
            { "severity", entry.severity == gsc::diagnostic::level::error ? 1 : 2 },
            { "source", "gsc" },
            { "message", entry.message },
        });
    }

    return notify("textDocument/publishDiagnostics", json::object{ { "uri", doc.uri }, { "version", doc.version }, { "diagnostics", std::move(list) } });
}

auto server::completion(json const& params) -> json
{
    auto const* doc = find(params);

    if (doc == nullptr || lang_ == nullptr)
        return json::array{};

    auto const line = static_cast<usize>(params["position"]["line"].num());
    auto const column = utf8_offset(doc->line(line), static_cast<u32>(params["position"]["character"].num()));
    auto world = unit{ cfg_, *lang_, *doc, docs_ };

    return json::object{ { "isIncomplete", false }, { "items", complete(*doc, world, natives_.has_value() ? &*natives_ : nullptr, cfg_, snippets_, line, column) } };
}

auto server::tokens(json const& params) -> json
{
    auto const* doc = find(params);
    auto data = json::array{};

    if (doc != nullptr && lang_ != nullptr)
    {
        for (auto const value : highlight(*doc, lang_->syntax, natives_.has_value() ? &*natives_ : nullptr))
            data.emplace_back(value);
    }

    return json::object{ { "data", std::move(data) } };
}

// The declaration in a block of code, then the comment above it, then what it is
// and where: what a name tells about itself in the editor.
auto server::hover(json const& params) -> json
{
    auto const found = lookup(params);

    if (!found.has_value())
        return nullptr;

    auto text = std::format("```gsc\n{}\n```", found->detail);

    if (!found->about.empty())
    {
        // a line break of the comment is one in the hover too, not a space
        text += "\n\n";

        for (auto const c : found->about)
            text += c == '\n' ? std::string{ "  \n" } : std::string{ c };
    }

    auto label = std::string{};

    switch (found->type)
    {
        case target::kind::script: label = found->path; break;
        case target::kind::function: label = found->script; break;
        case target::kind::builtin_function: label = "builtin function"; break;
        case target::kind::builtin_method: label = "builtin method"; break;
        case target::kind::macro:
            if (found->path.empty())
                label = "predefined macro";
            else
                label = found->script.empty() ? "macro" : std::format("macro in {}", found->script);
            break;
        case target::kind::parameter: label = "parameter"; break;
        case target::kind::local: label = "local variable"; break;
    }

    if (!label.empty())
        text += std::format("\n\n*{}*", label);

    return json::object{ { "contents", json::object{ { "kind", "markdown" }, { "value", std::move(text) } } } };
}

// where a name is declared, nothing for what the engine or the preprocessor gives
auto server::definition(json const& params) -> json
{
    auto const found = lookup(params);

    if (!found.has_value() || found->path.empty())
        return nullptr;

    auto const start = json::object{ { "line", found->line }, { "character", found->begin } };
    auto const end = json::object{ { "line", found->line }, { "character", found->end } };

    return json::object{ { "uri", path_to_uri(found->path) }, { "range", json::object{ { "start", start }, { "end", end } } } };
}

auto server::lookup(json const& params) -> std::optional<target>
{
    auto const* doc = find(params);

    if (doc == nullptr || lang_ == nullptr)
        return std::nullopt;

    auto const line = static_cast<usize>(params["position"]["line"].num());
    auto const column = utf8_offset(doc->line(line), static_cast<u32>(params["position"]["character"].num()));
    auto world = unit{ cfg_, *lang_, *doc, docs_ };

    return resolve(*doc, world, natives_.has_value() ? &*natives_ : nullptr, line, column);
}

auto server::signature_help(json const& params) -> json
{
    auto const* doc = find(params);

    if (doc == nullptr || lang_ == nullptr)
        return nullptr;

    auto const line = static_cast<usize>(params["position"]["line"].num());
    auto const column = utf8_offset(doc->line(line), static_cast<u32>(params["position"]["character"].num()));
    auto world = unit{ cfg_, *lang_, *doc, docs_ };

    return signature(*doc, world, natives_.has_value() ? &*natives_ : nullptr, line, column);
}

auto server::find(json const& params) -> document*
{
    auto const itr = docs_.find(params["textDocument"]["uri"].str());

    return itr != docs_.end() ? &itr->second : nullptr;
}

} // namespace xsk::lsp
