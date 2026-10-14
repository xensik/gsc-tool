# Copyright 2026 xensik. All rights reserved.
#
# Use of this source code is governed by a GNU GPLv3 license
# that can be found in the LICENSE file.

"""Exports the builtins of an Infinity Ward engine from its IDA database, for
scripts/meta_source.py to read the way it reads a decompilation (meta/README.md).

Runs inside IDA, with Hex-Rays, on a database whose functions are named:

    export(["Common_GetFunction", ...], ["Common_GetMethod", ...], "out.json")

A module that reaches the script VM through pointers the engine fills in, a Quake 3
descendant's game DLL, has none of the VM's names, nor of what it builds on them. name_by_votes() names those
pointers from another export of the same code base that has them: for every
builtin both list, the n-th VM call of one stands beside the n-th of the other,
and the getter that reads index i beside the pointer called with i. A pointer
takes the name it stands beside most, when that is most of the time.

Each lookup is a function the engine calls to find a builtin by name, in the order
it calls them. The table each one reads is the data it refers to: entries laid out
as 'layout' says, a name (an id, or a pointer to the string) and a function pointer
and a developer flag at their offsets. When IDA knows the table as an array its
size gives the count; otherwise entries are read for as long as they hold a name
and a function. The JSON holds every table's entries, and the pseudocode of every
builtin and of what it calls, a few calls deep, the script VM's own left out.
"""

import collections
import json
import re

import ida_bytes
import ida_funcs
import ida_hexrays
import ida_name
import idautils
import idc

DEPTH = 3

# Ghosts and after: { unsigned int name; void (*f)(); int type; }, 64-bit
IDS_64 = {"size": 24, "name": "id", "func": 8, "dev": 16}

# Call of Duty to Black Ops: { const char* name; void (*f)(); int type; }, 32-bit; some
# tables of the oldest leave the flag out, { name; f; }, which is found by trying
STRINGS_32 = {"size": (12, 8), "name": "string", "func": 4, "dev": 8}

# what a builtin calls that the importer knows by name and needs no code for
SKIP = ("Scr_Get", "Scr_Add", "Scr_MakeArray", "Scr_Error", "Scr_ParamError", "Scr_ObjectError", "Scr_Notify", "Com_", "Sys_", "va", "I_", "Q_", "MyAssertHandler", "j_", "__", "mem", "str", "operator")


def short(ea):
    """The name of a function the way pseudocode calls it: demangled, no signature."""
    name = ida_name.get_short_name(ea) or ida_name.get_name(ea)
    return name.split("(")[0].strip()


def by_name():
    return {short(ea): ea for ea in idautils.Functions()}


def pointer(at, layout):
    return ida_bytes.get_qword(at) if layout["size"] >= 24 else ida_bytes.get_dword(at)


def sized(head, layout):
    """The layout with one entry size: the first of the sizes it allows that puts an entry right after the first."""
    sizes = layout["size"] if isinstance(layout["size"], tuple) else (layout["size"],)

    for size in sizes:
        fixed = dict(layout, size=size)

        if len(sizes) == 1 or holds_entry(head + size, fixed):
            return fixed

    return None


def holds_entry(at, layout):
    """An entry is there when its function is a function, and its name a string when it is one.
    Code IDA left without a function, a table points at, is made one."""
    target = pointer(at + layout["func"], layout)
    func = ida_funcs.get_func(target)

    if func is None and ida_bytes.is_code(ida_bytes.get_flags(target)) and ida_funcs.add_func(target):
        func = ida_funcs.get_func(target)

    if func is None or func.start_ea != target:
        return False

    if layout["name"] == "string":
        name = ida_bytes.get_strlit_contents(pointer(at, layout), -1, 0)
        return bool(name) and name.decode("latin-1").replace("_", "a").isalnum()

    return True


def bound_of(lookup):
    """How many entries the lookup's loop goes through, when its pseudocode says: 'i <= 0x36', 'i < 119'."""
    try:
        code = str(ida_hexrays.decompile(lookup))
    except Exception:
        return None

    # for ( i = 0; i <= 0x36; ++i )
    if m := re.search(r"\b\w+\s*(<=|<)\s*(0x[0-9A-Fa-f]+|\d+)\s*;\s*\+\+", code):
        return int(m.group(2), 0) + (1 if m.group(1) == "<=" else 0)

    # if ( (unsigned int)++v2 >= 0x3B ) return 0;
    if m := re.search(r"\+\+(\w+)\s*>=\s*(0x[0-9A-Fa-f]+|\d+)", code):
        return int(m.group(2), 0)

    # v3 += 3; ... if ( v3 >= 363 ) return 0;   a step of one entry's words
    if m := re.search(r"\b(\w+)\s*\+=\s*(\d+)\s*;(?:(?!\breturn\b).)*?\b\1\s*>=\s*(0x[0-9A-Fa-f]+|\d+)", code, re.S):
        return int(m.group(3), 0) // int(m.group(2))

    return None


def table_of(lookup, layout):
    """The address, entry count and layout of the table a lookup reads. Position
    independent code reaches it through a pointer, which is followed."""
    for item in idautils.FuncItems(lookup):
        for ref in idautils.DataRefsFrom(item):
            for head in (ida_bytes.get_item_head(ref), ida_bytes.get_dword(ida_bytes.get_item_head(ref))):
                probe = dict(layout, size=layout["size"][0] if isinstance(layout["size"], tuple) else layout["size"])

                if ida_funcs.get_func(head) or not holds_entry(head, probe):
                    continue

                fixed = sized(head, layout)

                if fixed is None:
                    continue

                size = fixed["size"]
                known = ida_bytes.get_item_size(head)

                if known >= size * 2 and known % size == 0:
                    return head, known // size, fixed

                # the loop that reads it knows where it ends; a walk can run into the next table
                count, bound = 0, bound_of(lookup)

                while (bound is None or count < bound) and holds_entry(head + count * size, fixed):
                    count += 1

                return head, count, fixed

    return None, 0, layout


def entries(head, count, layout):
    out = []

    for i in range(count):
        at = head + i * layout["size"]
        func = pointer(at + layout["func"], layout)
        entry = {"func": short(func), "address": func, "dev": ida_bytes.get_dword(at + layout["dev"]) if layout["dev"] < layout["size"] else 0}

        if layout["name"] == "string":
            entry["name"] = ida_bytes.get_strlit_contents(pointer(at, layout), -1, 0).decode("latin-1")
        else:
            entry["id"] = ida_bytes.get_dword(at)

        out.append(entry)

    return out


def callees(ea):
    out = set()

    for item in idautils.FuncItems(ea):
        for ref in idautils.CodeRefsFrom(item, False):
            func = ida_funcs.get_func(ref)

            if func is not None and func.start_ea == ref and ref != ea:
                out.add(ref)

    return out


def name_by_votes(reference, function_lookups, method_lookups, layout, at_least=2, share=0.7):
    """Names the VM pointers of this database from 'reference', an export of the same
    code base with the VM's names. Returns what it named, and the tallies it did not."""
    with open(reference, encoding="utf-8") as source:
        known = json.load(source)

    theirs = {(e["name"], t["method"]): known["code"].get(e["func"].split("::")[-1], "") for t in known["tables"] for e in t["entries"]}
    names, votes = by_name(), collections.defaultdict(collections.Counter)

    for lookups, method in ((function_lookups, False), (method_lookups, True)):
        for lookup in lookups:
            head, count, fixed = table_of(names[lookup], layout)

            for entry in entries(head, count, fixed) if head is not None else []:
                if (entry["name"], method) not in theirs:
                    continue

                try:
                    mine = str(ida_hexrays.decompile(entry["address"]))
                except Exception:
                    continue

                other = theirs[(entry["name"], method)]

                # the calls in order, when there are as many on both sides
                a = re.findall(r"\b((?:dword|off|sub)_[0-9A-F]+)\s*\(", mine)
                b = re.findall(r"\b((?:Scr_|trap_)\w+)\s*\(", other)

                if a and len(a) == len(b):
                    for x, y in zip(a, b):
                        votes[x][y] += 1

                # the getter that reads an index, beside the pointer called with it
                by_index_a, by_index_b = collections.defaultdict(set), collections.defaultdict(set)

                for pointer_name, index in re.findall(r"\b((?:dword|off|sub)_[0-9A-F]+)\s*\(\s*(\d+)\s*[,)]", mine):
                    by_index_a[index].add(pointer_name)

                for getter, index in re.findall(r"\b(Scr_Get\w+)\s*\(\s*(?:&\w+\s*,\s*)?(\d+)\s*[,)]", other):
                    by_index_b[index].add(getter)

                for index, pointers in by_index_a.items():
                    if len(pointers) == 1 and len(by_index_b.get(index, ())) == 1:
                        votes[next(iter(pointers))][next(iter(by_index_b[index]))] += 1

    named, left = {}, {}

    for pointer_name, tally in votes.items():
        (name, n), total = tally.most_common(1)[0], sum(tally.values())

        if n >= at_least and n / total >= share and ida_name.set_name(ida_name.get_name_ea(idc.BADADDR, pointer_name), name, ida_name.SN_NOWARN | ida_name.SN_FORCE):
            named[pointer_name] = (name, n, total)
        else:
            left[pointer_name] = dict(tally.most_common(3))

    ida_hexrays.clear_cached_cfuncs()
    return named, left


def export(function_lookups, method_lookups, path, layout=IDS_64):
    names = by_name()
    tables = []
    roots = []

    for lookups, method in ((function_lookups, False), (method_lookups, True)):
        for lookup in lookups:
            head, count, fixed = table_of(names[lookup], layout) if lookup in names else (None, 0, layout)
            found = entries(head, count, fixed) if head is not None else []
            tables.append({"lookup": lookup, "method": method, "table": ida_name.get_name(head) if head else None, "entries": found})
            roots.extend(entry["address"] for entry in found)

    # the builtins, and what they call, breadth first
    code, seen, level = {}, set(), set(roots)

    for _ in range(DEPTH + 1):
        following = set()

        for ea in level:
            if ea in seen:
                continue

            seen.add(ea)
            name = short(ea)

            if name.startswith(SKIP) and ea not in roots:
                continue

            try:
                code[name] = str(ida_hexrays.decompile(ea))
            except Exception as error:
                code[name] = f"// decompilation failed: {error}"

            following |= callees(ea)

        level = following

    with open(path, "w", encoding="utf-8") as out:
        json.dump({"tables": tables, "code": code}, out)

    return {"tables": [(t["lookup"], t["table"], len(t["entries"])) for t in tables], "functions": len(code)}
