#!/usr/bin/env python3
# Copyright 2026 xensik. All rights reserved.
#
# Use of this source code is governed by a GNU GPLv3 license
# that can be found in the LICENSE file.

"""The builtin database: what each engine's native functions take, give back and do.

Every source of facts about an engine is a layer, meta/<engine>/sources/<id>.json.
Merging the layers gives meta/<engine>/builtins.json, each field taken from the
source trusted most for it, and generating turns every merged file into the C++
tables under src/gsc/meta/engine/. See meta/README.md for the format.

    scripts/meta.py merge [engine ...]   the layers into builtins.json, every engine when none is named
    scripts/meta.py gen                  every builtins.json into C++
    scripts/meta.py build [engine ...]   merge, then gen
    scripts/meta.py check                the layers are well formed, the sources agree, and the outputs are current
    scripts/meta.py selftest             merges a fixture and checks what comes out
"""

import json
import pathlib
import re
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

# the spellings of a type, and the name of its bit in meta::value_type
TYPES = {
    "void": "none",
    "undefined": "undefined",
    "bool": "boolean",
    "int": "integer",
    "float": "floating",
    "string": "string",
    "istring": "istring",
    "hash": "hash",
    "vector": "vector",
    "array": "array",
    "struct": "structure",
    "entity": "entity",
    "function": "function",
    "animation": "animation",
    "animtree": "animtree",
    "any": "any",
}

# who is trusted for what, best first
KINDS = ("manual", "native", "docs", "callsite")
SIGNATURE = ("manual", "native", "docs", "callsite")  # method, dev, sides, the params, their types, returns
TEXT = ("manual", "docs", "native", "callsite")  # the params' names and docs, doc, example, 'on'
CHECKED = {"manual", "native"}  # the sources whose counts a call is checked against

ENTRY_KEYS = {"name", "method", "dev", "server", "client", "on", "params", "variadic", "returns", "doc", "example"}
PARAM_KEYS = {"name", "type", "kind", "doc", "optional"}
IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


class Problems:
    """What is wrong or worth a look, said once at the end."""

    def __init__(self):
        self.errors = []
        self.notes = []

    def error(self, where, what):
        self.errors.append(f"{where}: {what}")

    def note(self, where, what):
        self.notes.append(f"{where}: {what}")


def engines(meta):
    return [entry["id"] for entry in json.loads((meta / "engines.json").read_text())["engines"]]


def check_type(spelling, where, problems):
    for part in spelling.split("|"):
        if part not in TYPES:
            problems.error(where, f"unknown type '{part}'")


def load_layers(meta, engine, problems):
    """The sources of an engine, best kind first."""
    layers = []

    for path in sorted((meta / engine / "sources").glob("*.json")):
        where = path.relative_to(meta.parent)
        layer = json.loads(path.read_text(encoding="utf-8"))
        source = layer.get("source", {})

        if source.get("kind") not in KINDS:
            problems.error(where, f"source kind must be one of {', '.join(KINDS)}")
            continue

        if not source.get("id"):
            problems.error(where, "source has no id")
            continue

        defaults = layer.get("defaults", {})
        seen = set()
        valid = []

        for entry in layer.get("builtins", []):
            entry = {**defaults, **entry}
            name = entry.get("name", "")

            if not IDENT.match(name) or "method" not in entry:
                problems.error(where, f"'{name}' needs a name that is an identifier and a 'method' flag")
                continue

            if unknown := set(entry) - ENTRY_KEYS:
                problems.error(where, f"'{name}' has unknown keys {sorted(unknown)}")

            key = (name.lower(), entry["method"])

            if key in seen:
                problems.error(where, f"'{name}' is listed twice")

            seen.add(key)

            if "returns" in entry:
                check_type(entry["returns"], f"{where} '{name}'", problems)

            for index, param in enumerate(entry.get("params", [])):
                if unknown := set(param) - PARAM_KEYS:
                    problems.error(where, f"'{name}' param {index} has unknown keys {sorted(unknown)}")

                if "type" in param:
                    check_type(param["type"], f"{where} '{name}' param {index}", problems)

            entry["name"] = name.lower()
            valid.append(entry)

        layers.append((source, valid))

    layers.sort(key=lambda layer: KINDS.index(layer[0]["kind"]))
    return layers


def required_of(params):
    """How many params come before the first optional one."""
    for index, param in enumerate(params):
        if param.get("optional"):
            return index

    return len(params)


def merge_entry(name, method, found, problems, where):
    """One builtin out of what every source says about it; 'found' is (source, entry) pairs."""

    def pick(field, order):
        for kind in order:
            for source, entry in found:
                if source["kind"] == kind and field in entry:
                    return entry[field]

        return None

    out = {"name": name, "method": method}
    out["dev"] = bool(pick("dev", SIGNATURE))
    out["server"] = pick("server", SIGNATURE) is not False
    out["client"] = bool(pick("client", SIGNATURE))
    out["on"] = pick("on", TEXT) or ""

    # the count of params comes from the best source for signatures that has any
    shapes = [(source, entry["params"]) for kind in SIGNATURE for source, entry in found if source["kind"] == kind and "params" in entry]
    params = []
    checked = False

    if shapes:
        best_source, best = shapes[0]
        checked = best_source["kind"] in CHECKED

        for source, other in shapes[1:]:
            if len(other) != len(best) or required_of(other) != required_of(best):
                problems.note(where, f"'{name}': {best_source['id']} says {required_of(best)}..{len(best)} params, {source['id']} {required_of(other)}..{len(other)}")

        # names and docs from the best source for text that agrees on the count
        texts = [(source, entry["params"]) for kind in TEXT for source, entry in found if source["kind"] == kind and len(entry.get("params", [])) == len(best)]

        for index, param in enumerate(best):
            merged = {"name": "", "type": "", "kind": "", "doc": "", "optional": bool(param.get("optional"))}

            for field in ("name", "kind", "doc"):
                merged[field] = next((p[index][field] for _, p in texts if p[index].get(field)), "")

            merged["type"] = next((p[index]["type"] for _, p in shapes if len(p) == len(best) and p[index].get("type")), "")
            params.append(merged)

    out["params"] = params
    out["variadic"] = bool(pick("variadic", SIGNATURE))
    out["checked"] = checked
    out["returns"] = pick("returns", SIGNATURE) or ""
    out["doc"] = pick("doc", TEXT) or ""
    out["example"] = pick("example", TEXT) or ""
    out["sources"] = sorted({source["id"] for source, _ in found})
    return out


def merge(meta, engine, problems):
    layers = load_layers(meta, engine, problems)

    if not layers:
        return None

    entries = {}

    for source, builtins in layers:
        for entry in builtins:
            entries.setdefault((entry["name"], entry["method"]), []).append((source, entry))

    where = f"meta/{engine}"
    builtins = [merge_entry(name, method, found, problems, where) for (name, method), found in sorted(entries.items())]
    return {"engine": engine, "builtins": builtins}


def dump(data):
    return json.dumps(data, indent=2, ensure_ascii=False) + "\n"


def cstr(text):
    """A C++ string literal: non-ASCII as octal escapes, which no compiler reads twice."""
    out = []

    for byte in text.encode("utf-8"):
        char = chr(byte)

        if char == "\\":
            out.append("\\\\")
        elif char == '"':
            out.append('\\"')
        elif char == "\n":
            out.append("\\n")
        elif char == "\t":
            out.append("\\t")
        elif char == "\r":
            continue
        elif 0x20 <= byte < 0x7F:
            out.append(char)
        else:
            out.append(f"\\{byte:03o}")

    return '"' + "".join(out) + '"'


def ctype(spelling):
    if not spelling:
        return "value_type::unknown"

    return " | ".join(f"value_type::{TYPES[part]}" for part in spelling.split("|"))


HEADER = """// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.
"""


def gen_table(data):
    engine = data["engine"]
    lines = [HEADER, f"// Generated by scripts/meta.py from meta/{engine}/builtins.json: change the sources there, then build.", "", '#include "xsk/stdinc.hpp"', '#include "xsk/gsc/meta/engines.hpp"', "", "namespace xsk::gsc::meta", "{", "", "namespace", "{", ""]
    rows = []

    for index, entry in enumerate(data["builtins"]):
        params = "{}"

        if entry["params"]:
            lines.append(f"constexpr param params_{index}[] = {{")

            for param in entry["params"]:
                lines.append(f"    {{ {cstr(param['name'])}, {ctype(param['type'])}, {cstr(param['kind'])}, {cstr(param['doc'])} }},")

            lines.append("};")
            lines.append("")
            params = f"params_{index}"

        required = required_of(entry["params"])
        rows.append(
            f"    {{ .name = {cstr(entry['name'])}, .method = {str(entry['method']).lower()}, .dev = {str(entry['dev']).lower()}, "
            f".server = {str(entry['server']).lower()}, .client = {str(entry['client']).lower()}, .on = {cstr(entry['on'])}, "
            f".params = {params}, .required = {required}, .variadic = {str(entry['variadic']).lower()}, .checked = {str(entry['checked']).lower()}, "
            f".returns = {ctype(entry['returns'])}, .doc = {cstr(entry['doc'])}, .example = {cstr(entry['example'])}, .sources = {cstr(','.join(entry['sources']))} }},"
        )

    lines.append("constexpr builtin table[] = {")
    lines.extend(rows)
    lines.extend(["};", "", "} // namespace", "", f"auto {engine}() -> library const&", "{", f"    static constexpr auto lib = library{{ {cstr(engine)}, table }};", "", "    return lib;", "}", "", "} // namespace xsk::gsc::meta", ""])
    return "\n".join(lines)


def gen_engines(names):
    lines = [HEADER, "// Generated by scripts/meta.py: an engine is here once meta/<engine>/builtins.json is.", "", "#pragma once", "", '#include "xsk/stdinc.hpp"', '#include "xsk/gsc/meta/library.hpp"', "", "namespace xsk::gsc::meta", "{", ""]
    lines.extend(f"auto {name}() -> library const&;" for name in names)
    lines.extend(["" if names else "// none yet", "} // namespace xsk::gsc::meta", ""])
    return "\n".join(line for line in lines)


def gen_catalog(names):
    lines = [HEADER, "// Generated by scripts/meta.py.", "", '#include "xsk/stdinc.hpp"', '#include "xsk/gsc/catalog/library.hpp"', '#include "xsk/gsc/meta/engines.hpp"', "", "namespace xsk::gsc::catalog", "{", ""]
    lines.append(f"auto library_of({'' if names else '[[maybe_unused]] '}std::string_view engine) -> meta::library const*")
    lines.append("{")

    for name in names:
        lines.append(f'    if (engine == "{name}")')
        lines.append(f"        return &meta::{name}();")
        lines.append("")

    lines.extend(["    return nullptr;", "}", "", "} // namespace xsk::gsc::catalog", ""])
    return "\n".join(lines)


def outputs(meta, root):
    """Every generated file, by path, from the merged files as they are."""
    files = {}
    names = []

    for engine in engines(meta):
        path = meta / engine / "builtins.json"

        if path.exists():
            names.append(engine)
            files[root / "src" / "gsc" / "meta" / "engine" / f"{engine}.cpp"] = gen_table(json.loads(path.read_text(encoding="utf-8")))

    files[root / "include" / "xsk" / "gsc" / "meta" / "engines.hpp"] = gen_engines(names)
    files[root / "src" / "gsc" / "catalog" / "library.cpp"] = gen_catalog(names)
    return files


def engine_table_names(root, engine):
    """The names the repository's own engine tables give, when it has tables for the engine."""
    names = set()

    for path in (root / "src" / "gsc" / "engine").glob(f"{engine}*_[fm][ue][nt]*.cpp"):
        names.update(re.findall(r'\{\s*0x[0-9A-Fa-f]+\s*,\s*"([^"]+)"\s*\}', path.read_text(encoding="utf-8", errors="replace")))

    return names


def run(argv, meta=ROOT / "meta", root=ROOT, quiet=False):
    command = argv[0] if argv else "help"
    named = argv[1:] or engines(meta)
    problems = Problems()

    if command in ("merge", "build"):
        for engine in named:
            if (data := merge(meta, engine, problems)) is not None:
                (meta / engine / "builtins.json").write_text(dump(data), encoding="utf-8")
                if not quiet:
                    print(f"merged {engine}: {len(data['builtins'])} builtins")

    if command in ("gen", "build") and not problems.errors:
        for path, text in outputs(meta, root).items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")

        if not quiet:
            print("generated the C++ tables")

    if command == "check":
        for engine in engines(meta):
            merged = meta / engine / "builtins.json"
            data = merge(meta, engine, problems)

            if data is None:
                continue

            if not merged.exists() or json.loads(merged.read_text(encoding="utf-8")) != data:
                problems.error(f"meta/{engine}", "builtins.json is not what the sources merge to: run scripts/meta.py build")

            # a name the engine's own tables lack is a typo or the wrong engine
            if known := engine_table_names(root, engine):
                for entry in data["builtins"]:
                    if entry["name"] not in known:
                        problems.note(f"meta/{engine}", f"'{entry['name']}' is not in the engine tables")

        for path, text in outputs(meta, root).items():
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                problems.error(str(path.relative_to(root)), "is not what the database generates: run scripts/meta.py gen")

    if command == "selftest":
        return selftest()

    if command not in ("merge", "gen", "build", "check", "selftest"):
        print(__doc__)
        return 2

    for line in [] if quiet else problems.notes:
        print(f"note: {line}")

    for line in [] if quiet else problems.errors:
        print(f"error: {line}", file=sys.stderr)

    return 1 if problems.errors else 0


def selftest():
    """The engine's code knows the counts and types, the docs the names: the merge takes each from the one it trusts."""
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        meta = root / "meta"
        (meta / "x" / "sources").mkdir(parents=True)
        (meta / "engines.json").write_text(json.dumps({"engines": [{"id": "x", "title": "X", "year": 2000, "client": False}]}))
        (meta / "x" / "sources" / "code.json").write_text(json.dumps({
            "source": {"id": "x-code", "kind": "native"},
            "defaults": {"method": True},
            "builtins": [{"name": "SetModel", "params": [{"type": "string"}, {"type": "int|float", "optional": True}], "returns": "void"}],
        }))
        (meta / "x" / "sources" / "docs.json").write_text(json.dumps({
            "source": {"id": "x-docs", "kind": "docs"},
            "builtins": [
                {"name": "setmodel", "method": True, "on": "entity", "doc": "Sets the model.", "params": [{"name": "model", "doc": "a model name", "type": "hash"}, {"name": "time"}]},
                {"name": "getent", "method": False, "params": [{"name": "value"}, {"name": "key"}], "returns": "entity"},
            ],
        }))

        assert run(["build"], meta, root, quiet=True) == 0
        data = json.loads((meta / "x" / "builtins.json").read_text())
        getent, setmodel = data["builtins"]

        assert setmodel["name"] == "setmodel" and setmodel["method"] and setmodel["checked"]
        assert [p["name"] for p in setmodel["params"]] == ["model", "time"]
        assert [p["type"] for p in setmodel["params"]] == ["string", "int|float"], "types come from the engine's code over the docs"
        assert setmodel["params"][0]["doc"] == "a model name" and setmodel["params"][1]["optional"]
        assert setmodel["on"] == "entity" and setmodel["doc"] == "Sets the model." and setmodel["sources"] == ["x-code", "x-docs"]
        assert not getent["checked"] and getent["returns"] == "entity", "counts from the docs alone are not checked against"

        table = (root / "src" / "gsc" / "meta" / "engine" / "x.cpp").read_text()
        assert '.name = "setmodel", .method = true' in table and ".required = 1" in table and "value_type::integer | value_type::floating" in table
        assert 'return &meta::x();' in (root / "src" / "gsc" / "catalog" / "library.cpp").read_text()
        assert run(["check"], meta, root, quiet=True) == 0

        (meta / "x" / "sources" / "bad.json").write_text(json.dumps({"source": {"id": "bad", "kind": "docs"}, "builtins": [{"name": "f", "method": False, "returns": "number"}]}))
        assert run(["check"], meta, root, quiet=True) == 1, "an unknown type is an error"

    print("selftest: ok")
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
