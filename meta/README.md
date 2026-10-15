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
    builtins.json               the layers merged: generated, committed so a change reads as a diff;
                                or, for an engine with no sources, curated by hand: edit it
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

An engine curated by hand has no `sources/`: its `builtins.json` is written by a
person who read each builtin's code, and `gen` takes it as it is. `check` holds it
to the format of a layer and to alphabetical order, a function before a method of
the same name.

Then build as usual; when an engine gets its first table, run `premake5 gmake2`
first, the build lists `src/gsc/meta/engine/*.cpp` when it is generated. A table
is only linked into a program that asks the catalog for it, so `gsc-tool` stays
the size it was.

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
| `bounded` | the engine rejects more arguments than `params`; without it what is past them is ignored, the way an Infinity Ward VM pops what it was given |
| `returns` | a type, `void` for nothing |
| `dev` | only in a developer build |
| `server`, `client` | callable from `.gsc`, from `.csc` |
| `doc`, `example` | what it does, and a call that shows it |

Types: `void undefined bool int float string istring hash vector array struct
entity function animation animtree any`. `istring` is a localized string
(`&"MENU_X"`), `hash` a hashed one (`#"name"`), `function` a function pointer,
`animation` a `%name`.

## A curated engine

```json
{
  "engine": "iw1",
  "builtins": [
    {
      "name": "ambientplay",
      "method": false,
      "params": [
        { "name": "alias", "type": "string", "doc": "a sound alias, not empty" },
        { "name": "fadetime", "type": "float", "optional": true, "doc": "seconds to fade in" }
      ],
      "bounded": true,
      "returns": "void",
      "doc": "Plays an ambient sound alias for everyone, replacing the one playing."
    }
  ]
}
```

The fields are a layer's. What an entry leaves out is the usual: a server builtin,
not developer only, taking exactly what it lists and ignoring the rest, and
checked, since its counts were read off the engine's code.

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

A parameter's name and doc come by its place, first from a source that agrees on
how many parameters there are. When two sources disagree on the counts, `check`
and `merge` say so.

Sources of the same kind that disagree, as the single player and the multiplayer
build of one game, are both right: the merged builtin takes what either takes,
the fewest required, the most parameters, every type either gives. A call one
build accepts is never reported.

A builtin is **checked**, and the checker reports a call with too few arguments,
only when its parameters come from a `manual` or `native` source. Counts read off
documentation or guessed from calls are shown, never enforced. Too few is an
error: the builtin reads a parameter that is not there and the script stops. Too
many is a warning, and only for a `bounded` builtin: elsewhere the engine ignores
the rest, and even a bounded one is called with more by shipped scripts, which a
retail build lets go.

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

### `scripts/meta_source.py`

Reads an IW-family source tree, never building or running it:

```bash
scripts/meta_source.py cod2rev path/to/CoD2rev_Server   # -> meta/iw2/sources/cod2rev.json
scripts/meta.py build iw2
```

Each source is an entry of `SOURCES` in the script: the engine; the files of the
build (every source file under a folder, or the lists a CMake project keeps) and
the defines it is compiled with, so an `#ifdef` is decided the way the build
decides it; and the builtin tables, by file and name, in the order the engine
looks a name up, a method table with what its methods are called on. A table is
named with its file because a decompilation reuses a static name across files,
and a helper is looked for in the file that calls it first, for the same reason.
Per builtin it reads:

- the getters, typed by what each one takes (the `GETTERS` table, read off the
  script VM's own code);
- a read guarded by a test of `Scr_GetNumParam()`, the else of one, or the code
  after an early `return` under one: optional;
- a read at a computed index, a loop over the count or a helper handed a range:
  variadic;
- an error on the count: tried for 0 to 16 arguments under every test of the
  count that leads to it, the ones around it, an `else` it sits in, and the tests
  before it that return or jump away; a switch on the count whose default is an
  error; the count is unsigned, so `n - 2 > 1` holds for 0 too. An error under a
  test of something else says nothing of the count;
- a read under `count >= 3 && Scr_GetInt( 2 )`: optional;
- a probe (`Scr_GetType(i) == VAR_ISTRING`) adds what it compares with; a getter
  that only runs after a probe (`... && Scr_GetEntity(i)`), or after a probe that
  answers what it turns away and returns, takes anything;
- `Scr_Add*` is what comes back, except what fills an array (`Scr_MakeArray`) or
  goes to a notify or a script thread, and only from the builtin or the helper it
  hands off to;
- calls into the source's own functions, with literal arguments put in place;
- a `"USAGE: ..."` string for the parameter names.

A builtin whose code is empty, only raises an error, or calls the script VM from
inline assembly gets no parameters at all: a decompiled dedicated server strips
developer functions, a reconstruction can leave one in assembly, and neither must
read as a builtin that takes nothing. An error on the count bounds the builtin
wherever it is raised, in a helper it hands off to as well.

What a getter accepts is wider than its type: an IW `Scr_GetFloat` takes an int,
`Scr_GetString` an int, a float or a vector, cast. A parameter says what the
engine asks for; those casts hold for the whole engine.

### `scripts/meta_ida.py`

For an engine with no source, its IDA database: run inside IDA, with Hex-Rays, on
a database whose functions are named (a PDB, a dedicated server built with
symbols). `export()` takes the lookups the engine calls, in order, and writes the
tables they read (id, function, developer flag) with the pseudocode of every
builtin and of what it calls. `scripts/meta_source.py` reads that export with a
source whose `files` is `{"ida": true}`, naming the ids by the engine tables of
this repository. A source marked `stripped`, a dedicated server, gets no
parameters for a native that neither reads one nor asks the count: such a build
keeps what only a client does as natives that ignore what they are given.

Pseudocode of an optimized build adds shapes of its own, read the same way: the
count kept with an offset (`v1 = Scr_GetNumParam() - 1`), errors with their text
stripped (`Scr_ErrorInternal()`), a jump to an error (`goto LABEL_20`), a test
partly about the count (`n == 1 && x`), and a read under a test of what another
parameter is (`if ( !I_stricmp( String, "weapon" ) )`), optional.

## Sources

| Engine | Source | Kind | Builtins |
|---|---|---|---|
| `iw1` | curated from the single player `gamex86.dll` and the multiplayer `main/game_mp_x86.dll`, read builtin by builtin in IDA | curated | 414, 54 multiplayer only |
| `uo` | curated from the single player `uo_gamex86.dll` and the multiplayer `uo/uo_game_mp_x86.dll`, the same way | curated | 450, 73 multiplayer only |
| `iw2` | curated from [voron00/CoD2rev_Server](https://github.com/voron00/CoD2rev_Server) @ `19e9c64`, the dedicated server, read builtin by builtin | curated | 293, multiplayer only |
| `iw3` | curated from KisakCOD @ `b3199b90`, its single and multiplayer builds read builtin by builtin | curated | 813, 105 multiplayer only |
| `iw4` | curated from mw2-decomp @ `0c8c60a42`, a reconstruction of `iw4mp.exe`, read builtin by builtin | curated | 725, multiplayer only |
| `iw6` | curated from the IDA database of `iw6_ds.exe`, the Ghosts dedicated server, read builtin by builtin | curated | 1163, 54 the server leaves empty |

Checked against what shipped: the 807 Call of Duty scripts of its `.pk3`s pass
21,011 calls to builtins, of which 4 pass too few (`getent( self.target )`, as in
Ghosts below); the 315 United Offensive scripts pass 31,802, of which 4 do
(`getent` again, and a `getnodearray` without its key). Calls with more arguments
than listed go to builtins that ignore them.

Call of Duty 2's 622 scripts, from the `.iwd`s of the game, pass 23,265 calls,
of which 2 pass too few (`getent` again). The source is the multiplayer server
alone: the 65 multiplayer scripts call nothing it lacks, and the single player
ones call 232 names it has not (actors, animation, vehicles, nodes, `getdebugcvar`,
`setsavedcvar`, `objective_string`). Where single player reads more, the scripts
pass it and the entry does not list it: `playsound` with a notify, `objective_add`
with a text.

Call of Duty 4's 823 scripts, the curated `raw` and `raw_sp` of a fastfile dump,
pass 39,655 calls, of which 2 pass too few (`getent` again).

Modern Warfare 2's 291 multiplayer scripts, the `raw` of a fastfile dump, pass
10,615 calls, none too few. `playsound` and `playsoundasmaster` take the notify
single player reads: `common_scripts/utility.gsc` passes it on the single
player branch, and multiplayer raises an error for it only when it runs.

When the two builds of a game read a builtin differently, the entry takes what
either takes and says which build reads what: United Offensive's multiplayer
`dodamage` takes an attacker, an inflictor and a means of death the single player
one does not.

For Ghosts, the 621 scripts in `data/bin/iw6`, decompiled into `data/raw/iw6`,
pass 43,335 calls. Opened in the language server they draw one error and one
warning about builtins, both the scripts' own: `getent( self.target )`, and
`randomint( 0, n )`, which the engine refuses for its second argument. The
dedicated server strips its error messages and leaves 54 builtins, the debug
draws, file I/O and console only ones, as one empty function: those take their
arguments from the scripts and the games around it, and say they do nothing on
the dedicated server. Identical functions are merged too, so a table entry can
point at another builtin's code (`assertmsg` at `Scr_SetPathnodeField`,
`spawnloopsound` at `spawn`); a builtin whose code only raises an error says so.

A decompilation carries its own mistakes: KisakCOD's single player `cansee`
reads its timeout from parameter 0, CoD2rev's `finishplayerdamage` its inflictor
from 1. The layers say what the code says; a `manual` layer is where a fix goes.
