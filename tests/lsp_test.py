#!/usr/bin/env python3
"""LSP smoke tests: drives bin/spl-lsp over stdio with JSON-RPC messages."""
import json, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LSP = os.path.join(ROOT, "bin", "spl-lsp")

SRC = "\n".join([
    "spl.main.app",
    "pack.age.app",
    "count = 0",
    "while (count < 3) {",
    "println(count)",
    "count = count + 1",
    "}",
    's = str.upper("x")',
    "bad line here !",
])

def msg(i, method, params):
    body = json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": params})
    return f"Content-Length: {len(body)}\r\n\r\n{body}"

uri = "file:///test.spl"
td = {"uri": uri}
inp = (
    msg(1, "initialize", {"processId": None, "rootUri": None, "capabilities": {}})
    + msg(2, "textDocument/didOpen", {"textDocument": {**td, "languageId": "spl", "text": SRC}})
    + msg(3, "textDocument/completion", {"textDocument": td, "position": {"line": 1, "character": 0}})
    + msg(4, "textDocument/completion", {"textDocument": td, "position": {"line": 7, "character": 9}})
    + msg(5, "textDocument/hover", {"textDocument": td, "position": {"line": 3, "character": 1}})
    + msg(6, "textDocument/hover", {"textDocument": td, "position": {"line": 7, "character": 8}})
    + msg(7, "shutdown", {})
    + msg(-1, "exit", {})
)
p = subprocess.run([LSP], input=inp.encode(), capture_output=True, timeout=30)
out = p.stdout.decode("utf-8", errors="replace")

# split framed messages (operate on bytes: Content-Length counts bytes, not chars)
data = p.stdout
msgs = []
i = 0
pat = re.compile(rb"Content-Length: (\d+)\r\n\r\n")
while True:
    m = pat.search(data, i)
    if not m:
        break
    n = int(m.group(1))
    s = m.end()
    msgs.append(json.loads(data[s:s + n].decode("utf-8", errors="replace")))
    i = s + n

fail = 0
def check(name, ok):
    global fail
    print(("PASS  " if ok else "FAIL  ") + name)
    if not ok:
        fail = 1

def by_id(mid):
    for d in msgs:
        if d.get("id") == mid:
            return d
    return None

def diags_for(uri):
    for d in msgs:
        if d.get("method") == "textDocument/publishDiagnostics" and d["params"]["uri"] == uri:
            return d["params"]["diagnostics"]
    return []

check("lsp:initialize", by_id(1) and by_id(1)["result"]["serverInfo"]["name"] == "spl-lsp")
dg = diags_for(uri)
check("lsp:diagnostics-sent", dg is not None)
check("lsp:diagnostics-parse-error", any("unexpected token" in d["message"] for d in dg))
check("lsp:diagnostics-single", len(dg) == 1)   # only the 'bad line here !' line

c3 = by_id(3)
items3 = c3["result"]["items"] if c3 and c3.get("result") else []
check("lsp:completion-keywords", any(x["label"] == "df" and x["kind"] == 14 for x in items3))
check("lsp:completion-widgets", any(x["label"] == "Window" for x in items3))
check("lsp:completion-ns", any(x["label"] == "str" and x["kind"] == 9 for x in items3))

c4 = by_id(4)
items4 = c4["result"]["items"] if c4 and c4.get("result") else []
check("lsp:completion-ns-members", any(x["label"] == "upper" for x in items4))
check("lsp:completion-ns-members-detail", any(x.get("detail", "").startswith("str.") for x in items4))

h5 = by_id(5)
h5ok = h5 and h5.get("result") and "while" in h5["result"]["contents"]["value"]
check("lsp:hover-keyword", bool(h5ok))

h6 = by_id(6)
h6ok = h6 and h6.get("result") and "upper" in h6["result"]["contents"]["value"]
check("lsp:hover-namespace-member", bool(h6ok))

check("lsp:shutdown", by_id(7) and by_id(7)["result"] is None)

sys.exit(fail)
