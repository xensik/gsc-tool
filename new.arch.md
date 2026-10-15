# New architecture: one language layer, typed IR, two-axis back end

Status: proposal, nothing implemented. Written 2026-10-13, numbers measured at `8f1d6bd`.

This replaces the "two families, same shape, separate code" layout described in `CLAUDE.md`. That file calls the duplication deliberate. The measurements below support that for the assembler and disassembler and contradict it for the front end. `CLAUDE.md` should be updated as each step lands, not before.

## Progress

Branch `new-arch`. The old code and the oracle live in the worktree `../gsc-tool-old`, with the reference outputs in `../gsc-tool-old/reference`. `scripts/reference.sh` produces that tree, and the same tree for a new build to compare with `diff -r`.

- [x] Step 0. Old stage code, driver and tests removed. Reference tree generated.
- [x] Track A step 1. `location` with a file id, `sources`, `diagnostics`, the merged token set, `syntax` flags, `source_env`.
- [x] Track A step 2. Lexer and preprocessor in `src/gsc/lang`, with tests.
- [x] Track A step 3. The merged AST (131 structs, 127 node kinds) and the printer.
- [x] Track A step 4. The parser with recovery, and the driver with the `parse` mode. `parsed/` matches the reference tree byte for byte: 2160 of 2160 files for iw5, 839 of 839 for t7, with the same 1225 warnings and no errors on either side.
- [x] Track A step 5. The symbol index, and the names of the builtins for the engines that keep them by name.
- [x] Track A step 6. The checker: name resolution, the rules, and the rules for locals. It reports nothing on the 2160 iw5 and 839 t7 source files, in production and in dev mode, which is what the old compilers do on all of them but two t7 files.
- [ ] Track B step 1. The template spike. Not run: it exists to try MSVC, and there is none here. Nothing built so far is a template.
- [x] Track B step 2. The IR: one opcode enum of 248, typed operands, the layout type, text assembly. The Infinity Ward layout table and engine records.
- [x] Track B step 3, Infinity Ward half. Disassembler, assembler and the `.gscbin` container, with the `disasm` and `asm` modes. Across the 13 Infinity Ward corpora the 9,147 files that `disasm` then `asm` writes are byte for byte the ones the old tool writes.
- [x] Track B step 3, Treyarch half. Layout table, engine records for t6 (pc, ps3, xb2, wiiu) and t7 (bytecode 0x1C and 0x1B), disassembler and assembler, with `disasm` and `asm` for both games. The 4,731 files that `disasm` then `asm` writes for t6, t6 on PS3 and t7 are byte for byte the ones the old tool writes. On PS3 the new tool assembles 11 more: the old one lost them to an animtree value it could not write back.
- [x] Track B step 4. Both decompilers, on the new IR, AST and engine records, with the `decomp` mode. Across the 16 corpora the 13,889 files `decomp` writes are byte for byte the ones the old tool writes, and the logs agree on every file that fails and every warning.
- [x] Track B step 5. Both compilers, with the `comp` mode. `compiled/` matches the reference tree byte for byte: 2160 of 2160 files for iw5 and 837 of 839 for t7, the two that fail being the two the old tool fails on, with the same message. The same holds with `-d`. There is original source for those two games only, so every other engine's compiler was put to work on what `decomp` writes: across the 16 corpora both tools compile the same 13,853 of those files to the same bytes (`scripts/reference.sh ... recompile`).
- [ ] Track B step 6. JUP. Skipped for now: there is no header layout, opcode table nor corpus reference to port it from.
- [x] Typed operands end to end. The compilers emit them and the decompilers read them, and the text view the ports went through (`text_function`) is gone. Every tree is unchanged by it: 2,999 parsed, 2,997 compiled, 13,889 decompiled, 13,878 assembled, 13,853 recompiled, and the 2,997 developer maps.
- [x] The language server, `gsc-lsp`, and a VS Code extension that runs it (`editors/vscode`). Diagnostics from the lexer, the preprocessor, the parser and the checker; semantic tokens; completion of script functions, builtin functions and methods, macros and keywords, and of the functions of a script behind `path::`. Hover and go to definition for functions, builtins, macros, parameters, locals and included scripts, read off the tokens around the cursor and resolved in the checker's order; a function's hover carries the comment above its declaration. Over every name of iw5 `maps/_utility.gsc` and t7 `zm/_zm.gsc` that takes 3 to 4 ms a request, with no error. Completion also offers the parameters and locals of the function around the cursor, and the folders and scripts behind an include. A `gsc.dumps` setting adds the game's own scripts to where includes are looked up; the extension watches script files and the server reads the open documents again when one changes on disk. The extension ships a TextMate grammar for the colors before the first semantic tokens. Signature help for script functions; document symbols (functions, t7 classes with their methods, macros) and folding ranges read off the tokens; completion of directives, of macros behind a condition, of calls as snippets, and of the engine's methods first behind an expression. Over the 2,160 iw5 and 839 t7 scripts the symbols and folds come out well formed, and the only declarations missing from the outline sit inside block comments. A workspace index over every script under the workdir and the dumps, kept between requests and told when a script changes (the symbol index now records each script's includes, and can forget a script): references, document highlights and rename, with every call bound the way the checker binds it; workspace symbols; and a quick fix that adds the include of a script declaring an unknown function. Rename refuses what the dumps declare or call. On iw5 the 3,249 references to `flag_set` across 250 scripts come back in 0.4 s cold and 0.2 s after, and every call a plain text search finds beyond those sits in a comment or a string; the first workspace symbol search reads the 2,160 scripts in 0.4 s. A diagnostic carries a code for the reports a script may want to mute (`unknown-function`, `missing-include`, `unreachable-code`, ...); the server drops the ones a `// gsc-ignore:` or `// gsc-ignore-file:` comment mutes, and offers the comment as a quick fix. The checker reports unreachable code after a `return`, `break` or `continue`, and a statement right below the brace-less body of an `if` or a loop with the same indentation: over the corpus that is 87 and 16 warnings, and each of the 16 reads as the bug the rule is for. The command line prints these warnings too; the mute comments are the server's only. The extension shows the game in the status bar and picks it from the setting's own list; a compiled script under a source extension gets one report and no answers. The extension was run against a stand-in for the `vscode` API, still not inside VS Code. Opened through the server, the 2,160 iw5 and 839 t7 original scripts report no error and the same 1,225 warnings the command line does, in 3.5 ms a script on average with its tokens. The wire was checked against `vscode-jsonrpc` and `vscode-languageserver-protocol`, the libraries VS Code's own client is built on. The extension itself was not run inside VS Code here.
- [x] A run over a directory lets go of each script's text once it is done with it, and of an include's once its functions are listed: iw5 `parse` peaks at 11 MB and `comp` at 32 MB, where they were at 40 and 69 and the old tool at 21 and 30. Labels are numbers everywhere: the compilers number their own, the IR keeps ids, and what a jump becomes in the decompilers keeps the offset it goes to. Decompiling is 1.7 to 2.0 times as fast as the old tool, from 1.4 to 1.6 before. Every corpus tree is unchanged.
- [x] `utils::reader` and `utils::writer` move values with `std::memcpy` and `std::bit_cast` instead of casting pointers into the buffer, swap with the compilers' byte swap builtins, and decide whether to swap from the order of the data against `std::endian::native` instead of taking the host to be little endian. Reading and writing are one header template each, which inlines into the codecs. The writer grows as it is written instead of zeroing a 1 MB buffer for every script, and `read_cstr` stops at the end of the buffer. On their own, against the old code on the same mix of reads and writes: reading inlined is 6.9 times as fast and writing 2.3 to 4 times, while the byte copies alone, called out of line like the old ones, are as fast as the old casts. The writer grows on a path kept out of line; inlined into every write it made writing slower than before. End to end, `comp` went from 1.03 to 1.15 times as fast as the old tool on iw5 and to 1.19 on t7, and every corpus tree is unchanged.
- [x] A context per game again, the API a program for one game embeds: `iw5_pc::context`, `t7::context` and the rest, each built from its own game's tables and nothing else's. The lookups by game name moved out of the libraries into `gsc-catalog`, which only `gsc-tool`, `gsc-lsp` and the tests link. A program built from the shared sources and `src/gsc/engine/iw5_pc_*.cpp` alone links, runs, and carries iw5_pc's tables and no other's; one linked against the whole of `gsc-lang`, `xsk-gsc` and `gsc-utils` carries the same, 2.6 MB against the tool's 21 MB. Every corpus tree is unchanged by it.
- [x] What the old tool did and the branch did not: developer maps, zonetool mode, includes that only exist compiled, and `rename`. Each was run next to the old tool: the 2,997 developer maps of iw5 and t7 are the same bytes, and so is everything zonetool mode writes for iw5 (4,320 files compiled, 2,160 decompiled, 2,546 assembled). 40 iw5 scripts whose includes were only there as `.gscbin` compile to the same bytes, and to nothing once those are taken away. `rename` writes the same trees for h1 and iw8.

The checker run over the decompiled output finds three decompiler defects, all of them in the old tool's output as well. Nothing was changed for them yet, since the gate for the port was the same bytes as before:

- iw5 `maps/mp/gametypes/dd.gsc`, line 49: `level.ddbombmodel = [] setbombtimerdvar();`, a statement swallowed into an expression.
- t7 `linker_scripts/zm_exp/gamemode/grief/zm_grief.gsc`, line 1626: a jump left behind as `__asm_jmp( loc_71B6 )`.
- t7 `scripts/shared/vehicle_shared.gsc`, line 2204: a `default:` printed after the last statement of the case before it, inside its block.

t6 decompiles to 2216 files the checker accepts in full.

The two old trees were merged by paragraph, not by line: a function or struct only one side has is kept, one both have and agree on is kept once, and one they disagree on is resolved by hand. That left 13 conflicts in `ast.hpp`, 15 in `ast.cpp`, 17 functions in the printer and 33 in the parser. The scripts that did it are in `plan/` (gitignored): `pmerge.py`, `gen_printer.py`, `gen_parser.py`. They were run once. The files they wrote are maintained by hand from here on.

The branch builds `gsc-utils`, `gsc-lang`, `gsc-tests` and `gsc-tool`. The tool has `parse`, a new `check` mode that parses and checks and writes nothing, and `disasm`, `asm`, `decomp` and `comp` for the Infinity Ward games, t6 and t7. Every mode and switch of the old tool is back. t8, t9 and jup have no dialect and no engine record, and get "not implemented in this build".

Where the implementation departed from the text below, the text was updated. The notable ones:

- The engine tables of every game with a back end are in `src/gsc/engine`, renamed to the new opcode enum. The t8, t9 and jup stubs stay in `src/arc/engine`, unbuilt.
- The lexer has no `token::ERROR`. It reports and returns the closest valid token, or skips the bad input.
- Dev blocks are always tokens, and the lexer no longer tracks whether they are balanced. The parser has to, in step 4.
- One type per header. The first cut had folded small types into their user's file; they are split now, and only the AST node family shares a file.
- No error nodes in the AST. With panic mode the broken statement is left out of its list and the diagnostic says where. `stmt_error` and friends can come back if a consumer needs to know something was there.
- No `parse_result` type yet. The driver uses the parser directly, and `parser::ppr()` gives the skipped ranges and macros. The struct comes with its first user, the LSP.
- The declaration anchor is stricter than "a name at the start of a line". It is `name( ... ) {` starting a line, or a word only a declaration starts with. The parser grew a lookahead queue for that scan, used only then. Unindented statements are safe.
- Dev block balance is checked for the Infinity Ward dialects only. The old Treyarch lexer had the check commented out and its parser never looked, so checking there could reject files the old tool took.
- The per-game language data is a `dialect` table in `gsc-lang`: the name, the predefined macro and the syntax flags. t8, t9 and jup have no row, since nothing was checked against their source, and the tool says "not implemented" for them as before.
- **Call of Duty (`iw1`) is the syntax baseline,** and United Offensive (`uo`) speaks the same language: its compiler's messages are Call of Duty's. Call of Duty 4 (`iw3`) is its own set, read off KisakCOD's compiler (the parse tree kinds it builds, its errors, and `Scr_GetBuiltin`, which takes a script's own function over a builtin): `#include`, `waittillframeend`, `breakpoint`, `prof_*` statements, a `/# #/` block as a brace-less branch body (a statement of its grammar, rule for rule as in Call of Duty 2), block-scoped locals and an error for an unknown local, and no casts, no empty argument slots, no `do ... while`. Call of Duty 2 (`iw2`), read off CoD2rev's compiler, has the same grammar and the same set. Modern Warfare 2 (`iw4`) is iw3's set and what mw2-decomp's compiler adds to it: `foreach`, `childthread`, `thisthread`, `call` (a pointer only, `call [[ f ]]()`, where the flag takes any call), file constants, and builtin names a script cannot define ("Trying to override builtin function"); still no `do`, `#inline`, `?:`, casts or `[ a, b ]`. Its compiler has no `#define`, so its file constants draw no warning: the "use #define instead" one is the `deprecated_constants` flag, which iw5 and later set. Their dialects have no engine record and no bytecode: only the language server reads them, with builtin names from the meta database. Everything a later game added to the language is a `syntax` flag set by the games that have it: `#include`, `#inline`, `?:`, `foreach`, `waittillframeend`, `breakpoint`, `childthread`, `thisthread`, `call`, the `assert` and `prof_*` statements, `[ a, b ]`, tuple assignment, file constants, block-scoped locals, an error for a local never assigned, and builtin names a script cannot take. Three things the two have that iw5 lost are flags they set: `(int)`/`(float)` casts, a `/# #/` block as the body of a brace-less branch, and an argument left out, `f( , a )`. A rule is only taken from a script the game loads, a level that ships or an animscript, since a file nothing loads can hold errors. Its rules were read off the 807 scripts of its `.pk3`s, United Offensive's 315, and the error strings of its compiler in `codsp.exe`; the flags every later Infinity Ward game sets together are one set until a game between iw1 and iw5 gets a dialect. `parse` and `check` output on the iw5 and t7 corpora did not change. A method's name can now sit on a line after its object in every dialect: the old parser asked for one line, and a shipped United Offensive level splits them.
- Diagnostics print as `path:line:column: error: message`, one per line, with a note line for a macro use site. The old `[ERROR]:compiler:` prefix is gone.
- A `check` mode was added to the tool. The plan had the checker run inside `comp`, which does not exist yet, and the checker needed a way to run over the corpus.
- The checker reports into the same diagnostics sink as the parser. `analysis` holds the bindings only.
- The builtin name tables are built into `gsc-lang` now, through slim engine headers under `include/xsk/gsc/engine/` that declare the func and meth tables and nothing else. iw9 keeps its builtins by hash: there a name is a builtin when its hash is in the table, which is what the old tool went by. The Treyarch engines have no table, and the checker does not report unknown functions for them.
- Two old rules are not in the checker. The Treyarch "class not found" rule needs classes in the index. The t6 "constant already defined as local variable" rule needs the function's locals, and there is no t6 source in the corpus to try it on.
- **The round trip is compared with the old tool's, not with the original files.** Stock binaries keep leftover pointer bytes where a string or a call is patched in at load, and the old tool writes zeros there, so it reproduces only a few of them exactly: 12 of 1273 for iw5. `scripts/reference.sh` has a `roundtrip` step that produces what the old tool writes.
- **An operand holds its text, it is not interned.** `operand` is a variant of a number, a float, a string and a label. There is no string table per assembly and no `sym`. Intern if a profile ever asks for it.
- **Operands are flat.** A far call is two text operands and a count, not a `callref`. The layout of the opcode says what each one is, which is what made one text printer and one parser enough.
- **A label is the index of the instruction it stands before**, not a byte offset. The assembler works offsets out as it writes, with fixups for what is not known yet, so nothing has to compute instruction sizes ahead of time.
- **The Infinity Ward disassembler and assembler are plain classes.** They read and write the stack stream directly. The interface between an instruction set and a container is left until the second container exists and shows what it has to carry.
- **There is no `obj` container yet.** The Treyarch disassembler and assembler read and write the whole file, as the old ones did. Operands are aligned to their offset in the file, the tables point at them by that offset, and on t7 a string operand holds the pool offset of its text, so the code cannot be laid out before the pool nor apart from the file. The split wants three steps (collect the pooled strings, encode at a known base, write the tables) and a second user to shape it. That user is JUP, whose header nobody here has read: the old tree had a zero for its size. Split when JUP is ported.
- **The text of a Treyarch script** has a `name` line, an `include` line per include, and a function header that says no more than it has to: `sub:name`, `sub:name parameters flags`, or `sub:namespace name parameters flags`. An Infinity Ward script only ever has the first.
- **An animtree reference keeps its number.** `get_integer "tree" -1` is two operands. On PC the number is always -1. On PS3 it runs from 1 to 6, and the old tool, which took any other number for the name of an animation, failed to assemble those 11 files.
- **Instruction sizes are not tabulated.** The old `opcode_size` is gone: an instruction takes what its operands and their alignment take, on reading and on writing. Two opcodes that table gave a size the old reader did not read (`safe_set_variable_field_cached` and `prof_begin` on t7) are refused on a 64 bit engine, as no shipped script uses them.
- **One pass on writing.** The old assembler laid a function out once to learn the addresses and again to write it. The new one writes once and patches the jumps and the switch tables at the end of the function, as the Infinity Ward one does.
- **Two decompilers, not one with shared passes.** The plan had the structural passes shared from the start. Of the 59 functions the two old decompilers have in common by name, 5 have the same body, 78 lines of about 6,400: one tracks locals through scopes and the other does not, and their loops, ifs and switches are recognized from different bytecode shapes. They were ported as `iw::decompiler` and `arc::decompiler`, by script (`plan/gen_decompiler.py`, run once) and then by hand.
- **The decompilers read typed operands.** They were ported by script (`plan/gen_decompiler.py`, run once) and by hand through a text view of each function, so the port could be checked line for line, and then moved onto the operands themselves, each asked for as what its layout says it is: `num`, `str`, `real`, `target`. A switch table is read from the instruction, and the `stmt_jmp_endswitch` node no longer carries a copy of it as text. What a jump becomes is still a node that knows its target by name, `loc_` and an offset, since that is what the passes that rebuild ifs and loops compare.
- **The compilers emit typed operands**, as `iw::compiler` and `arc::compiler`, ported by script (`plan/gen_compiler.py`, run once) and by hand. A literal is turned into a number where it is emitted, the way the old assemblers read it back from text: a 32 bit integer in any base and cut to size, the rest in decimal. An instruction is known by its place in the function while it is compiled, where the old compilers tracked byte offsets through a size table: the assembler is the only one that knows offsets now. A label is still a name of the compiler's own making while it compiles (`loc_1`, with an empty name for none, which is how the scopes keep their break and continue targets), and becomes a label id where a jump is emitted. Two labels on one instruction are two ids, so the old pass that rewrote earlier jumps to share one is gone.
- **The Infinity Ward compiler takes the checker's analysis.** What a function name stands for (this script, another one, the engine) comes from the bindings, and the compiler no longer loads includes nor keeps the builtin tables. The checker runs first and its errors stop the compile. What the compiler still checks on its own is reported to the same list, with the place, before it gives up on the script.
- **The Treyarch compiler does not need the analysis.** Its calls are imports the game resolves when it loads the script. It reads other scripts for one thing, a base class declared in a `#using`, and parses those through the source table.
- **Two engine questions are answered by the opcode table instead of a flag**: whether `!` after `&&` has its own opcode, and whether there are unsigned 32 bit literals. `iw::engine::has_opcode` says so.
- **The compiler does not share the scope steps with `scope_checker` yet.** Both carry a port of the same algorithm, one to report and one to emit. Folding them is the next thing to do here, and the corpus check is in place for it.
- **Three things the driver does differently from the old one**, all on purpose. `disasm -z` writes `.gscasm`, where the old tool wrote assembly text into a `.gsc`. `rename` keeps `fx_zones.csc.gscbin` under that name, where the old tool cut it down to `fx_zones.gscbin` and wrote it over the server script of the same name (5 files lost in s4). And a compiled include named by its id is looked for in the working directory, next to the ones named by path, where the old tool looked in the current one.
- **`rename` is refused once per run** for iw9 and the Treyarch games, which know their scripts by hash. The old tool said so per file for Treyarch and did nothing, silently, for iw9.
- **A developer map is its own type**, `devmap`, that either assembler fills when it is handed one.
- **The language server keeps no syntax tree.** The plan kept the trees of open documents. A document is read again on every edit, includes and all, and what the editor asks about in between is a small summary: the reports, the functions it declares, what it includes, its macros and the ranges its `#if`s left out. Reading a script takes a few milliseconds, so nothing is cached yet (`lsp::unit` says where to start when that changes).
- **Tokens are told apart from the token stream**, not from the tree as the plan had it: a name before `(` is a function, behind `.` a field, in front of `::` a script, and so on, with the builtin tables and the macro list for the rest. It cannot tell a local from a field of a class, and it does not need a script that parses.
- **Completion does not narrow by what stands before the cursor**, apart from `path::`. Functions and methods are both offered, each marked as what it is.
- **An include is looked for above the document** as well as in the working directory, so a script opened from anywhere inside a tree finds its neighbours with nothing configured. A document open in the editor is read from the editor.
- **JSON is a small type in `gsc-utils`**, not a dependency: about 400 lines with its tests, and marked with what to swap it for.
- **The keyword tables moved out of the parser** into `lang/keywords`, where the parser and the server both ask what a word is in a dialect.
- **A game is a context, again, and nothing in the libraries names a game.** The first cut had one loader per family that knew every game by name (`iw::engine::load`, `builtins::load`), which made every table a dependency of whoever used either. A program for one game now names its context, `iw5_pc::context`, the way programs embedding the old tool named `iw5_pc::context` before. `iw::context` and `arc::context` carry what all games share: the engine record, the dialect, the builtins, `compile`, `assemble`, `disassemble`, `decompile`, `print`, and `add_function`/`add_method` for builtins the program implements itself. The tool and the server, which serve every game, ask `gsc-catalog` for a context or a builtins table by name.
- **The files of one game** are `src/gsc/engine/<engine>_*.cpp`: `_code` and `_context`, `_func`, `_meth`, `_token` and `_builtins` where the game has names, `_hash` and `_path` on iw9 and the Treyarch games, `_crypt` on iw8. The front end needs only `_func`, `_meth` and `_builtins`, which is what `gsc-lang` builds of them.
- **The back end has one exception type**, `gsc::error`, in place of the old six.
- **A bug in `utils` came out of this.** `writer::write_i24` wrote four bytes on little endian targets and zeroed the byte after the value. The old assembler wrote in order and overwrote that byte right away. Patching an offset afterwards does not, and half the corpus came out wrong until it was fixed. `reader::read_i24` read four bytes the same way.
- The four `is_special_stmt` predicates take a flag. The old arc versions counted a do-while and the gsc ones did not, and the printers use them to place blank lines, so the merged printer has to say which.
- A newline inside a block comment used to count as a column of the next line, so a token after `*/` on the comment's last line was one column off. That is fixed. Developer maps record columns, so they can differ from the old tool's in that one case.

## Goals

1. One code bundle for all 15 games instead of the mirrored `xsk::gsc` and `xsk::arc` trees.
2. Support JUP (MWIII), which uses the Treyarch file envelope with Infinity Ward opcodes.
3. A normalized opcode enum and typed instruction operands, replacing `std::vector<std::string>`.
4. A front end that an LSP server can reuse: collected diagnostics, error recovery, syntax highlighting, completion.

## Ground rules

This is a reimplementation in a new tree, not a step-by-step migration of the old one.

- **Free to change.** Directory layout, class interfaces, the text assembly format, and the whole test suite.
- **Must still match the old tool.** Compiled and assembled binaries byte for byte, and decompiled source text.
- **Ported, not retyped.** The bodies of the compiler and decompiler. They hold rules read off shipped bytecode, and the T7 ones were derived next to original source. Move the code and adapt it to the new IR.
- **Oracle.** Build the old `gsc-tool` once from `8f1d6bd` and keep its outputs for the whole corpus as the reference tree.

## Summary

- GSC is one language with dialects. The lexer, preprocessor, parser, AST and printer become plain non-templated code in their own library, `gsc-lang`.
- The intermediate representation (opcode, operand, instruction, function, assembly) becomes plain non-templated code with one opcode enum.
- The back end is templated in the style of the mold linker, on two independent axes: instruction set and container.
- Engines stay runtime data. Feature flags stay runtime checks.

```
source ──→ lexer ──→ preprocessor ──→ parser ──→ AST
AST ──→ checker ──→ analysis
AST + analysis ──→ compiler<I> ──→ IR ──→ codec<I> ──→ container<C> ──→ file

file ──→ container<C> ──→ codec<I> ──→ IR ──→ decompiler<I> ──→ AST ──→ printer ──→ source
```

The checker is a stage of its own between the parser and the compiler. Constant folding is part of the compiler.

## Measurements

### Duplication per mirrored file pair

Identical lines after normalizing the namespace. Share is identical lines over the mean file size.

| stage | gsc | arc | identical | share |
|---|---|---|---|---|
| `lexer.cpp` | 625 | 673 | 611 | 94% |
| `preprocessor.cpp` | 1639 | 1730 | 1540 | 91% |
| `common/token.cpp` | 192 | 224 | 180 | 86% |
| `common/ast.cpp` | 928 | 1096 | 850 | 83% |
| `printer.cpp` | 1433 | 1730 | 1289 | 81% |
| `common/ast.hpp` | 1215 | 1458 | 1060 | 79% |
| `parser.cpp` | 2293 | 2647 | 1910 | 77% |
| `compiler.cpp` | 3119 | 2770 | 1475 | 50% |
| `decompiler.cpp` | 3239 | 3224 | 1646 | 50% |
| `disassembler.cpp` | 633 | 813 | 220 | 30% |
| `context.cpp` | 1026 | 507 | 201 | 26% |
| `assembler.cpp` | 625 | 1093 | 222 | 25% |

Hand-written code in `src/gsc` and `src/arc` totals about 32.6k lines. About 10.1k of those exist twice, line for line.

### Other facts

- **AST.** 85 node types are shared, 14 are IW only, 32 are arc only. Of the 85, 77 have identical definitions. The 8 that differ are `call decl_function expr_animation expr_binary expr_parameters node stmt_break stmt_foreach`.
- **Opcodes.** 204 in gsc and 143 in arc. 56 are spelled the same. After normalizing case, underscores and 15 renames such as `OP_equality` and `OP_Equal`, 99 match. The union is 248.
- **Operand layout is written three times per family**, in `context::opcode_size`, the assembler and the disassembler. That is 534 case labels in gsc and 438 in arc.
- **String operands.** The back end has about 99 `std::sto*` calls and 346 `data[n]` reads. A bad literal fails in the assembler as `std::out_of_range` with no source location.
- **Decompiler structural passes.** `decompile_loops` through `find_location_index` is 947 lines, 560 identical, with zero `opcode::` references. They only touch the AST.
- **Headers.** Six are byte-identical: `location space define lookahead buffer exception`.
- **Feature flags.** The two sets share one name, `foreach`. Every front-end difference in arc is gated by `size64`, which separates t6 from t7 inside the same family.
- **Parser errors** go through three throw sites: `expect` with 158 callers, `error()` with 31, and one direct throw. The lexer has 30 throws and the preprocessor 53.
- **Locations.** A `location` is 32 bytes and holds a `std::string const*` filename that points at a key of `header_files_` in the context.
- **Macros.** Expanded tokens carry the position of the macro definition. The `MACROBEGIN` and `MACROEND` markers that know the use site are consumed inside the preprocessor.
- **Comments** are dropped by the lexer. Identifiers are lowercased and turned into keywords only in `parser::read_token`.
- **Includes.** `context::load_include` parses an included file and caches its function names forever in `include_cache_`. It falls back to disassembling a compiled include.

## Libraries and layout

```
gsc-utils
gsc-lang    lexer preprocessor parser ast checker printer diagnostics sources index   no opcode, no context
xsk-gsc     ir compiler decompiler codec container engines                    depends on gsc-lang
gsc-tool    gsc-lang + xsk-gsc
gsc-lsp     gsc-lang + the language half of the engine tables
```

`xsk-arc` goes away. Everything lives in namespace `xsk::gsc`.

```
include/xsk/gsc/
  lang/     token ast lexer preprocessor parser checker printer diagnostic source index
  ir/       opcode operand assembly layout                       plain structs
  target.hpp                                                     tags, traits, concepts
  context compiler decompiler assembler disassembler container   templates
src/gsc/
  lang/*.cpp                                  compiled once
  ir/*.cpp                                    compiled once
  context.cpp compiler.cpp decompiler.cpp     generic bodies plus explicit instantiations
  isa/iw/    compiler decompiler layout
  isa/arc/   compiler decompiler layout
  container/ bin.cpp obj.cpp
  engine/    data tables, opcode names updated by script
```

## Language layer

Plain structs, compiled once, no dependency on opcodes or `context`.

### Dialects

- **Tokens and AST are the union of both sets**, 131 node kinds. A node one dialect lacks is never produced by its parser. `expr_istrue` and classes already work this way per engine. The 8 shared nodes that differ get merged fields.
- **A `syntax` flag set** replaces the feature checks the front end reads. From arc that is `size64 spaces refvarg foreach`, from gsc `waitframe boolfuncs foreach`.
- **Keyword tables are per dialect**, applied in `parser::read_token` where keywords are resolved today. `class new const var function private` must stay identifiers in IW scripts, and `call childthread thisthread waitframe istrue` in arc ones. This is the main correctness trap of the merge.
- **`source_env`** is a concrete struct with the syntax flags, build, engine macro name, source table and diagnostics sink. Lexer, preprocessor, parser and printer take it instead of `context*`.

Two things to settle before merging:

- Dev blocks. Decided: `/#` and `#/` are always tokens. The old gsc lexer also rejected nested and unmatched blocks, but a header spliced into a block has a lexer of its own, so that check moves to the parser.
- `src/gsc/parser.cpp:178` computes instruction sizes for text assembly. The old text assembly code in the parser and printer is dropped. The IR gets a new one, described under "Text assembly".

Which side to start each file from: the gsc lexer and preprocessor are the more recently cleaned ones, with const-correct signatures and structured bindings. The arc ones have the extra dialect features and the UTF-8 BOM skip. Start from gsc and add the arc features behind `syntax` flags.

### Source table and locations

`location` carries a `u32` file id instead of a filename pointer. An LSP must replace a header when it changes on disk or in an unsaved buffer, and today that would dangle every location held by an AST or a diagnostic.

- `location` shrinks from 32 to 20 bytes on every token and node.
- The source table maps id to path, text and version, with unsaved buffers layered over disk. It replaces `header_files_` and `fs_callback`.
- The lexer keeps counting columns in bytes and from 1. The LSP server converts to what the client negotiated.

### Diagnostics

```cpp
struct diagnostic
{
    enum class level : u8 { error, warning };
    level severity;
    location loc;
    location expanded_from;   // macro use site, empty outside an expansion
    std::string message;
};

struct parse_result
{
    program::ptr ast;                      // never null, may hold error nodes
    std::vector<diagnostic> diagnostics;
    std::vector<location> inactive;        // #if branches the preprocessor skipped
    std::vector<macro_info> macros;        // name, params, definition site
};
```

- **Lexer.** It never throws. Each of the old 30 throws is a report, after which the lexer returns the closest valid token or skips the bad input. A malformed number eats its own tail, so one bad literal is one error and one token.
- **Preprocessor.** It never throws. An error drops the rest of the directive's line, or the expansion under way. Internally it unwinds with a private exception that is caught in `process()`. Conditional directives keep their place on the stack when their own line is bad, so one bad `#if` or a second `#else` is one error and the `#endif` still matches.
- **Macro use sites.** The preprocessor exposes its current expansion site and the parser copies it into `expanded_from`. The token layout does not change.
- **CLI.** It prints every diagnostic and fails the file. The compiler refuses a program that has errors, so error nodes never reach `emit_*`.
- **No throwing entry point.** `parse` returns a `parse_result` and nothing else. Tests assert on the diagnostics list.

### Recovery

Start with panic mode and keep exceptions as the internal unwind. The three parser throw sites stay, and two loops catch.

```cpp
while (!check(token::RBRACE) && !check(token::EOS))
{
    try
    {
        list->list.push_back(parse_stmt());
    }
    catch (comp_error const& e)
    {
        // ponytail: panic mode, one error per statement. If cascades show up,
        // make expect() insert the missing ';' or ')' and carry on.
        report(e);
        list->list.push_back(stmt_error::make(tok_.pos));
        synchronize_stmt();
    }
}
```

- **Statement level.** Skip to a `;` or `}` at the brace depth where the error started, or past a nested block that closes back to it.
- **Declaration level.** A missing `}` normally swallows the rest of the file. Before each statement the parser checks whether a function declaration starts there: `name( ... ) {` at the start of a line, or `function`, `autoexec`, `private`, `codecall`. If so it reports the missing brace once and unwinds to the top level, which reads the declaration as one. The same test tells the top level where to resume after an error of its own.
- **Never standing still.** An error on the very token that opened a declaration advances past it before resuming.

### Checker

A stage in `gsc-lang` between the parser and the compiler. It enforces the rules the grammar cannot express, resolves names, and runs the flow check. It needs builtin names and the symbol index, and no opcode.

```cpp
struct analysis
{
    std::vector<diagnostic> diagnostics;
    std::unordered_map<node const*, binding> bindings;    // what each name refers to
    std::unordered_map<node const*, function_info> functions;   // params and locals per function
};

auto check(program const& prog, source_env const& env, index const& idx) -> analysis;
```

- **The AST is not modified.** An AST depends on the text of one file. An analysis also depends on the index and the engine tables, so it goes stale when another file changes while the AST does not. They are separate objects for that reason. The side table keyed by node is the pattern the IW compiler already uses for `scopes_`.
- **The compiler takes both.** `compile(program const&, analysis const&)` refuses to run when the analysis holds an error.
- **`comp` runs the checker. `parse` does not**, so it stays a pure syntax round trip.

#### Rules that move out of the compiler

The gsc compiler has 45 throws with 36 distinct messages. About two thirds are rules about the source, not about bytecode.

- **Context rules.** `illegal break statement`, `illegal continue statement`, `illegal case statement`, `illegal default statement`, `missing case statement`, `case type must be int or string`, `invalid lvalue`, `invalid array lvalue`, `illegal waittill param`, `builtin calls can't be threaded`, `condition can't be always false`, `cannot put #using_animtree inside developer comment`.
- **Declarations and names.** `duplicated constant`, `duplicated include file`, `function name '{}' already defined as local function`, `already defined as builtin`, `variable name already defined as constant`, `class '{}' not found`, use of an animation with no `#using_animtree`.
- **Flow.** `local variable '{}' not initialized`.

What stays in the compiler: the `unknown statement` and `unknown expression` defaults, which are internal errors, and anything that depends on encoding.

The ported compiler keeps its own throws at first. Each one becomes an internal error once the checker covers its rule. Until then the checker is validated against the compiler: on the corpus it must accept every file the compiler accepts.

#### Name resolution

Today `resolve_function_type` and `is_includecall` inside the IW compiler decide whether a call is local, far or builtin. That moves here, and three users read the result:

- the compiler, to pick the call opcode,
- the LSP, for the builtin and script call token roles and for go to definition,
- the checker itself, for the unknown function diagnostic.

Constants resolve here too. Both compilers keep a `constants_` map and look identifiers up in it at emit time.

One limit: the arc engines know builtins only through a hash table that mixes every name. An unresolved call in an arc script may be a builtin or live in a script outside the index, so it cannot be an error there.

#### Locals

Built, as two pieces, because the two dialect families do not share a model.

**Infinity Ward: `scope_checker`.** The rule first written here, a three state analysis, was wrong. Reading the old scope code showed what `init` means there: the slot exists, not that a value was assigned.

- After a loop, every local the body assigns is readable. The compiler creates them before the loop.
- After a plain `if`, a local assigned only inside it is not visible at all.
- After `if` and `else`, a local is visible when every branch that falls through has it. A branch that ends in `return`, `break` or `continue` does not count.
- A `switch` passes its locals up only when it has a `default`.

So the rule is the old algorithm, and `scope_checker` is a port of it: the pre-pass (`process_*`) and the scope steps of the 13 `emit_*` functions, in the same order, emitting nothing. `scope` is the old struct unchanged. It was checked case by case against the old compiler: 43 small scripts, same verdict and same message on each.

**Treyarch: `frame_checker`.** Every local of a function sits in one frame, so a name is a local when anything in the function assigns to it.

- Reading a name nothing assigns is an error, `local variable '{}' not found`. The old compiler had this rule, and 25 small scripts get the same verdict from both.
- Reading a local before any assignment that could reach it is a warning. This is new. It only fires when no assignment comes earlier in the text, and a loop counts everything its body assigns as assigned from the top. `isdefined( x )` never fires it.
- That warning fires zero times on the 839 shipped t7 scripts, so it stays a warning and stays on.
- A method of a class is skipped. A name in it can be a member of the class or of one it extends, and classes are not in the index.

**Shared with the compiler later.** The compiler port in track B needs the Infinity Ward scope steps to number the slots. They should become one piece of code then, with `scope_checker` recording what the compiler emits from. Byte-identical output is what will check that, so it is not attempted before the compiler exists.

Neither piece fills a per-function table of locals for the LSP yet.

### Symbol index

The index maps a file to its functions, with name, params, location and doc comment. That is the query `include_cache_` answers for the compiler today. One index serves the compiler and the LSP, and `include_cache_` goes away.

- Keep ASTs only for open documents. The comment in `include/xsk/utils/pool.hpp` already warns about holding many programs alive.
- The fallback that disassembles a compiled include becomes a provider callback. Stock scripts with no source still resolve, and `gsc-lang` does not link the back end.

### LSP features

**Highlighting.** Semantic tokens need the file as written, without include splicing or macro expansion.

- Run the lexer alone over the open file, with a new option that emits comment tokens. That includes the `/@ @/` doc blocks.
- Look up each identifier by location in the AST to get its role: declaration, script call, builtin call, method, parameter, local or macro.
- The `inactive` ranges let the editor grey out skipped `#if` branches.

**Completion.** Take the context from the tokens before the cursor, not from the AST. Code is broken at the cursor most of the time, and with panic mode that statement is a `stmt_error`.

- After `path::`, offer the functions of that file.
- After an expression and a space, offer methods.
- Otherwise offer builtins, local functions, included functions and macros.

**Diagnostics.** The server reports lexer, preprocessor, parser and checker diagnostics. The compiler does not run inside the server.

**Data gaps**, neither of them architecture:

- The arc engines have one hash table per game mixing all names. Nothing separates builtin functions from methods or fields, so method completion cannot be filtered there.
- No table in either family records argument counts.

### Builtin database

`meta/` holds what each engine's builtins take, give back and do, for every engine from `iw1` to `jup` (`meta/README.md`). The engine tables say a builtin exists; the database says what it is.

- One layer per source per engine (`meta/<engine>/sources/*.json`), merged into `builtins.json` with each field taken from the source trusted most for it: the engine's own code for counts and types, the documentation for names and prose.
- `scripts/meta.py` merges, checks and generates constexpr tables (`src/gsc/meta/engine/<engine>.cpp`) into `gsc-lang`, one function per engine; `catalog::library_of` is the only place that names them all.
- Types are `meta::builtin`, `meta::param`, `meta::value_type` (a bit set), and `meta::library` (sorted, found by binary search).
- The checker reports `builtin-arg-count` when the counts come from a `native` or `manual` source. The server shows parameters, types, returns and examples in hover, signature help and completion.
- [x] Scaffold: types, merge and generate, checker rule, LSP use, a fixture in the tests.
- [x] `iw2`, 293 builtins curated by hand from the CoD2rev decompilation, the multiplayer server only, its `sources/` dropped. The game's 622 scripts pass 23,265 calls, 2 too few (`getent( self.target )`); the single player scripts call 232 names the server has not. In the language server the 65 multiplayer scripts draw one report, that `getent`; the rest add the single player builtins as unknown functions and 2 syntax errors of their own, in traverse scripts nothing loads (`stairs_down.gsc` misses a `;`, `stairs_up.gsc` writes `self endnode.origin`).
- [x] `iw3`, 813 builtins from KisakCOD, its single player and multiplayer builds as two layers; where the builds take other arguments the merge takes what either takes. The importer reads a build as CMake lists it, decides `#ifdef` by the build's defines, finds tables and helpers by file, and follows Hex-Rays' shapes of a count test (path conditions, switches, early jumps, unsigned arithmetic).
- [x] `iw4`, 725 builtins curated from mw2-decomp by hand, multiplayer only, its `sources/` dropped. The 291 multiplayer scripts of a fastfile dump pass 10,615 calls; in the language server they draw 3 errors, each a script's own (`getent( self.target )`, a missing `;` in `dd.gsc`, and `_copter.gsc`, which nothing loads, defining `abs`).
- [x] `iw6`, 1163 builtins curated by hand from the IDA database of the Ghosts dedicated server, its `sources/` dropped; the 621 stock scripts, decompiled into `data/raw/iw6`, draw one error and one warning about builtins, both the scripts' own (`getent( self.target )`, `randomint( 0, n )`).
- [ ] More sources: the iw5 Xbox database (its dumps are here, its tables are not), the CoD4 and World at War mod tools documentation (`docs`), argument counts from the corpus (`callsite`)., IDA exports for the engines with no source (`native`), mod tools documentation (`docs`), argument counts from the corpus (`callsite`).
- [ ] The command line passes no library to the checker yet: linking every table into `gsc-tool` is the cost, a table per game context the way.
- [ ] Engine fields (`self.origin`, `level.players`) and their types, the same way.

### LSP backlog

What gscode has and this server does not, in the order the pieces depend on each other:

1. With the database: builtin docs, signatures and argument checks everywhere (above); a `sys::`-style namespace for the engine's functions on Treyarch.
2. Formatting, on the printer, if a parse and print keeps comments and blank lines; whitespace only, refusing a file with syntax errors, checking its own output.
3. Lints on the workspace index: unused `#include`/`#using`, unused locals and parameters, too many arguments to a script function, duplicate and non-constant `case` labels, a statement with no effect, division by a literal zero; organize imports.
4. Navigation: call hierarchy, selection range, document links on include paths, code lens with reference counts, semantic token deltas and ranges.
5. Fields: `level.x` and `self.x` as a workspace vocabulary of writes, for completion, references, rename and definition.
6. Completion that imports: a function from a script not included yet, adding the `#include` or `#using`.
7. Type flow: inferred local types in hover and inlay hints, parameter name hints at calls. Needs the database's return types.
8. Diagnostics for closed files across the workspace; `#pragma disable`/`restore` regions on top of `gsc-ignore`.
9. Extension: snippets, ScriptDoc generation, rewriting includes when a script is renamed.

## Intermediate representation

Plain structs, shared by every target.

### Normalized opcode enum

One `enum class opcode : u16` with 248 values.

- **Two opcodes merge only when the stack effect matches.** Operand layout may differ per instruction set, because it lives in a table and not in the enum.
- **The 26 IW short forms stay distinct.** `EvalLocalVariableCached0..5` and `CallBuiltin0..5` must survive, or `disasm` then `asm` stops being byte-identical.
- **Names are `snake_case` with no `OP_` prefix and avoid C++ alternative tokens.** `opcode::not`, `opcode::and` and `opcode::return` are illegal. Use `bool_not`, `bit_and`, `ret`.
- **Old `.gscasm` files stop assembling.** No alias table for the old names. The old-to-new mapping is a throwaway aid for porting the compiler and decompiler.

### Typed operands

```cpp
struct sym { u32 id; };       // index into assembly::strings
struct label { u32 id; };
struct local { u8 slot; sym name; };
struct callref { sym space; sym name; u8 argc; u8 flags; };   // far path or namespace
struct animref { sym tree; sym name; };
struct vec3 { f32 x, y, z; };

using operand = std::variant<i64, f32, vec3, sym, label, local, callref, animref>;

struct instruction
{
    u32 index{};
    u16 size{};
    opcode opcode{};
    u32 first{};              // into function::operands
    u16 count{};
    sourcepos pos{};
};
```

- **Strings are interned once per assembly.** That keeps `operand` at 16 bytes and trivially copyable. The arc assembler already keeps this structure as `strpool_`.
- **Operands live in one vector per function.** Switch tables and `FormalParams` lists are variable length, and a span into that vector covers them with no second mechanism and no allocation per instruction.
- **Unresolved hashes keep their string spelling in the pool.** The AST and printer need that text anyway.
- **A `label` indexes a per-function table** whose entries hold both the byte offset and the instruction index. The codec needs the first, the decompiler and a later interpreter need the second.
- **Conversions move to the AST boundary.** The compiler turns a literal into a number once and reports a bad one with its source location.
- `function` and `assembly` take the union of the fields both families use today: `id`, `params`, `flags`, `space`, `name`, `includes`.

### Layout table

```cpp
enum class enc : u8 { none, imm8, imm16, imm32, imm64, f32, vec3, str, istr, name, local, argc,
                      jump, call_local, call_far, call_builtin, import, anim, params, switch_table };

struct layout { std::array<enc, 2> ops; };

// one row per opcode, one table per instruction set
constexpr auto layouts = std::array<layout, opcode_count>{ /* ... */ };
```

- One table per instruction set replaces `opcode_size` and the per-opcode switches of the assembler and disassembler.
- Each `enc` has three small functions: width, decode and encode, all taking the feature flags.
- Quirks stay inside those functions: the big-endian `GetVector` that repeats the opcode in its alignment byte, the 8-byte iw9 switch entries, the t7 `code16` jump rounding.

### Text assembly

A new format, with one printer and one parser for every target, both driven by `enc`.

- The operand's `enc` decides its spelling: a quoted string, a number, a `loc_` label, a call reference.
- The file carries everything the container needs: script name, includes, and per function the namespace, param count and export flags. Then `disasm` followed by `asm` reproduces the input for `obj` targets with no side input. Today the arc assembler takes the script name as a separate argument.
- Instruction sizes come from the layout table, so the parser never computes them.

## Back end

### Two axes

A "family" bundles two things that JUP separates.

| target | instruction set | container | engines |
|---|---|---|---|
| `iw_bin` | `iw` | `bin`: `.gscbin`, or `.cgsc` plus stack | iw5 iw6 iw7 iw8 iw9 s1 s2 s4 h1 h2 |
| `arc_obj` | `arc` | `obj`: `\x80GSC` header with export, import and fixup tables | t6 t7 t8 t9 |
| `iw_obj` | `iw` | `obj` | jup |

### What is templated

- **`compiler<I>` and `decompiler<I>`**, where `I` is the instruction set.
- **`assembler<T>`, `disassembler<T>`, `context<T>`**, where `T` is a target naming an instruction set and a container.
- **`container<C>`**, with two implementations.

```cpp
// include/xsk/gsc/target.hpp
struct iw
{
    using feature = iw_feature;
    using fold_t = i64;
    struct scope;                // block scope with slot allocation, empty struct for arc
    struct compiler_state;       // scope map, break and continue lists
    static constexpr std::array<opcode, binary_op_count> binary_ops = { /* ... */ };
};
struct arc { /* same member names, arc values */ };

struct bin {};
struct obj {};

struct iw_bin { using isa = iw; using container = bin; };
struct arc_obj { using isa = arc; using container = obj; };
struct iw_obj { using isa = iw; using container = obj; };

template <typename I> concept is_iw = std::same_as<I, iw>;
template <typename I> concept is_arc = std::same_as<I, arc>;
```

```cpp
// include/xsk/gsc/compiler.hpp
template <typename I>
struct compiler
{
private:
    // generic, defined in src/gsc/compiler.cpp
    auto emit_expr(expr const& exp) -> void;
    auto emit_expr_binary(expr_binary const& exp) -> void;   // I::binary_ops replaces two 20-case switches
    auto fold_expr(expr const& exp) const -> std::optional<std::variant<typename I::fold_t, f32>>;

    // per instruction set, declared here, defined only in src/gsc/isa/<i>/compiler.cpp
    auto emit_stmt_while(stmt_while const& stm) -> void;

    // one instruction set only
    auto emit_decl_class(decl_class const& cls) -> void requires is_arc<I>;
    auto emit_expr_tuple(expr_tuple const& exp) -> void requires is_iw<I>;

    typename I::compiler_state state_;
};

// src/gsc/isa/iw/compiler.cpp
template <>
auto compiler<iw>::emit_stmt_while(stmt_while const& stm) -> void { /* ... */ }

// src/gsc/compiler.cpp, last lines
template struct compiler<iw>;
template struct compiler<arc>;
```

### Mapping to mold

| mold | here |
|---|---|
| target struct `E` | instruction set `I`, target `T` |
| `Context<E>`, `InputSection<E>` | `context<T>`, `compiler<I>` |
| `arch-x86-64.cc` member specializations | `src/gsc/isa/iw/*.cpp` |
| `is_x86<E>`, `if constexpr` | `is_iw<I>`, `is_arc<I>` |
| `InputSectionExtras<E>` | `I::compiler_state` |
| one object per target via `MOLD_TARGET` | explicit instantiation at file end, premake unchanged |
| relocation scan against the output file | `enc` codecs calling the container's reference sink |
| `redo_main<E>` chosen from machine type | `run<T>` chosen from `game` |

### Where a difference goes

1. Differs by engine inside an instruction set: runtime feature flag, as today.
2. A few lines differ inside a shared function: `if constexpr (is_iw<I>)`.
3. The whole function differs: declared in the template, specialized in `isa/<i>/`.
4. Exists for one instruction set: `requires` on the declaration.
5. State for one instruction set: `I::compiler_state`.

### Codec and container

The assembler and disassembler each mix both axes today. They split in two.

An IW string operand writes placeholder bytes to the script and appends the text to the stack stream, at about 28 `stack_.write` sites. A Treyarch one writes an aligned placeholder and records a fixup. That difference is the whole boundary between the axes.

```cpp
template <typename C>
concept ref_sink = requires(C c, sym s, callref f, animref a, u32 at)
{
    c.string_ref(s, at);
    c.call_ref(f, at);
    c.anim_ref(a, at);
};
```

- The `bin` container appends to the stack stream in encounter order.
- The `obj` container records a fixup and builds the tables at the end.
- JUP is the IW layout table feeding the `obj` sink.
- `assembler<T>` and `disassembler<T>` shrink to a loop over the layout table, instantiated three times.

### Per stage

- **Decompiler.** The structural passes become shared code over the unified AST. `decompile_instruction`, with 163 and 142 opcode cases, stays per instruction set.
- **Compiler.** Dispatch switches, label helpers, `emit_opcode`, `fold_expr` and literal emitters are shared. Control flow emitters stay per instruction set, because IW allocates local slots per block and arc creates every local in the prologue.
- **Constant folding stays inside the compiler**, as its own function per instruction set. It is not an optimization. It reproduces what each stock compiler folded, and the rules differ: IW folds through parentheses and arc does not, arc also folds `!`, `~`, `true` and `false`, and the integer width is 64 against 32 bits. It runs lazily at emit and never rewrites the AST. An AST pass would also make the printer and the LSP see folded source.
- **Scope parameter.** The IW compiler threads `scope& scp` through more than 100 signatures and arc does not. Every emitter takes `typename I::scope&` so the dispatch switches can be shared. For arc that is an empty struct and the parameter stays unnamed. The IW compiler is ported with its signatures intact.

### Engines and driver

Engines are not template parameters. One instantiation per engine would compile about 17k lines of stage code 15 times. It also breaks on t7, where `main.cpp` picks `0x1B` or `0x1C` per file from the header byte. The roughly 220 feature checks cost nothing at runtime.

- An engine is a data record with a language half and a bytecode half. The language half holds dialect flags, the engine macro name and builtin names. The bytecode half holds opcode ids, hashes and feature flags.
- The driver gets one `run<T>` and one set of `*_file<T>` functions.
- The 15 `init_*` switch clones collapse into a table of `{game, mach, factory}`.
- In the tests, `fam<Ctx>` disappears.

## Order of work

The oracle and the porting source are one worktree of the old code. The new tree is built bottom up on a single branch off `dev`.

### Step 0: setup

- `git worktree add ../gsc-tool-old 8f1d6bd`, build it, and run `parse`, `decomp` and `comp` over the corpus. Keep `parsed/`, `decompiled/` and `compiled/` as the reference tree.
- On the new branch, remove `src/gsc`, `src/arc`, `include/xsk/gsc`, `include/xsk/arc` and every test except `test/utils.cpp`. `gsc-utils`, `stdinc.hpp` and `pool.hpp` are unchanged.
- The engine tables are left in place and unbuilt. They move under the new `src/gsc/engine/` in track B step 2: the hash, func, meth, token, path and crypt tables only change namespace, and the `*_code.cpp` tables get the new opcode names by script.

The driver and the engine records grow with each mode. Write them with the first mode that needs them.

### Track A: front end, unblocks the LSP

1. **Foundations.** Source table, `location` with a file id, `diagnostic`, the token union, `syntax` flags and the dialect keyword tables.
2. **Lexer and preprocessor.** They report to the sink from the first line, with comment tokens, inactive ranges and the macro list built in. Check: unit tests, with preprocessor expectations contrasted against `clang -E -P -std=c2x`.
3. **AST union and printer.**
4. **Parser with recovery and error nodes**, plus the driver with the `parse` mode. The parser reports nested and unmatched dev blocks, which the lexer no longer does. Check: `parsed/` matches the reference tree for the whole corpus.
5. **Symbol index.**
6. **Checker.** Name resolution first, then the context and declaration rules, then the rules for locals. Check: no error on any corpus file the old compiler accepts. Then run it over `data/raw/t7` and read what the arc warnings catch before fixing their severity.

The LSP can start after step 4 and needs step 5 for cross-file completion. It needs none of track B.

### Track B: back end

1. **Spike.** Build the `context<T>` shell and one specialized member on MSVC, clang and gcc. Declaring a member in the template and defining it only as a specialization in another file is what mold relies on, but mold does not target MSVC the way this repo does. The fallback is declaring each specialization in the header.
2. **IR.** The opcode enum, operands, the two layout tables and text assembly.
3. **Codec and both containers**, with the `disasm` and `asm` modes. Check: `disasm` then `asm` reproduces every corpus binary byte for byte. This needs no reference tree, and it exercises the layout tables on every opcode the corpus uses.
4. **Decompiler port** onto the typed IR, with the structural passes shared from the start. Needs track A step 3. Check: `decompiled/` matches the reference tree.
5. **Compiler port.** It takes the AST and the analysis. Needs track A steps 4 to 6. Check: `compiled/` matches the reference tree byte for byte.
6. **JUP.** Fill `jup_code.cpp` and register `iw_obj`.

## Testing

The suite is new. `test/utils.cpp` stays.

- **Carry the cases, not the code.** The lexer and preprocessor expectations were verified against clang, and the T7 compiler cases were read off shipped bytecode. Port the inputs and expected outputs into the new scaffolding.
- **Front end.** One set of cases parameterized by dialect. `fam<Ctx>` has no successor.
- **Diagnostics and recovery.** Assert on the diagnostics list, and on what the parser still recognized after the error.
- **Checker.** One case per rule and dialect. As a corpus check, run it over the decompiled output: an error there points at a decompiler bug, and nothing else tests the decompiler outside the round trips.
- **Layout tables.** For each `enc` and feature combination, encode then decode, plus golden bytes for the quirks. `data/` is gitignored, so the corpus cannot run in CI and these committed fixtures are what CI checks.
- **Corpus round trips** stay the local gate for every back-end step.

## Expected size

Rough estimates from the identical-line counts: about 6k lines fewer in the front end, 2 to 3k fewer in the back end before the layout table, and about 500 fewer in `src/tool/main.cpp`. The layout table removes most of the 972 case labels on top of that.

## Later: execution layer

An interpreter for the bytecode, the script VM of the engine, fits as one more consumer of the IR. It is not designed here. This section records where it goes and what the rest of the plan must keep so it stays possible.

```
xsk-vm      interpreter scheduler host interface      depends on xsk-gsc
```

- **It depends on the instruction set only.** `interpreter<I>` has two instantiations. The container is gone once a script is loaded, so JUP runs on the IW interpreter.
- **It reads the same decoded form as the decompiler.** Typed operands mean no parsing per instruction, `sym` ids are the string table, and `label` gives the target instruction index directly.
- **The 26 IW short forms are what it wants.** They exist in the engine for speed.
- **Linking uses what the plan already has.** A `callref` resolves across scripts through the symbol index and the export tables of the `obj` container.
- **Line info is already there.** `sourcepos` per instruction and the `.gscmap` files are what a debugger needs.

What it brings that the plan does not: threads with `wait`, `waittill`, `notify` and `endon` need a scheduler, and builtins need a host interface. The func and meth tables hold names and ids, not implementations, so a host supplies the natives it wants and the rest are stubs.

The first use inside this repo would be testing. Running old and new compiled output and comparing behavior checks the compiler where byte equality cannot, for example after an intended change in code generation.

The name `vm` is reserved for this layer. Nothing else in the new tree uses it.

## Open questions


- **JUP call linkage.** IW opcodes encode calls as local, far or builtin with ids inline. The Treyarch envelope encodes them as import table entries with namespace, name, param count and flags. `jup_code.cpp` is empty, so the repo does not say which one JUP uses. If it uses imports, the compiler needs the container at call sites and becomes `compiler<T>`. If it uses inline ids, `compiler<I>` holds. The ACTS MW23 opcode header should settle it before track B step 8.
- **Instruction storage.** With operands out of line, instructions could live by value in a vector and drop `XSK_POOLED`. Check first that nothing holds an `instruction*` across inserts.
- **`plan/improvements.md`**, which `CLAUDE.md` points to for the "leave it" list, does not exist in this checkout. This plan was not checked against it.

## Deliberately skipped

- **Incremental parsing or a lossless syntax tree.** Reparse the whole file on each edit with a debounce, and measure before building more.
- **Threads in the LSP.** One parser per parse is already independent. The pool is thread-local, so free an AST on the thread that built it.
- **One template instantiation per engine.**
- **Folding the IW short-form opcodes** into their general forms.
- **Running the compiler inside the LSP.**
- **An optimization pass.** Anything beyond what the stock compilers fold changes the bytes and breaks the reference comparison. If one is ever wanted it should be opt-in and work on the IR, where a peephole pass sees typed instructions, not on the AST.
- **A shared constant evaluator in `gsc-lang`.** Move the fold function there, with a small rule set per instruction set, only when a checker rule needs constant values, for example duplicate case labels.
- **Compatibility with old `.gscasm` files.**
- **A throwing parse entry point** kept for the old tests.
