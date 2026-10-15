# GSC language support for VS Code

A thin client for `gsc-lsp`, the language server built from this repository. The
server does the work: this extension starts it and passes the settings on.

What you get in `.gsc`, `.csc` and `.gsh` files:

- **Diagnostics.** Every syntax error of a script at once, and what the checker
  finds once it parses: unknown functions, misplaced `break`, duplicate names,
  code after a `return` (faded), and a statement indented as if it were inside
  the brace-less `if` or loop above it.
- **Semantic highlighting.** Functions, methods, parameters, macros, fields,
  script paths, and what a `#if` left out greyed like a comment.
- **Completion.** The parameters and locals of the function you are in, the
  functions of the script and of the ones it includes, the engine's builtin
  functions and methods, macros and keywords. Behind `maps\mp\_utility::` only
  the functions of that script. Behind `#include` the folders and scripts under
  `gsc.workdir` and `gsc.dumps`. Behind `#` the directives, behind `#ifdef` the
  macros. A function goes in as a call with its parameters to fill in, and
  behind `self ` or `ent ` the engine's methods come first.
- **Signature help.** The parameters of the script function being called, with
  the one being written marked.
- **References, highlights and rename.** A function's calls across every script
  under `gsc.workdir` and `gsc.dumps`, each one bound the way the checker binds
  it: a script's own `helper()` is not the one in `maps\_utility`. A local
  across its function, a macro across its document. Rename writes them all, and
  refuses a function the game's own scripts declare or call.
- **Workspace symbols.** Every function of every script, by the letters of its
  name in order.
- **Add an include.** On an unknown function, a quick fix includes each script
  that declares it.
- **Outline and folding.** Functions, t7 classes and their methods, and macros
  in the outline and breadcrumbs. Blocks, comment runs, dev blocks, includes and
  what a `#if` left out fold.
- **Hover and go to definition.** A function shows how it is declared and the
  comment written above it, and jumps to that declaration in its own script. So
  do macros, parameters, locals, and the scripts and headers an include names.
  A builtin says it is one.

## Setup

1. Build the server from the repository root:

   ```bash
   scripts/generate.sh
   make -C build config=release_arm64 gsc-lsp-srv
   ```

   The binary is `build/bin/<platform>/release/gsc-lsp`.

2. Install the client library, in this directory:

   ```bash
   npm install
   ```

3. Open this directory in VS Code and press `F5` to try it in a development
   host, or package it with `npx @vscode/vsce package` and install the `.vsix`.

4. Point the extension at the server, unless `gsc-lsp` is on your `PATH`:

   ```json
   { "gsc.serverPath": "/path/to/gsc-tool/build/bin/arm64/release/gsc-lsp" }
   ```

## The game

The status bar shows the game and system the scripts are read as while a script
is open. Click it, or run **GSC: Select Game**, to change the game; a workspace
keeps its own. A compiled script that comes with a `.gsc` name, as the t7 ones
out of a fastfile do, is said to be one and left alone instead of reported as
a thousand syntax errors.

## Muting a report

A report that can be wrong for reasons outside the script, or that a script
means, has a code, and a comment mutes it:

```c
// gsc-ignore-file: missing-include

main()
{
    helper(); // gsc-ignore: unknown-function

    // gsc-ignore: unreachable-code, misleading-indentation
    return;
}
```

On a line of its own the comment mutes the line below it, after code its own
line, and `gsc-ignore-file` the whole file. `all` stands for every code. The
quick fixes on a report write the comment for you. A syntax error has no code.

| Code | Severity | What it says |
|---|---|---|
| `unknown-function` | error | a call to a function nothing in reach declares |
| `missing-include` | error | an include that is not found |
| `include-errors` | error | an include that does not parse |
| `unknown-local` | error | a local that is never assigned |
| `uninitialized-local` | error | a local read before every path assigns it |
| `read-before-assign` | warning | a Treyarch local read before it is assigned |
| `deprecated-constant` | warning | a `NAME = value;` constant outside a function |
| `unreachable-code` | warning | what follows a `return`, `break` or `continue` |
| `misleading-indentation` | warning | a statement indented like the body of the brace-less `if` or loop above it |
| `compiled-script` | warning | the file is bytecode, not source |

## Settings

| Setting | Default | What it is |
|---|---|---|
| `gsc.serverPath` | `gsc-lsp` | The server executable, a full path or a name on `PATH`. |
| `gsc.game` | `iw5` | The game the scripts are for: `iw1 uo iw2 iw3 iw4 iw5 iw6 iw7 iw8 iw9 s1 s2 s4 h1 h2 t6 t7`. |
| `gsc.system` | `pc` | The system, which picks the builtin tables on the older consoles. |
| `gsc.workdir` | *(workspace)* | Where includes and headers are looked up. |
| `gsc.dumps` | `[]` | Folders holding the game's own scripts. |

An include is looked for in `gsc.workdir`, then in each of `gsc.dumps`, then in
every directory above the script that includes it. A script opened from anywhere
inside a tree of scripts finds its neighbours with nothing configured. Point
`gsc.dumps` at a dump of the game's scripts and a call into a stock script
resolves, completes, and jumps to its source.

A script that changes on disk, in the workspace, is read again by every open
script that includes it.

## Limits

- The Treyarch games (`t6`, `t7`) have no table of builtins by name, so their
  builtins are not offered and unknown functions are not reported.
- The engine's functions have no parameters on record, so signature help and
  the call a completion writes have none for them.
- The grammar the editor colors with before the server answers knows the
  language's shape, not its names: a builtin and a script function look the same
  until the semantic tokens arrive.
- References and rename look includes up in `gsc.workdir` and `gsc.dumps` only,
  not in the folders above a script, so they need one of those to point at the
  root of the scripts.
- The first search over the workspace reads every script, a fraction of a
  second for a game's worth; the ones after only read what changed.
- A dump outside the workspace is not watched: a change there shows after the
  next edit or save.
