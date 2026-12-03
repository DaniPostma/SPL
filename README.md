<div align="center">

# SPL — Simple Programming Language

**An ultra-easy, C11-powered scripting & desktop GUI language.**

[![Language: C11](https://img.shields.io/badge/language-C11-blue.svg)](https://en.cppreference.com/w/c/11)
[![Build: Make](https://img.shields.io/badge/build-make-brightgreen.svg)](#building-from-source)
[![Editor: Zed](https://img.shields.io/badge/editor-Zed%20%2B%20LSP-purple.svg)](#zed-editor--spl-lsp-setup)
[![Tests: Passing](https://img.shields.io/badge/tests-passing-success.svg)](#testing)

Build native desktop GUI apps and fast CLI scripts with zero boilerplate.

</div>

---

## One-Command Install (`./install.sh`)

```bash
./install.sh
```

This builds `bin/spl` and `bin/spl-lsp`, installs them to `~/.local/bin`, and (if `cargo` is available) builds `zed-spl/extension.wasm`.

---

## Why SPL?

- **Blazing-fast C11 core**: Lexer, recursive-descent parser, stack VM, standard library, and native GUI runtime all written in clean C11 (`-O2 -Wall -Wextra`).
- **Ultra-easy `df.Window()` GUI**: Create windows, buttons, inputs, sliders, checkboxes, layouts, and canvases with `df.*` — no XML, no CSS, no build-tool maze.
- **Clean comments**: Use `##( ... )` for inline or multi-line comments (supports nesting!) and `#` for single-line comments.
- **Shebang-ready**: Start any file with `#!/usr/bin/env spl`, `chmod +x app.spl`, and run `./app.spl` directly.
- **First-class tooling**: Includes `spl initialize`, `spl --update-spl-core`, a C11 Language Server (`bin/spl-lsp`), and a Zed editor extension (`zed-spl/`).

---

## Quick Start

### 1. Build from Source

```bash
make
```

This builds `bin/spl` (and `bin/spl-lsp` via `lsp/Makefile`).

### 2. Initialize a Project

```bash
spl initialize my-app
cd my-app
```

This creates `spl.json` and a ready-to-edit `main.spl`.

### 3. Keep Core & LSP Up to Date

```bash
spl --update-spl-core
```

Updates `spl.json` (`spl_core_version`, `updated_at`) and rebuilds/syncs `bin/spl` and `bin/spl-lsp`.

### 4. Write & Run `./app.spl`

```spl
#!/usr/bin/env spl

##(
  My first SPL GUI application.
  Run directly with ./app.spl
)

win = df.Window("Hello SPL", 400, 220)
win.theme("dark")

col = df.Col()
col.add(df.Label("Welcome to SPL!"))
col.add(df.Button("Click Me", -> {
    df.Alert("Hello from SPL!")
}))

win.add(col)
win.show()
```

```bash
chmod +x app.spl
./app.spl
```

Or run via the CLI:

```bash
spl app.spl      # run a specific file
spl run          # run main.spl in the current project
spl --help       # show CLI help
spl --version    # show SPL version
```

---

## Syntax & Widget Cheat Sheet

### Language Basics

| Feature | Syntax |
|---------|--------|
| Shebang | `#!/usr/bin/env spl` |
| Single-line comment | `# comment` |
| Inline / multi-line comment | `##( comment )` |
| Variables | `x = 10`, `name = "SPL"`, `ok = true` |
| Collections | `[1, 2, 3]`, `{ key: "value" }` |
| Functions | `df add(a, b) { return a + b }` |
| Lambdas / callbacks | `-> { println("clicked") }` |
| Control flow | `if / else`, `while`, `for x in list` |

### GUI Widgets (`df.*`)

| Widget / Method | Purpose |
|-----------------|---------|
| `df.Window(title, w, h)` | Top-level window |
| `df.Button(text, on_click)` | Clickable button |
| `df.Label(text)` | Text label (`.set_text(...)`) |
| `df.Input(placeholder)` | Text input (`.get_text()`, `.set_text(...)`) |
| `df.Box()` / `df.Row()` / `df.Col()` | Layout containers (`.add(widget)`) |
| `df.Slider(min, max, on_change)` | Numeric slider (`.get_value()`) |
| `df.Check(text, on_change)` | Checkbox |
| `df.Canvas(w, h)` | 2D drawing canvas (`.clear()`) |
| `df.Alert(msg)` | Modal alert dialog |
| `win.theme("dark")` | Apply dark theme |
| `win.show()` | Show window & start event loop |

---

## Standard Library Overview

- **I/O**: `print(...)`, `println(...)`
- **`math`**: `sin`, `cos`, `tan`, `sqrt`, `pow`, `abs`, `floor`, `ceil`, `round`, `min`, `max`, `clamp`, `rand`, `randint`, `PI`, `E`
- **`time`**: `now`, `now_ms`, `sleep`, `format`
- **`fs`**: `exists`, `read`, `write`, `append`, `remove`
- **`str`**: `len`, `upper`, `lower`, `trim`, `split`, `join`, `contains`, `starts_with`, `ends_with`, `replace`, `substr`
- **`list`**: `len`, `push`, `pop`, `map`, `filter`, `reverse`, `contains`
- **`sys`**: `args`, `env`, `exit`

See [docs/LANGUAGE.md](docs/LANGUAGE.md) for the complete language reference.

---

## Zed Editor + `spl-lsp` Setup

1. Build `bin/spl-lsp` (`make -C lsp`) and ensure `bin/spl-lsp` is on your `PATH`.
2. In Zed, open **Extensions** → **Install Dev Extension** and select the `zed-spl/` directory.
3. Open any `.spl` file for syntax highlighting (`df`, `##(...)`, strings, widgets), bracket matching, document outline, and `spl-lsp` autocomplete & diagnostics.

---

## Examples

All examples in `examples/` are executable (`#!/usr/bin/env spl`):

- [examples/hello.spl](examples/hello.spl) — Minimal GUI window with `##(...)` comments and `df.Window()`
- [examples/counter.spl](examples/counter.spl) — Interactive counter with `+`, `-`, and `Reset`
- [examples/calculator.spl](examples/calculator.spl) — Two-number arithmetic calculator
- [examples/todo.spl](examples/todo.spl) — Todo list with input, checkboxes, and dynamic rows
- [examples/clock.spl](examples/clock.spl) — Digital clock using `time.now()` and `time.format()`
- [examples/paint.spl](examples/paint.spl) — Canvas drawing app with brush size slider

---

## Testing

Run the full C unit test suite and CLI/LSP integration tests:

```bash
make test
```
