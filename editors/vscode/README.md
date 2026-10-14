# GSC language support for VS Code

A thin client for `gsc-lsp`, the language server built from this repository. The
server does the work: this extension starts it and passes the settings on.

What you get in `.gsc`, `.csc` and `.gsh` files:

- **Diagnostics.** Every syntax error of a script at once, and what the checker
  finds once it parses: unknown functions, misplaced `break`, duplicate names.
- **Semantic highlighting.** Functions, methods, parameters, macros, fields,
  script paths, and what a `#if` left out greyed like a comment.
- **Completion.** The functions of the script and of the ones it includes, the
  engine's builtin functions and methods, macros and keywords. Behind
  `maps\mp\_utility::` only the functions of that script.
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

## Settings

| Setting | Default | What it is |
|---|---|---|
| `gsc.serverPath` | `gsc-lsp` | The server executable, a full path or a name on `PATH`. |
| `gsc.game` | `iw5` | The game the scripts are for: `iw5 iw6 iw7 iw8 iw9 s1 s2 s4 h1 h2 t6 t7`. |
| `gsc.system` | `pc` | The system, which picks the builtin tables on the older consoles. |
| `gsc.workdir` | *(workspace)* | Where includes and headers are looked up. |

An include is looked for in `gsc.workdir`, then in every directory above the
script that includes it. A script opened from anywhere inside a tree of scripts
finds its neighbours with nothing configured.

## Limits

- The Treyarch games (`t6`, `t7`) have no table of builtins by name, so their
  builtins are not offered and unknown functions are not reported.
- There is no TextMate grammar: colors come from the server, a moment after a
  file opens, and not at all while the server is not running.
- A script that includes another is checked again when either is edited or any
  file is saved, not when the included one changes on disk behind the editor.
