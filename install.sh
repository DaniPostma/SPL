#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

echo "==> Building SPL and spl-lsp..."
make
make install

WASM_BUILT=0
if [ -d "$HOME/.cargo/bin" ]; then
    export PATH="$HOME/.cargo/bin:$PATH"
fi

if command -v cargo >/dev/null 2>&1 && [ -f "zed-spl/Cargo.toml" ]; then
    echo "==> Building Zed extension (zed-spl/extension.wasm)..."
    if (cd zed-spl && cargo build --release --target wasm32-wasip1); then
        if [ -f "zed-spl/target/wasm32-wasip1/release/spl_zed.wasm" ]; then
            cp "zed-spl/target/wasm32-wasip1/release/spl_zed.wasm" "zed-spl/extension.wasm"
        fi
        WASM_BUILT=1
    else
        echo "Warning: failed to build zed-spl/extension.wasm (continuing)."
    fi
else
    echo "==> Skipping Zed WASM build (cargo or zed-spl/Cargo.toml not found)."
fi

echo ""
echo "SPL installation complete!"
echo "  - Installed: ~/.local/bin/spl"
echo "  - Installed: ~/.local/bin/spl-lsp"
if [ "$WASM_BUILT" -eq 1 ]; then
    echo "  - Built:     zed-spl/extension.wasm"
fi
echo ""
echo "Next steps:"
echo "  1. Ensure ~/.local/bin is in your PATH:"
echo "       export PATH=\"\$HOME/.local/bin:\$PATH\""
echo "  2. Verify:"
echo "       spl --version"
echo "  3. In Zed: Extensions -> Install Dev Extension -> select $ROOT_DIR/zed-spl"
