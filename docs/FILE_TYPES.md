# SPL File Types

SPL projects organize code by concern using four distinct file extensions. Each file type has a dedicated purpose and a matching Line 1 header prefix so the package resolver, LSP, and editors can identify its role immediately.

---

## Summary Table

| Extension | Name | Purpose | Line 1 Header Prefix | Strictness |
|-----------|------|---------|----------------------|------------|
| `.spl` | **SPL Module / App** | Application entry points, business logic, and event handlers | `spl.<name>.<tag>` | Unrestricted |
| `.splv` | **SPL View** | Declarative UI layouts and `pos(x, y)` widget coordinates | `splv.<name>.<tag>` | Strict View |
| `.spls` | **SPL Style** | Reusable theme, color, spacing, and font tokens | `spls.<name>.<tag>` | Strict Style |
| `.splc` | **SPL Component** | Reusable custom widgets combining layout, state, and behavior | `splc.<name>.<tag>` | Strict Component |

---

## 1. `.spl` — Standard SPL App / Module

Used for application entry points (`main.spl`), event handlers (`handlers.spl`), and general-purpose logic.

```spl
spl.main.app
pack.age.app
button = spl.Button
```

---

## 2. `.splv` — SPL View

Used for declarative UI layouts and explicit `pos(x, y)` coordinate placement, keeping visual structure separate from application logic.

**Header rule**: Line 1 must begin with `splv.<name>.<tag>`.

```spl
splv.home.view
pack.age.views
label = spl.Label
```

---

## 3. `.spls` — SPL Style

Used for reusable design tokens such as themes, color palettes, and typography settings shared across views and components.

**Header rule**: Line 1 must begin with `spls.<name>.<tag>`.

```spl
spls.theme.dark
pack.age.styles
```

---

## 4. `.splc` — SPL Component

Used for self-contained, reusable custom widgets that encapsulate their own layout, styling, and interaction handlers.

**Header rule**: Line 1 must begin with `splc.<name>.<tag>`.

```spl
splc.card.widget
pack.age.components
button = spl.Button
```
