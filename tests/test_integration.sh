#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
SPL_BIN="$ROOT_DIR/bin/spl"
LSP_BIN="$ROOT_DIR/bin/spl-lsp"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Running SPL integration tests:"

echo -n "  [TEST] spl --version and --help... "
"$SPL_BIN" --version >/dev/null
"$SPL_BIN" --help >/dev/null
echo "PASS"

echo -n "  [TEST] spl initialize creates project + empty main.spl... "
PROJ_DIR="$TMP_DIR/myproj"
"$SPL_BIN" initialize "$PROJ_DIR" >/dev/null
test -f "$PROJ_DIR/spl.json"
test -f "$PROJ_DIR/main.spl"
echo "PASS"

echo -n "  [TEST] ./file.spl shebang execution + ##(...) + df.Window()... "
SCRIPT="$TMP_DIR/app.spl"
cat > "$SCRIPT" <<'EOF'
#!/usr/bin/env spl
##(
  Multi-line SPL comment
  ##( nested )##
)##
win = df.Window("Shebang App", 320, 240)
win.show()
println("shebang_ok")
EOF
chmod +x "$SCRIPT"
OUT="$(PATH="$ROOT_DIR/bin:$PATH" SPL_GUI_HEADLESS=1 "$SCRIPT")"
echo "$OUT" | grep -q "shebang_ok"
echo "PASS"

echo -n "  [TEST] spl-lsp completion JSON-RPC... "
python3 - "$LSP_BIN" <<'PY'
import json
import subprocess
import sys

lsp_bin = sys.argv[1]
proc = subprocess.Popen(
    [lsp_bin],
    stdin=subprocess.PIPE,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
)

def send(msg):
    body = json.dumps(msg).encode("utf-8")
    header = f"Content-Length: {len(body)}\r\n\r\n".encode("ascii")
    proc.stdin.write(header + body)
    proc.stdin.flush()

def recv():
    headers = {}
    while True:
        line = proc.stdout.readline()
        if not line:
            raise EOFError("EOF from spl-lsp")
        line_str = line.decode("ascii").strip()
        if line_str == "":
            break
        k, v = line_str.split(":", 1)
        headers[k.strip().lower()] = v.strip()
    length = int(headers["content-length"])
    body = proc.stdout.read(length)
    return json.loads(body.decode("utf-8"))

send({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"capabilities": {}}})
init_resp = recv()
assert init_resp["id"] == 1 and "result" in init_resp

send({"jsonrpc": "2.0", "method": "initialized", "params": {}})
send({
    "jsonrpc": "2.0",
    "method": "textDocument/didOpen",
    "params": {
        "textDocument": {
            "uri": "file:///test.spl",
            "languageId": "spl",
            "version": 1,
            "text": "df.\n"
        }
    }
})
# Drain any publishDiagnostics notification before reading completion response
send({
    "jsonrpc": "2.0",
    "id": 2,
    "method": "textDocument/completion",
    "params": {
        "textDocument": {"uri": "file:///test.spl"},
        "position": {"line": 0, "character": 3}
    }
})

comp_resp = None
for _ in range(5):
    msg = recv()
    if msg.get("id") == 2:
        comp_resp = msg
        break

assert comp_resp is not None, "No completion response received"
items = comp_resp["result"]
if isinstance(items, dict):
    items = items.get("items", [])
labels = [it.get("label", "") for it in items]
assert any("Window" in lbl for lbl in labels), f"Window not found in {labels}"

send({"jsonrpc": "2.0", "id": 3, "method": "shutdown", "params": None})
send({"jsonrpc": "2.0", "method": "exit", "params": None})
proc.wait(timeout=5)
PY
echo "PASS"

echo "Integration tests: 4/4 passed."
