#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
SPL_BIN="$ROOT_DIR/bin/spl"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Running SPL package & --debug --coord CLI tests:"

cat > "$TMP_DIR/handlers.spl" <<'EOF'
spl.handlers.core
pack.age.fun
button = spl.Button

df on_press() {
    println("cross_file_ok")
}
EOF

cat > "$TMP_DIR/main.spl" <<'EOF'
spl.main.app
pack.age.app
button = spl.Button

win = spl.Window("Coord Test", 400, 300)
btn = button("Click", -> { pack.age.fun.on_press() })
btn.pos(40, 60)
win.add(btn)
win.show()
pack.age.fun.on_press()
println("coord_cli_ok")
EOF

echo -n "  [TEST] spl <file.spl> --debug --coord with 3-line header + cross-file call... "
OUT="$(SPL_GUI_HEADLESS=1 "$SPL_BIN" "$TMP_DIR/main.spl" --debug --coord)"
echo "$OUT" | grep -q "cross_file_ok"
echo "$OUT" | grep -q "coord_cli_ok"
echo "PASS"

echo -n "  [TEST] ./file.spl --debug --coord shebang execution... "
cat > "$TMP_DIR/shebang.spl" <<'EOF'
#!/usr/bin/env spl
win = spl.Window("Shebang Coord", 300, 200)
win.show()
println("shebang_coord_ok")
EOF
chmod +x "$TMP_DIR/shebang.spl"
OUT2="$(PATH="$ROOT_DIR/bin:$PATH" SPL_GUI_HEADLESS=1 "$TMP_DIR/shebang.spl" --debug --coord)"
echo "$OUT2" | grep -q "shebang_coord_ok"
echo "PASS"

echo "All package & --debug --coord CLI tests passed!"
