# SPL — Bootstrap Compiler (`splc`)

This is the entire repository: one pure C11 toolchain and nothing else.

100% pure C11 implementation of the SPL language. No Python, no Rust, no
tree-sitter, no external dependencies — build with just `make` (cc + libc + libm).

## Why

SPL is its own language, not based on anything else. the toolchain follows
the classic bootstrap model (like C itself):

1. **Phase 1 (done):** `splc` written in hand-written C11 —
   lexer, recursive-descent parser, tree-walking interpreter, package
   resolver, stdlib, headless GUI stub.
2. **Phase 2 (done):** the SPL engine is rewritten **in SPL itself** —
   `bootstrap/splc.spl` is a complete lexer + parser + evaluator for the
   SPL core, executed by the C `splc` (`splc selfhost app.spl`). A parity
   test suite proves the SPL engine's output is byte-identical to the C
   engine's.
3. **Phase 3 (next):** from then on, `splc` compiles its own future versions
   forever (full self-hosting).

## One-command install (everything, including Zed)

```bash
sh install.sh            # or: make setup
```

`install.sh` sets the whole environment up for you:

1. builds `splc` + `spl-lsp` (pure C11 — only needs `cc` + `make`)
2. installs the binaries to `/usr/local/bin` (or `~/.local/bin` if not root),
   plus the examples and docs to `<prefix>/share/spl`
3. fixes your `PATH` automatically (`.profile` / `.zshrc` / `.bashrc`)
4. **installs the SPL extension into Zed** (dev-extension work dir on Linux
   and macOS) and merges `"languages": { "SPL": { "language_servers": ["spl-lsp"] } }`
   into Zed's `settings.json` — restart Zed and open any `.spl` file and you
   get diagnostics, hover docs and completion out of the box

If Zed is installed later, just re-run `sh install.sh`.

## Easy updates

```bash
splc --update-core    # fetch latest master from GitHub, rebuild, install
                      # splc + spl-lsp in one command (into $SPL_HOME,
                      # /usr/local/bin, or ~/.local/bin — first writable wins)
```

The updater keeps a shallow clone in `$SPL_CORE` (default `~/.spl/core`) so
subsequent updates are incremental `git fetch` + rebuild. Manual install is
also available: `make install PREFIX=/usr/local`.

## Build & Run

```bash
make                        # builds bin/splc + bin/spl-lsp
make test                   # full suite: language core, structural rules,
                            # LSP, and C-vs-SPL selfhost parity tests
bin/splc app.spl            # run a script
bin/splc run                # run main.spl in current dir
bin/splc selfhost app.spl   # run a script on the SPL interpreter written in SPL
bin/splc --check app.spl    # parse a script and report errors, no execution
bin/splc --tokens app.spl   # dump the token stream
bin/splc init my-app        # scaffold a new SPL project
splc --update-core          # self-update splc + spl-lsp (+ Zed extension)
```

## Rules implemented (kept exactly as documented)

From `docs/PACKAGES_AND_COORD.md` — the 3-line file header:

```spl
spl.main.app          # line 1: spl.<file>.<tag> file identifier
pack.age.app          # line 2: package namespace (all df exports live here)
button = spl.Button   # line 3: optional widget alias
```

Cross-file package calls: `pack.age.fun.on_press(...)` — resolved by scanning
all `.spl` files in the script's directory. Also reachable via file tag
(`spl.handlers.ui.on_press(...)`).

From `docs/IMPORTS.md` — the import rule:

```spl
import spl.colors to pack.age.app, main.spl
{spl.colors {
import}
```

Baked-in libraries (`spl.backgrounds`, `spl.animations`, `spl.icons`,
`spl.audio`, `spl.net`, `spl.storage`, `spl.crypto`, `spl.charts`,
`spl.colors`) are **only usable after explicit import** — `splc` enforces
this at runtime. Widget constructors (`spl.Window`, `spl.Button`, ...) do not
require import.

## Language core

- Shebang (`#!/usr/bin/env spl`), `#` comments, nestable `##( ... )` comments
- Variables, numbers, strings, lists, maps
- `df name(args) { ... }` functions, `-> { ... }` lambdas (callbacks)
- `if / else`, `while`, `for x in list`
- List methods: `push`, `pop`, `reverse`, `sort`, `slice`, `first`, `last`,
  `index_of`, `contains`, `join` — plus `list.*`, `map.*` (`keys`, `values`,
  `has`, `del`), `str.*` (`upper`, `lower`, `trim`, `split`, `join`,
  `contains`, `starts_with`, `ends_with`, `replace`, `substr`, `index_of`,
  `repeat`, `count`), `math.*` (`sin` … `hypot`, `PI`, `E`), `time.*`, `fs.*`,
  `sys.*` namespaces and `str(x)` / `num(x)` conversions
- `df.*` GUI widgets (`Window`, `Button`, `Label`, `Input`, `Col`, `Row`,
  `Slider`, `Check`, `Canvas`, `Textarea`, `Dropdown`, `Progress`, `Tabs`,
  `Modal`, `Alert`) with a headless event stub: `win.show()` fires button
  callbacks once so scripts (and cross-file handlers) are testable without a
  display

## Language server (`spl-lsp`)

A full LSP 3.x server in pure C11 (`lsp/main.c`), speaking JSON-RPC over
stdio — plugs into Zed, VS Code, Neovim, Helix, anything that speaks LSP:

- **Diagnostics**: runs the real `splc` parser as you type (soft-error mode
  recovers per line), publishes parse errors with exact lines
- **Completion**: context-aware — `str.` → string members, `math.` → math
  members, `spl.` → libraries + widgets, plus keywords, namespaces and
  `df.*` widget constructors
- **Hover**: markdown docs for keywords, namespaces, widgets, libraries and
  namespace members (`str.upper` etc.)

## Zed editor support

`zed-spl/` is a Zed extension that wires the language into the editor and
connects it to `spl-lsp`:

```bash
make && sudo cp bin/spl-lsp /usr/local/bin/
# then: Zed → Extensions → Install Dev Extension → select zed-spl/
```

The tiny Rust glue exists only because Zed extensions must be WASM; all
diagnostics/completion/hover work happens in C.

## Layout

```
Makefile
  src/spl.h       common definitions
  src/lexer.c     tokenizer (nested block comments, shebang)
  src/parser.c    recursive-descent parser (header + import rules, soft-error mode)
  src/value.c     runtime values, env, package registry
  src/interp.c    evaluator, stdlib, spl.* libs, df.* widgets, symbol docs
  src/main.c      CLI, cross-file package scanner
  lsp/main.c      spl-lsp language server (JSON-RPC over stdio)
  zed-spl/        Zed editor extension
  tests/          test suite (35 language + 12 LSP checks)
```

## Next steps (toward self-hosting)

- [ ] Bytecode compiler + stack VM (replacing the tree-walker) for speed
- [ ] Real native GUI backend (X11/GDK) behind the same `df.*` API
- [x] Self-updater: `splc --update-core` (fetch + rebuild + install)
- [ ] `spl.json` project support (`spl initialize`)
- [ ] Write `splc.spl` — the compiler in SPL itself — and bootstrap it:
      `splc splc.spl` produces the self-hosted `splc` binary
