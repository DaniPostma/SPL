# SPL for Zed

Zed editor extension for the **SPL** programming language (`.spl` files).

## Features

- File type recognition for `.spl` files
- Syntax highlighting (`df` definitions, `##(...)` and `#` comments, strings, numbers, and GUI widgets)
- Bracket matching and auto-closing
- Code outline support for `df` functions and GUI widgets
- Language Server Protocol (LSP) integration via `spl-lsp` for autocomplete and diagnostics

## Prerequisites

Ensure `spl-lsp` is installed and available in your `PATH`:

```bash
which spl-lsp
```

## Installation

### Dev Extension (Local)

1. Open Zed.
2. Open the Command Palette (`Cmd+Shift+P` on macOS, `Ctrl+Shift+P` on Linux/Windows).
3. Run **zed: install dev extension**.
4. Select the `zed-spl/` directory.

### Manual Symlink

```bash
# Linux
ln -s /path/to/zed-spl ~/.local/share/zed/extensions/installed/spl

# macOS
ln -s /path/to/zed-spl ~/Library/Application\ Support/Zed/extensions/installed/spl
```

## Configuration

Add the following to `~/.config/zed/settings.json` to launch `spl-lsp` directly:

```json
{
  "lsp": {
    "spl-lsp": {
      "binary": {
        "path": "/home/dxn1/.local/bin/spl-lsp"
      }
    }
  }
}
```
