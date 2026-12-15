#!/usr/bin/env bash
set -u

LUMEN="${1:-./lumen}"
TMPDIR_TOOL="/tmp/lumen_tooling_test_$$"
mkdir -p "$TMPDIR_TOOL"
trap 'rm -rf "$TMPDIR_TOOL"' EXIT

# -------------------------------------------------------------------------
# 1. Test `lumen fmt`: stdin, --check, -w, import sorting/grouping, comments, idempotency
# -------------------------------------------------------------------------
cat > "$TMPDIR_TOOL/messy.lm" <<'EOF'
// Geometry module header.

import proj.zeta.{b,a};
import std.math;
import std.io.{println,print};
import proj.alpha;


// A circle.
pub struct Circle
{
	// Radius field
	pub r:f64,
}


// Constructs a circle.
pub func Circle.new(r:f64)->Circle
{
    return Circle{r:r};
}


// Computes area.
pub func area(self:in Circle)->f64
{
    let x=1+2*-3; // trailing note
    let arr=[1,2,3,];
    return 3.14*self.r*self.r;
}
EOF

cat > "$TMPDIR_TOOL/expected.lm" <<'EOF'
// Geometry module header.

import std.io.{print, println};
import std.math;

import proj.alpha;
import proj.zeta.{a, b};

// A circle.
pub struct Circle {
    // Radius field
    pub r: f64,
}

// Constructs a circle.
pub func Circle.new(r: f64) -> Circle {
    return Circle { r: r };
}

// Computes area.
pub func area(self: in Circle) -> f64 {
    let x = 1 + 2 * -3; // trailing note
    let arr = [1, 2, 3];
    return 3.14 * self.r * self.r;
}
EOF

# stdin formatting
"$LUMEN" fmt < "$TMPDIR_TOOL/messy.lm" > "$TMPDIR_TOOL/out_stdin.lm" || { echo "FAIL: lumen fmt stdin"; exit 1; }
diff -u "$TMPDIR_TOOL/expected.lm" "$TMPDIR_TOOL/out_stdin.lm" || { echo "FAIL: lumen fmt output mismatch"; exit 1; }

# --check must fail on messy file
if "$LUMEN" fmt --check "$TMPDIR_TOOL/messy.lm" >/dev/null 2>&1; then
    echo "FAIL: lumen fmt --check should fail on unformatted file"
    exit 1
fi

# -w rewrites in place, then --check passes (idempotency!)
"$LUMEN" fmt -w "$TMPDIR_TOOL/messy.lm" || { echo "FAIL: lumen fmt -w"; exit 1; }
diff -u "$TMPDIR_TOOL/expected.lm" "$TMPDIR_TOOL/messy.lm" || { echo "FAIL: lumen fmt -w mismatch"; exit 1; }
"$LUMEN" fmt --check "$TMPDIR_TOOL/messy.lm" || { echo "FAIL: lumen fmt not idempotent"; exit 1; }

# -------------------------------------------------------------------------
# 2. Test `lumen doc`: module/decl/field/variant docs, UFCS & impl grouping, MD + HTML, --private
# -------------------------------------------------------------------------
cat > "$TMPDIR_TOOL/geom.lm" <<'EOF'
// Geometry primitives and area calculations.

import std.math;

// A circle defined by its radius.
pub struct Circle {
    // Radius in units; must be non-negative.
    pub r: f64,
    label: String, // private field
}

// Shape kinds.
pub enum ShapeKind {
    Round, // circular
    // Rectangular shape.
    Rect(f64, f64),
}

// Measurable shape contract.
pub interface Measurable {
    func area(self: in Self) -> f64;
}

// Creates a circle with the given radius.
pub func Circle.new(r: f64) -> Circle {
    return Circle { r: r };
}

// Returns the area of the circle.
pub func area(self: in Circle) -> f64 {
    return 3.14159 * self.r * self.r;
}

impl Measurable for Circle;

// Standalone helper.
pub func unitRadius() -> f64 {
    return 1.0;
}

func secretHelper() -> i32 {
    return 7;
}
EOF

"$LUMEN" doc "$TMPDIR_TOOL/geom.lm" -o "$TMPDIR_TOOL/docs_pub" >/dev/null || { echo "FAIL: lumen doc"; exit 1; }
[ -f "$TMPDIR_TOOL/docs_pub/geom.md" ] || { echo "FAIL: missing geom.md"; exit 1; }
[ -f "$TMPDIR_TOOL/docs_pub/geom.html" ] || { echo "FAIL: missing geom.html"; exit 1; }
[ -f "$TMPDIR_TOOL/docs_pub/index.md" ] || { echo "FAIL: missing index.md"; exit 1; }
[ -f "$TMPDIR_TOOL/docs_pub/index.html" ] || { echo "FAIL: missing index.html"; exit 1; }

grep -q "Geometry primitives and area calculations." "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing module doc"; exit 1; }
grep -q "Radius in units; must be non-negative." "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing field doc"; exit 1; }
grep -q "Implements:.*Measurable" "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing impl conformance"; exit 1; }
grep -q "pub func Circle.new(r: f64) -> Circle" "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing type-qualified static constructor"; exit 1; }
grep -q "pub func area(self: in Circle) -> f64" "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing UFCS method"; exit 1; }
grep -q "Round.*circular" "$TMPDIR_TOOL/docs_pub/geom.md" || { echo "FAIL: missing trailing variant doc"; exit 1; }
if grep -q "secretHelper" "$TMPDIR_TOOL/docs_pub/geom.md"; then
    echo "FAIL: private item leaked without --private"
    exit 1
fi
grep -q "<h1>Module <code>geom</code></h1>" "$TMPDIR_TOOL/docs_pub/geom.html" || { echo "FAIL: html output malformed"; exit 1; }

# --private + --format markdown
"$LUMEN" doc "$TMPDIR_TOOL/geom.lm" -o "$TMPDIR_TOOL/docs_priv" --format markdown --private >/dev/null || { echo "FAIL: lumen doc --private"; exit 1; }
grep -q "secretHelper" "$TMPDIR_TOOL/docs_priv/geom.md" || { echo "FAIL: --private omitted secretHelper"; exit 1; }
if [ -f "$TMPDIR_TOOL/docs_priv/geom.html" ]; then
    echo "FAIL: --format markdown should not emit HTML"
    exit 1
fi

# -------------------------------------------------------------------------
# 3. Test `lumen lsp`: JSON-RPC 2.0 initialize, diagnostics, symbols, hover, definition, formatting, shutdown/exit
# -------------------------------------------------------------------------
python3 - "$LUMEN" "$TMPDIR_TOOL" <<'PY'
import json, subprocess, sys, os

lumen_bin = sys.argv[1]
tmpdir = sys.argv[2]

def send(proc, obj):
    body = json.dumps(obj).encode("utf-8")
    header = f"Content-Length: {len(body)}\r\n\r\n".encode("ascii")
    proc.stdin.write(header + body)
    proc.stdin.flush()

def recv(proc):
    headers = {}
    while True:
        line = proc.stdout.readline()
        if not line:
            return None
        s = line.decode("ascii").strip()
        if not s:
            break
        k, v = s.split(":", 1)
        headers[k.lower()] = v.strip()
    n = int(headers["content-length"])
    body = proc.stdout.read(n)
    return json.loads(body.decode("utf-8"))

src = """// Geometry module.

// A circle.
pub struct Circle {
    // Radius value.
    pub r: f64,
}

// Creates a circle.
pub func Circle.new(r: f64) -> Circle {
    return Circle { r: r };
}

// Computes area.
pub func area(self: in Circle) -> f64 {
    return 3.14 * self.r * self.r;
}

// Alias with its own static constructor.
pub type Round = Circle;

// Creates a unit circle.
pub func Round.unit() -> Round {
    return Circle.new(1.0);
}

func main() {
    let c = Circle.new(2.0);
    let u = Round.unit();
    let a = c.area() + u.area();
    let _ = a;
}
"""
demo_path = os.path.join(tmpdir, "lsp_demo.lm")
uri = "file://" + demo_path

proc = subprocess.Popen([lumen_bin, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

# 1. initialize
send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"capabilities": {}}})
r1 = recv(proc)
caps = r1["result"]["capabilities"]
assert caps["hoverProvider"] is True
assert caps["definitionProvider"] is True
assert caps["documentFormattingProvider"] is True
assert caps["documentSymbolProvider"] is True

# 2. didOpen (valid file -> 0 diagnostics)
send(proc, {"jsonrpc": "2.0", "method": "textDocument/didOpen",
            "params": {"textDocument": {"uri": uri, "languageId": "lumen", "version": 1, "text": src}}})
d1 = recv(proc)
assert d1["method"] == "textDocument/publishDiagnostics"
assert d1["params"]["diagnostics"] == [], f"expected no diagnostics, got {d1}"

# 3. documentSymbol
send(proc, {"jsonrpc": "2.0", "id": 2, "method": "textDocument/documentSymbol",
            "params": {"textDocument": {"uri": uri}}})
r2 = recv(proc)
sym_names = [s["name"] for s in r2["result"]]
assert sym_names == ["Circle", "Circle.new", "area", "Round", "Round.unit", "main"], f"unexpected symbols: {sym_names}"
assert r2["result"][0]["children"][0]["name"] == "r"

# 4. hover on UFCS call `c.area()` (line 29, character 15)
send(proc, {"jsonrpc": "2.0", "id": 3, "method": "textDocument/hover",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 29, "character": 15}}})
r3 = recv(proc)
assert r3["result"] is not None, "expected hover on UFCS method"
hval = r3["result"]["contents"]["value"]
assert "func area(self: in Circle) -> f64" in hval, f"bad hover: {hval}"
assert "Computes area." in hval, f"missing doc comment in hover: {hval}"

# 4b. hover on type-qualified call `Circle.new(2.0)` (line 27, character 20)
send(proc, {"jsonrpc": "2.0", "id": 30, "method": "textDocument/hover",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 27, "character": 20}}})
r30 = recv(proc)
assert r30["result"] is not None, "expected hover on Circle.new"
hval30 = r30["result"]["contents"]["value"]
assert "func Circle.new(r: f64) -> Circle" in hval30, f"bad static hover: {hval30}"
assert "Creates a circle." in hval30, f"missing doc comment in static hover: {hval30}"

# 4c. completion after `Circle.` (line 27, character 19)
send(proc, {"jsonrpc": "2.0", "id": 31, "method": "textDocument/completion",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 27, "character": 19}}})
r31 = recv(proc)
assert r31["result"] is not None, "expected completion after Circle."
comp_labels = [it["label"] for it in r31["result"]["items"]]
assert "new" in comp_labels, f"expected 'new' in Circle. completions, got {comp_labels}"

# 4d. completion after `Round.` (line 28, character 18) returns both alias `unit` and underlying `new`
send(proc, {"jsonrpc": "2.0", "id": 32, "method": "textDocument/completion",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 28, "character": 18}}})
r32 = recv(proc)
assert r32["result"] is not None, "expected completion after Round."
round_labels = [it["label"] for it in r32["result"]["items"]]
assert "unit" in round_labels and "new" in round_labels, f"expected 'unit' and 'new' in Round. completions, got {round_labels}"

# 5. definition on UFCS call `c.area()` -> jumps to line 14 (`pub func area`)
send(proc, {"jsonrpc": "2.0", "id": 4, "method": "textDocument/definition",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 29, "character": 15}}})
r4 = recv(proc)
assert r4["result"] is not None, "expected definition on UFCS method"
assert r4["result"]["range"]["start"]["line"] == 14, f"wrong def line: {r4}"

# 5b. definition on type-qualified call `Circle.new(2.0)` -> jumps to line 9 (`pub func Circle.new`)
send(proc, {"jsonrpc": "2.0", "id": 40, "method": "textDocument/definition",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 27, "character": 20}}})
r40 = recv(proc)
assert r40["result"] is not None, "expected definition on Circle.new"
assert r40["result"]["range"]["start"]["line"] == 9, f"wrong static def line: {r40}"

# 5c. definition on alias static call `Round.unit()` -> jumps to line 22 (`pub func Round.unit`)
send(proc, {"jsonrpc": "2.0", "id": 41, "method": "textDocument/definition",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 28, "character": 19}}})
r41 = recv(proc)
assert r41["result"] is not None, "expected definition on Round.unit"
assert r41["result"]["range"]["start"]["line"] == 22, f"wrong alias static def line: {r41}"

# 6. definition on struct field `self.r` -> jumps to line 5 (`pub r: f64`)
send(proc, {"jsonrpc": "2.0", "id": 5, "method": "textDocument/definition",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 15, "character": 23}}})
r5 = recv(proc)
assert r5["result"] is not None, "expected definition on field r"
assert r5["result"]["range"]["start"]["line"] == 5, f"wrong field def line: {r5}"

# 7. didChange with type error -> live diagnostics
bad_src = "func main(){\nlet x:i32=\"oops\";\n}\n"
send(proc, {"jsonrpc": "2.0", "method": "textDocument/didChange",
            "params": {"textDocument": {"uri": uri, "version": 2},
                       "contentChanges": [{"text": bad_src}]}})
d2 = recv(proc)
assert len(d2["params"]["diagnostics"]) >= 1, "expected live type diagnostic"
assert "type mismatch" in d2["params"]["diagnostics"][0]["message"]

# 8. formatting delegates to lumen fmt
send(proc, {"jsonrpc": "2.0", "id": 6, "method": "textDocument/formatting",
            "params": {"textDocument": {"uri": uri}, "options": {"tabSize": 4, "insertSpaces": True}}})
r6 = recv(proc)
assert len(r6["result"]) == 1
assert r6["result"][0]["newText"] == "func main() {\n    let x: i32 = \"oops\";\n}\n"

# 9. shutdown + exit
send(proc, {"jsonrpc": "2.0", "id": 7, "method": "shutdown", "params": None})
r7 = recv(proc)
assert r7["result"] is None
send(proc, {"jsonrpc": "2.0", "method": "exit", "params": None})
rc = proc.wait(timeout=5)
assert rc == 0, f"expected lsp exit 0, got {rc}"
PY
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "FAIL: lumen lsp core integration test failed (exit $rc)"
    exit 1
fi

# -------------------------------------------------------------------------
# 4. Test `--module <name>=<dir>` and `lumen.toml` manifest (`build`, `run`, `test`, `lsp`)
# -------------------------------------------------------------------------
PROJ_DIR="$TMPDIR_TOOL/proj"
mkdir -p "$PROJ_DIR/src" "$PROJ_DIR/deps/extlib" "$PROJ_DIR/deps/extlib_override" "$PROJ_DIR/cshim"

# Build a tiny C static library to verify [build] libdirs/libs/cflags in lumen.toml
cat > "$PROJ_DIR/cshim/calc.c" <<'EOF'
#include <stdint.h>
int32_t c_triple(int32_t x) { return x * 3; }
EOF
cc -std=c11 -c "$PROJ_DIR/cshim/calc.c" -o "$PROJ_DIR/cshim/calc.o" || { echo "FAIL: compile cshim"; exit 1; }
ar rcs "$PROJ_DIR/cshim/libcalc.a" "$PROJ_DIR/cshim/calc.o" || { echo "FAIL: ar libcalc.a"; exit 1; }

# External module `ext` with mod.lm + submodule sub.lm
cat > "$PROJ_DIR/deps/extlib/sub.lm" <<'EOF'
pub func bonus() -> i32 {
    return 7;
}
EOF

cat > "$PROJ_DIR/deps/extlib/mod.lm" <<'EOF'
import ext.sub;

extern "C" {
    func c_triple(x: i32) -> i32;
}

pub func compute(x: i32) -> i32 {
    return unsafe(c_triple(x)) + sub.bonus();
}
EOF

# Alternate override module for testing CLI --module overriding lumen.toml [modules]
cat > "$PROJ_DIR/deps/extlib_override/mod.lm" <<'EOF'
pub func compute(x: i32) -> i32 {
    return x + 1000;
}
EOF

cat > "$PROJ_DIR/lumen.toml" <<'EOF'
[modules]
ext = "deps/extlib"

[build]
cflags = ["-O1"]
libdirs = ["cshim"]
libs = ["calc"]
EOF

cat > "$PROJ_DIR/src/main.lm" <<'EOF'
import ext;
import std.io;

func main() -> i32 {
    io.printf("res=%d\n", ext.compute(10));
    return 0;
}
EOF

cat > "$PROJ_DIR/src/main_test.lm" <<'EOF'
import ext;
import std.testing.assert;

@test
func testExternalModuleAndManifestBuild() {
    assert.eqI64(cast!(i64)(ext.compute(10)), 37i64, "ext.compute(10) == 37");
}
EOF

# 4a. `lumen run` auto-discovers lumen.toml upward from src/main.lm (modules + C static lib)
run_out=$("$LUMEN" run "$PROJ_DIR/src/main.lm") || { echo "FAIL: lumen run with lumen.toml"; exit 1; }
if [ "$run_out" != "res=37" ]; then
    echo "FAIL: lumen.toml run output mismatch: '$run_out'"
    exit 1
fi

# 4b. CLI `--module` overrides lumen.toml [modules]
override_out=$("$LUMEN" run "$PROJ_DIR/src/main.lm" --module "ext=$PROJ_DIR/deps/extlib_override") || { echo "FAIL: lumen run --module override"; exit 1; }
if [ "$override_out" != "res=1010" ]; then
    echo "FAIL: --module override output mismatch: '$override_out'"
    exit 1
fi

# 4c. Standalone `--module` without any lumen.toml
STANDALONE_DIR="$TMPDIR_TOOL/standalone"
mkdir -p "$STANDALONE_DIR"
cat > "$STANDALONE_DIR/app.lm" <<'EOF'
import mymod;
import std.io;

func main() -> i32 {
    io.printf("standalone=%d\n", mymod.compute(5));
    return 0;
}
EOF
standalone_out=$("$LUMEN" run "$STANDALONE_DIR/app.lm" --module "mymod=$PROJ_DIR/deps/extlib_override") || { echo "FAIL: standalone --module"; exit 1; }
if [ "$standalone_out" != "standalone=1005" ]; then
    echo "FAIL: standalone --module output mismatch: '$standalone_out'"
    exit 1
fi

# 4d. `lumen test` auto-discovers lumen.toml (modules + C static lib)
"$LUMEN" test "$PROJ_DIR/src" >/dev/null || { echo "FAIL: lumen test with lumen.toml"; exit 1; }

# 4e. `lumen lsp` auto-discovers lumen.toml [modules] for diagnostics & go-to-definition
python3 - "$LUMEN" "$PROJ_DIR/src/main.lm" "$PROJ_DIR/deps/extlib/mod.lm" <<'PY'
import json, subprocess, sys

lumen_bin, main_path, ext_mod_path = sys.argv[1], sys.argv[2], sys.argv[3]

def send(proc, obj):
    body = json.dumps(obj).encode("utf-8")
    header = f"Content-Length: {len(body)}\r\n\r\n".encode("ascii")
    proc.stdin.write(header + body)
    proc.stdin.flush()

def recv(proc):
    clen = 0
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("EOF from lumen lsp")
        if line in (b"\r\n", b"\n"):
            break
        k, _, v = line.decode("ascii").partition(":")
        if k.strip().lower() == "content-length":
            clen = int(v.strip())
    return json.loads(proc.stdout.read(clen).decode("utf-8"))

with open(main_path, "r", encoding="utf-8") as f:
    src = f.read()

uri = "file://" + main_path
proc = subprocess.Popen([lumen_bin, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"capabilities": {}}})
recv(proc)

send(proc, {"jsonrpc": "2.0", "method": "textDocument/didOpen",
            "params": {"textDocument": {"uri": uri, "languageId": "lumen", "version": 1, "text": src}}})
d1 = recv(proc)
assert d1["params"]["diagnostics"] == [], f"expected no diagnostics with lumen.toml, got {d1}"

# Go-to-definition on `compute` in `ext.compute(10)` (line 4, character 31)
send(proc, {"jsonrpc": "2.0", "id": 2, "method": "textDocument/definition",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 4, "character": 31}}})
r2 = recv(proc)
assert r2["result"] is not None, f"expected definition into external module, got {r2}"
assert r2["result"]["uri"].endswith("deps/extlib/mod.lm"), f"wrong target uri: {r2}"

send(proc, {"jsonrpc": "2.0", "id": 3, "method": "shutdown", "params": None})
recv(proc)
send(proc, {"jsonrpc": "2.0", "method": "exit", "params": None})
assert proc.wait(timeout=5) == 0
PY
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "FAIL: lumen lsp manifest/module integration test failed (exit $rc)"
    exit 1
fi

# -------------------------------------------------------------------------
# 5. Test `lumen bench`: discovery, sibling private access, skip, filter,
#    default & go formats, --count, --benchtime, --debug, panic isolation
# -------------------------------------------------------------------------
BENCH_DIR="$TMPDIR_TOOL/bench_proj"
mkdir -p "$BENCH_DIR"

cat > "$BENCH_DIR/calc.lm" <<'EOF'
func secretWork(n: u64) -> u64 {
    var acc: u64 = 0u64;
    for i in 0u64..n {
        acc += i;
    }
    return acc;
}

pub func publicWork(n: u64) -> u64 {
    return secretWork(n);
}
EOF

cat > "$BENCH_DIR/calc_test.lm" <<'EOF'
import std.testing.assert;
import std.testing.bench;

@test
func testSecretWork() {
    assert.eqI64(cast!(i64)(secretWork(5u64)), 10i64, "sum 0..5");
}

@benchmark
func benchSecret() {
    bench.measure("n32", func() {
        bench.blackBox(secretWork(32u64));
    });
}

@benchmark
func benchAlloc() {
    bench.measureTrackedBytes("list8", 64u64, func(a: in Allocator) {
        var xs = List.newIn!(u64)(a.clone());
        for i in 0u64..8u64 {
            xs.push(i);
        }
        bench.blackBox(xs);
    });
}

@benchmark(skip = "disabled for demo")
func benchSkipped() {
    panic("skipped benchmark must not run");
}
EOF

# 5a. Default format
bench_out=$("$LUMEN" bench "$BENCH_DIR" --benchtime 15) || { echo "FAIL: lumen bench default"; exit 1; }
echo "$bench_out" | grep -q "BENCH calc_test::benchSecret/n32" || { echo "FAIL: missing benchSecret line: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "ns/op" || { echo "FAIL: missing ns/op: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "p50=" || { echo "FAIL: missing quantiles: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "BENCH calc_test::benchAlloc/list8" || { echo "FAIL: missing benchAlloc line: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "MB/s" || { echo "FAIL: missing MB/s: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "B/op" || { echo "FAIL: missing B/op: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "allocs/op" || { echo "FAIL: missing allocs/op: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "SKIP calc_test::benchSkipped (disabled for demo)" || { echo "FAIL: missing SKIP line: $bench_out"; exit 1; }
echo "$bench_out" | grep -q "=== Lumen Benchmark Suite: 2 ran, 0 failed, 1 skipped ===" || { echo "FAIL: wrong bench summary: $bench_out"; exit 1; }

# 5b. Go benchfmt format + --count 2 + --filter
bench_go=$("$LUMEN" bench "$BENCH_DIR" --format go --count 2 --benchtime 10 --filter benchSecret) || { echo "FAIL: lumen bench --format go"; exit 1; }
echo "$bench_go" | grep -q "^os: " || { echo "FAIL: missing go os header: $bench_go"; exit 1; }
echo "$bench_go" | grep -q "^arch: " || { echo "FAIL: missing go arch header: $bench_go"; exit 1; }
echo "$bench_go" | grep -q "^cpu: " || { echo "FAIL: missing go cpu header: $bench_go"; exit 1; }
go_lines=$(echo "$bench_go" | grep -c "^Benchmarkcalc_test::benchSecret/n32-")
if [ "$go_lines" -ne 2 ]; then
    echo "FAIL: expected 2 Benchmark lines for --count 2, got $go_lines: $bench_go"
    exit 1
fi
if echo "$bench_go" | grep -q "benchAlloc"; then
    echo "FAIL: --filter benchSecret should exclude benchAlloc: $bench_go"
    exit 1
fi

# 5c. --debug mode works
"$LUMEN" bench "$BENCH_DIR" --debug --benchtime 10 --filter benchSecret >/dev/null || { echo "FAIL: lumen bench --debug"; exit 1; }

# 5d. --deterministic is rejected for lumen bench
if "$LUMEN" bench "$BENCH_DIR" --deterministic >/dev/null 2>&1; then
    echo "FAIL: lumen bench --deterministic should fail"
    exit 1
fi

# 5e. Panicking benchmark is isolated and causes non-zero exit while remaining benchmarks still run
cat > "$BENCH_DIR/panic_bench_test.lm" <<'EOF'
import std.testing.bench;

@benchmark
func benchA_Panics() {
    panic("intentional benchmark failure");
}

@benchmark
func benchB_Ok() {
    bench.measure("ok", func() {
        bench.blackBox(42i64);
    });
}
EOF
panic_out=$("$LUMEN" bench "$BENCH_DIR/panic_bench_test.lm" --benchtime 10 2>&1)
panic_rc=$?
if [ "$panic_rc" -eq 0 ]; then
    echo "FAIL: panicking benchmark should exit non-zero"
    exit 1
fi
echo "$panic_out" | grep -q "FAIL panic_bench_test::benchA_Panics" || { echo "FAIL: missing FAIL line: $panic_out"; exit 1; }
echo "$panic_out" | grep -q "BENCH panic_bench_test::benchB_Ok/ok" || { echo "FAIL: subsequent benchmark did not run: $panic_out"; exit 1; }
echo "$panic_out" | grep -q "=== Lumen Benchmark Suite: 1 ran, 1 failed, 0 skipped ===" || { echo "FAIL: wrong failure summary: $panic_out"; exit 1; }

# -------------------------------------------------------------------------
# 6. Regression tests for fmt spacing, doc root mod.lm / array lengths /
#    unclosed backticks, CLI flag validation, and LSP URI / completion / rename
# -------------------------------------------------------------------------
FMT_REG_IN='func f(a: in[i32], b: inout[u8]) -> i32 {
    var ps: [4]*const u8 = [cast!(*const u8)(0usize); 4];
    let _ = ps;
    let _ = b;
    if a.len() > 0usize {
        return a[0usize] * 2;
    } else {
        return 0;
    }
}
'
FMT_REG_OUT=$(printf "%s" "$FMT_REG_IN" | "$LUMEN" fmt) || { echo "FAIL: lumen fmt spacing regression"; exit 1; }
echo "$FMT_REG_OUT" | grep -Fq "func f(a: in [i32], b: inout [u8])" || { echo "FAIL: fmt broke in/inout slice spacing: $FMT_REG_OUT"; exit 1; }
echo "$FMT_REG_OUT" | grep -Fq "[4]*const u8" || { echo "FAIL: fmt broke [4]*const u8 spacing: $FMT_REG_OUT"; exit 1; }
echo "$FMT_REG_OUT" | grep -Fq "return a[0usize] * 2;" || { echo "FAIL: fmt broke a[0] * 2 spacing: $FMT_REG_OUT"; exit 1; }
echo "$FMT_REG_OUT" | grep -Fq "} else {" || { echo "FAIL: fmt broke } else { spacing: $FMT_REG_OUT"; exit 1; }

# Reject conflicting fmt flags `-w --check`
if "$LUMEN" fmt -w --check "$TMPDIR_TOOL" >/dev/null 2>&1; then
    echo "FAIL: lumen fmt -w --check should fail"
    exit 1
fi

# Doc directory mode with root mod.lm, fixed array length, struct conformance, and unclosed backtick
DOC_MOD_DIR="$TMPDIR_TOOL/mywidget"
DOC_MOD_OUT="$TMPDIR_TOOL/mywidget_docs"
mkdir -p "$DOC_MOD_DIR"
cat > "$DOC_MOD_DIR/mod.lm" <<'EOF'
// Widget module with unclosed `backtick in docs.

pub interface Drawable {
    func draw(self: in Self);
}

// A fixed-buffer widget.
pub struct Widget : Drawable {
    pub buf: [16]u8,
}

pub func draw(self: in Widget) {}
EOF
"$LUMEN" doc "$DOC_MOD_DIR" -o "$DOC_MOD_OUT" --format all >/dev/null || { echo "FAIL: lumen doc dir mod.lm"; exit 1; }
[ -f "$DOC_MOD_OUT/mywidget.md" ] || { echo "FAIL: root mod.lm should derive module name 'mywidget'"; exit 1; }
[ -f "$DOC_MOD_OUT/mywidget.html" ] || { echo "FAIL: missing mywidget.html"; exit 1; }
grep -Fq "[16]u8" "$DOC_MOD_OUT/mywidget.md" || { echo "FAIL: doc erased array length [16]u8"; exit 1; }
grep -Fq "pub struct Widget: Drawable" "$DOC_MOD_OUT/mywidget.md" || { echo "FAIL: doc omitted struct conformance"; exit 1; }
if grep -Fq "<code>backtick in docs.</code>" "$DOC_MOD_OUT/mywidget.html"; then
    echo "FAIL: unclosed backtick should not wrap trailing text in <code>"
    exit 1
fi

# CLI validation: missing flag values, unknown lsp flags, --emit-c-only without --emit-c, run -- args
missing_o=$("$LUMEN" build "$DOC_MOD_DIR/mod.lm" -o 2>&1)
[ $? -ne 0 ] && echo "$missing_o" | grep -Fq "missing value for '-o'" || { echo "FAIL: expected missing value for -o, got: $missing_o"; exit 1; }

if "$LUMEN" lsp --bogus-flag >/dev/null 2>&1; then
    echo "FAIL: lumen lsp --bogus-flag should fail"
    exit 1
fi

if "$LUMEN" build "$DOC_MOD_DIR/mod.lm" --emit-c-only >/dev/null 2>&1; then
    echo "FAIL: --emit-c-only without --emit-c should fail"
    exit 1
fi

cat > "$TMPDIR_TOOL/echo_args.lm" <<'EOF'
import std.io;
import std.os;

func main() -> i32 {
    let args = os.args();
    if args.len() != 3usize { return 1; }
    io.printf("%s:%s\n", args[1usize], args[2usize]);
    return 0;
}
EOF
args_out=$("$LUMEN" run "$TMPDIR_TOOL/echo_args.lm" -- hello world) || { echo "FAIL: lumen run -- args"; exit 1; }
[ "$args_out" = "hello:world" ] || { echo "FAIL: expected hello:world, got '$args_out'"; exit 1; }

# LSP regression: `+` in file:// URI path, completion keyword list, and struct field rename
PLUS_DIR="$TMPDIR_TOOL/c++proj"
mkdir -p "$PLUS_DIR"
cat > "$PLUS_DIR/main.lm" <<'EOF'
struct Item {
    pub count: i32,
}

func main() -> i32 {
    let it = Item { count: 7 };
    return it.count;
}
EOF

python3 - "$LUMEN" "$PLUS_DIR/main.lm" <<'PY'
import json, subprocess, sys

lumen_bin, src_path = sys.argv[1], sys.argv[2]
with open(src_path, "r") as f:
    src = f.read()
uri = "file://" + src_path

def send(proc, obj):
    body = json.dumps(obj).encode("utf-8")
    proc.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body)
    proc.stdin.flush()

def recv(proc):
    clen = None
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("EOF from lumen lsp")
        line = line.strip()
        if not line:
            break
        k, v = line.decode("ascii").split(":", 1)
        if k.lower() == "content-length":
            clen = int(v.strip())
    return json.loads(proc.stdout.read(clen).decode("utf-8"))

proc = subprocess.Popen([lumen_bin, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"processId": None, "rootUri": None, "capabilities": {}}})
r1 = recv(proc)
assert "result" in r1

send(proc, {"jsonrpc": "2.0", "method": "textDocument/didOpen",
            "params": {"textDocument": {"uri": uri, "languageId": "lumen", "version": 1, "text": src}}})
d1 = recv(proc)
assert d1["params"]["diagnostics"] == [], f"expected no diagnostics for c++proj path, got {d1}"

# Completion: `copy` must not appear, `export` must appear
send(proc, {"jsonrpc": "2.0", "id": 2, "method": "textDocument/completion",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 4, "character": 0}}})
r2 = recv(proc)
labels = {item["label"] for item in r2["result"]["items"]}
assert "copy" not in labels, "removed non-keyword 'copy' still in completions"
assert "export" in labels, "'export' keyword missing from completions"

# Rename struct field `count` at line 6 (`return it.count;`, col 15)
send(proc, {"jsonrpc": "2.0", "id": 3, "method": "textDocument/rename",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 6, "character": 15}, "newName": "total"}})
r3 = recv(proc)
assert r3["result"] is not None, f"expected struct field rename WorkspaceEdit, got {r3}"
changes = r3["result"]["changes"]
edits = changes[uri]
assert len(edits) == 3, f"expected 3 field rename edits (decl, lit, access), got {edits}"
assert all(e["newText"] == "total" for e in edits)

send(proc, {"jsonrpc": "2.0", "id": 4, "method": "shutdown", "params": None})
recv(proc)
send(proc, {"jsonrpc": "2.0", "method": "exit", "params": None})
assert proc.wait(timeout=5) == 0
PY
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "FAIL: lumen lsp regression test (URI +, completion, field rename) failed (exit $rc)"
    exit 1
fi

# -------------------------------------------------------------------------
# 7. Regression tests for `lumen fmt` syntax preservation, `lumen doc` FFI,
#    `lumen lsp` UTF-8 safety, and multi-TU C11 linking (`lumen_rt.h`)
# -------------------------------------------------------------------------
cat > "$TMPDIR_TOOL/fmt_edge.lm" <<'EOF'
interface Show {
    func show(self: in Self) -> i32;
}

func show(self: in *const i32) -> i32 {
    return 0;
}

impl Show for *const i32;

func f(a: bool, b: bool) -> (i32, i32) {
    if !(a && b) {
        let (x, y) = (1, 2);
        return (x, y);
    }
    return (3, 4);
}
EOF

"$LUMEN" fmt < "$TMPDIR_TOOL/fmt_edge.lm" > "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt edge cases"; exit 1; }
grep -Fq "if !(a && b)" "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt corrupted 'if !(a && b)'"; cat "$TMPDIR_TOOL/fmt_edge_out.lm"; exit 1; }
grep -Fq "let (x, y) = (1, 2);" "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt corrupted 'let (x, y)'"; cat "$TMPDIR_TOOL/fmt_edge_out.lm"; exit 1; }
grep -Fq "return (x, y);" "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt corrupted 'return (x, y)'"; cat "$TMPDIR_TOOL/fmt_edge_out.lm"; exit 1; }
grep -Fq "impl Show for *const i32;" "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt corrupted '*const i32'"; cat "$TMPDIR_TOOL/fmt_edge_out.lm"; exit 1; }
"$LUMEN" fmt --check "$TMPDIR_TOOL/fmt_edge_out.lm" || { echo "FAIL: lumen fmt edge output not idempotent"; exit 1; }
if "$LUMEN" fmt -w </dev/null >/dev/null 2>&1; then
    echo "FAIL: lumen fmt -w with no paths should fail"
    exit 1
fi

# Doc test for export "C", @layout(C), and extern "C"
cat > "$TMPDIR_TOOL/ffi_doc.lm" <<'EOF'
// FFI documentation module.

// C-compatible point.
@layout(C)
pub struct CPoint {
    pub x: i32,
    pub y: i32,
}

// Exported sum function.
pub export "C" func c_sum(p: CPoint) -> i32 {
    return p.x + p.y;
}

pub extern "C" {
    // External C helper.
    func c_ext_helper(a: i32) -> i32;
}
EOF

"$LUMEN" doc "$TMPDIR_TOOL/ffi_doc.lm" -o "$TMPDIR_TOOL/docs_ffi" --format markdown >/dev/null || { echo "FAIL: lumen doc ffi"; exit 1; }
grep -Fq '@layout(C) pub struct CPoint' "$TMPDIR_TOOL/docs_ffi/ffi_doc.md" || { echo "FAIL: doc missing @layout(C)"; cat "$TMPDIR_TOOL/docs_ffi/ffi_doc.md"; exit 1; }
grep -Fq 'pub export "C" func c_sum' "$TMPDIR_TOOL/docs_ffi/ffi_doc.md" || { echo "FAIL: doc missing export \"C\""; cat "$TMPDIR_TOOL/docs_ffi/ffi_doc.md"; exit 1; }
grep -Fq 'pub extern "C" func c_ext_helper' "$TMPDIR_TOOL/docs_ffi/ffi_doc.md" || { echo "FAIL: doc missing extern \"C\""; cat "$TMPDIR_TOOL/docs_ffi/ffi_doc.md"; exit 1; }

# LSP UTF-8 multibyte safety & positionEncoding
cat > "$TMPDIR_TOOL/utf8_lsp.lm" <<'EOF'
func main() -> i32 {
    let msg = "héllo 🌍 world";
    return cast!(i32)(msg.len());
}
EOF

python3 - "$LUMEN" "$TMPDIR_TOOL/utf8_lsp.lm" <<'PY'
import json, subprocess, sys

lumen_bin, src_path = sys.argv[1], sys.argv[2]
with open(src_path, "r", encoding="utf-8") as f:
    src = f.read()
uri = "file://" + src_path

def send(proc, obj):
    body = json.dumps(obj).encode("utf-8")
    proc.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body)
    proc.stdin.flush()

def recv(proc):
    clen = None
    while True:
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("EOF from lumen lsp")
        line = line.strip()
        if not line:
            break
        k, v = line.decode("ascii").split(":", 1)
        if k.lower() == "content-length":
            clen = int(v.strip())
    return json.loads(proc.stdout.read(clen).decode("utf-8"))

proc = subprocess.Popen([lumen_bin, "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"processId": None, "rootUri": None, "capabilities": {}}})
r1 = recv(proc)
assert r1["result"]["capabilities"].get("positionEncoding") == "utf-8", f"missing utf-8 positionEncoding: {r1}"
send(proc, {"jsonrpc": "2.0", "method": "textDocument/didOpen",
            "params": {"textDocument": {"uri": uri, "languageId": "lumen", "version": 1, "text": src}}})
d1 = recv(proc)
assert d1["params"]["diagnostics"] == [], f"unexpected diagnostics: {d1}"
# Query completion mid-multibyte UTF-8 line (must never panic!)
send(proc, {"jsonrpc": "2.0", "id": 2, "method": "textDocument/completion",
            "params": {"textDocument": {"uri": uri}, "position": {"line": 1, "character": 17}}})
r2 = recv(proc)
assert "result" in r2
send(proc, {"jsonrpc": "2.0", "id": 3, "method": "shutdown", "params": None})
recv(proc)
send(proc, {"jsonrpc": "2.0", "method": "exit", "params": None})
assert proc.wait(timeout=5) == 0
PY
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "FAIL: lumen lsp UTF-8 test failed (exit $rc)"
    exit 1
fi

# Multi-TU C11 linking test (`export "C"` + C host including `lumen_rt.h`)
cat > "$TMPDIR_TOOL/lib_export.lm" <<'EOF'
pub export "C" func lm_multi_add(a: i32, b: i32) -> i32 {
    return a + b;
}
EOF

cat > "$TMPDIR_TOOL/host.c" <<'EOF'
#include "lumen_rt.h"
#include <stdio.h>
extern int32_t lm_multi_add(int32_t a, int32_t b);
int main(int argc, char **argv) {
    lm_sys_init_args(argc, argv);
    lm_conc_init();
    lm_string s = lm_string_from(lm_str_lit("ok", 2));
    int32_t sum = lm_multi_add(19, 23);
    int ok = (sum == 42 && s.len == 2);
    lm_string_drop(&s);
    return ok ? 0 : 1;
}
EOF

"$LUMEN" build "$TMPDIR_TOOL/lib_export.lm" --emit-c "$TMPDIR_TOOL/lib_export.c" --emit-c-only || { echo "FAIL: multi-TU emit-c"; exit 1; }
cc -std=c11 -fno-strict-aliasing -O2 -Wall -Wextra -Werror -Iruntime -c "$TMPDIR_TOOL/lib_export.c" -o "$TMPDIR_TOOL/lib_export.o" || { echo "FAIL: multi-TU cc lib"; exit 1; }
cc -std=c11 -fno-strict-aliasing -O2 -Wall -Wextra -Werror -Iruntime -c "$TMPDIR_TOOL/host.c" -o "$TMPDIR_TOOL/host.o" || { echo "FAIL: multi-TU cc host"; exit 1; }
cc "$TMPDIR_TOOL/lib_export.o" "$TMPDIR_TOOL/host.o" -o "$TMPDIR_TOOL/multi_tu_bin" -lpthread -lm || { echo "FAIL: multi-TU link"; exit 1; }
"$TMPDIR_TOOL/multi_tu_bin" || { echo "FAIL: multi-TU run"; exit 1; }
