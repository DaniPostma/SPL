# SPL Language Reference

SPL is designed to be readable, concise, and immediately productive for both CLI scripts and desktop GUI applications.

---

## 1. Shebang & Running Scripts

Any `.spl` file can be executed directly on Unix-like systems:

```spl
#!/usr/bin/env spl
println("Hello, world!")
```

```bash
chmod +x app.spl
./app.spl
```

You can also run files with:

```bash
spl app.spl
spl run            # runs main.spl in a project initialized with `spl initialize`
spl --help         # show CLI help
spl --version      # show SPL version
```

---

## 2. Comments

SPL supports two comment styles:

- **Single-line comments**: `#` to end of line
- **Inline / multi-line comments**: `##( ... )`

```spl
# This is a single-line comment

##( This is an inline comment )

##(
  This is a multi-line comment.
  It can span as many lines as you like.
)
```

---

## 3. Variables & Data Types

Variables are dynamically typed and assigned with `=`:

```spl
name = "SPL"
version = 1.0
count = 42
active = true
items = [1, 2, 3, "four"]
config = { theme: "dark", width: 800, height: 600 }
```

### Supported Types
- **Numbers**: integers (`42`) and floats (`3.14`)
- **Strings**: double-quoted (`"hello"`) or single-quoted (`'hello'`)
- **Booleans**: `true`, `false`
- **Lists**: `[a, b, c]`
- **Maps**: `{ key: value }`

---

## 4. Operators

| Category   | Operators |
|------------|-----------|
| Arithmetic | `+`, `-`, `*`, `/`, `%` |
| Assignment | `=`, `+=`, `-=` |
| Comparison | `==`, `!=`, `<`, `<=`, `>`, `>=` |
| Logical    | `&&`, `||`, `!` |

---

## 5. Control Flow

```spl
if (count > 10) {
    println("Large")
} else if (count < 3) {
    println("Small")
} else {
    println("Medium")
}

i = 0
while i < 5 {
    println(i)
    i += 1
}

for item in items {
    println(item)
}
```

---

## 6. Functions (`df`) & Callbacks

Define functions with `df`:

```spl
df add(a, b) {
    return a + b
}

result = add(3, 4)
```

Inline callbacks/lambdas use `-> { ... }` (or `{ ... }`):

```spl
btn = df.Button("Save", -> {
    println("Saved!")
})
```

---

## 7. GUI Runtime (`df.*`)

SPL includes a high-level native GUI runtime:

| Widget / Call | Description |
|---------------|-------------|
| `df.Window(title, w, h)` | Create a top-level window |
| `df.Button(text, on_click)` | Clickable button |
| `df.Label(text)` | Static or updatable text label |
| `df.Input(placeholder)` | Single-line text input |
| `df.Box()` | Generic container |
| `df.Row()` | Horizontal layout container |
| `df.Col()` | Vertical layout container |
| `df.Slider(min, max, on_change)` | Numeric slider |
| `df.Check(text, on_change)` | Checkbox |
| `df.Canvas(w, h)` | 2D drawing canvas |
| `df.Alert(msg)` | Modal alert dialog |
| `win.theme("dark")` | Set window theme |
| `win.show()` | Display window and start event loop |

---

## 8. Standard Library

- **I/O**: `print(...)`, `println(...)`
- **Math (`math`)**: `sin`, `cos`, `sqrt`, `abs`, `rand`
- **Time (`time`)**: `now`, `sleep`, `format`
- **Filesystem (`fs`)**: `read`, `write`, `exists`
- **Strings (`str`)**: `len`, `split`, `join`, `upper`, `lower`, `trim`
- **Lists (`list`)**: `len`, `push`, `pop`, `map`, `filter`
- **System (`sys`)**: `args`, `env`, `exit`

---

## 9. Project Workflow (`spl initialize`)

```bash
spl initialize my-project
cd my-project
spl run
```

`spl initialize` creates:
- `spl.json` (project manifest)
- `main.spl` (entry point)

---

## 10. Zed Editor Setup

1. Build `bin/spl-lsp` and place it in your `PATH`.
2. Open Zed -> **Extensions** -> **Install Dev Extension** -> choose `zed-spl/`.
3. Enjoy syntax highlighting for `df`, `##(...)`, strings, widgets, bracket matching, and LSP autocomplete.

---

## 11. Bracket-Rich Syntax & Rules

SPL embraces an expressive, bracket-rich syntax across package declarations, comments, imports, and scoped blocks:

- **Package Header (`package=("...")`)**: Declares the file's package namespace on Line 1.
- **Inline / Multi-line Comments (`##(...)`)**: Delimited with `##(` and `)`.
- **Explicit Library Imports (`import spl.<lib> to pkg, file {spl.<lib> { import }`)**: Baked-in libraries are only available after an explicit braced import block.
- **Double-Brace Scoped Blocks (`{{ ... }}`)**: Use `{{ ... }}` anywhere a block or lambda is expected for explicit, visually distinct lexical scoping.
- **Double-Bracket Guard / Assert (`[[ condition ]]`)**: Evaluates `condition` and aborts with a runtime assertion error if falsy.

```spl
package=("pack.age.app")

##(
  Bracket-rich SPL example
)

import spl.backgrounds to pack.age.app, main.spl
{spl.backgrounds {
import}

df render_panel(width) {{
    [[ width > 0 ]]
    bg = backgrounds.solid("#1e1e2e")
    println("Panel rendered")
}}
```
