# SPL Packages, File Headers & Coordinate Debugger

SPL supports structured multi-file projects using a concise 3-line file header, cross-file package calls, explicit `pos(x, y)` widget placement, and an interactive `--debug --coord` coordinate picker.

---

## 1. The 3-Line File Header

Every `.spl` file in a package-structured project can declare its file identity, package namespace, and local widget aliases in its first three lines:

```spl
spl.main.app
pack.age.app
button = spl.Button
```

- **Line 1 (`spl.<file>.<tag>`)**: File identifier and tag (e.g. `spl.main.app`, `spl.handlers.ui`). Registers the file in the project package table under `spl.<file>.<tag>`.
- **Line 2 (`<packagename>`)**: Package namespace (e.g. `pack.age.fun`, `pack.age.app`). All `df` functions defined in the file are exported under this package name.
- **Line 3 (`<alias> = spl.<Widget>`)**: Optional local alias for `spl.*` GUI constructors, such as `button = spl.Button`, `window = spl.Window`, or `label = spl.Label`.

---

## 2. Cross-File Package Calls

When `.spl` files in the same project directory declare Line 1 and Line 2 headers, SPL's package resolver scans the directory and maps both `<packagename>` and `spl.<file>.<tag>` to their exported `df` symbols.

For example, if `handlers.spl` declares:

```spl
spl.handlers.ui
pack.age.fun
label = spl.Label

df on_press(display, count) {
    display.set_text("Pressed: " + str(count))
}
```

Then `main.spl` can call `on_press` directly without manual imports:

```spl
pack.age.fun.on_press(display, count)
```

You can also reference it via its file tag (`spl.handlers.ui.on_press(...)`).

---

## 3. Coordinate Placement with `pos(x, y)`

In addition to `Row()` and `Col()` layouts, widgets support explicit coordinate placement using `pos(x, y)`:

```spl
win = spl.Window("Package Demo", 360, 220)
title = spl.Label("Click a button")
title.pos(24, 20)

btn = button("Press Me", -> {
    pack.age.fun.on_press(title, 1)
})
btn.pos(24, 70)

win.add(title)
win.add(btn)
win.show()
```

---

## 4. Interactive Coordinate Picker (`--debug --coord`)

Finding exact `pos(x, y)` coordinates by trial and error is slow. Launch any GUI script with `--debug --coord` to enable the interactive coordinate debugger:

```bash
spl examples/package_demo/main.spl --debug --coord
```

### Controls

- **Left-click** anywhere on the window:
  - Copies a `pos(x, y)` placement snippet to the clipboard (via Tkinter clipboard, `xclip`, or stdout).
  - Displays an on-screen coordinate overlay at the clicked position.
- **Right-click** on a point or widget:
  - Locks that target point/widget for fine-grained adjustment.
- **Arrow keys (`Up`, `Down`, `Left`, `Right`)**:
  - Nudges the locked target by **1px** per keypress and updates the copied `pos(x, y)` snippet in real time.

---

## 5. Example Project

See [examples/package_demo/](file:///home/dxn1/SPL/examples/package_demo/main.spl) for a complete two-file example:

- [main.spl](file:///home/dxn1/SPL/examples/package_demo/main.spl) — Entry point with `spl.main.app`, `button = spl.Button`, `pos(x, y)` placement, and cross-file handler calls.
- [handlers.spl](file:///home/dxn1/SPL/examples/package_demo/handlers.spl) — Handler module in package `pack.age.fun` exporting `df on_press(...)` and `df on_reset(...)`.
