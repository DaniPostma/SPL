# spl — Zed extension

SPL language support for the [Zed editor](https://zed.dev): diagnostics,
completion and hover, all served by **spl-lsp** — the pure C11 language
server in [`lsp/`](../lsp) (no Node, no Python, no tree-sitter glue).

## Install

1. Build the toolchain (this also builds the language server):

   ```bash
   make        # produces bin/splc and bin/spl-lsp
   sudo cp bin/spl-lsp /usr/local/bin/   # or anywhere on $PATH
   ```

2. In Zed: **Extensions → Install Dev Extension**, select the `zed-spl/`
   directory.

3. Open any `.spl`, `.spls` or `.splv` file. You get:

   - **Diagnostics** — real compiler parse errors (the server runs the actual
     `splc` parser), published as you type
   - **Completion** — keywords, `str.*`/`math.*`/`list.*`/`map.*`/`time.*`/
     `fs.*`/`sys.*` members after `.`, `spl.*` libraries, `df.*` widgets
   - **Hover docs** — for keywords, namespaces, widgets and library functions

## Files

| file | purpose |
|---|---|
| `extension.toml` | extension manifest |
| `src/lib.rs` | glue: points Zed at the `spl-lsp` binary |
| `languages/spl/config.toml` | file types, comments, server wiring |

The Rust glue is the only non-C code and exists because Zed extensions must
be WASM; everything that does actual work is C11.
