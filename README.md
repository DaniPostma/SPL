# SPL — Bootstrap Compiler (`splc`)

This is the entire repository: one pure C11 toolchain and nothing else.

100% pure C11 implementation of the SPL language. No Python, no Rust, no
tree-sitter, no external dependencies — build with just `make` (cc + libc + libm).

## Why

SPL is its own language, not based on anything else. the toolchain follows
the classic bootstrap model (like C itself):

1. **Phase 1 (this repo):** `splc` written in hand-written C11 —
   lexer, recursive-descent parser, tree-walking interpreter, package
   resolver, stdlib, headless GUI stub.
2. **Phase 2 (roadmap):** the SPL compiler is rewritten **in SPL itself**
   (`splc.spl`) and compiled once with the C `splc`.
3. **Phase 3:** from then on, `splc` compiles its own future versions forever
   (self-hosting).

## Build & Run

```bash
make            # builds bin/splc
make test       # runs the full test suite (language core + structural rules)
bin/splc app.spl            # run a script
bin/splc run                # run main.spl in current dir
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
- List methods: `push`, `pop`, `reverse`, plus `list.*`, `str.*`, `math.*`,
  `time.*`, `fs.*`, `sys.*` namespaces and `str(x)` conversion
- `df.*` GUI widgets (`Window`, `Button`, `Label`, `Input`, `Col`, `Row`,
  `Slider`, `Check`, `Canvas`, `Textarea`, `Dropdown`, `Progress`, `Tabs`,
  `Modal`, `Alert`) with a headless event stub: `win.show()` fires button
  callbacks once so scripts (and cross-file handlers) are testable without a
  display

## Layout

```
Makefile
  src/spl.h       common definitions
  src/lexer.c     tokenizer (nested block comments, shebang)
  src/parser.c    recursive-descent parser (header + import rules)
  src/value.c     runtime values, env, package registry
  src/interp.c    evaluator, stdlib, spl.* libs, df.* widgets
  src/main.c      CLI, cross-file package scanner
  tests/          test suite + SPL test scripts
```

## Next steps (toward self-hosting)

- [ ] Bytecode compiler + stack VM (replacing the tree-walker) for speed
- [ ] Real native GUI backend (X11/GDK) behind the same `df.*` API
- [ ] `spl.json` project support (`spl initialize`, `--update-spl-core`)
- [ ] Write `splc.spl` — the compiler in SPL itself — and bootstrap it:
      `splc splc.spl` produces the self-hosted `splc` binary
