# SPL Imports & Baked-In Libraries

SPL includes a set of baked-in C11 standard libraries that are compiled into the runtime but **only usable after explicit import** using `import spl.<lib> to <package>, <filename>` followed by `{spl.<lib> { import }`.

---

## Syntax

```spl
import spl.<lib> to <package>, <filename>
{spl.<lib> {
import}
```

- `spl.<lib>` — The baked-in library to import (e.g., `spl.backgrounds`, `spl.colors`).
- `<package>` — Target package namespace (e.g., `pack.age.fun`).
- `<filename>` — Target file identifier (e.g., `main.spl`).

### Example

```spl
spl.main.app
pack.age.app
button = spl.Button

import spl.backgrounds to pack.age.fun, main.spl
{spl.backgrounds {
import}

import spl.colors to pack.age.fun, main.spl
{spl.colors {
import}
```

---

## Baked-In Libraries

| Library | Description |
|---------|-------------|
| `spl.backgrounds` | Window and container background gradients, patterns, and wallpapers |
| `spl.animations` | Keyframe, easing, and transition animations for widgets |
| `spl.icons` | Built-in vector/bitmap icon set for buttons, menus, and toolbars |
| `spl.audio` | Audio playback, sound effects, and volume control |
| `spl.net` | HTTP/HTTPS requests, WebSockets, and network utilities |
| `spl.storage` | Local key-value persistence, file I/O, and JSON storage |
| `spl.crypto` | Hashing, HMAC, random bytes, and encryption helpers |
| `spl.charts` | Line, bar, pie, and scatter chart widgets |
| `spl.colors` | Color utilities (`hex`, `rgb`, `rgba`, `hsl`, `mix`, `lighten`, `darken`) |
