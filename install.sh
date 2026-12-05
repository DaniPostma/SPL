#!/bin/sh
# install.sh — one-command setup for the SPL toolchain.
#
# Builds splc + spl-lsp, installs the binaries, the docs and the examples,
# and wires up the Zed editor (dev extension + settings) automatically.
#
#   sh install.sh              # default prefix: /usr/local if writable, else ~/.local
#   sh install.sh ~/.local     # custom prefix
#   PREFIX=/opt/spl sh install.sh
#
set -eu

REPO_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$REPO_DIR"

# ---------- 1. prefix ----------
if [ -n "${PREFIX:-}" ]; then
    PREFIX=$PREFIX
elif [ -n "${SPL_HOME:-}" ] && [ -d "$SPL_HOME" ]; then
    PREFIX=$SPL_HOME
elif [ -w /usr/local ] 2>/dev/null || { [ -w /usr/local/bin ] 2>/dev/null || [ "$(id -u)" = "0" ]; }; then
    PREFIX=/usr/local
else
    PREFIX=$HOME/.local
fi
BINDIR=$PREFIX/bin
SHAREDIR=$PREFIX/share/spl
echo "==> SPL install prefix: $PREFIX"

# ---------- 2. checks ----------
command -v cc >/dev/null 2>&1 || { echo "error: no C compiler (cc) found"; exit 1; }
command -v make >/dev/null 2>&1 || { echo "error: make not found"; exit 1; }

# ---------- 3. build ----------
echo "==> building splc + spl-lsp (pure C11, no dependencies)"
make clean >/dev/null
make

# ---------- 4. install binaries + docs + examples ----------
echo "==> installing binaries to $BINDIR"
mkdir -p "$BINDIR" "$SHAREDIR"
install -m 755 bin/splc   "$BINDIR/splc"
install -m 755 bin/spl-lsp "$BINDIR/spl-lsp"
rm -rf "$SHAREDIR/examples" "$SHAREDIR/docs"
cp -r examples "$SHAREDIR/examples" 2>/dev/null || true
cp -r docs    "$SHAREDIR/docs" 2>/dev/null || true
cp -r bootstrap "$SHAREDIR/bootstrap" 2>/dev/null || true
echo "    installed: $BINDIR/splc, $BINDIR/spl-lsp, $SHAREDIR/{examples,docs}"

# ---------- 5. PATH fix (skip when root / system dir) ----------
PATH_OK=false
case ":$PATH:" in
    *":$BINDIR:"*) PATH_OK=true ;;
esac
if [ "$PATH_OK" = false ] && [ "$BINDIR" != "/usr/local/bin" ] && [ "$BINDIR" != "/usr/bin" ]; then
    for RC in "$HOME/.profile" "$HOME/.zshrc" "$HOME/.bashrc"; do
        if [ -f "$RC" ] && ! grep -q "SPL install: $BINDIR" "$RC"; then
            printf '\n# SPL install: %s\nexport PATH="%s:$PATH"\n' "$BINDIR" "$BINDIR" >> "$RC"
            echo "==> PATH updated in $RC (open a new shell to apply)"
            break
        fi
    done
fi

# ---------- 6. Zed editor setup ----------
ZED_INSTALLED=false
command -v zed >/dev/null 2>&1 && ZED_INSTALLED=true

# dev-extension work dir (Linux + macOS)
for EXTROOT in \
    "$HOME/.local/share/zed/extensions/work" \
    "$HOME/Library/Application Support/Zed/extensions/work"; do
    if [ -d "${EXTROOT%/work}" ] || [ "$ZED_INSTALLED" = true ]; then
        echo "==> installing SPL extension for Zed -> $EXTROOT/spl"
        rm -rf "$EXTROOT/spl"
        mkdir -p "$EXTROOT"
        cp -r "$REPO_DIR/zed-spl" "$EXTROOT/spl"
        ZED_DIR=$(dirname "$EXTROOT")   # ~/.local/share/zed or .../Zed
        ZED_CONFIG=$ZED_DIR/zed/settings.json
        break
    fi
done

# merge settings.json: enable the spl-lsp server for the SPL language
if [ -n "${ZED_CONFIG:-}" ] && [ ! -f "$ZED_CONFIG" ]; then
    mkdir -p "$(dirname "$ZED_CONFIG")"
    echo '{}' > "$ZED_CONFIG"
fi
if [ -n "${ZED_CONFIG:-}" ] && command -v python3 >/dev/null 2>&1; then
    SPL_CONFIG="$ZED_CONFIG" python3 - <<'EOF'
import json, os
p = os.environ["SPL_CONFIG"]
with open(p) as f: cfg = json.load(f)
langs = cfg.setdefault("languages", {})
spl = langs.setdefault("SPL", {})
spl["language_servers"] = ["spl-lsp"]
spl.setdefault("format_on_save", "off")
with open(p, "w") as f:
    json.dump(cfg, f, indent=4)
    f.write("\n")
print("    settings.json updated: SPL -> spl-lsp enabled")
EOF
elif [ -n "${ZED_CONFIG:-}" ]; then
    echo "    note: python3 missing — manually add to $ZED_CONFIG:"
    echo '      "languages": { "SPL": { "language_servers": ["spl-lsp"] } }'
fi

# ---------- 7. done ----------
echo
echo "== SPL is ready =="
echo "  splc      : $BINDIR/splc     (run a script: splc $SHAREDIR/examples/hello.spl)"
echo "  spl-lsp   : $BINDIR/spl-lsp  (LSP server, launched by Zed automatically)"
echo "  examples  : $SHAREDIR/examples"
echo "  updates   : splc --update-core"
if [ -n "${ZED_CONFIG:-}" ]; then
    echo "  Zed       : extension installed; restart Zed and open any .spl file"
else
    echo "  Zed       : not detected — if you install Zed later, re-run this script"
fi
"$BINDIR/splc" --version 2>/dev/null || true
