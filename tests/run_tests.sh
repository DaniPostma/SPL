#!/usr/bin/env bash
# SPL v2 test suite — verifies language core + structural rules
set -u
cd "$(dirname "$0")"
SPLC=../bin/splc
fail=0

run() { "$SPLC" "$@" 2>&1; }
check() { # name, expected substring, output
    local name="$1" expected="$2" out="$3"
    if [[ "$out" == *"$expected"* ]]; then
        echo "PASS  $name"
    else
        echo "FAIL  $name"
        echo "  expected substring: $expected"
        echo "  got: $(echo "$out" | head -5)"
        fail=1
    fi
}

# ---- language core ----
out=$(run basic.spl)
check "core:hello"        "hello from SPL" "$out"
check "core:add"          "13.5"           "$out"
check "core:greet"        "hi, world!"     "$out"
check "core:lambda"       "84"             "$out"
check "core:list-push"    "[1, 2, 3, 4]"   "$out"
check "core:list-len"     "4"              "$out"
check "core:map"          "Dani"           "$out"
check "core:forin"        "10"             "$out"
check "core:while"        "3"              "$out"
check "core:if-else"      "big"            "$out"
check "core:str-upper"    "ABC"            "$out"
check "core:str-split"    "[a, b, c]"      "$out"
check "core:math"         "4"              "$out"
check "core:fib"          "55"             "$out"
check "core:gui-stub"     "done"           "$out"

# ---- CLI: version & update flag ----
out=$("$SPLC" --version)
check "cli:version" "splc 2.0.0-bootstrap" "$out"
out=$("$SPLC" --help)
check "cli:update-flag" "--update-core" "$out"

# ---- expanded stdlib ----
out=$(run newlib.spl)
check "std:list-sort"     "[1, 2, 3]"    "$out"
check "std:slice"         "[1, 2]"       "$out"
check "std:first-last"    "3 2"          "$out"
check "std:index-of"      "2"            "$out"
check "std:join"          "3-1-2"        "$out"
check "std:repeat"        "ababab"       "$out"
check "std:count"         "2"            "$out"
check "std:str-index-of"  "2"            "$out"
check "std:map-keys"      "[x, y]"       "$out"
check "std:map-has"       "true false"   "$out"
check "std:map-del"       "2"            "$out"
check "std:math-sign"     "-1 5"         "$out"
check "std:num-convert"   "43"           "$out"

# ---- package header + import rules ----
out=$(run pkg_main.spl)
check "pkg:color-hex"     "color: #FF8000" "$out"
check "pkg:colors-lib"    "lighten"        "$out"
check "pkg:alias-button"  "Button"         "$out"
check "pkg:pos"           "Label.pos"      "$out"
check "pkg:cross-file"    "Pressed: 1"     "$out"
check "pkg:done"          "pkg main ok"    "$out"

# ---- import rule enforcement: using spl.colors WITHOUT import must fail ----
cat > /tmp/noimport.spl <<'EOF'
spl.test.lib
pack.age.test
c = spl.colors.hex(1, 2, 3)
println(c)
EOF
out=$(run /tmp/noimport.spl)
if [[ "$out" == *"not imported"* ]]; then
    echo "PASS  import-rule:unimported-lib-rejected"
else
    echo "FAIL  import-rule:unimported-lib-rejected"
    echo "  got: $out"
    fail=1
fi

# ---- self-hosting: SPL-in-SPL interpreter must match the C engine ----
if [ -d selfhost ]; then
    for d in selfhost/*/; do
        name=$(basename "$d")
        f="$d$name.spl"
        [ -f "$f" ] || continue
        out_c=$("$SPLC" "$f" 2>/dev/null)
        out_sh=$("$SPLC" selfhost "$f" 2>/dev/null)
        if [ "$out_c" == "$out_sh" ]; then
            echo "PASS  selfhost:$name"
        else
            echo "FAIL  selfhost:$name (C and SPL outputs differ)"
            fail=1
        fi
    done
fi

if [ $fail -eq 0 ]; then
    echo "ALL TESTS PASSED"
fi
exit $fail
