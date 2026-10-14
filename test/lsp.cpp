// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "common.hpp"
#include "xsk/gsc/catalog/builtins.hpp"
#include "xsk/gsc/lang/dialect.hpp"
#include "xsk/lsp/complete.hpp"
#include "xsk/lsp/describe.hpp"
#include "xsk/lsp/highlight.hpp"
#include "xsk/lsp/resolve.hpp"
#include "xsk/lsp/signature.hpp"
#include "xsk/lsp/server.hpp"
#include "xsk/lsp/text.hpp"
#include "xsk/lsp/transport.hpp"
#include "xsk/lsp/uri.hpp"
#include <catch_amalgamated.hpp>

namespace xsk::test
{

using utils::json;

namespace
{

// An editor with a server on the other end and no wire in between. Documents live
// under /ws, which nothing on disk has to back: a script that is open is read from
// the editor, and that is where the ones these cases include are.
struct editor
{
    lsp::server server;
    i64 id{ 0 };

    explicit editor(std::string_view game = "iw5")
    {
        request("initialize", json::object{ { "rootUri", "file:///ws" }, { "initializationOptions", json::object{ { "game", game }, { "system", "pc" } } } });
    }

    // the answer to a request
    auto request(std::string_view method, json params) -> json
    {
        auto const want = ++id;

        for (auto const& msg : server.handle(json::object{ { "jsonrpc", "2.0" }, { "id", want }, { "method", method }, { "params", std::move(params) } }))
        {
            if (msg["id"].num(-1) == want)
                return msg;
        }

        return {};
    }

    // what the server says without being asked
    auto notify(std::string_view method, json params) -> std::vector<json>
    {
        return server.handle(json::object{ { "jsonrpc", "2.0" }, { "method", method }, { "params", std::move(params) } });
    }

    // opens a document and gives the diagnostics that come back for it
    auto open(std::string_view name, std::string_view text) -> json
    {
        auto const out = notify("textDocument/didOpen", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) }, { "version", 1 }, { "text", text } } } });

        REQUIRE(out.size() == 1);
        REQUIRE(out[0]["method"].str() == "textDocument/publishDiagnostics");

        return out[0]["params"];
    }

    auto change(std::string_view name, std::string_view text) -> json
    {
        auto const out = notify("textDocument/didChange", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) }, { "version", 2 } } }, { "contentChanges", json::array{ json::object{ { "text", text } } } } });

        REQUIRE(out.size() == 1);
        return out[0]["params"];
    }

    // the labels offered at a place, in the order they come
    auto complete(std::string_view name, i64 line, i64 character) -> std::vector<std::string>
    {
        auto const reply = request("textDocument/completion", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } }, { "position", json::object{ { "line", line }, { "character", character } } } });
        auto out = std::vector<std::string>{};

        for (auto const& item : reply["result"]["items"].items())
            out.push_back(item["label"].str());

        return out;
    }

    // the answer to a request about a place in a document
    auto at(std::string_view method, std::string_view name, i64 line, i64 character) -> json
    {
        return request(method, json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } }, { "position", json::object{ { "line", line }, { "character", character } } } })["result"];
    }

    // the answer to a request about a whole document
    auto whole(std::string_view method, std::string_view name) -> json
    {
        return request(method, json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } } })["result"];
    }

    // 'file line:begin-end' of each place, files from the workspace, sorted
    static auto places(json const& list) -> std::vector<std::string>
    {
        auto out = std::vector<std::string>{};

        for (auto const& item : list.items())
        {
            auto const& r = item["range"];
            auto uri = item["uri"].str();

            if (uri.starts_with("file:///ws/"))
                uri.erase(0, std::string_view{ "file:///ws/" }.size());

            out.push_back(std::format("{} {}:{}-{}", uri, r["start"]["line"].num(), r["start"]["character"].num(), r["end"]["character"].num()));
        }

        std::ranges::sort(out);
        return out;
    }

    auto refs(std::string_view name, i64 line, i64 character, bool declaration = true) -> std::vector<std::string>
    {
        auto const reply = request("textDocument/references", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } }, { "position", json::object{ { "line", line }, { "character", character } } }, { "context", json::object{ { "includeDeclaration", declaration } } } });

        return places(reply["result"]);
    }

    // what the editor shows for the name at a place, empty for nothing
    auto hover(std::string_view name, i64 line, i64 character) -> std::string
    {
        return request("textDocument/hover", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } }, { "position", json::object{ { "line", line }, { "character", character } } } })["result"]["contents"]["value"].str();
    }

    // 'uri line:begin-end' of where the name at a place is declared, empty for nowhere
    auto declared(std::string_view name, i64 line, i64 character) -> std::string
    {
        auto const reply = request("textDocument/definition", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } }, { "position", json::object{ { "line", line }, { "character", character } } } });
        auto const& at = reply["result"];

        if (at.is_null())
            return {};

        return std::format("{} {}:{}-{}", at["uri"].str(), at["range"]["start"]["line"].num(), at["range"]["start"]["character"].num(), at["range"]["end"]["character"].num());
    }

    // 'line:column text type' for every token, with a '+' for each modifier bit set
    auto tokens(std::string_view name, std::string_view text) -> std::vector<std::string>
    {
        auto const reply = request("textDocument/semanticTokens/full", json::object{ { "textDocument", json::object{ { "uri", std::format("file:///ws/{}", name) } } } });
        auto const& data = reply["result"]["data"].items();
        auto const starts = lsp::line_starts(text);
        auto out = std::vector<std::string>{};
        auto line = i64{ 0 };
        auto column = i64{ 0 };

        for (auto i = usize{ 0 }; i + 4 < data.size(); i += 5)
        {
            line += data[i].num();
            column = data[i].num() != 0 ? data[i + 1].num() : column + data[i + 1].num();

            // these cases are plain ASCII, so a UTF-16 column is a byte
            auto const word = text.substr(starts[static_cast<usize>(line)] + static_cast<usize>(column), static_cast<usize>(data[i + 2].num()));

            out.push_back(std::format("{}:{} {} {}{}", line + 1, column + 1, word, lsp::token_types[static_cast<usize>(data[i + 3].num())], data[i + 4].num() != 0 ? std::format(" +{}", data[i + 4].num()) : ""));
        }

        return out;
    }
};

auto has(std::vector<std::string> const& list, std::string_view what) -> bool
{
    return std::ranges::find(list, what) != list.end();
}

} // namespace

TEST_CASE("lsp: positions go between bytes and UTF-16 code units", "[lsp]")
{
    // 'é' is two bytes and one unit, the emoji four bytes and two
    auto const line = std::string_view{ "a\xC3\xA9\xF0\x9F\x98\x80z" };

    REQUIRE(lsp::utf16_length("abc") == 3);
    REQUIRE(lsp::utf16_length(line) == 5);
    REQUIRE(lsp::utf8_offset(line, 0) == 0);
    REQUIRE(lsp::utf8_offset(line, 2) == 3);
    REQUIRE(lsp::utf8_offset(line, 4) == 7);
    REQUIRE(lsp::utf8_offset(line, 99) == line.size());

    SECTION("a byte that starts no character still counts as one")
    {
        REQUIRE(lsp::utf16_length("a\xE9z") == 3);
        REQUIRE(lsp::utf16_length("\xF0\x9F") == 2);
    }

    SECTION("lines start behind each line break")
    {
        REQUIRE(lsp::line_starts("a\nbc\n") == std::vector<usize>{ 0, 2, 5 });
        REQUIRE(lsp::line_starts("") == std::vector<usize>{ 0 });
    }
}

TEST_CASE("lsp: a document is a URI on the wire and a path elsewhere", "[lsp]")
{
    REQUIRE(lsp::uri_to_path("file:///home/me/maps/a%20b.gsc") == "/home/me/maps/a b.gsc");
    REQUIRE(lsp::uri_to_path("file:///c%3A/games/maps/a.gsc") == "c:/games/maps/a.gsc");
    REQUIRE(lsp::path_to_uri("/home/me/maps/a b.gsc") == "file:///home/me/maps/a%20b.gsc");
    REQUIRE(lsp::path_to_uri("c:/games/a.gsc") == "file:///c%3A/games/a.gsc");
    REQUIRE(lsp::uri_to_path(lsp::path_to_uri("/x/y z/\xC3\xA9.gsc")) == "/x/y z/\xC3\xA9.gsc");
}

TEST_CASE("lsp: a message is framed by its length", "[lsp]")
{
    auto wire = std::stringstream{};

    lsp::write_message(wire, R"({"a":1})");
    lsp::write_message(wire, "{}");

    REQUIRE(wire.str() == "Content-Length: 7\r\n\r\n{\"a\":1}Content-Length: 2\r\n\r\n{}");
    REQUIRE(lsp::read_message(wire) == R"({"a":1})");
    REQUIRE(lsp::read_message(wire) == "{}");
    REQUIRE_FALSE(lsp::read_message(wire).has_value());

    SECTION("other headers are skipped, and the name can be in any case")
    {
        auto in = std::stringstream{ "Content-Type: x\r\ncontent-length: 2\r\n\r\n{}" };

        REQUIRE(lsp::read_message(in) == "{}");
    }

    SECTION("a stream cut short or with no length ends the reading")
    {
        auto cut = std::stringstream{ "Content-Length: 10\r\n\r\n{}" };
        auto none = std::stringstream{ "Content-Type: x\r\n\r\n{}" };

        REQUIRE_FALSE(lsp::read_message(cut).has_value());
        REQUIRE_FALSE(lsp::read_message(none).has_value());
    }
}

TEST_CASE("lsp: the server says what it can do", "[lsp]")
{
    auto ed = editor{};
    auto const reply = ed.request("initialize", json::object{ { "rootUri", "file:///ws" } });
    auto const& caps = reply["result"]["capabilities"];

    REQUIRE(caps["textDocumentSync"]["change"].num() == 1);
    REQUIRE(caps["completionProvider"]["triggerCharacters"][0].str() == ":");
    REQUIRE(caps["completionProvider"]["triggerCharacters"][1].str() == "\\");
    REQUIRE(caps["semanticTokensProvider"]["full"].flag());
    REQUIRE(caps["hoverProvider"].flag());
    REQUIRE(caps["definitionProvider"].flag());
    REQUIRE(caps["documentSymbolProvider"].flag());
    REQUIRE(caps["foldingRangeProvider"].flag());
    REQUIRE(caps["signatureHelpProvider"]["triggerCharacters"][0].str() == "(");
    REQUIRE(caps["semanticTokensProvider"]["legend"]["tokenTypes"].items().size() == lsp::token_types.size());

    SECTION("a request it does not know gets an error, a notification nothing")
    {
        REQUIRE(ed.request("textDocument/formatting", json::object{})["error"]["code"].num() == -32601);
        REQUIRE(ed.notify("$/setTrace", json::object{}).empty());
    }

    SECTION("it leaves when told to, cleanly when asked to shut down first")
    {
        REQUIRE_FALSE(ed.server.exited());
        REQUIRE(ed.request("shutdown", nullptr)["result"].is_null());
        ed.notify("exit", nullptr);
        REQUIRE(ed.server.exited());
        REQUIRE(ed.server.exit_code() == 0);
    }

    SECTION("a game it has no language for is said out loud")
    {
        auto other = lsp::server{};
        auto const out = other.handle(json::object{ { "id", 1 }, { "method", "initialize" }, { "params", json::object{ { "initializationOptions", json::object{ { "game", "t9" } } } } } });

        REQUIRE(out.size() == 2);
        REQUIRE(out[1]["method"].str() == "window/showMessage");
    }
}

TEST_CASE("lsp: diagnostics follow the document", "[lsp]")
{
    auto ed = editor{};

    SECTION("a clean script reports nothing")
    {
        REQUIRE(ed.open("main.gsc", "main()\n{\n    x = 1;\n}\n")["diagnostics"].items().empty());
    }

    SECTION("an error has its place, counted from 0")
    {
        auto const out = ed.open("main.gsc", "main()\n{\n    x = ;\n}\n");
        auto const& list = out["diagnostics"].items();

        REQUIRE(list.size() == 1);
        REQUIRE(list[0]["severity"].num() == 1);
        REQUIRE(list[0]["source"].str() == "gsc");
        REQUIRE(list[0]["range"]["start"]["line"].num() == 2);
        REQUIRE(list[0]["range"]["start"]["character"].num() == 8);
    }

    SECTION("every error of the script comes in one go")
    {
        REQUIRE(ed.open("main.gsc", "a()\n{\n    x = ;\n}\n\nb()\n{\n    y = ;\n}\n")["diagnostics"].items().size() == 2);
    }

    SECTION("what the checker finds comes too, once the script parses")
    {
        auto const out = ed.open("main.gsc", "main()\n{\n    nowhere();\n}\n");

        REQUIRE(out["diagnostics"][0]["message"].str() == "unknown function 'nowhere'");
    }

    SECTION("an edit that fixes it clears it")
    {
        REQUIRE(ed.open("main.gsc", "main()\n{\n    x = ;\n}\n")["diagnostics"].items().size() == 1);

        auto const out = ed.change("main.gsc", "main()\n{\n    x = 2;\n}\n");

        REQUIRE(out["version"].num() == 2);
        REQUIRE(out["diagnostics"].items().empty());
    }

    SECTION("a column is counted in UTF-16, whatever comes before it on the line")
    {
        auto const out = ed.open("main.gsc", "main()\n{\n    x = \"\xC3\xA9\xC3\xA9\"; y = ;\n}\n");

        // the ';' is 20 bytes in, and the two letters before it take four bytes and two units
        REQUIRE(out["diagnostics"][0]["range"]["start"]["character"].num() == 18);
    }

    SECTION("an include is read from the editor when it is open there")
    {
        ed.open("maps/util.gsc", "helper( a )\n{\n}\n");

        REQUIRE(ed.open("main.gsc", "#include maps\\util;\n\nmain()\n{\n    helper( 1 );\n}\n")["diagnostics"].items().empty());
    }

    SECTION("closing a document takes its diagnostics with it")
    {
        ed.open("main.gsc", "main()\n{\n    x = ;\n}\n");

        auto const out = ed.notify("textDocument/didClose", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } } });

        REQUIRE(out.size() == 1);
        REQUIRE(out[0]["params"]["diagnostics"].items().empty());
    }
}

TEST_CASE("lsp: semantic tokens read the document as it is written", "[lsp]")
{
    auto ed = editor{};
    auto const text = std::string_view{
        "#include maps\\util;\n"
        "#define LIMIT 5\n"
        "\n"
        "main( a )\n"
        "{\n"
        "    // note\n"
        "    x = maps\\util::helper( a, \"s\", 1.5 ) + LIMIT;\n"
        "    self thread watch();\n"
        "    self.count = isdefined( x );\n"
        "#if 0\n"
        "    y = 1;\n"
        "#endif\n"
        "}\n"
    };

    ed.open("main.gsc", text);

    auto const toks = ed.tokens("main.gsc", text);

    SECTION("directives, macros and what a directive left out")
    {
        REQUIRE(has(toks, "1:1 # macro"));
        REQUIRE(has(toks, "1:2 include macro"));
        REQUIRE(has(toks, "1:10 maps\\util namespace"));
        REQUIRE(has(toks, "2:9 LIMIT macro +1"));
        REQUIRE(has(toks, "7:44 LIMIT macro"));
        REQUIRE(has(toks, "10:2 if macro"));
        REQUIRE(has(toks, "11:5 y comment"));
        REQUIRE(has(toks, "12:2 endif macro"));
    }

    SECTION("a function where it is declared, its parameters, and its calls")
    {
        REQUIRE(has(toks, "4:1 main function +1"));
        REQUIRE(has(toks, "4:7 a parameter"));
        REQUIRE(has(toks, "7:28 a parameter"));
        REQUIRE(has(toks, "7:20 helper function"));
        REQUIRE(has(toks, "8:17 watch function"));
        REQUIRE(has(toks, "7:5 x variable"));
    }

    SECTION("literals, comments, keywords and fields")
    {
        REQUIRE(has(toks, "6:5 // note comment"));
        REQUIRE(has(toks, "7:31 \"s\" string"));
        REQUIRE(has(toks, "7:36 1.5 number"));
        REQUIRE(has(toks, "8:5 self keyword"));
        REQUIRE(has(toks, "8:10 thread keyword"));
        REQUIRE(has(toks, "9:10 count property"));
    }

    SECTION("a builtin is a function of the engine")
    {
        REQUIRE(has(toks, "9:18 isdefined function +2"));
    }

    SECTION("a comment over several lines is one token a line")
    {
        auto const block = std::string_view{ "/* one\n   two */\nmain()\n{\n}\n" };

        ed.open("block.gsc", block);

        auto const out = ed.tokens("block.gsc", block);

        REQUIRE(has(out, "1:1 /* one comment"));
        REQUIRE(has(out, "2:1    two */ comment"));
    }
}

TEST_CASE("lsp: completion offers what can be written there", "[lsp]")
{
    auto ed = editor{};

    ed.open("maps/util.gsc", "helper( a, b )\n{\n}\n\nother()\n{\n}\n");
    ed.open("main.gsc", "#include maps\\util;\n#define LIMIT 5\n\nmain()\n{\n    x = maps\\util::\n    // he\n    y = \"he\n    he\n}\n\nlocal()\n{\n}\n");

    SECTION("behind 'path::' the functions of that script, and nothing else")
    {
        REQUIRE(ed.complete("main.gsc", 5, 19) == std::vector<std::string>{ "helper", "other" });
    }

    SECTION("anywhere else the functions in reach, the builtins, the macros and the keywords")
    {
        auto const list = ed.complete("main.gsc", 8, 6);

        REQUIRE(has(list, "main"));
        REQUIRE(has(list, "local"));
        REQUIRE(has(list, "helper"));
        REQUIRE(has(list, "getentarray"));
        REQUIRE(has(list, "setmodel"));
        REQUIRE(has(list, "LIMIT"));
        REQUIRE(has(list, "waittill"));
    }

    SECTION("nothing inside a comment or a string")
    {
        REQUIRE(ed.complete("main.gsc", 6, 9).empty());
        REQUIRE(ed.complete("main.gsc", 7, 10).empty());
    }

    SECTION("an item says what it is and how it is called")
    {
        auto const reply = ed.request("textDocument/completion", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "position", json::object{ { "line", 5 }, { "character", 19 } } } });
        auto const& item = reply["result"]["items"][0];

        REQUIRE(item["kind"].num() == 3);
        REQUIRE(item["detail"].str() == "helper( a, b )  maps/util");
    }
}

TEST_CASE("lsp: completion knows the variables of the function it is in", "[lsp]")
{
    auto ed = editor{};

    ed.open("main.gsc", "#define LIMIT 5\n\nf( a, b )\n{\n    c = a;\n    self.d = b;\n    e = LIMIT + g();\n    \n}\n\ng()\n{\n    h = 1;\n}\n");

    auto const reply = ed.request("textDocument/completion", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "position", json::object{ { "line", 7 }, { "character", 4 } } } });
    auto vars = std::vector<std::string>{};

    for (auto const& item : reply["result"]["items"].items())
    {
        if (item["kind"].num() == 6)
            vars.push_back(std::format("{} {}", item["label"].str(), item["detail"].str()));
    }

    REQUIRE(vars == std::vector<std::string>{ "a parameter", "b parameter", "c local variable", "e local variable" });

    SECTION("and none outside of one")
    {
        auto const out = ed.request("textDocument/completion", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "position", json::object{ { "line", 9 }, { "character", 0 } } } });

        REQUIRE(std::ranges::none_of(out["result"]["items"].items(), [](json const& item) { return item["kind"].num() == 6; }));
    }
}

TEST_CASE("lsp: completion behind an include offers folders and scripts", "[lsp]")
{
    namespace fs = std::filesystem;

    auto const root = fs::temp_directory_path() / "gsc-lsp-paths";

    fs::remove_all(root);
    fs::create_directories(root / "maps" / "mp");
    fs::create_directories(root / ".git");

    for (auto const* name : { "maps/mp/_utility.gsc", "maps/mp/_load.gsc", "maps/mp/client.csc", "maps/_art.gsc", "common.gsh", "readme.txt" })
        std::ofstream{ root / name } << "\n";

    auto ed = editor{};

    ed.notify("workspace/didChangeConfiguration", json::object{ { "settings", json::object{ { "gsc", json::object{ { "workdir", root.generic_string() } } } } } });
    ed.open("main.gsc", "#include \n#include maps\\mp\\_\n#inline \n#include maps/\nx = maps\\\n");

    REQUIRE(ed.complete("main.gsc", 0, 9) == std::vector<std::string>{ "maps" });
    REQUIRE(ed.complete("main.gsc", 1, 18) == std::vector<std::string>{ "_load", "_utility" });
    REQUIRE(ed.complete("main.gsc", 2, 8) == std::vector<std::string>{ "common", "maps" });
    REQUIRE(ed.complete("main.gsc", 3, 14) == std::vector<std::string>{ "_art", "mp" });

    // a path anywhere else is not a file name
    REQUIRE_FALSE(has(ed.complete("main.gsc", 4, 9), "mp"));

    fs::remove_all(root);
}

TEST_CASE("lsp: the game's own scripts are found in a dump, and read again when they change", "[lsp]")
{
    namespace fs = std::filesystem;

    auto const root = fs::temp_directory_path() / "gsc-lsp-dump";
    auto const hud = root / "maps" / "mp" / "_hud.gsc";

    fs::remove_all(root);
    fs::create_directories(hud.parent_path());
    std::ofstream{ hud } << "hud()\n{\n}\n";

    auto ed = editor{};

    ed.notify("workspace/didChangeConfiguration", json::object{ { "settings", json::object{ { "gsc", json::object{ { "dumps", json::array{ root.generic_string() } } } } } } });

    REQUIRE(ed.open("main.gsc", "#include maps\\mp\\_hud;\n\nmain()\n{\n    hud();\n}\n")["diagnostics"].items().empty());
    REQUIRE(ed.declared("main.gsc", 4, 5) == std::format("{} 0:0-3", lsp::path_to_uri(hud.generic_string())));
    REQUIRE(ed.complete("main.gsc", 0, 12) == std::vector<std::string>{ "maps" });

    // the script loses the function on disk, behind the editor's back
    std::ofstream{ hud } << "other()\n{\n}\n";

    auto const out = ed.notify("workspace/didChangeWatchedFiles", json::object{ { "changes", json::array{ json::object{ { "uri", lsp::path_to_uri(hud.generic_string()) }, { "type", 2 } } } } });

    REQUIRE(out.size() == 1);
    REQUIRE(out[0]["params"]["diagnostics"][0]["message"].str() == "unknown function 'hud'");

    fs::remove_all(root);
}

TEST_CASE("lsp: a name says what it is and where it is declared", "[lsp]")
{
    auto ed = editor{};

    ed.open("maps/util.gsc", "// waits for a thing\n// then for another\nhelper( a, b )\n{\n}\n");
    ed.open("common.gsh", "#define LIMIT 5\n");
    ed.open("main.gsc", "#include maps\\util;\n#inline common;\n\n/*\n * starts it all\n */\nmain( who )\n{\n    x = LIMIT;\n    helper( x, who );\n    maps\\util::helper( x, x );\n    other();\n    who setmodel( \"a\" );\n    self.field = x;\n}\n\nother()\n{\n    thread main( 1 );\n    x = 2;\n}\n");

    SECTION("a function of an included script, with the comment above it")
    {
        REQUIRE(ed.hover("main.gsc", 9, 6) == "```gsc\nhelper( a, b )\n```\n\nwaits for a thing  \nthen for another\n\n*maps/util.gsc*");
        REQUIRE(ed.declared("main.gsc", 9, 6) == "file:///ws/maps/util.gsc 2:0-6");
        REQUIRE(ed.declared("main.gsc", 10, 16) == "file:///ws/maps/util.gsc 2:0-6");
    }

    SECTION("a function of the document, with its block comment")
    {
        REQUIRE(ed.hover("main.gsc", 11, 5) == "```gsc\nother()\n```");
        REQUIRE(ed.hover("main.gsc", 18, 12) == "```gsc\nmain( who )\n```\n\nstarts it all");
        REQUIRE(ed.declared("main.gsc", 18, 12) == "file:///ws/main.gsc 6:0-4");
    }

    SECTION("a script or a header named by an include")
    {
        REQUIRE(ed.declared("main.gsc", 0, 12) == "file:///ws/maps/util.gsc 0:0-0");
        REQUIRE(ed.declared("main.gsc", 1, 9) == "file:///ws/common.gsh 0:0-0");
        REQUIRE(ed.declared("main.gsc", 10, 6) == "file:///ws/maps/util.gsc 0:0-0");
    }

    SECTION("a macro, a builtin, a parameter and a local")
    {
        REQUIRE(ed.hover("main.gsc", 8, 9) == "```gsc\n#define LIMIT 5\n```\n\n*macro in common.gsh*");
        REQUIRE(ed.declared("main.gsc", 8, 9) == "file:///ws/common.gsh 0:8-13");
        REQUIRE(ed.hover("main.gsc", 12, 10) == "```gsc\nsetmodel\n```\n\n*builtin method*");
        REQUIRE(ed.declared("main.gsc", 12, 10).empty());
        REQUIRE(ed.declared("main.gsc", 9, 16) == "file:///ws/main.gsc 6:6-9");
        REQUIRE(ed.hover("main.gsc", 12, 4) == "```gsc\nwho\n```\n\n*parameter*");
        REQUIRE(ed.declared("main.gsc", 13, 18) == "file:///ws/main.gsc 8:4-5");
        REQUIRE(ed.declared("main.gsc", 19, 4) == "file:///ws/main.gsc 19:4-5");
    }

    SECTION("nothing for a field, a keyword or a blank")
    {
        REQUIRE(ed.hover("main.gsc", 13, 10).empty());
        REQUIRE(ed.hover("main.gsc", 13, 5).empty());
        REQUIRE(ed.hover("main.gsc", 18, 6).empty());
        REQUIRE(ed.hover("main.gsc", 2, 0).empty());
    }
}

TEST_CASE("lsp: completion knows directives, macros, calls and methods", "[lsp]")
{
    auto ed = editor{};

    ed.request("initialize", json::object{ { "rootUri", "file:///ws" }, { "capabilities", json::object{ { "textDocument", json::object{ { "completion", json::object{ { "completionItem", json::object{ { "snippetSupport", true } } } } } } } } }, { "initializationOptions", json::object{ { "game", "iw5" } } } });
    ed.open("maps/util.gsc", "helper( a, b )\n{\n}\n\nnone()\n{\n}\n");
    ed.open("main.gsc", "#include maps\\util;\n#define LIMIT 5\n\nmain()\n{\n    self \n    x = \n    f = ::\n    helper();\n    /#\n}\n#\n#ifdef \n#if \n");

    // the item of a label, null when there is none
    auto const item = [&ed](i64 line, i64 character, std::string_view label) {
        auto const list = ed.at("textDocument/completion", "main.gsc", line, character);

        for (auto const& entry : list["items"].items())
        {
            if (entry["label"].str() == label)
                return entry;
        }

        return json{};
    };

    SECTION("behind '#' the directives of the dialect")
    {
        auto const list = ed.complete("main.gsc", 11, 1);

        REQUIRE(has(list, "include"));
        REQUIRE(has(list, "ifdef"));
        REQUIRE_FALSE(has(list, "using"));
        REQUIRE_FALSE(has(list, "main"));
    }

    SECTION("behind a condition the macros, the engine's name, and 'defined' for '#if'")
    {
        REQUIRE(ed.complete("main.gsc", 12, 7) == std::vector<std::string>{ "LIMIT", "IW5" });
        REQUIRE(has(ed.complete("main.gsc", 13, 4), "defined"));
    }

    SECTION("nothing behind a '#' that starts no directive")
    {
        REQUIRE(ed.complete("main.gsc", 9, 6).empty());
    }

    SECTION("a function is written as a call, unless the text says it is none")
    {
        REQUIRE(item(6, 8, "helper")["insertText"].str() == "helper( ${1:a}, ${2:b} )");
        REQUIRE(item(6, 8, "helper")["insertTextFormat"].num() == 2);
        REQUIRE(item(6, 8, "none")["insertText"].str() == "none()");
        REQUIRE(item(6, 8, "setmodel")["insertText"].str() == "setmodel( $0 )");
        REQUIRE(item(7, 10, "main")["insertText"].is_null());
        REQUIRE(item(8, 6, "helper")["insertText"].is_null());
    }

    SECTION("the engine's methods come first where a method goes, and last elsewhere")
    {
        REQUIRE(item(5, 9, "setmodel")["sortText"].str() == "0setmodel");
        REQUIRE(item(6, 8, "setmodel")["sortText"].str() == "~setmodel");
    }
}

TEST_CASE("lsp: signature help follows the arguments being written", "[lsp]")
{
    auto ed = editor{};

    ed.open("maps/util.gsc", "// waits\nhelper( a, b )\n{\n}\n");
    ed.open("main.gsc", "#include maps\\util;\n\nmain()\n{\n    helper( 1, \n    helper( x[ 1, \n    setmodel( \n}\n");

    auto const help = ed.at("textDocument/signatureHelp", "main.gsc", 4, 15);
    auto const& sig = help["signatures"][0];

    REQUIRE(sig["label"].str() == "helper( a, b )");
    REQUIRE(sig["parameters"][0]["label"][0].num() == 8);
    REQUIRE(sig["parameters"][1]["label"][0].num() == 11);
    REQUIRE(sig["documentation"]["value"].str() == "waits");
    REQUIRE(help["activeParameter"].num() == 1);

    REQUIRE(ed.at("textDocument/signatureHelp", "main.gsc", 4, 12)["activeParameter"].num() == 0);

    // a comma inside an index is not one between arguments
    REQUIRE(ed.at("textDocument/signatureHelp", "main.gsc", 5, 18)["activeParameter"].num() == 0);

    // the engine's functions have no parameters on record, and a block is no call
    REQUIRE(ed.at("textDocument/signatureHelp", "main.gsc", 6, 14).is_null());
    REQUIRE(ed.at("textDocument/signatureHelp", "main.gsc", 7, 1).is_null());
}

TEST_CASE("lsp: a document has an outline and folds", "[lsp]")
{
    // 'name kind line:column-line:column', and the children after a '>'
    auto const outline = [](json const& list) {
        auto out = std::vector<std::string>{};
        auto const walk = [&out](auto const& self, json const& items, std::string_view prefix) -> void {
            for (auto const& item : items.items())
            {
                auto const& r = item["range"];

                out.push_back(std::format("{}{} {} {}:{}-{}:{}", prefix, item["name"].str(), item["kind"].num(), r["start"]["line"].num(), r["start"]["character"].num(), r["end"]["line"].num(), r["end"]["character"].num()));
                self(self, item["children"], ">");
            }
        };

        walk(walk, list, "");
        return out;
    };

    SECTION("functions and macros")
    {
        auto ed = editor{};

        ed.open("main.gsc", "#include maps\\util;\n#define LIMIT 5\n\nmain( a, b )\n{\n    if ( a )\n    {\n    }\n}\n\nother()\n{\n}\n");

        auto const list = ed.whole("textDocument/documentSymbol", "main.gsc");

        REQUIRE(outline(list) == std::vector<std::string>{ "LIMIT 14 1:0-1:15", "main 12 3:0-8:1", "other 12 10:0-12:1" });
        REQUIRE(list[1]["detail"].str() == "( a, b )");
        REQUIRE(list[1]["selectionRange"]["end"]["character"].num() == 4);
    }

    SECTION("a t7 class holds its methods")
    {
        auto ed = editor{ "t7" };

        ed.open("main.gsc", "class thing\n{\n    var x;\n\n    constructor()\n    {\n    }\n\n    function go( a )\n    {\n    }\n}\n\nfunction main()\n{\n}\n");

        REQUIRE(outline(ed.whole("textDocument/documentSymbol", "main.gsc")) == std::vector<std::string>{ "thing 5 0:0-11:1", ">constructor 6 4:0-6:5", ">go 6 8:0-10:5", "main 12 13:0-15:1" });
    }

    SECTION("blocks, comments, dev blocks, includes and what '#if' left out")
    {
        auto ed = editor{};

        ed.open("main.gsc", "#include a;\n#include b;\n// one\n// two\nmain()\n{\n    /#\n    x = 1;\n    #/\n    if ( x )\n    {\n    }\n    else\n    {\n        y = 2;\n    }\n}\n/*\n block\n*/\n#if 0\nz\n#endif\n");

        auto const folds = ed.whole("textDocument/foldingRange", "main.gsc");
        auto out = std::vector<std::string>{};

        for (auto const& fold : folds.items())
            out.push_back(std::format("{}-{} {}", fold["startLine"].num(), fold["endLine"].num(), fold["kind"].str()));

        std::ranges::sort(out);

        REQUIRE(out == std::vector<std::string>{ "0-1 imports", "12-15 ", "17-19 comment", "2-3 comment", "20-21 region", "4-16 ", "6-8 region", "9-11 " });
    }
}

TEST_CASE("lsp: a function is found wherever the workspace calls it", "[lsp]")
{
    auto ed = editor{};

    ed.open("maps/util.gsc", "helper( a, b )\n{\n}\n\nother()\n{\n    helper( 1, 2 );\n}\n");
    ed.open("side.gsc", "helper()\n{\n}\n\ngo()\n{\n    helper();\n}\n");
    ed.open("extra.gsc", "missing()\n{\n}\n");

    auto const main = ed.open("main.gsc", "#include maps\\util;\n#define LIMIT 5\n\nmain( who )\n{\n    helper( who, LIMIT );\n    maps\\util::helper( 1, 2 );\n    f = ::helper;\n    helper = 1;\n    who.helper = 2;\n    x = LIMIT;\n    thread missing();\n}\n");

    SECTION("references follow what a call binds to, not its spelling")
    {
        auto const all = std::vector<std::string>{ "main.gsc 5:4-10", "main.gsc 6:15-21", "main.gsc 7:10-16", "maps/util.gsc 0:0-6", "maps/util.gsc 6:4-10" };

        REQUIRE(ed.refs("main.gsc", 5, 6) == all);
        REQUIRE(ed.refs("maps/util.gsc", 0, 2) == all);
        REQUIRE(ed.refs("main.gsc", 5, 6, false).size() == 4);
        REQUIRE(ed.refs("side.gsc", 6, 5) == std::vector<std::string>{ "side.gsc 0:0-6", "side.gsc 6:4-10" });
    }

    SECTION("a local in its function, a macro in its document")
    {
        REQUIRE(ed.refs("main.gsc", 5, 13) == std::vector<std::string>{ "main.gsc 3:6-9", "main.gsc 5:12-15", "main.gsc 9:4-7" });
        REQUIRE(ed.refs("main.gsc", 10, 9) == std::vector<std::string>{ "main.gsc 10:8-13", "main.gsc 1:8-13", "main.gsc 5:17-22" });
    }

    SECTION("highlights stay in the document")
    {
        auto const list = ed.at("textDocument/documentHighlight", "main.gsc", 6, 16);

        REQUIRE(list.items().size() == 3);
        REQUIRE(list[0]["kind"].num() == 2);
    }

    SECTION("an edit is seen by the next question")
    {
        ed.change("maps/util.gsc", "helper( a, b )\n{\n}\n");

        REQUIRE(ed.refs("main.gsc", 5, 6).size() == 4);
    }

    SECTION("rename writes every place, and refuses what it cannot")
    {
        auto const prepared = ed.at("textDocument/prepareRename", "main.gsc", 5, 6);

        REQUIRE(prepared["defaultBehavior"].flag());
        REQUIRE(ed.at("textDocument/prepareRename", "main.gsc", 11, 5).is_null());

        auto const reply = ed.request("textDocument/rename", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "position", json::object{ { "line", 5 }, { "character", 6 } } }, { "newName", "assist" } });
        auto const& changes = reply["result"]["changes"];

        REQUIRE(changes["file:///ws/main.gsc"].items().size() == 3);
        REQUIRE(changes["file:///ws/maps/util.gsc"].items().size() == 2);
        REQUIRE(changes["file:///ws/main.gsc"][0]["newText"].str() == "assist");
        REQUIRE(changes["file:///ws/side.gsc"].is_null());

        auto const bad = ed.request("textDocument/rename", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "position", json::object{ { "line", 5 }, { "character", 6 } } }, { "newName", "wait" } });

        REQUIRE(bad["error"]["message"].str() == "'wait' is not a name a script can declare");
    }

    SECTION("workspace symbols hold the query's letters in order")
    {
        auto const list = ed.request("workspace/symbol", json::object{ { "query", "HLP" } })["result"];
        auto names = std::vector<std::string>{};

        for (auto const& item : list.items())
            names.push_back(std::format("{} {}", item["name"].str(), item["containerName"].str()));

        std::ranges::sort(names);

        REQUIRE(names == std::vector<std::string>{ "helper maps/util.gsc", "helper side.gsc" });
        REQUIRE(ed.request("workspace/symbol", json::object{ { "query", "" } })["result"].items().size() == 6);
    }

    SECTION("a function nothing declares gets the include of the script that does")
    {
        auto const& diags = main["diagnostics"];

        REQUIRE(diags[0]["message"].str() == "unknown function 'missing'");

        auto const reply = ed.request("textDocument/codeAction", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "range", diags[0]["range"] }, { "context", json::object{ { "diagnostics", diags } } } });
        auto const& action = reply["result"][0];
        auto const& edit = action["edit"]["changes"]["file:///ws/main.gsc"][0];

        REQUIRE(action["title"].str() == "Add #include extra");
        REQUIRE(action["isPreferred"].flag());
        REQUIRE(edit["newText"].str() == "#include extra;\n");
        REQUIRE(edit["range"]["start"]["line"].num() == 1);
    }
}

TEST_CASE("lsp: the game's own scripts are read, never written", "[lsp]")
{
    auto ed = editor{};

    ed.notify("workspace/didChangeConfiguration", json::object{ { "settings", json::object{ { "gsc", json::object{ { "dumps", json::array{ "/dump" } } } } } } });
    ed.notify("textDocument/didOpen", json::object{ { "textDocument", json::object{ { "uri", "file:///dump/maps/hud.gsc" }, { "version", 1 }, { "text", "hud()\n{\n}\n" } } } });
    ed.open("main.gsc", "#include maps\\hud;\n\nmain()\n{\n    hud();\n}\n");

    REQUIRE(ed.refs("main.gsc", 4, 5) == std::vector<std::string>{ "file:///dump/maps/hud.gsc 0:0-3", "main.gsc 4:4-7" });
    REQUIRE(ed.at("textDocument/prepareRename", "main.gsc", 4, 5).is_null());
}

TEST_CASE("lsp: a report has a code, and a comment mutes it", "[lsp]")
{
    auto ed = editor{};

    SECTION("by the line, the line below, or the file; code that never runs is faded whole")
    {
        auto const out = ed.open("main.gsc", "// gsc-ignore-file: include-errors\nmain()\n{\n    a(); // gsc-ignore: unknown-function\n    // gsc-ignore: unknown-function\n    b();\n    c();\n    return;\n    x = 1;\n    y = 2;\n}\n");
        auto const& list = out["diagnostics"].items();

        REQUIRE(list.size() == 2);
        REQUIRE(list[0]["code"].str() == "unknown-function");
        REQUIRE(list[0]["range"]["start"]["line"].num() == 6);
        REQUIRE(list[1]["code"].str() == "unreachable-code");
        REQUIRE(list[1]["tags"][0].num() == 1);
        REQUIRE(list[1]["range"]["start"]["line"].num() == 8);
        REQUIRE(list[1]["range"]["end"]["line"].num() == 9);
        REQUIRE(list[1]["range"]["end"]["character"].num() == 10);

        auto const reply = ed.request("textDocument/codeAction", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" } } }, { "range", list[0]["range"] }, { "context", json::object{ { "diagnostics", json::array{ list[0] } } } } });
        auto const& actions = reply["result"];

        REQUIRE(actions[0]["title"].str() == "Ignore 'unknown-function' here");
        REQUIRE(actions[0]["edit"]["changes"]["file:///ws/main.gsc"][0]["newText"].str() == "    // gsc-ignore: unknown-function\n");
        REQUIRE(actions[0]["edit"]["changes"]["file:///ws/main.gsc"][0]["range"]["start"]["line"].num() == 6);
        REQUIRE(actions[1]["title"].str() == "Ignore 'unknown-function' in this file");
    }

    SECTION("'all' mutes every rule, and a syntax error has none to mute")
    {
        REQUIRE(ed.open("all.gsc", "// gsc-ignore-file: all\nmain()\n{\n    a();\n}\n")["diagnostics"].items().empty());
        REQUIRE(ed.open("bad.gsc", "// gsc-ignore-file: all\nmain()\n{\n    x = ;\n}\n")["diagnostics"].items().size() == 1);
    }
}

TEST_CASE("lsp: a compiled script is said to be one, and nothing more", "[lsp]")
{
    auto ed = editor{ "t7" };
    auto const text = std::string{ "\x80GSC\r\n\0\x1c"
                                   "SCOB main()",
                                   16 };
    auto const out = ed.open("struct.gsc", text);

    REQUIRE(out["diagnostics"].items().size() == 1);
    REQUIRE(out["diagnostics"][0]["code"].str() == "compiled-script");
    REQUIRE(ed.whole("textDocument/semanticTokens/full", "struct.gsc").is_null());
    REQUIRE(ed.at("textDocument/completion", "struct.gsc", 0, 3).is_null());
}

TEST_CASE("lsp: what the builtin database knows shows where a builtin is used", "[lsp]")
{
    auto const open = lsp::unit::documents{};
    auto const cfg = lsp::settings{};
    auto const natives = gsc::catalog::builtins_of("iw5", "pc32");
    auto doc = lsp::document{};

    doc.uri = "file:///ws/main.gsc";
    doc.path = "/ws/main.gsc";
    doc.text = "main()\n{\n    e = getent( \"a\", \n    self setmodel( \"m\" );\n    iprintln( \"x\" );\n    \n}\n";
    doc.lines = lsp::line_starts(doc.text);

    auto world = lsp::unit{ cfg, *gsc::dialect::find("iw5"), doc, open };

    SECTION("hover: the parameters with their types and docs, what comes back, a use, and where it is called")
    {
        auto const getent = lsp::resolve(doc, world, &*natives, &fixture::library, 2, 9);
        auto const setmodel = lsp::resolve(doc, world, &*natives, &fixture::library, 3, 10);

        REQUIRE(getent->detail == "getent( value, key )");
        REQUIRE(lsp::describe(*getent) == "```gsc\ngetent( value, key )\n```\n\nThe entity a key has a value on.\n\n- `value` string: what the key has to be\n- `key` string\n\nReturns `undefined|entity`.\n\n```gsc\nspawn = getent( \"start\", \"targetname\" );\n```\n\n*builtin function*");
        REQUIRE(setmodel->detail == "setmodel( model, [arg2] )");
        REQUIRE(lsp::describe(*setmodel).ends_with("- `arg2` int|float, optional\n\n*builtin method, called on entity*"));
        REQUIRE(lsp::resolve(doc, world, &*natives, &fixture::library, 4, 5)->detail == "iprintln( text, ... )");

        // and without the database, only that it is one
        REQUIRE(lsp::describe(*lsp::resolve(doc, world, &*natives, nullptr, 2, 9)) == "```gsc\ngetent\n```\n\n*builtin function*");
    }

    SECTION("signature help: the parameter being written, with what it is")
    {
        auto const help = lsp::signature(doc, world, &*natives, &fixture::library, 2, 21);

        REQUIRE(help["signatures"][0]["label"].str() == "getent( value, key )");
        REQUIRE(help["signatures"][0]["parameters"][0]["documentation"].str() == "string: what the key has to be");
        REQUIRE(help["activeParameter"].num() == 1);
    }

    SECTION("completion: a call with the parameters it must have, the rest left to type")
    {
        auto const items = json{ lsp::complete(doc, world, &*natives, &fixture::library, cfg, true, 5, 4) };
        auto const text = [&items](std::string_view label) {
            for (auto const& item : items.items())
            {
                if (item["label"].str() == label)
                    return item["insertText"].str();
            }

            return std::string{};
        };

        REQUIRE(text("getent") == "getent( ${1:value}, ${2:key} )");
        REQUIRE(text("setmodel") == "setmodel( ${1:model} )");
        REQUIRE(text("spawn") == "spawn( $0 )");
    }
}

TEST_CASE("lsp: the game decides the language", "[lsp][feature]")
{
    auto const text = std::string_view{ "#namespace demo;\n\nfunction main( a )\n{\n    b = a;\n}\n" };

    SECTION("t7 has namespaces and the 'function' keyword")
    {
        auto ed = editor{ "t7" };

        REQUIRE(ed.open("main.gsc", text)["diagnostics"].items().empty());
        REQUIRE(has(ed.tokens("main.gsc", text), "3:1 function keyword"));
        REQUIRE(has(ed.tokens("main.gsc", text), "3:10 main function +1"));
    }

    SECTION("a t7 call names a namespace, and '&' takes a function")
    {
        auto ed = editor{ "t7" };

        ed.open("scripts/shared/util_shared.gsc", "#namespace util;\n\nfunction private wait_for( a )\n{\n}\n");
        ed.open("main.gsc", "#using scripts\\shared\\util_shared;\n\n#namespace demo;\n\nfunction main( a )\n{\n    util::wait_for( a );\n    f = &main;\n}\n");

        REQUIRE(ed.declared("main.gsc", 6, 12) == "file:///ws/scripts/shared/util_shared.gsc 2:17-25");
        REQUIRE(ed.declared("main.gsc", 7, 10) == "file:///ws/main.gsc 4:9-13");
        REQUIRE(ed.declared("main.gsc", 0, 10) == "file:///ws/scripts/shared/util_shared.gsc 0:0-0");
        REQUIRE(ed.hover("main.gsc", 6, 20) == "```gsc\na\n```\n\n*parameter*");
    }

    SECTION("iw1 has no engine tables: its builtins come from the database")
    {
        auto ed = editor{ "iw1" };
        auto const out = ed.open("main.gsc", "main()\n{\n    iprintln( \"x\" );\n    a = getent( \"a\" );\n    b();\n}\n");
        auto const& list = out["diagnostics"].items();

        REQUIRE(list.size() == 2);
        REQUIRE(list[0]["code"].str() == "builtin-arg-count");
        REQUIRE(list[1]["code"].str() == "unknown-function");
    }

    SECTION("iw5 has neither")
    {
        auto ed = editor{ "iw5" };

        REQUIRE_FALSE(ed.open("main.gsc", text)["diagnostics"].items().empty());
    }

    SECTION("an editor that can repaint is told to when the settings change")
    {
        auto server = lsp::server{};

        server.handle(json::object{ { "id", 1 }, { "method", "initialize" }, { "params", json::object{ { "capabilities", json::object{ { "workspace", json::object{ { "semanticTokens", json::object{ { "refreshSupport", true } } } } } } } } } });
        server.handle(json::object{ { "method", "textDocument/didOpen" }, { "params", json::object{ { "textDocument", json::object{ { "uri", "file:///ws/main.gsc" }, { "text", "main()\n{\n}\n" } } } } } });

        auto const out = server.handle(json::object{ { "method", "workspace/didChangeConfiguration" }, { "params", json::object{ { "settings", json::object{ { "gsc", json::object{ { "game", "iw6" } } } } } } } });

        REQUIRE(out.size() == 2);
        REQUIRE(out[1]["method"].str() == "workspace/semanticTokens/refresh");

        // and its answer to that is not taken for a request
        REQUIRE(server.handle(json::object{ { "id", "gsc-lsp/repaint" }, { "result", nullptr } }).empty());
    }

    SECTION("a change of settings reads the open documents again")
    {
        auto ed = editor{ "iw5" };

        ed.open("main.gsc", text);

        auto const out = ed.notify("workspace/didChangeConfiguration", json::object{ { "settings", json::object{ { "gsc", json::object{ { "game", "t7" } } } } } });

        REQUIRE(out.size() == 1);
        REQUIRE(out[0]["params"]["diagnostics"].items().empty());
    }
}

} // namespace xsk::test
