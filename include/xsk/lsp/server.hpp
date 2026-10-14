// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/utils/json.hpp"
#include "xsk/gsc/lang/builtins.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/gsc/meta/library.hpp"
#include "xsk/lsp/document.hpp"
#include "xsk/lsp/occurrence.hpp"
#include "xsk/lsp/settings.hpp"
#include "xsk/lsp/target.hpp"
#include "xsk/lsp/workspace.hpp"

namespace xsk::lsp
{

// The language server, without the wire: a message goes in, the messages to send
// back come out. It reads a document with the front end every time the editor
// changes it, and answers from what that left.
//
// - diagnostics: what the lexer, the preprocessor, the parser and the checker report
// - semantic tokens: the document as it is written, token by token
// - completion: functions, methods, macros and keywords
// - hover and definition: what a name stands for and where it is declared
// - signature help: the parameters of the call being written
// - document symbols and folding ranges: the shape of a document
// - references, highlights and rename: where a name is written, across the
//   workspace for a function and inside its function for a local
// - workspace symbols, and an include to add for a function nothing declares
struct server
{
private:
    settings cfg_;
    std::string root_;
    gsc::dialect const* lang_{ nullptr };
    std::optional<gsc::builtins> natives_;
    gsc::meta::library const* library_{ nullptr };   // what the builtin database knows of the game
    std::unordered_map<std::string, document> docs_; // by uri
    std::unique_ptr<workspace> ws_;                  // built when first asked about, and again when it changes shape
    bool repaint_{ false };                          // the editor asks for its tokens again when told to
    bool snippets_{ false };                         // and can fill in the parameters of a call
    bool shutdown_{ false };
    bool exited_{ false };

public:
    using json = utils::json;

    // a request is answered, a notification is not, either can make the server speak up
    auto handle(json const& msg) -> std::vector<json>;

    // true once the editor has told the server to leave
    auto exited() const -> bool { return exited_; }

    // 0 when it asked for a shutdown first, as the protocol wants it
    auto exit_code() const -> int { return shutdown_ ? 0 : 1; }

private:
    auto initialize(json const& params) -> json;
    auto configure(json const& options) -> void;
    auto open(json const& params, std::vector<json>& out) -> void;
    auto change(json const& params, std::vector<json>& out) -> void;
    auto close(json const& params, std::vector<json>& out) -> void;
    auto refresh(std::vector<json>& out) -> void;
    auto analyze(document& doc) -> void;
    auto report(document const& doc) const -> json;
    auto completion(json const& params) -> json;
    auto tokens(json const& params) -> json;
    auto hover(json const& params) -> json;
    auto definition(json const& params) -> json;
    auto lookup(json const& params) -> std::optional<target>;
    auto signature_help(json const& params) -> json;
    auto references(json const& params) -> json;
    auto highlights(json const& params) -> json;
    auto prepare_rename(json const& params) -> json;
    auto rename(json const& params) -> json;
    auto workspace_symbols(json const& params) -> json;
    auto code_actions(json const& params) -> json;
    auto uses(document const& doc, target const& found, json const& params, bool here) -> std::vector<occurrence>;
    auto ws() -> workspace&;
    auto forget(std::string const& path) -> void;
    auto find(json const& params) -> document*;
};

} // namespace xsk::lsp
