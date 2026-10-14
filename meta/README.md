# Builtin database

What every engine's native functions and methods take, give back and do, from
Call of Duty (`iw1`) to Modern Warfare III (`jup`). The language server shows it
in hover, signature help and completion, and the checker uses it to report a
builtin called with the wrong number of arguments.

The engine's own tables in `src/gsc/engine/` say which builtins exist. This
database says what they are.

## Layout

```
meta/
  engines.json                  the engines, by id: iw1 uo iw2 t3 iw3 t4 iw4 t5 iw5 t6 iw6 s1 t7 iw7 h1 s2 t8 iw8 h2 t9 s4 iw9 jup
  <engine>/
    sources/<source>.json       one layer per source, as imported: edit these
    builtins.json               the layers merged: generated, committed so a change reads as a diff
src/gsc/meta/engine/<engine>.cpp    the C++ table: generated
include/xsk/gsc/meta/engines.hpp    their declarations: generated
src/gsc/catalog/library.cpp         the lookup by engine id: generated
```

`scripts/meta.py` does the merging and the generating:

```bash
scripts/meta.py build iw3     # merge iw3's layers, then generate every table
scripts/meta.py check         # layers well formed, sources agreeing, outputs current
scripts/meta.py selftest      # the merge rules, on a fixture
```

Then build as usual. A table is only linked into a program that asks the catalog
for it, so `gsc-tool` stays the size it was.

## A layer

```json
{
  "source": { "id": "iw3-kisak", "kind": "native", "note": "kisak-iw3 decompilation, g_scr_main.cpp" },
  "defaults": { "server": true },
  "builtins": [
    {
      "name": "SetModel",
      "method": true,
      "on": "entity",
      "params": [
        { "name": "model", "type": "string", "doc": "the xmodel to show" },
        { "name": "time", "type": "int|float", "optional": true }
      ],
      "variadic": false,
      "returns": "void",
      "dev": false,
      "server": true,
      "client": false,
      "doc": "Sets the model of the entity.",
      "example": "self setmodel( \"body_complete\" );"
    }
  ]
}
```

Only `name` and `method` are required: a source says what it knows and leaves out
the rest. `defaults` fills a field every entry of the layer leaves out, as
`"client": true` for a layer read from a client-script API. Names are matched
lowercase, the way scripts are.

| Field | Meaning |
|---|---|
| `name` | the builtin's name |
| `method` | `true` for one called on something, `ent name()` |
| `on` | what a method is called on: `entity`, `player`, `ai`, `vehicle`, `hudelem`, ... |
| `params` | in order; a parameter after the first `optional` one is optional too |
| `params[].name` | empty when the source only knows the count |
| `params[].type` | a type, or several joined by `\|` |
| `params[].kind` | the kind of entity a parameter takes, when it takes one |
| `params[].doc` | what the parameter is for |
| `variadic` | takes any number of arguments past `params` |
| `returns` | a type, `void` for nothing |
| `dev` | only in a developer build |
| `server`, `client` | callable from `.gsc`, from `.csc` |
| `doc`, `example` | what it does, and a call that shows it |

Types: `void undefined bool int float string istring hash vector array struct
entity function animation animtree any`. `istring` is a localized string
(`&"MENU_X"`), `hash` a hashed one (`#"name"`), `function` a function pointer,
`animation` a `%name`.

## Who is trusted for what

A layer's `kind` says where its facts come from:

| Kind | Source | Example |
|---|---|---|
| `manual` | written here by hand, to correct the others | a fix for a wrong count |
| `native` | the engine's own code | a decompilation, an IDA export |
| `docs` | the developer's documentation | mod tools docs, a wordfile |
| `callsite` | guessed from how shipped scripts call it | argument counts seen in a dump |

Each field of a merged builtin comes from the best source that has it:

- **Signature** (the params, their types, `optional`, `variadic`, `returns`,
  `method`, `dev`, sides): `manual`, then `native`, then `docs`, then `callsite`.
  The engine's code is what decides whether a call works.
- **Text** (parameter names and docs, `doc`, `example`, `on`): `manual`, then
  `docs`, then `native`, then `callsite`. A decompilation has no names worth
  showing.

A parameter's name and doc are only taken from a source that agrees on how many
parameters there are. When two sources disagree on the counts, `check` and
`merge` say so.

A builtin is **checked**, and the checker reports a call with too few or too many
arguments, only when its parameters come from a `manual` or `native` source.
Counts read off documentation or guessed from calls are shown, never enforced.

## What a native source can tell

In the IW engines a builtin is a C function in one of the script function tables
(`functions[]`, `methods[]` and their per-file friends), each entry a name, a
pointer and a developer flag. Reading the function gives most of a signature:

- `Scr_GetNumParam()` compared against a number: how many it takes, and from
  where they are optional.
- `Scr_GetInt(i)`, `Scr_GetFloat(i)`, `Scr_GetString(i)`, `Scr_GetConstString(i)`,
  `Scr_GetIString(i)`, `Scr_GetVector(i)`, `Scr_GetEntity(i)`, `Scr_GetFunc(i)`,
  `Scr_GetAnim(i)`: the type of parameter `i`. A `Scr_GetType(i)` switch takes
  several.
- `Scr_AddInt`, `Scr_AddFloat`, `Scr_AddString`, `Scr_AddVector`,
  `Scr_AddEntity`, `Scr_MakeArray`, `Scr_AddUndefined`: what comes back.
- `Scr_Error("USAGE: ...")` strings: often the parameter names.

An importer turns one source into one layer, and does nothing else.
