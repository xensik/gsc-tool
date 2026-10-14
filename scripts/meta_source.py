#!/usr/bin/env python3
# Copyright 2026 xensik. All rights reserved.
#
# Use of this source code is governed by a GNU GPLv3 license
# that can be found in the LICENSE file.

"""Reads the builtins of an Infinity Ward engine out of its C source, a decompilation,
into a 'native' layer of the builtin database (meta/README.md).

    scripts/meta_source.py <source> <path to the source tree>
    scripts/meta_source.py <source> <export.json>     for a source read out of IDA by scripts/meta_ida.py

<source> names an entry of SOURCES: which engine it is, which files make the build
and with what defines, and which tables list the builtins, in the order the engine
looks a name up. The layer goes to meta/<engine>/sources/<source>.json.

The source is read, never built or run. For each builtin the table points at:

- each Scr_Get*(n) is parameter n, typed by what that getter takes;
- a read under a test of Scr_GetNumParam() is an optional parameter;
- a read at an index the code computes, in a loop or a helper given a range, makes it variadic;
- a Scr_Error under a test of Scr_GetNumParam() bounds the count;
- Scr_Add* is what it gives back, Scr_MakeArray an array;
- a "USAGE: ..." string names the parameters;
- a call to a function of the source is followed, with literal arguments put in place of its parameters.
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

SOURCES = {
    "cod2rev": {
        "engine": "iw2",
        "id": "iw2-cod2rev",
        "note": "voron00/CoD2rev_Server, a decompilation of the Call of Duty 2 dedicated server",
        # every source file but a mod's extension built into the same tree
        "files": {"glob": "src", "exclude": ["libcod"]},
        "defines": [],
        "known": ["LIBCOD"],
        # (file, table) in the order Scr_GetFunction looks; methods with what they are called on, as Scr_GetMethod
        "functions": [("g_scr_main_mp.cpp", "functions")],
        "methods": [
            ("g_client_script_cmd_mp.cpp", "player_methods", "player"),
            ("g_scr_mover_mp.cpp", "scriptent_methods", "entity"),
            ("g_scr_main_mp.cpp", "methods", "entity"),
            ("g_hudelem_mp.cpp", "g_he_methods", "hudelem"),
        ],
    },
    "iw1-mp": {
        "engine": "iw1",
        "id": "iw1-mp",
        "note": "the multiplayer game module of Call of Duty (gamex86.dll), its VM pointers named from uo-linux by scripts/meta_ida.py's name_by_votes",
        "files": {"ida": True},
        "defines": [],
        "known": [],
        # the module has no names: these are its lookups, the way Scr_GetMethod at 0x20038930 calls them
        "functions": [("sub_20038830",)],
        "methods": [
            ("sub_20069E10", "ai"),
            ("sub_20074750", "sentient"),
            ("sub_20016B40", "player"),
            ("sub_2003A080", "entity"),
            ("sub_2003FC30", "vehicle"),
            ("sub_2001A780", "hudelem"),
            ("sub_200388C0", "entity"),
        ],
    },
    "uo-linux": {
        "engine": "uo",
        "id": "uo-linux",
        "note": "the multiplayer game module of Call of Duty: United Offensive for Linux (game.mp.uo.i386.so), its exported names, exported by scripts/meta_ida.py",
        "files": {"ida": True},
        "defines": [],
        "known": [],
        "functions": [("Scr_GetFunction",)],
        "methods": [
            ("Player_GetMethod", "player"),
            ("ScriptEnt_GetMethod", "entity"),
            ("ScriptVehicle_GetMethod", "vehicle"),
            ("HudElem_GetMethod", "hudelem"),
            # the builtin methods, a function the module does not export by name
            ("sub_6B5BA", "entity"),
        ],
    },
    "iw6-ds": {
        "engine": "iw6",
        "id": "iw6-ds",
        "note": "the IDA database of the Call of Duty: Ghosts dedicated server (iw6_ds.exe), exported by scripts/meta_ida.py",
        # the export holds the tables and the code; the ids are named by the engine's own tables here
        "files": {"ida": True},
        # a dedicated server: what only a client does is left as natives that ignore their arguments
        "stripped": True,
        "names": {"functions": "src/gsc/engine/iw6_pc_func.cpp", "methods": "src/gsc/engine/iw6_pc_meth.cpp"},
        "defines": [],
        "known": [],
        "functions": [("Common_GetFunction",), ("Objectives_GetFunction",), ("Sentient_GetFunction",), ("Scr_GetFunction",)],
        "methods": [
            ("Common_GetMethod", "entity"),
            ("Player_GetMethod", "player"),
            ("PlayerCommon_GetMethod", "player"),
            ("ScriptEnt_GetMethod", "entity"),
            ("VehicleScript_GetMethod", "vehicle"),
            ("Helicopter_GetMethod", "vehicle"),
            ("HudElem_GetMethod", "hudelem"),
            ("Sentient_GetMethod", "sentient"),
            ("Scr_GetMethod", "entity"),
        ],
    },
    "mw2-decomp": {
        "engine": "iw4",
        "id": "iw4-mw2-decomp",
        "note": "mw2-decomp, a reconstruction of Call of Duty: Modern Warfare 2 multiplayer (iw4mp.exe)",
        "files": {"glob": "src", "exclude": ["test_mp"]},
        "defines": [],
        "known": ["IW4_DEDICATED"],
        "functions": [
            ("g_scr_main.cpp", "functions"),
            ("g_scr_objectives_mp.cpp", "kObjectiveFunctions"),
            ("g_scr_main_mp.cpp", "functions"),
        ],
        "methods": [
            ("g_scr_main.cpp", "methods", "entity"),
            ("g_client_script_cmd_mp.cpp", "methods", "player"),
            ("g_client_script_cmd.cpp", "kPlayerCommonMethodTable", "player"),
            ("g_scr_mover.cpp", "methods", "entity"),
            ("vehicle_script.cpp", "s_methods", "vehicle"),
            ("vehicle_helicopter_mp.cpp", "s_methods", "vehicle"),
            ("g_hudelem.cpp", "methods", "hudelem"),
            ("g_scr_main_mp.cpp", "methods", "entity"),
        ],
    },
    "kisak-sp": {
        "engine": "iw3",
        "id": "iw3-kisak-sp",
        "note": "KisakCOD, a decompilation of Call of Duty 4, the single player build",
        "files": {"cmake": ["scripts/common_files.cmake", "scripts/sp/sp_files.cmake"]},
        "defines": ["KISAK_SP"],
        "known": ["KISAK_SP", "KISAK_MP", "KISAK_DEDI", "KISAK_DEDICATED"],
        "functions": [("sentient_script_cmd.cpp", "sentfunctions"), ("g_scr_main.cpp", "functions")],
        "methods": [
            ("g_scr_main.cpp", "methods", "ai"),
            ("sentient_script_cmd.cpp", "methods_4", "sentient"),
            ("g_client_script_cmd.cpp", "methods_0", "player"),
            ("g_scr_mover.cpp", "methods_1", "entity"),
            ("g_scr_vehicle.cpp", "s_methods", "vehicle"),
            ("g_hudelem.cpp", "methods_0", "hudelem"),
            ("g_scr_main.cpp", "methods_2", "entity"),
        ],
    },
    "kisak-mp": {
        "engine": "iw3",
        "id": "iw3-kisak-mp",
        "note": "KisakCOD, a decompilation of Call of Duty 4, the multiplayer build",
        "files": {"cmake": ["scripts/common_files.cmake", "scripts/mp/mp_files.cmake"]},
        "defines": ["KISAK_MP"],
        "known": ["KISAK_SP", "KISAK_MP", "KISAK_DEDI", "KISAK_DEDICATED"],
        "functions": [("g_scr_main_mp.cpp", "functions")],
        "methods": [
            ("g_client_script_cmd_mp.cpp", "methods", "player"),
            ("g_scr_mover.cpp", "methods_1", "entity"),
            ("g_hudelem.cpp", "methods_0", "hudelem"),
            ("g_scr_helicopter.cpp", "s_methods", "vehicle"),
            ("g_scr_main_mp.cpp", "methods_2", "entity"),
        ],
    },
}

# a getter that only looks at what a value is, before a getter that takes it
PROBES = {"Scr_GetType", "Scr_GetPointerType", "Scr_GetTypeName"}

# what a probe compared with a constant says the parameter can be
VAR_TYPES = {
    "VAR_UNDEFINED": "undefined",
    "VAR_INTEGER": "int",
    "VAR_FLOAT": "float",
    "VAR_STRING": "string",
    "VAR_ISTRING": "istring",
    "VAR_VECTOR": "vector",
    "VAR_ENTITY": "entity",
    "VAR_FUNCTION": "function",
    "VAR_ANIMATION": "animation",
    "VAR_ARRAY": "array",
    "VAR_OBJECT": "struct",
}

GETTERS = {
    "Scr_GetInt": "int",
    "Scr_GetBool": "bool",
    "Scr_GetFloat": "float",  # an int is taken and cast
    "Scr_GetString": "string",  # an int, a float or a vector is cast
    "Scr_GetConstString": "string",
    "Scr_GetConstLowercaseString": "string",
    "Scr_GetDebugString": "string",
    "Scr_GetConstStringIncludeNull": "string|undefined",
    "Scr_GetIString": "istring",
    "Scr_GetConstIString": "istring",
    "Scr_GetVector": "vector",
    "Scr_GetEntity": "entity",
    "Scr_GetEntityRef": "entity",
    "Scr_GetHudElem": "entity",
    "Scr_GetObject": "struct|array|entity",
    "Scr_GetFunc": "function",
    "Scr_GetAnim": "animation",
    "Scr_GetAnimTree": "animtree",
    "Scr_GetType": "any",
    "Scr_GetPointerType": "struct|array|entity",
    "Scr_GetTypeName": "any",
}

RETURNS = {
    "Scr_AddInt": "int",
    "Scr_AddBool": "bool",
    "Scr_AddFloat": "float",
    "Scr_AddString": "string",
    "Scr_AddConstString": "string",
    "Scr_AddIString": "istring",
    "Scr_AddVector": "vector",
    "Scr_AddEntity": "entity",
    "Scr_AddHudElem": "entity",
    "Scr_AddUndefined": "undefined",
    "Scr_AddObject": "struct",
    "Scr_AddStruct": "struct",
    "Scr_AddAnim": "animation",
    "Scr_MakeArray": "array",
}

# what the VM does with every argument from one on, known by name where only the engine has its code
READS_THE_REST = {"Scr_ConstructMessageString"}

TYPE_ORDER = ["void", "undefined", "bool", "int", "float", "string", "istring", "hash", "vector", "array", "struct", "entity", "function", "animation", "animtree", "any"]

NUM = "Scr_GetNumParam()"

# set from the source's "stripped" for the run
STRIPPED = False
MAX_DEPTH = 4


def condition(kind, cond, defines, known):
    """What a preprocessor test comes to for a build: True, False, or None when it
    names something the build does not say, and both branches are kept."""
    cond = cond.strip()

    if kind in ("ifdef", "ifndef"):
        name = cond.split()[0] if cond.split() else ""

        if name not in known:
            return None

        return (name in defines) == (kind == "ifdef")

    expr = re.sub(r"defined\s*\(\s*(\w+)\s*\)|defined\s+(\w+)", lambda m: m.group(0) if (m.group(1) or m.group(2)) not in known else str(int((m.group(1) or m.group(2)) in defines)), cond)
    expr = re.sub(r"\b(\w+)\b", lambda m: m.group(1) if m.group(1).isdigit() else (str(int(m.group(1) in defines)) if m.group(1) in known else m.group(1)), expr)

    if re.search(r"[A-Za-z_]", expr):
        return None

    expr = expr.replace("&&", " and ").replace("||", " or ")
    expr = re.sub(r"!(?!=)", " not ", expr)

    try:
        return bool(eval(expr, {"__builtins__": {}}, {}))
    except Exception:
        return None


def uncomment(text):
    """The text with its comments blanked, lines kept: a '/*' inside a string is no comment."""
    out = []
    i, n = 0, len(text)

    while i < n:
        c = text[i]

        if c in "\"'":
            # a string or a character, escapes and all
            j = i + 1

            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1

            out.append(text[i : j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j == -1 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j == -1 else j + 2
            out.append("\n" * text.count("\n", i, j))
            i = j
        else:
            out.append(c)
            i += 1

    return "".join(out)


def strip(text, defines, known):
    """The text one build compiles: comments out, and the branches of a test it can
    decide that the build does not take."""
    text = uncomment(text)
    out, stack = [], []  # per level: [outer on, a branch was taken, this one on, undecided]

    def on():
        return not stack or stack[-1][2]

    for line in text.split("\n"):
        directive = line.strip()

        if m := re.match(r"#\s*(ifdef|ifndef|if)\b(.*)", directive):
            value = condition(m.group(1), m.group(2), defines, known)
            outer = on()
            stack.append([outer, bool(value), outer and value is not False, value is None])
        elif (m := re.match(r"#\s*elif\b(.*)", directive)) and stack:
            level = stack[-1]
            value = condition("if", m.group(1), defines, known)

            if level[3] or value is None:
                level[2], level[3] = level[0], True
            else:
                level[2] = level[0] and not level[1] and value
                level[1] = level[1] or value
        elif re.match(r"#\s*else\b", directive) and stack:
            level = stack[-1]
            level[2] = level[0] and (level[3] or not level[1])
        elif re.match(r"#\s*endif\b", directive) and stack:
            stack.pop()
        else:
            out.append(line if on() else "")
            continue

        out.append("")

    return "\n".join(out)


def matching(text, at, open_char="{", close_char="}"):
    """The index just past the bracket that closes the one at 'at'."""
    depth = 0

    for i in range(at, len(text)):
        if text[i] in "\"'":
            # a string or a character: jump over it
            quote, i = text[i], i + 1

            while i < len(text) and text[i] != quote:
                i += 2 if text[i] == "\\" else 1

            continue

        if text[i] == open_char:
            depth += 1
        elif text[i] == close_char:
            depth -= 1

            if depth == 0:
                return i + 1

    return len(text)


def thunk(body, name):
    """A body that only calls the function of its own name."""
    return re.fullmatch(rf"\{{\s*(?:return\s+)?(?:\([^()]*\)\s*)?{re.escape(name)}\s*\([^;]*\)\s*;\s*\}}", body.strip()) is not None


def definitions(text):
    """Every function defined at the top of a file: name -> (parameter names, body)."""
    out = {}

    for m in re.finditer(r"^[A-Za-z_][\w\s\*&:<>,]*?\b([A-Za-z_]\w*)\s*\(([^;{}()]*)\)\s*\{", text, flags=re.M):
        name = m.group(1)

        if name in ("if", "for", "while", "switch", "return"):
            continue

        start = m.end() - 1
        params = [re.findall(r"(\w+)\s*(?:\[[^\]]*\])?\s*$", p.strip())[0] if re.findall(r"(\w+)\s*(?:\[[^\]]*\])?\s*$", p.strip()) else "" for p in m.group(2).split(",")]
        body = text[start : matching(text, start)]

        # an exported name can come twice, the export a thunk that calls the code: keep the code
        if name not in out or thunk(out[name][1], name):
            out[name] = (params, body)

    return out


def table(text, name):
    """The entries of a builtin table in one file's text: [(name, function, developer)].
    An entry can cast its function, '(void(*)())f', 'reinterpret_cast<fn>(f)', and run over lines."""
    if m := re.search(rf"\b{name}\s*\[\s*\w*\s*\]\s*=\s*\{{", text):
        body = text[m.end() - 1 : matching(text, m.end() - 1)]
        return [(entry, func, flag in ("qtrue", "1", "true")) for entry, func, flag in re.findall(r'\{\s*"(\w+)"\s*,\s*(?:\(\s*void\s*\([^()]*\)\s*\([^()]*\)\s*\)\s*|\w+_cast\s*<[^<>]*>\s*\(\s*)?&?\s*(\w+)\s*\)?\s*,\s*(\w+)\s*,?\s*\}', body)]

    return None


def literal(arg):
    """An argument as written, without what a decompiler puts around a number: '1u', '(unsigned int)1'."""
    arg = re.sub(r"^\(\s*(?:unsigned\s+|signed\s+|const\s+)*\w+\s*\)\s*", "", arg.strip())
    return re.sub(r"^(\d+)[uUlL]+$", r"\1", arg)


def split_args(text):
    """The arguments of a call, split at the commas of its own depth."""
    args, depth, current = [], 0, ""

    for char in text:
        if char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1

        if char == "," and depth == 0:
            args.append(current.strip())
            current = ""
        else:
            current += char

    if current.strip():
        args.append(current.strip())

    return [literal(arg) for arg in args]


def guarded_spans(body, counters):
    """Where the code runs only for some parameter counts: the statements under a test of
    the count, the else that goes with one, and the rest of a ternary on it."""
    spans = []

    for m in re.finditer(r"\b(if|while|switch|for)\s*\(", body):
        cond_end = matching(body, m.end() - 1, "(", ")")
        cond = body[m.end() : cond_end - 1]

        if not any(c in cond for c in counters):
            continue

        # a loop up to the count reads at an index it computes: variadic, said where the read is
        start = cond_end
        rest = body[start:].lstrip()
        start += len(body[start:]) - len(rest)
        end = matching(body, start) if rest.startswith("{") else body.find(";", start) + 1
        spans.append((cond_end, end, cond))

        # 'if ( count == 0 ) { ...; return; }': what follows runs only for the counts that did not leave
        if m.group(1) == "if" and re.search(r"\b(return|goto)\b[^;]*;\s*\}?\s*$", body[start:end]) and not re.match(r"\s*else\b", body[end:]):
            spans.append((end, len(body), "after"))

        # the else that goes with it
        tail = body[end:]

        if e := re.match(r"\s*else\b\s*", tail):
            at = end + e.end()

            if body[at:].startswith("{"):
                spans.append((at, matching(body, at), "else"))
            else:
                spans.append((at, body.find(";", at) + 1, "else"))

    for m in re.finditer(r"\?", body):
        line_start = body.rfind(";", 0, m.start()) + 1
        if any(c in body[line_start : m.start()] for c in counters):
            spans.append((m.start(), body.find(";", m.start()) + 1, "?"))

    return spans


def statement(body, at):
    """(start, end) of the statement that starts at or after 'at': a block, an if with
    its else, or one up to its ';'."""
    rest = body[at:]
    start = at + len(rest) - len(rest.lstrip())

    if body.startswith("{", start):
        return start, matching(body, start)

    if m := re.match(r"(if|while|for|switch)\s*\(", body[start:]):
        cond_end = matching(body, start + m.end() - 1, "(", ")")
        _, end = statement(body, cond_end)

        if m.group(1) == "if" and (e := re.match(r"\s*else\b", body[end:])):
            _, end = statement(body, end + e.end())

        return start, end

    return start, body.find(";", start) + 1


def is_error(text):
    """A branch that raises an error before anything else: 'Scr_Error( ... );', '{ v = va( ... ); Scr_Error( v ); }',
    'Scr_ErrorInternal();' where a retail build stripped the message."""
    # the message can hold a ';' of its own: 'va( "USAGE: f(a, <b>);\n" )'
    # and is made by va, which a module without names calls sub_2004AD70
    return bool(re.match(r'\s*\{?\s*(?:\w+\s*=\s*\w+\s*\((?:"(?:[^"\\]|\\.)*"|[^;"])*\)\s*;\s*)?(?:return\s+)?Scr_(?:Error|ParamError|ErrorInternal)\s*\(', text))


def tryable(cond, counters):
    """A test of the count as a Python test of n, None when it tests anything else."""
    expr = cond

    # a whole word, so 'v1' is not found in 'v10'; the count itself is a call, not a word
    for counter in sorted(counters, key=len, reverse=True):
        stands = counters[counter] if isinstance(counters, dict) else "n"
        pattern = re.escape(counter) if counter == NUM else rf"\b{re.escape(counter)}\b"
        expr = re.sub(pattern, f" ({stands}) ", expr)

    if not re.search(r"\bn\b", expr) or not re.fullmatch(r"[\sn\d<>=!&|()+\-uU]*", expr):
        return None

    expr = re.sub(r"(\d+)[uU]", r"\1", expr).replace("&&", " and ").replace("||", " or ")

    # the count is unsigned: 'n - 2 > 1' holds for 0 and 1 too
    while re.search(r"\(\s*n\s*\)", expr):
        expr = re.sub(r"\(\s*n\s*\)", "n", expr)

    expr = re.sub(r"\bn\s*-\s*(\d+)", r"((n - \1) % 4294967296)", expr)
    expr = re.sub(r"!(?!=)", " not ", expr)

    try:
        eval(expr, {"__builtins__": {}}, {"n": 0})
    except Exception:
        return None

    return expr


def split_top(text, op):
    """A test split at an '&&' or '||' outside any parentheses."""
    parts, depth, current, i = [], 0, "", 0

    while i < len(text):
        c = text[i]
        depth += c == "("
        depth -= c == ")"

        if depth == 0 and text.startswith(op, i):
            parts.append(current.strip())
            current, i = "", i + len(op)
            continue

        current += c
        i += 1

    parts.append(current.strip())
    return [p for p in parts if p]


def ifs(body):
    """Every if of a body: (test, (start, end) of what it runs, (start, end) of its else or None)."""
    out = []

    for m in re.finditer(r"\bif\s*\(", body):
        cond_end = matching(body, m.end() - 1, "(", ")")
        then = statement(body, cond_end)
        other = None

        if e := re.match(r"\s*else\b", body[then[1] :]):
            other = statement(body, then[1] + e.end())

        out.append((body[m.end() : cond_end - 1], then, other))

    return out


def count_bounds(body, counters):
    """The counts a builtin lets through: every error the code raises is tried for 0 to
    16 arguments, under the tests of the count that lead to it, the ones around it
    included: 'if ( n != 2 ) error', 'if ( n > 1 ) ... else error', an 'else if'
    chain that ends in one, a test inside another's block; and a switch on the count
    whose default is one. (fewest, most), or Nones for what no test bounds."""
    allowed = set(range(17))
    tests = ifs(body)
    paths = []

    # 'if ( n < 8 ) goto LABEL_20;' where the label raises the error
    def raises(text):
        if m := re.match(r"\s*\{?\s*goto\s+(\w+)\s*;", text):
            label = re.search(rf"\b{m.group(1)}\s*:(?!:)", body)
            return label is not None and is_error(body[label.end() :])

        return is_error(text)

    for cond, then, other in tests:
        for branch, holds in ((then, True), (other, False)):
            if branch is None or not raises(body[branch[0] : branch[1]]):
                continue

            # An error is about the count when its own test is; one under a test of
            # anything else ('if ( !ent ) error') says nothing of it, wherever it sits.
            # A test that is partly about the count says what that part says, when
            # that part alone decides: 'if ( n == 1 && x ) ... else error' errs for
            # every n but 1, 'if ( n < 2 || x ) error' for every n below 2.
            own = cond

            if tryable(own, counters) is None:
                joint = "&&" if not holds else "||"
                every = split_top(own, joint)
                parts = [p for p in every if tryable(p, counters) is not None]

                if not parts or len(every) < 2:
                    continue

                own = f" {joint} ".join(f"({p})" for p in parts)

            # this test, and every test around it, the way the error sits in each
            path = [(own, holds)]

            for outer, outer_then, outer_else in tests:
                if outer_then[0] <= branch[0] < outer_then[1] and (outer, outer_then) != (cond, then):
                    path.append((outer, True))
                elif outer_else is not None and outer_else[0] <= branch[0] < outer_else[1] and outer_else != branch:
                    path.append((outer, False))

            # a test around it of anything but the count is taken to hold
            tried = [(tryable(c, counters), h) for c, h in path]
            paths.append([(e, h) for e, h in tried if e is not None])

    # an error at the top of the function is reached when every test before it that
    # returns or jumps away was false: 'if ( n == 1 ) goto x; if ( n == 2 ) { ...; return; } error'
    at, passed = 1, []

    while at < len(body) - 1:
        start, end = statement(body, at)

        if end <= start:
            break

        text = body[start:end]

        if m := re.match(r"if\s*\(", text):
            cond = body[start + m.end() : matching(body, start + m.end() - 1, "(", ")") - 1]
            leaves = re.search(r"\b(return|goto)\b[^;]*;\s*\}?\s*$", text) and not re.search(r"\belse\b", text)

            if leaves and (expr := tryable(cond, counters)) is not None:
                passed.append((expr, False))
        elif passed and is_error(text):
            paths.append(list(passed))

        at = end

    def test(expr, n):
        return eval(expr, {"__builtins__": {}}, {"n": n})

    for path in paths:
        allowed = {n for n in allowed if not all(test(e, n) == h for e, h in path)}

    # 'switch ( n ) { case 2: ... case 5: ...; default: error }': the cases are the counts
    for m in re.finditer(r"\bswitch\s*\(", body):
        cond_end = matching(body, m.end() - 1, "(", ")")

        if tryable(body[m.end() : cond_end - 1], counters) is None:
            continue

        start, end = statement(body, cond_end)
        block = body[start:end]
        cases = [int(v) for v in re.findall(r"\bcase\s+(\d+)[uU]?\s*:", block)]
        default = re.search(r"\bdefault\s*:", block)

        if cases and default and is_error(block[default.end() :]):
            allowed &= set(cases)

    if allowed == set(range(17)) or not allowed:
        return None, None

    return min(allowed), (max(allowed) if 16 not in allowed else None)


class Reads:
    """What a builtin's code does with its arguments."""

    def __init__(self):
        self.types = {}  # index -> set of types
        self.probed = {}  # index -> set of types a probe was compared with
        self.optional = set()  # indices read only for some counts
        self.required = set()  # indices read whatever the count
        self.variadic = set()  # types read at computed indices
        self.returns = set()
        self.fewest = None
        self.most = None
        self.usage = None
        self.player = False
        self.stub = False  # the source has no code for it


class Functions:
    """Every function a build defines, found from where it is called: a decompilation
    reuses a static name across files, so the caller's own file comes first."""

    def __init__(self):
        self.by_file = {}
        self.everywhere = {}

    def add(self, file, name, params, body):
        self.by_file.setdefault(file, {}).setdefault(name, (params, body, file))
        self.everywhere.setdefault(name, (params, body, file))

    def find(self, name, file):
        return self.by_file.get(file, {}).get(name) or self.everywhere.get(name)


def analyze(name, file, defs, reads, depth=0, bind=None, guarded=False, seen=None):
    """Walks a function's body, and the functions of the source it calls."""
    seen = seen or set()
    found = defs.find(name, file)

    if found is None or depth > MAX_DEPTH or (name, tuple(sorted((bind or {}).items()))) in seen:
        return

    seen.add((name, tuple(sorted((bind or {}).items()))))
    params, body, file = found

    # a table can point straight at what the VM pushes: 'spawnstruct' is Scr_AddStruct
    if depth == 0 and name in RETURNS:
        reads.returns.add(RETURNS[name])
    bind = bind or {}
    # the count, and what holds it: 'n = Scr_GetNumParam();', 'v1 = Scr_GetNumParam() - 1;'
    counters = {NUM: "n"}

    # and what holds one of those: 'v4 = NumParam - 4;'
    while True:
        known = "|".join(re.escape(c) if c == NUM else rf"\b{re.escape(c)}\b" for c in counters)
        found = {var: f"({counters.get(src, 'n')}) {offset}".strip() for var, src, offset in re.findall(rf"\b(\w+)\s*=\s*({known})\s*((?:[-+]\s*\d+)?)\s*;", body) if var not in counters}

        if not found:
            break

        counters.update(found)
    spans = guarded_spans(body, counters)

    # A read under a test of what another parameter is takes place for some calls only:
    # 'String = Scr_GetString( 1 ); if ( !I_stricmp( String, "weapon" ) ) Scr_GetString( 2 );'.
    # A variable is such a value when what it was last set to before the test is a
    # getter's answer; 'pEnt' set from 'self' and only later from a parameter is not.
    getters = "|".join(g for g in GETTERS if g not in PROBES)
    test_at = {m.end() - 1: body[m.end() : matching(body, m.end() - 1, "(", ")") - 1] for m in re.finditer(r"\bif\s*\(", body)}

    def is_value(var, at):
        last = None

        for m in re.finditer(rf"\b{re.escape(var)}\s*=(?!=)\s*([^;]*);", body[:at]):
            last = m.group(1)

        return last is not None and re.match(rf"(?:\([^()]*\)\s*)?(?:{getters})\s*\(", last.strip()) is not None

    for cond, then, other in ifs(body):
        at = then[0] - 1
        names = set(re.findall(r"\b([A-Za-z_]\w*)\b", cond)) - set(counters)

        if any(is_value(name, at) for name in names):
            spans.append((then[0], then[1], "value"))

            if other is not None:
                spans.append((other[0], other[1], "value"))

    def under(at):
        # 'v = Scr_GetNumParam() >= 3 && Scr_GetInt( 2 );': read only when the test lets it,
        before = body[max(body.rfind(c, 0, at) for c in ";{}") + 1 : at]
        # and 'if ( n != 2 || Scr_GetInt( 1 ) > 0xFF )', the other way round
        short = any(re.search(rf"{re.escape(c)}[^;]*(&&|\|\|)", before) for c in counters)

        return guarded or short or any(start <= at < end for start, end, _ in spans)

    if depth == 0:
        # a function the decompilation left empty, or that only says it is not there, says nothing of what it takes
        # and one whose assembly calls the script VM reads its arguments where this cannot see
        if re.search(r"\b__asm\b[^}]*\bcall\s+Scr_\w+", body) or re.fullmatch(r"\{[\s;]*(return\s*;\s*)?\}", body) or (re.fullmatch(r"\{\s*(Scr_Error|Scr_ErrorInternal|Com_Error)\s*\((?:[^;]|\\.)*\)\s*;\s*\}", body) and not re.search(r"\bScr_Get\w*\s*\(", body)):
            reads.stub = True
            return

        if usage := re.search(r'"USAGE:\s*((?:[^"\\]|\\.)*)"', body):
            reads.usage = usage.group(1)

    # an error on the count bounds the builtin wherever it is raised, in a helper too,
    # as long as nothing about the count chose to call that helper
    if not guarded:
        fewest, most = count_bounds(body, counters)

        if fewest is not None:
            reads.fewest = max(reads.fewest or 0, fewest)

        if most is not None:
            reads.most = most if reads.most is None else min(reads.most, most)

    if re.search(r"\bGetPlayerEntity\s*\(", body):
        reads.player = True

    # what a probe is compared with: Scr_GetType( 1 ) == VAR_ISTRING
    for probe, index, op, constant in re.findall(r"\b(Scr_GetType|Scr_GetPointerType)\s*\(\s*(\w+)\s*\)\s*([!=]=)\s*(VAR_\w+)", body):
        index = bind.get(index, index)

        # 'is it an istring' takes one, 'is it defined' takes undefined; 'is it not an entity' is an error path
        taken = VAR_TYPES.get(constant) if op == "==" else ("undefined" if constant == "VAR_UNDEFINED" else None)

        if re.fullmatch(r"\d+", index) and taken:
            reads.probed.setdefault(int(index), set()).add(taken)

    # 'if ( Scr_GetType( 0 ) != VAR_POINTER ) { Scr_AddInt( 0 ); return; }': what the probe
    # turns away gets an answer, not an error, so the parameter takes anything
    for cond, then, other in ifs(body):
        branch = body[then[0] : then[1]]

        if re.search(r"\b(return|goto)\b[^;]*;\s*\}?\s*$", branch) and not is_error(branch):
            for index in re.findall(r"\bScr_Get(?:Pointer)?Type\s*\(\s*(\w+)\s*\)", cond):
                index = bind.get(index, index)

                if re.fullmatch(r"\d+", index):
                    reads.probed.setdefault(int(index), set()).add("any")

    # the elements an array is filled with are not what comes back
    makes_array = "Scr_MakeArray" in body

    for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", body):
        callee = m.group(1)
        args = split_args(body[m.end() : matching(body, m.end() - 1, "(", ")") - 1])

        # a getter that returns a struct takes where to put it first: 'Scr_GetAnim( &anim, 0, tree )'
        if callee in GETTERS and len(args) > 1 and args[0].startswith("&"):
            args = args[1:]

        if callee in READS_THE_REST:
            reads.variadic.add("any")
        elif callee in GETTERS and args:
            index = bind.get(args[0], args[0])

            if re.fullmatch(r"\d+", index):
                index = int(index)
                taken = "probe" if callee in PROBES else GETTERS[callee]

                # 'Scr_GetType( 0 ) == VAR_POINTER && Scr_GetEntity( 0 )': the getter only runs on
                # what the probe let through, so anything else is taken too
                statement = body[max(body.rfind(c, 0, m.start()) for c in ";{}") + 1 : m.start()]

                if taken != "probe" and re.search(rf"\bScr_Get(Pointer)?Type\s*\(\s*{re.escape(args[0])}\s*\)[^;]*&&", statement):
                    taken = "any"

                reads.types.setdefault(index, set()).add(taken)
                (reads.optional if under(m.start()) else reads.required).add(index)
            else:
                reads.variadic.add(GETTERS[callee])
        elif callee in RETURNS:
            # what is pushed before a notify or a script thread is started goes to them;
            # and what comes back is pushed by the builtin or the helper it hands off to
            consumed = re.search(r"\bScr_(Notify|Exec|AddExec|RunScript)\w*\s*\(", body[m.end() :])

            if (not makes_array or callee == "Scr_MakeArray") and not consumed and depth <= 1:
                reads.returns.add(RETURNS[callee])
        elif (target := defs.find(callee, file)) is not None and callee != name and callee not in GETTERS:
            # a literal argument stands in for the parameter it is passed as
            inner = {}

            callee_body = target[1]

            for param, arg in zip(target[0], args):
                arg = bind.get(arg, arg)

                # a parameter the helper steps through is no fixed index: 'first++'
                changed = re.search(rf"(\+\+|--)\s*{param}\b|\b{param}\s*(\+\+|--|[-+*/]?=(?!=))", callee_body)

                if param and re.fullmatch(r"\d+", arg) and not changed:
                    inner[param] = arg

            analyze(callee, file, defs, reads, depth + 1, inner, under(m.start()), seen)


def usage_names(usage, name, count):
    """The parameter names a usage string gives: 'spawn( "classname", origin, flags )',
    '<player> viewkick <force 0-127> <source position>'."""
    text = usage.replace("\\n", "").replace('\\"', "")
    text = re.sub(rf"^.*?\b{name}\b", "", text, flags=re.I)

    if "(" in text:
        inner = text[text.find("(") + 1 : text.rfind(")") if ")" in text else len(text)]
        names = [n.strip(" <>[]") for n in inner.split(",") if n.strip()]
    else:
        names = re.findall(r"<([^>]+)>", text)

    names = [re.sub(r"[^\w]+", "_", n.split()[0] if n.split() else n).strip("_").lower() for n in names]
    return names if len(names) == count and all(names) else None


def spell(types):
    if not types:
        return ""

    if "any" in types:
        return "any"

    flat = set()

    for t in types:
        flat.update(t.split("|"))

    return "|".join(t for t in TYPE_ORDER if t in flat)


def resolve_types(reads):
    """What a getter takes, and what a probe compared it with on the way: a parameter only
    ever probed is looked at whatever it is."""
    for index in set(reads.types):
        concrete = reads.types[index] - {"probe"}
        reads.types[index] = (concrete | reads.probed.get(index, set())) if concrete else {"any"}


def entry(name, method, on, dev, reads):
    out = {"name": name, "method": method}

    if on:
        out["on"] = "player" if reads.player and on == "entity" else on

    if dev:
        out["dev"] = True

    if reads.stub:
        return out

    # a build that strips what it does not run, a dedicated server, leaves natives that
    # ignore what they are given: one that reads nothing and asks for no count says nothing
    if STRIPPED and not reads.types and not reads.variadic and reads.fewest is None and reads.most is None:
        return out

    resolve_types(reads)
    indices = set(reads.types)
    count = max(indices) + 1 if indices else 0
    required = max(reads.required) + 1 if reads.required else 0

    # what an error on the count says outweighs what the reads suggest
    if reads.fewest is not None:
        required = max(required, reads.fewest)

    if reads.most is not None and reads.most >= count:
        count = reads.most

    count = max(count, required)
    variadic = bool(reads.variadic) and reads.most is None
    params = []

    for index in range(count):
        # one only read in the loop over all of them takes what the loop reads
        param = {}

        if found := spell(reads.types.get(index, set())) or (spell(reads.variadic) if variadic else ""):
            param["type"] = found

        if index >= required:
            param["optional"] = True

        params.append(param)

    if reads.usage and (names := usage_names(reads.usage, name, count)):
        for param, label in zip(params, names):
            param["name"] = label

    out["params"] = params

    if variadic:
        out["variadic"] = True

    # an error on the count past the params: the engine rejects more, it does not ignore them
    if reads.most is not None and not variadic:
        out["bounded"] = True

    out["returns"] = spell(reads.returns) or "void"
    return out


def sources(tree, files):
    """The C and C++ files a build compiles."""
    if "cmake" in files:
        out = []

        for listing in files["cmake"]:
            for path in re.findall(r'"\$\{SRC_DIR\}/([^"]+\.(?:c|cpp))"', (tree / listing).read_text(encoding="utf-8")):
                out.append(tree / "src" / path)

        return [path for path in dict.fromkeys(out) if path.exists()]

    return [path for path in sorted((tree / files["glob"]).rglob("*")) if path.suffix in (".c", ".cpp") and not any(part in files.get("exclude", []) for part in path.parts)]


def main(argv):
    if len(argv) != 2 or argv[0] not in SOURCES:
        print(__doc__)
        print("sources:", ", ".join(SOURCES))
        return 2

    config = SOURCES[argv[0]]
    tree = pathlib.Path(argv[1])
    defs = Functions()
    texts = {}

    if config["files"].get("ida"):
        return main_ida(argv[0], config, tree)

    # a file goes by its path in the tree: two folders can hold files of the same name
    for path in sources(tree, config["files"]):
        text = strip(path.read_text(encoding="utf-8", errors="replace"), set(config["defines"]), set(config["known"]))
        key = path.relative_to(tree).as_posix()
        texts[key] = text

        for name, (params, body) in definitions(text).items():
            defs.add(key, name, params, body)

    builtins = []
    seen = set()
    problems = []
    counts = []

    for kind, method in (("functions", False), ("methods", True)):
        for spec in config[kind]:
            name = spec[1]
            on = spec[2] if method else ""
            matches = [key for key in texts if key == spec[0] or key.endswith("/" + spec[0])]

            if len(matches) > 1:
                problems.append(f"{spec[0]} names {len(matches)} files: give more of its path")
                continue

            file = matches[0] if matches else spec[0]
            entries = table(texts.get(file, ""), name)

            if entries is None:
                problems.append(f"no table {name} in {file}")
                continue

            counts.append(f"{name} {len(entries)}")

            for builtin, func, dev in entries:
                # the engine takes the first table a name is in
                if (builtin, method) in seen:
                    continue

                seen.add((builtin, method))
                reads = Reads()

                if defs.find(func, file) is None:
                    problems.append(f"no body for {builtin} -> {func}")

                analyze(func, file, defs, reads)
                builtins.append(entry(builtin, method, on, dev, reads))

    layer = {
        "source": {"id": config["id"], "kind": "native", "note": config["note"]},
        "defaults": {"server": True, "client": False},
        "builtins": builtins,
    }

    out = ROOT / "meta" / config["engine"] / "sources" / f"{argv[0]}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(layer, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"{len(builtins)} builtins from {', '.join(counts)} -> {out.relative_to(ROOT)}")

    for line in problems:
        print(line, file=sys.stderr)

    return 0


def ids_of(path):
    """An engine table of the repository, id -> name: '{ 0x001, "precacheturret" }'."""
    text = (ROOT / path).read_text(encoding="utf-8")
    return {int(i, 16): name for i, name in re.findall(r'\{\s*0x([0-9A-Fa-f]+)\s*,\s*"([^"]+)"\s*\}', text)}


def main_ida(source, config, export):
    """A source read out of IDA: tables of ids from the export, the code of what they point at
    as pseudocode, the names of the ids from the engine's tables in this repository."""
    global STRIPPED
    STRIPPED = config.get("stripped", False)
    data = json.loads(export.read_text(encoding="utf-8"))
    defs = Functions()
    # '__usercall f@<eax>(long double a1@<st0>)': where a value travels is no part of its name
    text = re.sub(r"@<\w+>", "", uncomment("\n\n".join(data["code"].values())))

    # 'Scr_GetNumParam(Float)': an x87 value Hex-Rays shows as an argument of a call that takes none
    text = re.sub(r"\bScr_GetNumParam\s*\([^()]*\)", NUM, text)

    # '((int (__cdecl *)(float *, int, int))Scr_AddVector)(v4, ...)': a call through a cast is a call
    text = re.sub(r"\(\((?:[^()]|\([^()]*\))*\)\s*(\w+)\s*\)\s*\(", r"\1(", text)

    for name, (params, body) in definitions(text).items():
        defs.add("ida", name, params, body)

    names = {method: ids_of(config["names"][kind]) if "names" in config else {} for kind, method in (("functions", False), ("methods", True))}
    tables = {(t["lookup"], t["method"]): t for t in data["tables"]}
    builtins, seen, problems, counts = [], set(), [], []

    for kind, method in (("functions", False), ("methods", True)):
        for spec in config[kind]:
            found = tables.get((spec[0], method))
            on = spec[1] if method else ""

            if found is None:
                problems.append(f"no table for {spec[0]} in the export")
                continue

            counts.append(f"{found['table']} {len(found['entries'])}")

            for entry in found["entries"]:
                # a table that keeps names keeps them as strings; one that keeps ids is named here
                name = entry["name"].lower() if "name" in entry else names[method].get(entry["id"], f"{'_meth' if method else '_func'}_{entry['id']:04X}")

                if (name, method) in seen:
                    continue

                seen.add((name, method))

                # 'hks::Visitor::everyVisitCallback': pseudocode calls a member by its last name
                func = entry["func"].split("::")[-1]
                reads = Reads()

                if defs.find(func, "ida") is None:
                    problems.append(f"no body for {name} -> {entry['func']}")

                analyze(func, "ida", defs, reads)
                builtins.append(globals()["entry"](name, method, on, bool(entry["dev"]), reads))

    layer = {
        "source": {"id": config["id"], "kind": "native", "note": config["note"]},
        "defaults": {"server": True, "client": False},
        "builtins": builtins,
    }

    out = ROOT / "meta" / config["engine"] / "sources" / f"{source}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(layer, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"{len(builtins)} builtins from {', '.join(counts)} -> {out.relative_to(ROOT)}")

    for line in problems:
        print(line, file=sys.stderr)

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
