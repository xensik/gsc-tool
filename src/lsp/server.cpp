// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
#include "xsk/gsc/lang/checker.hpp"
#include "xsk/gsc/lang/keywords.hpp"
#include "xsk/gsc/lang/parser.hpp"
#include "xsk/lsp/complete.hpp"
#include "xsk/lsp/highlight.hpp"
#include "xsk/lsp/mute.hpp"
#include "xsk/lsp/outline.hpp"
#include "xsk/lsp/place.hpp"
#include "xsk/lsp/resolve.hpp"
#include "xsk/lsp/scan.hpp"
#include "xsk/lsp/signature.hpp"
#include "xsk/lsp/server.hpp"
#include "xsk/lsp/text.hpp"
#include "xsk/lsp/unit.hpp"
#include "xsk/lsp/uses.hpp"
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

// a line from 0 and a byte into it, from the line and UTF-16 column a request gives
auto where(document const& doc, json const& params) -> std::pair<usize, usize>
{
    auto const line = static_cast<usize>(params["position"]["line"].num());

    return { line, utf8_offset(doc.line(line), static_cast<u32>(params["position"]["character"].num())) };
}

// the end of the last token before the brace that closes the block a place is in
auto block_end(std::vector<gsc::token> const& toks, gsc::position const& from) -> gsc::position
{
    auto depth = 0;
    auto end = from;

    for (auto const& tok : toks)
    {
        if (tok.type == gsc::token::NEWLINE || tok.type == gsc::token::COMMENT)
            continue;

        if (tok.pos.begin.line < from.line || (tok.pos.begin.line == from.line && tok.pos.begin.column < from.column))
            continue;

        if (tok.type == gsc::token::LBRACE)
            depth++;
        else if (tok.type == gsc::token::RBRACE && depth-- == 0)
            break;

        end = tok.pos.end;
    }

    return end;
}

// a name a script can declare: not a keyword, and spelled the way the lexer reads a name
auto valid_name(gsc::syntax flags, std::string_view name) -> bool
{
    auto const head = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    auto const tail = [&head](char c) { return head(c) || (c >= '0' && c <= '9'); };

    return !name.empty() && head(name.front()) && std::ranges::all_of(name, tail) && gsc::keyword_of(flags, gsc::make_token(name)) == gsc::token::NAME;
}

// true when a query's characters appear in a name in order, whatever their case
auto matches(std::string_view query, std::string_view name) -> bool
{
    auto at = usize{ 0 };

    for (auto const c : name)
    {
        if (at < query.size() && gsc::make_token(std::string_view{ &c, 1 })[0] == query[at])
            at++;
    }

    return at == query.size();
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
        // there is nothing to say about the bytes of a compiled script but that it is one
        if (auto const* doc = request && method.starts_with("textDocument/") ? find(params) : nullptr; doc != nullptr && compiled(doc->text))
        {
            out.push_back(respond(id, nullptr));
        }
        else if (method == "initialize")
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
        else if (method == "workspace/didChangeWatchedFiles")
        {
            // a script that appeared or went away changes the list, the rest only themselves
            for (auto const& change : params["changes"].items())
            {
                if (change["type"].num() == 2)
                    forget(uri_to_path(change["uri"].str()));
                else
                    ws_.reset();
            }

            refresh(out);
        }
        else if (method == "textDocument/didSave")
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
        else if (method == "textDocument/references")
        {
            out.push_back(respond(id, references(params)));
        }
        else if (method == "textDocument/documentHighlight")
        {
            out.push_back(respond(id, highlights(params)));
        }
        else if (method == "textDocument/prepareRename")
        {
            out.push_back(respond(id, prepare_rename(params)));
        }
        else if (method == "textDocument/rename")
        {
            out.push_back(respond(id, rename(params)));
        }
        else if (method == "workspace/symbol")
        {
            out.push_back(respond(id, workspace_symbols(params)));
        }
        else if (method == "textDocument/codeAction")
        {
            out.push_back(respond(id, code_actions(params)));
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
                              { "referencesProvider", true },
                              { "documentHighlightProvider", true },
                              { "renameProvider", json::object{ { "prepareProvider", true } } },
                              { "workspaceSymbolProvider", true },
                              { "codeActionProvider", json::object{ { "codeActionKinds", json::array{ "quickfix" } } } },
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

    ws_.reset();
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

    // what the editor shows wins over what is saved
    forget(doc.path);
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

    forget(doc->path);
    analyze(*doc);
    out.push_back(report(*doc));
}

auto server::close(json const& params, std::vector<json>& out) -> void
{
    auto const uri = params["textDocument"]["uri"].str();

    // what is saved is what counts again
    if (auto const* doc = find(params); doc != nullptr)
        forget(doc->path);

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

    if (compiled(doc.text))
    {
        doc.info.reports.push_back({ gsc::diagnostic::level::warning, {}, {}, "this is a compiled script, not source: 'gsc-tool -m decomp' turns it back into one", "compiled-script" });
        return;
    }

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

    // code that never runs is shown whole, so the editor can fade all of it
    if (std::ranges::find(doc.info.reports, std::string_view{ "unreachable-code" }, &gsc::diagnostic::code) != doc.info.reports.end())
    {
        auto const toks = scan(doc, lang_->syntax);

        for (auto& entry : doc.info.reports)
        {
            if (entry.code == "unreachable-code")
                entry.loc.end = block_end(toks, entry.loc.begin);
        }
    }

    doc.info.reports = unmuted(doc, std::move(doc.info.reports));
}

auto server::report(document const& doc) const -> json
{
    auto list = json::array{};

    for (auto const& entry : doc.info.reports)
    {
        auto item = json::object{
            { "range", range(doc, entry.loc) },
            { "severity", entry.severity == gsc::diagnostic::level::error ? 1 : 2 },
            { "source", "gsc" },
            { "message", entry.message },
        };

        if (!entry.code.empty())
            item.emplace_back("code", entry.code);

        // 1: unnecessary, which an editor shows faded
        if (entry.code == "unreachable-code")
            item.emplace_back("tags", json::array{ 1 });

        list.push_back(std::move(item));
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

    auto const [line, column] = where(*doc, params);
    auto world = unit{ cfg_, *lang_, *doc, docs_ };

    return resolve(*doc, world, natives_.has_value() ? &*natives_ : nullptr, line, column);
}

auto server::signature_help(json const& params) -> json
{
    auto const* doc = find(params);

    if (doc == nullptr || lang_ == nullptr)
        return nullptr;

    auto const [line, column] = where(*doc, params);
    auto world = unit{ cfg_, *lang_, *doc, docs_ };

    return signature(*doc, world, natives_.has_value() ? &*natives_ : nullptr, line, column);
}

auto server::ws() -> workspace&
{
    if (ws_ == nullptr)
        ws_ = std::make_unique<workspace>(cfg_, *lang_, natives_.has_value() ? &*natives_ : nullptr, &docs_);

    return *ws_;
}

auto server::forget(std::string const& path) -> void
{
    if (ws_ != nullptr)
        ws_->forget(ws_->name_of(path));
}

// Where the name at a place is written: a function across the workspace, or in
// this document alone when 'here'; a local across its function; a macro in the
// document. Nothing for the rest.
auto server::uses(document const& doc, target const& found, json const& params, bool here) -> std::vector<occurrence>
{
    auto const [line, column] = where(doc, params);

    switch (found.type)
    {
        case target::kind::function:
            return ws().calls(found.path, found.name, here ? ws().name_of(doc.path) : std::string{});
        case target::kind::parameter:
        case target::kind::local:
            return local_uses(doc, lang_->syntax, line, column);
        case target::kind::macro:
            return macro_uses(doc, lang_->syntax, found.name);
        default:
            return {};
    }
}

auto server::references(json const& params) -> json
{
    auto const* doc = find(params);
    auto const found = lookup(params);
    auto out = json::array{};

    if (doc == nullptr || !found.has_value())
        return out;

    auto const declaration = params["context"]["includeDeclaration"].flag(true);

    for (auto const& use : uses(*doc, *found, params, false))
    {
        if (declaration || !use.declaration)
            out.push_back(json::object{ { "uri", path_to_uri(use.path) }, { "range", use.range } });
    }

    return out;
}

auto server::highlights(json const& params) -> json
{
    auto const* doc = find(params);
    auto const found = lookup(params);
    auto out = json::array{};

    if (doc == nullptr || !found.has_value())
        return out;

    for (auto const& use : uses(*doc, *found, params, true))
    {
        // 3 is where it is written to, 2 where it is read: a declaration is the one and a use the other
        if (use.path == doc->path)
            out.push_back(json::object{ { "range", use.range }, { "kind", use.declaration ? 3 : 2 } });
    }

    return out;
}

// what can be renamed: a function of a script that is not the game's own, a local,
// and a macro the document defines itself
auto server::prepare_rename(json const& params) -> json
{
    auto const* doc = find(params);
    auto const found = lookup(params);

    if (doc == nullptr || !found.has_value())
        return nullptr;

    auto const ok = (found->type == target::kind::function && ws().editable(found->path)) || found->type == target::kind::parameter || found->type == target::kind::local || (found->type == target::kind::macro && found->path == doc->path);

    return ok ? json{ json::object{ { "defaultBehavior", true } } } : json{ nullptr };
}

auto server::rename(json const& params) -> json
{
    auto const* doc = find(params);
    auto const found = lookup(params);
    auto const name = params["newName"].str();

    if (doc == nullptr || !found.has_value() || prepare_rename(params).is_null())
        throw std::runtime_error{ "this can't be renamed" };

    if (!valid_name(lang_->syntax, name))
        throw std::runtime_error{ std::format("'{}' is not a name a script can declare", name) };

    auto const list = uses(*doc, *found, params, false);
    auto changes = json::object{};

    for (auto const& use : list)
    {
        // a call from the game's own scripts would be left calling what is no longer there
        if (!ws().editable(use.path))
            throw std::runtime_error{ std::format("'{}' is called from {}, which is the game's own", found->name, use.path) };

        auto const uri = path_to_uri(use.path);
        auto itr = std::ranges::find(changes, uri, &json::member::first);

        if (itr == changes.end())
            itr = changes.emplace(changes.end(), uri, json::array{});

        std::get<json::array>(itr->second.value).push_back(json::object{ { "range", use.range }, { "newText", name } });
    }

    return json::object{ { "changes", std::move(changes) } };
}

// Every function of every script whose name holds the query's letters in order.
// The first one reads every script there is; the ones after only what changed.
auto server::workspace_symbols(json const& params) -> json
{
    auto out = json::array{};

    if (lang_ == nullptr)
        return out;

    auto const query = gsc::make_token(params["query"].str());

    // ponytail: no ranking, the editor sorts what it gets; cap it so a one-letter query stays cheap
    constexpr auto max_results = usize{ 1000 };

    for (auto const& script : ws().scripts())
    {
        for (auto const& func : ws().symbols(script).functions)
        {
            if (out.size() == max_results)
                return out;

            if (!matches(query, func.name))
                continue;

            // ponytail: the column counts bytes; a declaration with non-ASCII before its name on the line lands a little off
            auto const at = json::object{ { "line", std::max(func.loc.begin.line, 1) - 1 }, { "character", std::max(func.loc.begin.column, 1) - 1 } };
            auto const to = json::object{ { "line", std::max(func.loc.end.line, 1) - 1 }, { "character", std::max(func.loc.end.column, 1) - 1 } };

            out.push_back(json::object{ { "name", func.name }, { "kind", 12 }, { "containerName", script }, { "location", json::object{ { "uri", path_to_uri(ws().path_of(script)) }, { "range", json::object{ { "start", at }, { "end", to } } } } } });
        }
    }

    return out;
}

// For a function nothing declares, an include of each script that does, written
// after the includes the document has. For any report with a code, the comment
// that mutes it there or in the whole file.
auto server::code_actions(json const& params) -> json
{
    auto const* doc = find(params);
    auto out = json::array{};

    if (doc == nullptr || lang_ == nullptr)
        return out;

    // the line after the last include, the first line when there is none
    auto line = usize{ 0 };

    for (auto i = usize{ 0 }; i < doc->lines.size(); i++)
    {
        auto const text = doc->line(i);

        if (text.substr(std::min(text.find_first_not_of(" \t"), text.size())).starts_with("#include"))
            line = i + 1;
    }

    auto const self = ws().name_of(doc->path);
    auto const extension = std::filesystem::path{ doc->path }.extension().string();

    // an edit that puts a line of text before a line of the document
    auto const insert = [doc](usize at, std::string text) {
        auto const where = json::object{ { "line", at }, { "character", 0 } };
        auto const edit = json::object{ { "range", json::object{ { "start", where }, { "end", where } } }, { "newText", std::move(text) } };

        return json::object{ { "changes", json::object{ { doc->uri, json::array{ edit } } } } };
    };

    for (auto const& diag : params["context"]["diagnostics"].items())
    {
        auto const code = diag["code"].str();

        if (code.empty())
            continue;

        auto const at = static_cast<usize>(diag["range"]["start"]["line"].num());
        auto const text = doc->line(at);
        auto const indent = text.substr(0, std::min(text.find_first_not_of(" \t"), text.size()));

        out.push_back(json::object{ { "title", std::format("Ignore '{}' here", code) }, { "kind", "quickfix" }, { "diagnostics", json::array{ diag } }, { "edit", insert(at, std::format("{}// gsc-ignore: {}\n", indent, code)) } });
        out.push_back(json::object{ { "title", std::format("Ignore '{}' in this file", code) }, { "kind", "quickfix" }, { "diagnostics", json::array{ diag } }, { "edit", insert(0, std::format("// gsc-ignore-file: {}\n", code)) } });

        auto const message = diag["message"].str();
        constexpr auto prefix = std::string_view{ "unknown function '" };

        if (code != "unknown-function" || !message.starts_with(prefix) || !message.ends_with('\''))
            continue;

        auto const name = message.substr(prefix.size(), message.size() - prefix.size() - 1);
        auto found = std::vector<std::string>{};

        for (auto const& script : ws().scripts())
        {
            if (script != self && script.ends_with(extension) && ws().symbols(script).find(name) != nullptr)
                found.push_back(script.substr(0, script.size() - extension.size()));
        }

        std::ranges::sort(found);

        // the include goes first: it is the fix, muting is not
        auto fixes = json::array{};

        for (auto path : found)
        {
            std::ranges::replace(path, '/', '\\');

            fixes.push_back(json::object{
                { "title", std::format("Add #include {}", path) },
                { "kind", "quickfix" },
                { "diagnostics", json::array{ diag } },
                { "isPreferred", found.size() == 1 },
                { "edit", insert(line, std::format("#include {};\n", path)) },
            });
        }

        out.insert(out.end() - 2, fixes.begin(), fixes.end());
    }

    return out;
}

auto server::find(json const& params) -> document*
{
    auto const itr = docs_.find(params["textDocument"]["uri"].str());

    return itr != docs_.end() ? &itr->second : nullptr;
}

} // namespace xsk::lsp
